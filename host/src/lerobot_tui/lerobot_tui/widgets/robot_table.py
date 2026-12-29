from __future__ import annotations

from collections.abc import Iterable
from itertools import zip_longest
from time import monotonic
from typing import TYPE_CHECKING

from rich.text import Text
from textual import events
from textual.app import ComposeResult
from textual.containers import Grid, Vertical, VerticalScroll
from textual.widgets import DataTable, Static

from lerobot_tui.backends.robot_monitor import SEVERITIES, ControllerState, Heartbeat, RobotMonitor

if TYPE_CHECKING:
    from lerobot_interfaces.msg import RobotInfo

ROBOT_LOGO = r"""
    ____        __          __
   / __ \____  / /_  ____  / /______
  / /_/ / __ \/ __ \/ __ \/ __/ ___/
 / _, _/ /_/ / /_/ / /_/ / /_(__  )
/_/ |_|\____/_.___/\____/\__/____/
""".strip("\n")

UNAVAILABLE = "Unavailable"
COLUMNS = ("Namespace", "Model", "Type", "DOF", "Lifecycle", "Health")
CONTROLLER_COLUMNS = ("Name", "Type", "State")
STYLES = {0: "green", 1: "yellow", 2: "red", 3: "yellow"}
HISTORICAL_STYLE = "dim grey70"


def available(value: str | int | None) -> str | int:
    return value if value is not None and value not in ("", "unavailable") else UNAVAILABLE


def flag(value: str | None, yes: str = "Yes", no: str = "No") -> str:
    return {"true": yes, "false": no}.get(value or "", UNAVAILABLE)


def milliseconds(value: str | None) -> str:
    return f"{value} ms" if value and value.isdecimal() else UNAVAILABLE


def fields(entries: Iterable[tuple[str | None, str | int | None]]) -> str:
    return "\n".join(f"{label}: {available(value)}" for label, value in entries)


def identity(beat: Heartbeat, info: RobotInfo | None) -> tuple[str, str, str, int | None]:
    return (
        beat.namespace,
        info.model if info else "",
        info.robot_type if info else "",
        info.dof or None if info else None,
    )


def configuration(beat: Heartbeat, info: RobotInfo | None) -> str:
    namespace, model, robot_type, dof = identity(beat, info)
    return fields(
        [
            ("Hardware ID", beat.hardware_id),
            ("Namespace", namespace),
            ("Model", model),
            ("Type", robot_type),
            ("DOF", dof),
            ("Gripper", info.gripper_type if info else None),
            ("Backend", info.hardware_plugin if info else None),
            ("Port", info.port if info and info.port else beat.values.get("port")),
            ("Baud rate", info.baud_rate or None if info else None),
        ]
    )


def hardware_status(beat: Heartbeat, now: float) -> str:
    data = beat.values
    age = now - beat.received
    return fields(
        [
            ("Heartbeat", f"{age:.1f} s ago" + (" · OFFLINE" if beat.offline(now) else "")),
            ("Lifecycle", data.get("lifecycle_state")),
            ("Communication", data.get("communication_status")),
            ("Severity", SEVERITIES.get(beat.level)),
            ("Connection established", flag(data.get("connection_established"))),
            ("Guiding mode", flag(data.get("guiding_mode_active"), "Enabled", "Disabled")),
            ("Feedback", flag(data.get("feedback_received"), "Received", "Unavailable")),
            ("Feedback age at heartbeat", milliseconds(data.get("last_successful_read_age_ms"))),
            (
                "Motor monitoring",
                flag(data.get("motor_monitoring_available"), "Available", "Unavailable"),
            ),
            ("Monitored motors", data.get("monitored_motors")),
        ]
    )


def violations(data: dict[str, str], offline: bool) -> Text:
    groups: dict[str, list[str]] = {"Active violations": [], "Historical violations": []}
    stems = sorted(key[:-7] for key in data if key.startswith("motor.") and key.endswith(".active"))
    for stem in stems:
        parts = stem.split(".", 2)
        if len(parts) != 3:
            continue
        _, motor, metric = parts
        active = data.get(f"{stem}.active") == "true" and not offline
        group = "Active violations" if active else "Historical violations"
        sample = "pending" if not active and f"{stem}.pending.value" in data else "last"
        prefix = f"{stem}.{sample}"
        unit = data.get(f"{stem}.unit", "")
        joint = available(data.get(f"{stem}.joint"))
        value = available(data.get(f"{prefix}.value"))
        limit = available(data.get(f"{prefix}.limit"))
        age = milliseconds(data.get(f"{prefix}.age_ms"))
        groups[group].append(
            f"Motor {motor} · {joint} · {metric}: {value} / {limit} {unit} ({age})"
        )
    return Text("\n\n").join(
        Text(
            name + "\n" + "\n".join(samples),
            style="red" if name == "Active violations" else HISTORICAL_STYLE,
        )
        for name, samples in groups.items()
        if samples
    )


def diagnostic_details(beat: Heartbeat, now: float) -> Text:
    data = beat.values
    offline = beat.offline(now)
    message = Text()
    message.append(
        beat.message or UNAVAILABLE, style=HISTORICAL_STYLE if offline else STYLES.get(beat.level)
    )
    code = data.get("last_error_code")
    if code and code != "NONE":
        active = data.get("fault_latched") == "true" and not offline
        label = "Active error" if active else "Last error"
        message.append(
            "\n\n"
            + fields(
                [
                    (label, code),
                    ("Motor ID", data.get("last_error_motor_id")),
                    ("Joint", data.get("last_error_joint_name")),
                    ("Native source", data.get("last_error_native_source")),
                    ("Native code", data.get("last_error_native_code")),
                    ("Native name", data.get("last_error_native_name")),
                    ("Detail", data.get("last_error_detail")),
                    ("Error age at heartbeat", milliseconds(data.get("last_error_age_ms"))),
                ]
            ),
            style="red" if active else HISTORICAL_STYLE,
        )
    elif data.get("error_code") not in (None, "", "NONE"):
        message.append(
            f"\n\n{'Last' if offline else 'Active'} error: {data['error_code']}",
            style=HISTORICAL_STYLE if offline else "red",
        )
    limits = violations(data, offline)
    if limits:
        message.append("\n\n")
        message.append(limits)
    return message


class RobotsView(VerticalScroll):
    def __init__(self, monitor: RobotMonitor) -> None:
        super().__init__()
        self.monitor = monitor
        self._robots: dict[str, tuple[Heartbeat, RobotInfo | None]] = {}
        self._cells: dict[str, tuple[object, ...]] = {}
        self._content: dict[str, str | Text] = {}
        self._active = False
        self._controller_rows: tuple[ControllerState, ...] = ()

    def compose(self) -> ComposeResult:
        yield Static(ROBOT_LOGO, id="robots-logo", markup=False)
        yield Static("Discovered Robots (0)", id="discovered-robots", classes="section-title")
        yield Static(
            "No robots discovered. Listening for /diagnostics…", id="robot-discovery-status"
        )
        yield DataTable(id="discovered-robot-table", cursor_type="row")
        with Vertical(id="robot-details"):
            yield Static("", id="selected-robot", classes="section-title", markup=False)
            with Grid(id="robot-panels"):
                for label, key in (
                    ("Robot Configuration", "robot-configuration"),
                    ("Hardware Status", "robot-health"),
                    ("Motor Configuration", "robot-motors"),
                    ("Diagnostics", "robot-diagnostics"),
                ):
                    with Vertical(classes="robot-panel"):
                        yield Static(label, classes="section-title")
                        yield Static("", id=key, markup=False)

            with Vertical(classes="robot-panel"):
                yield Static("Controllers", classes="section-title")
                yield Static("", id="controller-status", markup=False)
                controller_table: DataTable[Text] = DataTable(
                    id="controller-table", show_cursor=False, cursor_type="none"
                )
                controller_table.display = False
                yield controller_table

    def on_mount(self) -> None:
        table = self.query_one("#discovered-robot-table", DataTable)
        for column in COLUMNS:
            table.add_column(column, key=column)
        controller_table = self.query_one("#controller-table", DataTable)
        controller_table.add_columns(*CONTROLLER_COLUMNS)
        self.refresh_robots()
        self.set_interval(0.25, self.refresh_robots)

    def on_resize(self, event: events.Resize) -> None:
        self.set_class(event.size.width < 90, "narrow")

    def refresh_robots(self) -> None:
        robots, error = self.monitor.snapshot()
        now = monotonic()
        self._robots = {beat.hardware_id: (beat, info) for beat, info in robots}
        self._show("discovered-robots", f"Discovered Robots ({len(robots)})")
        status = self.query_one("#robot-discovery-status", Static)
        status.display = bool(error or not robots)
        self._show(
            "robot-discovery-status", error or "No robots discovered. Listening for /diagnostics…"
        )
        self.query_one("#discovered-robot-table", DataTable).display = bool(robots)
        for beat, info in robots:
            self._update_row(beat, info, now)
        self._show_selected(now)

    def _show(self, key: str, content: str | Text) -> None:
        if self._content.get(key) != content:
            self.query_one(f"#{key}", Static).update(content)
            self._content[key] = content

    def _update_row(self, beat: Heartbeat, info: RobotInfo | None, now: float) -> None:
        data = beat.values
        health = (
            "OFFLINE"
            if beat.offline(now)
            else {
                0: data.get("communication_status", UNAVAILABLE),
                1: "WARN",
                2: "ERROR",
                3: "STALE",
            }.get(beat.level, UNAVAILABLE)
        )
        style = "dim" if beat.offline(now) else STYLES.get(beat.level, "dim")
        values = (*identity(beat, info), data.get("lifecycle_state"), (health, style))
        table = self.query_one("#discovered-robot-table", DataTable)
        previous = self._cells.get(beat.hardware_id)
        if previous == values:
            return
        cells = [
            Text(str(value), "dim" if value == UNAVAILABLE else "")
            for value in map(available, values[:-1])
        ]
        cells.append(Text(health, style))
        if previous is None:
            table.add_row(*cells, key=beat.hardware_id)
        else:
            for column, before, after, cell in zip(COLUMNS, previous, values, cells, strict=True):
                if before != after:
                    table.update_cell(beat.hardware_id, column, cell, update_width=True)
        self._cells[beat.hardware_id] = values

    def set_active(self, active: bool) -> None:
        self._active = active
        if active:
            self._show_selected(monotonic())
        else:
            self.monitor.select_robot(None)

    def on_data_table_row_highlighted(self, event: DataTable.RowHighlighted) -> None:
        if event.data_table.id == "discovered-robot-table":
            self._show_selected(monotonic())

    def _show_selected(self, now: float) -> None:
        details = self.query_one("#robot-details")
        table = self.query_one("#discovered-robot-table", DataTable)
        details.display = bool(table.row_count)
        if not table.row_count:
            return
        key = table.coordinate_to_cell_key(table.cursor_coordinate).row_key.value
        assert key is not None
        beat, info = self._robots[key]
        if self._active:
            self.monitor.select_robot(beat.hardware_id)
        self._show_controllers(beat.offline(now))
        self._show("selected-robot", f"Selected Robot: {beat.hardware_id}")
        self._show("robot-configuration", configuration(beat, info))
        status = hardware_status(beat, now)
        self._show("robot-health", "Last known state\n" + status if beat.offline(now) else status)
        motors = zip_longest(info.joint_names, info.motor_ids) if info else ()
        self._show("robot-motors", fields(motors) or UNAVAILABLE)
        self._show("robot-diagnostics", diagnostic_details(beat, now))

    def _show_controllers(self, offline: bool) -> None:
        readout = self.monitor.controller_readout()
        status = []
        if readout.manager and not offline:
            status.append(f"Controller Manager: {readout.manager}")
        if offline:
            status.append("Robot offline. Controller information unavailable.")
        elif readout.message:
            status.append(readout.message)
        elif readout.controllers == ():
            status.append("No controllers loaded.")

        unavailable = offline or bool(readout.message)
        if unavailable and readout.controllers is not None:
            status.append("Previously received controller information is no longer live.")
        self._show("controller-status", "\n".join(status))
        self._show_controller_rows(() if unavailable else readout.controllers or ())

    def _show_controller_rows(self, controllers: tuple[ControllerState, ...]) -> None:
        if controllers == self._controller_rows:
            return
        table = self.query_one("#controller-table", DataTable)
        scroll_x = table.scroll_x
        table.clear()
        for controller in controllers:
            state = controller.state.upper() or "UNAVAILABLE"
            if state == "ACTIVE":
                style = "green"
            elif state in ("INACTIVE", "FINALIZED", "UNAVAILABLE"):
                style = HISTORICAL_STYLE
            else:
                style = "yellow"
                if state != "UNCONFIGURED":
                    state = "UNKNOWN"
            table.add_row(
                Text(controller.name),
                Text(controller.plugin_type.rsplit("/", 1)[-1]),
                Text(state, style=style),
            )
        table.display = bool(controllers)
        table.scroll_to(x=scroll_x, animate=False)
        self._controller_rows = controllers
