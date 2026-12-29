"""Read-only ROS discovery and thread-safe snapshots for the Robots tab."""

from __future__ import annotations

from dataclasses import dataclass, replace
from threading import Event, Lock, Thread
from time import monotonic
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from lerobot_interfaces.msg import RobotInfo
    from rclpy.client import Client
    from rclpy.node import Node
    from rclpy.task import Future

HEARTBEAT_TIMEOUT = 3.0
CONTROLLER_POLL_PERIOD = 1.0
LIST_CONTROLLERS_TYPE = "controller_manager_msgs/srv/ListControllers"
SEVERITIES = {0: "OK", 1: "WARN", 2: "ERROR", 3: "STALE"}


@dataclass(frozen=True)
class Heartbeat:
    hardware_id: str
    namespace: str
    received: float
    level: int
    message: str
    values: dict[str, str]

    def offline(self, now: float) -> bool:
        return now - self.received >= HEARTBEAT_TIMEOUT


@dataclass(frozen=True)
class ControllerState:
    name: str
    plugin_type: str
    state: str
    claimed_interfaces: tuple[str, ...]


@dataclass(frozen=True)
class ControllerReadout:
    manager: str = ""
    message: str = "Waiting for ListControllers service…"
    controllers: tuple[ControllerState, ...] | None = None


@dataclass(frozen=True)
class _ControllerRequest:
    selection_revision: int
    service: str
    client: Client
    future: Future

    def cancel(self) -> None:
        self.client.remove_pending_request(self.future)
        self.future.cancel()


def _controller_services(graph: list[tuple[str, list[str]]], namespace: str) -> set[str]:
    return {
        service
        for service, types in graph
        if LIST_CONTROLLERS_TYPE in types
        and service.endswith("/list_controllers")
        and service.count("/") >= 2
        and (service.rsplit("/", 2)[0] or "/") == namespace
    }


class RobotMonitor:
    def __init__(self) -> None:
        self._stop = Event()
        self._lock = Lock()
        self._thread = Thread(target=self._listen, name="robot-monitor")
        self._heartbeats: dict[str, Heartbeat] = {}
        self._info: dict[tuple[str, str], RobotInfo] = {}
        self._error = ""
        self._selected_robot: str | None = None
        self._selection_revision = 0
        self._controller_readout = ControllerReadout()

    def start(self) -> None:
        self._thread.start()

    def close(self) -> None:
        self._stop.set()
        if self._thread.ident is not None:
            self._thread.join()

    def snapshot(self) -> tuple[tuple[tuple[Heartbeat, RobotInfo | None], ...], str]:
        with self._lock:
            robots = tuple(
                (beat, self._info.get((beat.namespace, beat.hardware_id)))
                for beat in self._heartbeats.values()
            )
            return robots, self._error

    def select_robot(self, hardware_id: str | None) -> None:
        with self._lock:
            if hardware_id != self._selected_robot:
                self._selected_robot = hardware_id
                self._selection_revision += 1
                self._controller_readout = ControllerReadout()

    def controller_readout(self) -> ControllerReadout:
        with self._lock:
            return self._controller_readout

    def _publish_controller_readout(self, revision: int, readout: ControllerReadout) -> None:
        with self._lock:
            if revision != self._selection_revision:
                return
            previous = self._controller_readout
            if readout.message and (not readout.manager or readout.manager == previous.manager):
                readout = replace(readout, controllers=previous.controllers)
            self._controller_readout = readout

    def _poll_controllers(
        self, node: Node, clients: dict[str, Client], pending: _ControllerRequest | None, now: float
    ) -> _ControllerRequest | None:
        from controller_manager_msgs.srv import ListControllers

        with self._lock:
            beat = (
                self._heartbeats.get(self._selected_robot)
                if self._selected_robot is not None
                else None
            )
            revision = self._selection_revision
        if beat is None or beat.offline(now):
            if pending is not None:
                pending.cancel()
            self._publish_controller_readout(revision, ControllerReadout())
            return None

        services = _controller_services(node.get_service_names_and_types(), beat.namespace)
        if len(services) != 1:
            if pending is not None:
                pending.cancel()
            message = (
                "Multiple Controller Managers in this namespace."
                if services
                else "Controller Manager unavailable. Waiting for ListControllers service…"
            )
            self._publish_controller_readout(revision, ControllerReadout(message=message))
            return None

        service = next(iter(services))
        manager = service.rsplit("/", 1)[0]
        if service not in clients:
            clients[service] = node.create_client(ListControllers, service)
        client = clients[service]
        if not client.service_is_ready():
            if pending is not None:
                pending.cancel()
            self._publish_controller_readout(
                revision, ControllerReadout(manager, "ListControllers service unavailable.")
            )
            return None

        if pending is not None:
            self._finish_controller_request(pending, revision, service)
        try:
            return _ControllerRequest(
                revision, service, client, client.call_async(ListControllers.Request())
            )
        except Exception:
            self._publish_controller_readout(
                revision, ControllerReadout(manager, "ListControllers request failed.")
            )
            return None

    def _finish_controller_request(
        self, request: _ControllerRequest, revision: int, service: str
    ) -> None:
        if request.selection_revision != revision or request.service != service:
            request.cancel()
            self._publish_controller_readout(revision, ControllerReadout(service.rsplit("/", 1)[0]))
            return

        manager = service.rsplit("/", 1)[0]
        if not request.future.done():
            request.cancel()
            self._publish_controller_readout(
                revision, ControllerReadout(manager, "ListControllers request timed out.")
            )
            return
        try:
            controllers = tuple(
                ControllerState(
                    entry.name, entry.type, entry.state, tuple(entry.claimed_interfaces)
                )
                for entry in request.future.result().controller
            )
        except Exception:
            self._publish_controller_readout(
                revision, ControllerReadout(manager, "ListControllers response failed.")
            )
        else:
            self._publish_controller_readout(revision, ControllerReadout(manager, "", controllers))

    def _listen(self) -> None:
        try:
            self._spin()
        except ImportError as error:
            with self._lock:
                self._error = f"ROS monitoring unavailable: {error}. Start with pixi run tui."
        except Exception as error:
            with self._lock:
                self._error = f"ROS monitoring stopped: {error}"

    def _spin(self) -> None:
        import rclpy
        from rclpy.context import Context
        from rclpy.executors import SingleThreadedExecutor
        from rclpy.signals import SignalHandlerOptions

        context = Context()
        rclpy.init(args=[], context=context, signal_handler_options=SignalHandlerOptions.NO)
        try:
            node = rclpy.create_node(
                "lerobot_tui_monitor",
                context=context,
                enable_rosout=False,
                start_parameter_services=False,
            )
            executor = SingleThreadedExecutor(context=context)
            pending = None
            clients: dict[str, Client] = {}
            next_poll = monotonic()
            try:
                self._subscribe(node)
                executor.add_node(node)
                while not self._stop.is_set() and context.ok():
                    executor.spin_once(timeout_sec=0.1)
                    now = monotonic()
                    # Each poll retires the previous request before sending a new one.
                    if not self._stop.is_set() and now >= next_poll:
                        pending = self._poll_controllers(node, clients, pending, now)
                        next_poll = now + CONTROLLER_POLL_PERIOD
            finally:
                if pending is not None:
                    pending.cancel()
                executor.shutdown()
                node.destroy_node()
        finally:
            context.try_shutdown()

    def _subscribe(self, node: Node) -> None:
        from diagnostic_msgs.msg import DiagnosticArray
        from lerobot_interfaces.msg import RobotInfo
        from rclpy.exceptions import InvalidNamespaceException
        from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
        from rclpy.validate_namespace import validate_namespace

        info_qos = QoSProfile(
            depth=1,
            reliability=ReliabilityPolicy.RELIABLE,
            durability=DurabilityPolicy.TRANSIENT_LOCAL,
        )
        subscribed = set()

        def save_info(namespace: str, message: RobotInfo) -> None:
            if message.robot_namespace == namespace and message.hardware_id:
                with self._lock:
                    self._info[namespace, message.hardware_id] = message

        def receive(message: DiagnosticArray) -> None:
            for status in message.status:
                values = {entry.key: entry.value for entry in status.values}
                namespace = values.get("robot_namespace", "")
                if not (
                    status.name.endswith(": Hardware Health")
                    and status.hardware_id
                    and namespace.startswith("/")
                    and values.get("hardware_name")
                    and "communication_status" in values
                    and "lifecycle_state" in values
                ):
                    continue
                try:
                    validate_namespace(namespace)
                except InvalidNamespaceException:
                    continue
                if namespace not in subscribed:
                    node.create_subscription(
                        RobotInfo,
                        f"{namespace.rstrip('/')}/robot_info",
                        lambda info, ns=namespace: save_info(ns, info),
                        info_qos,
                    )
                    subscribed.add(namespace)
                # Jazzy represents the ROS byte field as bytes in Python.
                level = status.level
                if isinstance(level, bytes):
                    level = int.from_bytes(level, "big")
                beat = Heartbeat(
                    status.hardware_id,
                    namespace,
                    monotonic(),
                    level,
                    status.message,
                    values,
                )
                with self._lock:
                    self._heartbeats[beat.hardware_id] = beat

        # diagnostic_updater uses a reliable, volatile publisher.
        node.create_subscription(DiagnosticArray, "/diagnostics", receive, 10)
