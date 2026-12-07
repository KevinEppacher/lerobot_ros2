# lerobot_ros2_control

## Overview

`lerobot_ros2_control` exports the
[`lerobot_ros2_control/LeRobotSystemHardware` system plugin](lerobot_ros2_control.xml).
It maps ROS 2 joint commands and feedback to a robot hardware backend.

## Architecture

The ROS 2 controller manager loads the system plugin from the robot description.
The system plugin loads a [`lerobot::Robot` backend](../lerobot_cpp/README.md)
through pluginlib. The stock SO-101 descriptions select
[`hiwonder_lerobot_cpp/Robot`](../hiwonder_lerobot_cpp/README.md), which handles
servo communication through [`hiwonder_servo_driver`](../hiwonder_servo_driver/README.md).

## Configuration

Set these hardware parameters in the URDF's `ros2_control` block.

| Parameter | Purpose |
| --- | --- |
| `robot_plugin` | Required pluginlib lookup name for the backend. |
| `port` | Required serial device path passed to the backend. |
| `baud_rate` | Required serial baud rate passed to the backend. |
| `calibration_file` | Required path to the joint calibration YAML. |
| `joint_prefix` | Optional prefix stripped from every controlled joint name for calibration lookup. Defaults to empty. |

Every controlled joint, including the gripper when present, must exist in the
URDF. Declare exactly one `position` command interface with numeric `min` and
`max` bounds, where `min < max`. Declare a `position` state interface.
Velocity, current, and extended telemetry interfaces are optional and can appear
in any order. The framework exports the URDF declarations. See the
[SO-101 control Xacros](../../lemodel/so101_description/urdf/control/).

Each controlled joint needs a calibration entry with a unique integer
`servo_id` from 0 to 253 and distinct signed 16-bit `lower_position` and
`upper_position` endpoints. Inverted raw endpoints are supported. The adapter
passes motor IDs to the backend in `ros2_control` joint declaration order.
Commands and feedback must follow that order. If `joint_prefix` is set, all
controlled joint names must start with it and the YAML keys omit it. See the
[calibration guide and examples](../../lemodel/so101_description/config/README.md).

The adapter maps raw positions to the configured joint bounds and uses the
same calibration slope for velocity. Backends supply velocity in raw position
ticks per second and current in milliamps, which the adapter converts to amps.
Position commands are clamped to the configured bounds before conversion.
If the backend rejects the converted targets, the adapter logs a warning and
skips the write. Read and write failures are reported to the controller manager.

## Usage

Use [SO-101 bringup](../../lebringup/lerobot_bringup/README.md) with the matching
robot description and calibration. Bringup starts the controller manager.
[MoveIt](../lerobot_moveit_config/README.md) connects to the arm and gripper
trajectory controllers started by bringup.

The adapter validates parameters at initialization and connects to the backend
during hardware configuration. Activation synchronizes position commands to
the measured positions before enabling torque. Deactivation disables torque.
Cleanup disconnects and releases the backend.

The hardware node's private `~/set_guiding_mode` service
(`std_srvs/srv/SetBool`) acknowledges the request when queued. The write cycle
applies the change. Guiding disables torque and suppresses position writes.
Leaving guiding mode synchronizes commands to measured positions before
re-enabling torque.

## Testing

From a built workspace, run the hardware-free tests for calibration conversion,
servo ID ordering, and initialization.

```bash
colcon test --packages-select lerobot_ros2_control --return-code-on-test-failure
```

## Robot information

Each hardware component publishes a `lerobot_interfaces/msg/RobotInfo` message
once on `robot_info` in its robot namespace. The publisher retains the
message for late subscribers as long as the hardware component exists.

```bash
ros2 topic echo /leader/robot_info \
    --qos-durability transient_local \
    --qos-reliability reliable \
    --once
```

The message describes the configured robot, including its backend plugin,
port, baud rate, and ordered joint names and motor IDs. Custom descriptions
can set the optional hardware parameters `robot_model`, `robot_type`,
`dof` (arm joints excluding the gripper), and `gripper_type`. Missing
metadata is represented by empty strings or a zero DOF. For example,
a robot in the `/lab/bench` namespace can report `robot_type: leader` and
`gripper_type: compliant`.

Use `hardware_id` to match this message to its dynamic health status on
`/diagnostics`. Robot information is published before connecting to the
hardware and can remain available after a connection or activation failure.

## Hardware diagnostics heartbeat

Each hardware component publishes a `Hardware Health` status on the standard
`/diagnostics` topic through its Controller Manager hardware node. The
`hardware_id` is the fully qualified hardware node name, for example
`/leader/leader_so101`. By default the updater uses that same qualified name
as the status prefix. Set the standard `diagnostic_updater.period` parameter
on the hardware node at startup to change the default period of one second.

| Level | Meaning |
| --- | --- |
| OK | Active with fresh complete feedback and no latched fault |
| WARN | Inactive, unconfigured, or awaiting initial feedback |
| ERROR | A structured hardware failure is latched |
| STALE | Expected complete feedback has gone missing for at least 500 ms |

Feedback freshness and error ages use `std::chrono::steady_clock`. The standard
updater uses the hardware node clock for heartbeat publication. Paused simulation
time can interrupt the heartbeat when `use_sim_time` is enabled.

Only complete state reads refresh feedback. Position synchronization,
writes, and torque commands do not update it. An unavailable feedback age is
reported as `unavailable`. Guiding mode reports the last applied software mode
and does not establish physical torque state.

A failed operation replaces the last error and latches the fault. The latch
survives lifecycle transitions and clears only after a successful connection
during reconfiguration or an explicit monitor reset. Successful reconfiguration
starts a fresh feedback session and retains the most recent error as historical
context. Backend disconnection clears the connection flag and feedback age
while retaining the current fault and last error. A monitor reset or component
destruction clears that history.
The heartbeat can report a failed startup while the hardware node and its
executor remain available. Initialization failures before node or diagnostics
setup can leave no heartbeat.

Consumers should track each hardware identity independently and may use a
three-second absence timeout with the default period. Missing diagnostics can
result from component destruction, process or container termination, host
shutdown, network or DDS interruption, or executor starvation. Check the
cadence of the hardware's status rather than the aggregate topic rate, which
includes other publishers.
## Extended motor feedback

SO-101 Xacros declare `temperature` (°C), `voltage` (V), and `load` by
default. Set `extended_feedback:=false` when expanding either robot Xacro to
omit these interfaces. Custom robot descriptions can expose any subset of
`velocity`, `current`, `temperature`, `voltage`, and `load` alongside
`position`. Individual controllers can still require particular interfaces.
When a backend omits a declared measurement, ROS 2 Control reports NaN.
The joint state broadcaster publishes these custom interfaces in
`dynamic_joint_states`.

HiWonder feedback uses a single 15-byte read from `0x38` through `0x46`.
The driver decodes only the documented feedback fields and skips the contents
of `0x40`–`0x44`. Load represents signed motor output normalized to full
scale. It is a servo-reported output estimate, separate from measured torque
and electrical current. The load direction bit follows the compatible SMS/STS
register format. Current retains the existing unsigned milliamps convention.
See the [HiWonder protocol](https://github.com/Hiwonder/hiwonder-servo-sdk/blob/main/docs/protocol_en.md)
and [FEETECH SMS register map](https://ftservo.github.io/ftservo-wiki/reference/parameter/memory-sms/).

On an already-running robot, inspect the published values, feedback cadence,
and Controller Manager diagnostics without sending commands:

```bash
ros2 control list_hardware_interfaces -c /leader/controller_manager
ros2 topic echo --once /leader/dynamic_joint_states
ros2 topic hz /leader/dynamic_joint_states
ros2 topic echo /diagnostics
```

Compare cadence and Controller Manager read timing before and after the
change at the same update rate and with the same motor IDs and baud rate.
For direct serial timing, stop the Controller Manager first so only the
read-only test process owns the adapter.

## Motor Protection Monitoring

The hardware component evaluates available temperature, current, voltage, and
load against the limits cached for each motor at connection. HiWonder reads
one configuration block per motor at startup. A failed limit read is logged
with its structured context, and monitoring continues with the available
limits. The regular feedback loop sends no extra requests.

Temperature, current, and absolute load enter warning at 80% of the upper
limit and recover at or below 75%. Voltage enters warning within the outer
10% at either end of a valid range and recovers at the inner edge of the
outer 15%. Violations are detected immediately outside the configured bounds.
On returning within bounds, the warning recovery threshold determines whether
the measurement is still near its limit. A single voltage
bound can detect violations without supplying a warning region. Negative or non-finite limits, inverted voltage ranges, and load limits above
full scale are unusable. Zero is treated as a configured limit. These host comparisons
apply regardless of firmware protection enable bits. Load describes motor
output and is evaluated only after a successful operation that enables torque.

The optional URDF hardware parameters below are read at initialization.
Missing parameters use the defaults shown. Ratios must satisfy
`0 <= recovery < warning <= 1`. Voltage margins must satisfy
`0 < warning < recovery < 0.5`. All values must be finite.

```xml
<hardware>
    <plugin>lerobot_ros2_control/LeRobotSystemHardware</plugin>
    <!-- Keep the existing robot plugin, port, baud rate, and calibration parameters. -->
    <param name="motor_warning_ratio">0.80</param>
    <param name="motor_recovery_ratio">0.75</param>
    <param name="motor_voltage_warning_margin">0.10</param>
    <param name="motor_voltage_recovery_margin">0.15</param>
</hardware>
```

Logs are emitted on state transitions. The existing `/diagnostics` heartbeat
reports an error for active violations and events observed since the previous
heartbeat. Each motor and measurement retains the first pending violation and
the most recent violation onset. If several violations of the same measurement
occur between heartbeats, the first pending observation and latest onset are
reported. Diagnostic keys use lowercase snake_case measurement names, for
example `motor.4.absolute_load.active`. The heartbeat reports
`motor_monitoring_available` and `monitored_motors`, counting motors with at
least one usable limit in the current connected session. Unsupported or
unavailable monitoring has no effect on diagnostic severity.

History survives recovery and reconnect for the lifetime of the
hardware component. The active flag clears when feedback becomes unavailable
or stale and does not carry over to a new connection. Diagnostic age uses a
steady clock. Events between feedback reads can be missed.

The monitor does not decode firmware status or control torque or lifecycle.
