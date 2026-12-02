# so101_description

## Overview

`so101_description` provides modular Xacro models for the 5-DOF and 6-DOF SO-101 arms, with RViz visualization and descriptions for hardware bringup.

Both arm variants support three interchangeable gripper configurations: `follower`, `leader`, and `compliant`. The arm and gripper geometries can be selected independently.

## Structure

The [robot entry points](urdf/robots/) compose a reusable arm macro, a selectable [gripper macro](urdf/links/gripper/), shared materials, and a matching [ROS 2 control macro](urdf/control/).

The arm macros combine common and variant-specific [links](urdf/links/) with each variant's [joint chain](urdf/joints/). Each arm exposes a fixed `tcp` frame for attaching the gripper or another tool when composing a robot.

All gripper variants expose a common `gripper` joint interface.

## Usage

In a sourced ROS 2 Jazzy workspace, launch RViz and the joint-state sliders without connecting hardware.

```bash
ros2 launch so101_description display.launch.py dof:=6 robot_type:=follower
```

The following launch arguments are available:

| Argument | Options | Default | Description |
| --- | --- | --- | --- |
| `dof` | `5`, `6` | `5` | Arm degrees of freedom |
| `robot_type` | `leader`, `follower` | `follower` | Namespace, frame prefix, and RViz preset |
| `gripper_type` | `leader`, `follower`, `compliant` | `robot_type` | Gripper geometry and joint limits |
| `gui` | `true`, `false` | `true` | Enable RViz and joint-state sliders |

By default, the gripper matches the robot role. Override `gripper_type` to select a different gripper independently.

For example, visualize a 6-DOF follower with a compliant gripper:

```bash
ros2 launch so101_description display.launch.py \
    dof:=6 \
    robot_type:=follower \
    gripper_type:=compliant
```

Set `gui:=false` to use the plain joint-state publisher and skip RViz.

See [`display.launch.py`](launch/display.launch.py).

## CAD Workflow

```mermaid
flowchart LR
    A["Onshape arm and gripper assemblies"] --> B["onshape-to-robot export"]
    B --> C["URDF and STL reference snapshots"]
    C --> D["Manual integration into Xacro and runtime meshes"]
```

See the [CAD workflow guide](urdf/onshape_to_robot/README.md) for export, comparison, and integration steps.

## Configuration

The robot entry point selects the [5-DOF](config/5dof/joint_limits.yaml) or
[6-DOF](config/6dof/joint_limits.yaml) mechanical limits. The `gripper_type`
argument selects an entry in the [gripper limits](config/gripper/joint_limits.yaml).
Edit the relevant YAML entry to update the URDF position, velocity, and effort
limits and the ros2_control position bounds together. MoveIt applies additional
[planning acceleration limits and scaling defaults](../../lemotion/lerobot_moveit_config/config/common/joint_limits.yaml).

Custom compositions pass the loaded limits explicitly to the arm, gripper, and
control macros. To compose multiple arms in one description, give each instance
a distinct frame `prefix` and pass a matching `joint_name_prefix` to its arm,
gripper, and control macros. Include different gripper macros in distinct Xacro
namespaces.

For hardware, select the arm DOF and gripper type matching the physical robot. Supply the serial device and a calibration matching the installed hardware through [`lerobot_bringup`](../../lebringup/lerobot_bringup/README.md).

The default calibration is selected by arm DOF and robot role. Alternative gripper configurations may require a dedicated calibration file.
Calibration stores servo IDs and raw endpoints. After changing a mechanical
position limit, validate that the raw endpoints still correspond to the intended
physical angles and recalibrate as needed before running trajectories.

See the [calibration guide and examples](config/README.md) and the [calibration CLI](../../lemotion/hiwonder_lerobot_cpp/README.md#lerobot-calibrate).

For motion planning and trajectory execution, see [`lerobot_moveit_config`](../../lemotion/lerobot_moveit_config/README.md).

## Credits

The original SO-101 arm was developed by The Robot Studio in collaboration with Hugging Face. [Original SO-101 project](https://github.com/TheRobotStudio/SO-ARM100)

The 6-DOF model in this package draws on EmbodiedAI-Group's hardware extension, including its `link_4` design. [SO-ARM101-6DoF](https://github.com/EmbodiedAI-Group/SO-ARM101-6DoF)

The compliant gripper is based on Gaurav Manek's Fin-Ray gripper design for the SO-101, which uses flexible structures to enable adaptive grasping.
[Original design](https://www.gauravmanek.com/blog/2025/fin-ray-gripper/)
| [MakerWorld model](https://makerworld.com/en/models/2075813-so101-robot-arm-fin-ray-gripper)
