# lerobot_bringup

## Overview

Use `so101_bringup.launch.py` for a 5-DOF or 6-DOF SO-101 arm on hardware,
in Isaac Sim, or in Gazebo. The package also provides paired hardware launches
and leader–follower teleoperation.

## Usage

Source the ROS 2 Jazzy workspace and choose one backend. The defaults are
`backend:=hardware`, `dof:=5`, and `robot_type:=follower`.

```bash
ros2 launch lerobot_bringup so101_bringup.launch.py backend:=hardware dof:=6
ros2 launch lerobot_bringup so101_bringup.launch.py backend:=isaac dof:=6
ros2 launch lerobot_bringup so101_bringup.launch.py backend:=gazebo dof:=6
```

- For hardware, check the [serial device](../../../README.md#hardware-configuration)
  and [calibration](../../../README.md#robot-calibration) before starting.
- For Isaac Sim, run a matching robot and namespace in the
  [simulation task](../../../docker/dev/README.md#isaac-asset-generation).
- For Gazebo, build the optional [Gazebo bringup](../lerobot_gz_bringup/README.md).
  Gazebo starts unpaused in `empty_world.sdf` with its GUI enabled.
  Use `world_path` for a custom SDF, `run_on_start:=false` to pause, or
  `gz_gui:=false` for server-only mode. `gz_ros2_control` provides the
  controller manager.

Use `gui:=true` for RViz with any backend. Inspect all single-arm options with
`ros2 launch lerobot_bringup so101_bringup.launch.py --show-args`.

| Launch file | Use |
| --- | --- |
| [`so101_bringup.launch.py`](launch/so101_bringup.launch.py) | Start one leader or follower arm. |
| [`so101_leader_follower_bringup.launch.xml`](launch/so101_leader_follower_bringup.launch.xml) | Start both arms with independently selectable DOF. |
| [`so101_teleop.launch.xml`](launch/so101_teleop.launch.xml) | Start both arms with a shared DOF setting and enable leader–follower teleoperation. |

For example, start a 5-DOF follower using your serial device and calibration file.
Replace both example paths with your own.

```bash
ros2 launch lerobot_bringup so101_bringup.launch.py \
  robot_type:=follower dof:=5 port:=/dev/serial/by-id/your-device-id \
  calibration_path:=/path/to/follower_calibration.yaml
```

## Configuration

- **Hardware.** Set `port` and `calibration_path` for a single arm. For either
  paired launch, set `leader_port`, `follower_port`,
  `leader_calibration_path`, and `follower_calibration_path`. Use a persistent
  serial path where available.
- **Namespaces and RViz.** The single-arm launch defaults its namespace to
  `robot_type` and accepts a `namespace` override. The paired launches use
  `leader` and `follower`. The bundled
  [teleop configuration](../../lemotion/lerobot_teleop/config/leader_follower_config.yaml)
  uses those namespaces. Set `gui:=true` to start RViz. The paired launches open
  the leader view, and custom namespaces may require an adjusted RViz preset.
- **Controllers and robot description.** The selected DOF determines the
  [5-DOF](config/so101_5dof_controllers.yaml) or
  [6-DOF](config/so101_6dof_controllers.yaml) controller configuration.
  The single-arm launch accepts `description_package` and a package-relative
  `description_file` for a compatible Xacro, as used by
  [workcell bringup](../lerobot_workcell_bringup/launch/workcell_bringup.launch.py).
