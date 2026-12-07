"""Read-only ROS discovery and thread-safe snapshots for the Robots tab."""

from dataclasses import dataclass
from threading import Event, Lock, Thread
from time import monotonic

HEARTBEAT_TIMEOUT = 3.0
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


class RobotMonitor:
    def __init__(self) -> None:
        self._stop = Event()
        self._lock = Lock()
        self._thread = Thread(target=self._listen, name="robot-monitor")
        self._heartbeats: dict[str, Heartbeat] = {}
        self._info = {}
        self._error = ""

    def start(self) -> None:
        self._thread.start()

    def close(self) -> None:
        self._stop.set()
        if self._thread.ident is not None:
            self._thread.join()

    def snapshot(self):
        with self._lock:
            robots = tuple(
                (beat, self._info.get((beat.namespace, beat.hardware_id)))
                for beat in self._heartbeats.values()
            )
            return robots, self._error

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
            try:
                self._subscribe(node)
                executor.add_node(node)
                while not self._stop.is_set() and context.ok():
                    executor.spin_once(timeout_sec=0.1)
            finally:
                executor.shutdown()
                node.destroy_node()
        finally:
            context.try_shutdown()

    def _subscribe(self, node) -> None:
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

        def save_info(namespace, message):
            if message.robot_namespace == namespace and message.hardware_id:
                with self._lock:
                    self._info[namespace, message.hardware_id] = message

        def receive(message):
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
