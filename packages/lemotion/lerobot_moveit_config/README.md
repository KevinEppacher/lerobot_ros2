# lerobot_moveit_config

## Overview

This package configures MoveIt 2 for the modular 5-DOF and 6-DOF SO-101 models from [`so101_description`](../../lemodel/so101_description/README.md).

Both arm variants support the follower, leader, and compliant grippers, with modular self-collision configurations for all six arm and gripper combinations.

## Usage

From a sourced ROS 2 Jazzy workspace, start `move_group` and RViz:

```bash
ros2 launch lerobot_moveit_config moveit.launch.py \
    dof:=5 \
    robot_type:=follower
```

The following launch arguments are available:

| Argument | Options | Default | Description |
| --- | --- | --- | --- |
| `dof` | `5`, `6` | `5` | Arm degrees of freedom |
| `robot_type` | `leader`, `follower` | `follower` | Robot role |
| `gripper_type` | `leader`, `follower`, `compliant` | `robot_type` | Gripper geometry and collision configuration |
| `namespace` | ROS namespace segment | `robot_type` | Robot namespace and frame prefix |
| `gui` | `true`, `false` | `true` | Enable RViz |
| `use_sim_time` | `false` | Use simulation time instead of system time. Enable this when running with Gazebo or Isaac Sim. |

For example, start MoveIt for a 6-DOF follower with a compliant gripper:

```bash
ros2 launch lerobot_moveit_config moveit.launch.py \
    dof:=6 \
    robot_type:=follower \
    gripper_type:=compliant
```

Match the DOF, gripper type, and namespace of the running robot bringup. The namespace must be a single nonempty segment. The RViz configuration is generated for the selected namespace.

For planning from the current robot state and live visualization, provide joint states and TF for the selected model. The MoveIt launch starts neither the robot state publisher nor the hardware controllers. This package provides no simulator or mock hardware launch.

### Simulation support

When using MoveIt with a simulation backend such as Gazebo or Isaac Sim, enable simulation time to ensure consistent timestamps between MoveIt, RViz, and the simulated robot.

```bash
ros2 launch lerobot_moveit_config moveit.launch.py \
    robot_type:=follower \
    gripper_type:=compliant \
    dof:=6 \
    use_sim_time:=true
```

The `use_sim_time` argument defaults to `false` for physical hardware operation.

| Backend | `use_sim_time` |
| --- | --- |
| Physical hardware | `false` |
| Gazebo | `true` |
| Isaac Sim | `true` |

The simulation backend must publish `/clock`. Without a consistent time source, MoveIt may reject trajectory execution because the received joint states are considered outdated.

## Configuration

- The [5-DOF SRDF](config/5dof/so101.srdf) and [6-DOF SRDF](config/6dof/so101.srdf) define the `manipulator` chain from `base_link` to `tcp`, a separate `gripper` group, named arm poses, and manipulator self-collision exclusions.
- The [gripper SRDF macros](config/gripper/) provide gripper-specific self-collision exclusions for both arm variants. The matching macro is selected through `gripper_type`.
- Both arm variants use KDL for the manipulator. The [5-DOF settings](config/5dof/kinematics.yaml) enable position-only inverse kinematics. See the [6-DOF settings](config/6dof/kinematics.yaml) for the six-joint solver configuration.
- [OMPL](config/common/ompl_planning.yaml) uses `RRTConnect` for both planning groups.
- The [planning limits](config/common/joint_limits.yaml) supply acceleration limits and scaling defaults. The selected arm and gripper YAML files in [`so101_description`](../../lemodel/so101_description/README.md#configuration) supply the mechanical limits used by the URDF and ros2_control.

## Integration

For hardware execution, use [`lerobot_bringup`](../../lebringup/lerobot_bringup/README.md) with the same DOF, gripper type, and namespace.

For example, start a follower with a compliant gripper:

```bash
ros2 launch lerobot_bringup so101_bringup.launch.py \
    dof:=6 \
    robot_type:=follower \
    gripper_type:=compliant
```

Supply a calibration matching the physical arm and gripper before executing trajectories.

Bringup starts the [`lerobot_ros2_control` hardware adapter](../lerobot_ros2_control/) through the ROS 2 controller manager and loads the manipulator and gripper trajectory controllers inactive.

The [MoveIt controller configuration](config/common/moveit_controllers.yaml) selects `Ros2ControlManager` to discover and manage controllers in the selected namespace.

Both the arm and gripper use `FollowJointTrajectory` actions. Execution requires current joint feedback and controllers that can activate with the required joint interfaces.

See the [bringup controller configuration](../../lebringup/lerobot_bringup/config/).

## Collision Configuration

The collision configuration is composed of a DOF-specific manipulator SRDF and a gripper-specific SRDF macro.

Each gripper macro defines common and DOF-specific collision exclusions. This avoids maintaining separate complete SRDF files for every arm and gripper combination.

When modifying the robot geometry, regenerate the affected self-collision matrices using the MoveIt Setup Assistant. Review generated collision exclusions before integrating them into the corresponding SRDF macros.

For example, generate a URDF for the 6-DOF arm with a compliant gripper:

```bash
xacro "$(ros2 pkg prefix --share so101_description)/urdf/robots/so101_6dof.urdf.xacro" \
    gripper_type:=compliant \
    > /tmp/so101_6dof_compliant.urdf
```

Start the MoveIt Setup Assistant and import the generated URDF:

```bash
ros2 launch moveit_setup_assistant setup_assistant.launch.py
```

Transfer the validated collision exclusions into the corresponding manipulator SRDF or gripper SRDF macro.
