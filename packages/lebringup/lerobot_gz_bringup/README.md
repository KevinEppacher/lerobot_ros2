# LeRobot Gazebo bringup

Use ROS 2 Jazzy with Gazebo Harmonic, `ros_gz_sim`, `ros_gz_bridge`, and
`gz_ros2_control`. The development motion image includes these packages.
Build and source the workspace with `packages/lebringup` available to colcon.

Start Gazebo through the [unified bringup](../lerobot_bringup/README.md#usage)
with `backend:=gazebo`. The direct launch below remains available. Its `gui`
and `rviz` arguments correspond to `gz_gui` and `gui` on the unified launch.

```bash
ros2 launch lerobot_gz_bringup so101_sim.launch.py
ros2 launch lerobot_gz_bringup so101_sim.launch.py dof:=6 robot_type:=leader gui:=false
ros2 launch lerobot_gz_bringup so101_sim.launch.py rviz:=true
```

| Argument | Default |
| --- | --- |
| `dof` | `5` (also accepts `6`) |
| `robot_type` | `follower` (also accepts `leader`) |
| `gripper_type` | Robot type (also accepts `compliant`) |
| `namespace` | `robot_type` |
| `gui`, `rviz` | `true`, `false` |
| `world_path` | Installed `empty_world.sdf` |
| `run_on_start` | `true` |
| `description_package`, `description_file` | `so101_description`, DOF-specific Xacro |

The arm is fixed at the world origin in Gazebo and ROS TF. Gazebo creates
the Controller Manager and activates the Joint State Broadcaster and Position
Controller. Bringup also starts the LeRobot Control Mode Manager. To inspect
the default follower simulation:

```bash
ros2 control list_controllers -c /follower/controller_manager
ros2 topic echo /follower/joint_states --once
```

The position controller accepts `std_msgs/msg/Float64MultiArray` on
`/<namespace>/position_controller/commands`. Supply a position in radians for
each configured joint in controller YAML order, ending with the gripper.
Start with the simulated joint feedback and apply a small change within the
shared mechanical limits. Use an isolated ROS domain when testing commands.

## Physical leader and simulated follower

The bundled teleoperation configuration uses `/leader` and `/follower`.
With a physical leader already running under `/leader`, start a simulated
follower with the same DOF in the same ROS domain. For a 6-DOF leader, run
these commands in separate terminals:

```bash
ros2 launch lerobot_gz_bringup so101_sim.launch.py dof:=6 namespace:=follower
ros2 launch lerobot_teleop leader_follower_teleop.launch.py
```

Wait until both arms publish joint states before starting teleoperation.
Teleoperation requests TELEOP mode from both arms and guiding mode from the
physical leader. **Never run a physical and simulated robot in the same ROS
namespace.** Before using `/follower` for simulation, stop any physical
follower in that namespace.

## Custom worlds and paused startup

A custom SDF world must contain a named world with the Gazebo User Commands
system. If starting paused, resume within the controller spawner's 60-second
switch timeout. For the default world, resume headlessly with:

```bash
gz service -s /world/empty/control --reqtype gz.msgs.WorldControl \
  --reptype gz.msgs.Boolean --timeout 5000 --req 'pause: false'
```

This bringup is for one simulated arm and uses the global `/clock` topic.

## Wrist camera

Simulated follower robots include an RGB wrist camera by default.

| Topic | Message type |
| --- | --- |
| `/<namespace>/wrist_camera/image_raw` | `sensor_msgs/msg/Image` |
| `/<namespace>/wrist_camera/camera_info` | `sensor_msgs/msg/CameraInfo` |

Disable the camera with `use_wrist_camera:=false`.

The camera is configured with a resolution of 1280 × 720,
a horizontal field of view of 90 degrees, and an update
rate of 30 Hz in simulation time.