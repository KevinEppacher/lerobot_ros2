# lerobot_cpp

## Overview

`lerobot_cpp` defines the header-only C++ interface for LeRobot hardware
backends. The contract is declared in
[`lerobot_cpp/robot.hpp`](include/lerobot_cpp/robot.hpp).

## Architecture

[`lerobot_ros2_control`](../lerobot_ros2_control/) loads a backend and converts
between raw hardware values and ROS 2 joint values.
[`hiwonder_lerobot_cpp`](../hiwonder_lerobot_cpp/) implements the interface for
HiWonder hardware using the serial bus operations in
[`hiwonder_servo_driver`](../hiwonder_servo_driver/).

## Plugin Interface

- **`RobotConfig`** carries the serial device path, baud rate (default
  1,000,000), and ordered motor IDs. The list length defines the configured
  motor count. Backends validate the settings for their hardware.
- **`JointState`** carries position and optional velocity, current,
  temperature, voltage, and load in the units below.
- **`Robot`** requires configuration, connection and disconnection,
  connection status, motor count, torque control, raw position reads and
  writes, target validation, and state feedback. Operations returning
  `bool` report failure with `false`. The status and motor-count queries are
  `noexcept`. The interface provides no thread-safety guarantee.

For the ROS 2 adapter, return one entry per configured motor in
`RobotConfig::motor_ids` order and interpret position commands in that same
order. Fill the read output vectors even when the caller passes them empty.
Allow cleanup after a failed configuration or connection.

### Joint Feedback Units

| Field | Required unit |
| --- | --- |
| `position` | Native position ticks, using the same scale as position commands and calibration |
| `velocity` | Native position ticks per second, using the same tick scale as `position` |
| `current` | Milliamps (mA) |
| `temperature` | Degrees Celsius (°C) |
| `voltage` | Volts (V) |
| `load` | Signed, dimensionless fraction of full-scale motor output. For example, −0.25 represents 25% output in the negative direction |

Position is required. Set unavailable optional measurements to `std::nullopt`.
Backends convert device-specific current and telemetry to the units above
before returning `JointState`. For example, a voltage reading in tenths of a volt
is divided by 10, and motor output in thousandths of full scale is divided by
1,000. Load describes reported motor output and cannot be interpreted as
measured joint torque or electrical current.

The ROS 2 adapter applies joint calibration to position and velocity and
converts milliamps to amps. Temperature, voltage, and load pass through in
the units above. [Adapter conversion](../lerobot_ros2_control/src/robot_hardware.cpp)

### Optional Motor Protection Configuration

`Robot::protectionConfiguration()` returns a read-only view ordered by
`RobotConfig::motor_ids`. The default empty view means the backend does not
provide limits. Supporting backends return one entry per motor and keep the
view valid until reconfiguration or disconnection. Read and cache the limits
during connection. Use the entry's structured `read_result` for retrieval
failures, and leave the affected limits unavailable.

Return maximum temperature in °C, voltage bounds in V, maximum current in A,
and maximum absolute load as a fraction of full-scale motor output. These
are configured limits and do not describe firmware enable flags or confirm
a device fault. Use `std::nullopt` for unavailable or invalid limits. Zero is
a numeric limit unless the backend's documented encoding defines it otherwise.

The default method lets existing backend sources build without an override.
The new virtual method changes the ABI, so rebuild plugins and consumers
against the same version of the header.

## Plugin Integration

1. Declare dependencies on `lerobot_cpp` and `pluginlib`. Implement all pure
   virtual methods in a concrete class derived from `lerobot::Robot` with a
   public default constructor. See the
   [HiWonder backend header](../hiwonder_lerobot_cpp/include/hiwonder_lerobot_cpp/robot.hpp).
2. Register the shared library's class with `PLUGINLIB_EXPORT_CLASS`, using
   `lerobot::Robot` as the base type. Give the class a lookup name in the plugin
   XML and export that XML under the `lerobot_cpp` category. See the
   [HiWonder registration](../hiwonder_lerobot_cpp/hiwonder_lerobot_cpp_plugins.xml)
   and [CMake export](../hiwonder_lerobot_cpp/CMakeLists.txt).
3. Install the provider, source the workspace, and select its lookup name
   through the URDF hardware parameter `robot_plugin`. The adapter constructs
   the backend, supplies the serial settings and calibration-derived IDs in
   control-joint order, checks the motor count, then connects. It disconnects
   and releases the backend during cleanup.

Build the provider and consumer against the same version of the public header.
