# Development containers

## Isaac Asset Generation

Run commands from `docker/dev`. From the repository root, replace
`docker compose` with `docker compose -f docker/dev/compose.yaml`.
Each command starts a temporary container. Neither Motion nor Isaac Sim
needs to be running.

The converter uses `lerobot-ros2-motion-dev:jazzy`. Build it with
`docker compose build motion_container` if needed. The builder uses OpenUSD
and PyYAML bundled with `nvcr.io/nvidia/isaac-sim:6.2.0`.

### Build the examples

```bash
docker compose run --rm motion-converter --all
docker compose run --rm isaac-builder -m lerobot_isaac_assets.robot --all
docker compose run --rm isaac-builder -m lerobot_isaac_assets.task \
    /app/usd/tasks/examples/minimal/task.yaml
docker compose run --rm isaac-builder -m lerobot_isaac_assets.task \
    /app/usd/tasks/examples/advanced/task.yaml
```

Open the resulting [minimal](../../isaac_ws/usd/tasks/examples/minimal/task.yaml)
or [advanced](../../isaac_ws/usd/tasks/examples/advanced/task.yaml) example's
`task.usda` in Isaac Sim with the workspace mounts available. Offline builds validate local references and payloads after composition and
defer remote NVIDIA mesh payloads. Isaac Sim needs access to those assets
during playback.

### Build a single robot

Select 5 or 6 DOF and a `follower` or `compliant` gripper.

```bash
docker compose run --rm motion-converter --dof 6 --gripper-type compliant
docker compose run --rm isaac-builder -m lerobot_isaac_assets.robot \
    --dof 6 --gripper-type compliant
```

| Step | Input | Output |
| --- | --- | --- |
| Convert | `packages/lemodel/so101_description/urdf/robots/` | `packages/lemodel/so101_description/usd/` |
| Compose robot | Converted arm, calibrated wrist camera, shared graphs and physics material | `isaac_ws/usd/robots/so101/<dof>dof/<gripper>/robot.usda` |
| Compose task | YAML, environment, generated robots and assets | `task.usda` and `layers/` beside the YAML |

Robot builds replace validated generated files. Task builds only reference
existing robots. Rebuild a task directly after changing its YAML.

### Task YAML

Paths are relative to `/app/usd` (`isaac_ws/usd` on the host). Use a separate
directory for each task. Only `name` is required at the top level.

| Field | Meaning and defaults |
| --- | --- |
| `name`, `description` | Task name and optional descriptive text. Objects and the environment can also have a description. |
| `simulation.physics`, `simulation.publish_ros2_sim_clock` | Both default to `true`. Add missing components only. Setting either to `false` leaves existing scene components alone. |
| `environment.path` | Optional environment USD sublayer. Omit the section for an empty world. |
| `robots.<id>` | Required `dof` (5 or 6). Defaults are `model: so101`, `robot_type: follower`, `gripper_type: follower` and `wrist_camera.enabled: true`. Disabling the wrist graph leaves its camera and mount intact. |
| `initial_joint_positions` | Optional robot array in radians, ordered from `joint_1` through `joint_N`, then `gripper`. Supply 6 or 7 values within joint limits. Sets initial state and drive targets once. Omit to keep the robot defaults. |
| `cameras.<id>` | External `camera_type: rgb` by default. Supply `prim_path` to reuse an existing camera. |
| `assets.<id>` | Supply either `path` to reference a USD file or `prim_path` to reuse an existing prim, such as `/World/banana` in the kitchen. |

Object IDs are unique across sections. Use IDs in references. For example,
`follower/left` defaults to USD path `/World/follower/left` and ROS namespace
`/follower/left`. A robot or camera's `namespace: robot_1` changes the ROS
namespace to `/robot_1` and the frame prefix to `robot_1_`. Nested namespaces
use underscores in frame prefixes. Robots and external cameras may share a
namespace when topics are distinct. Distinct namespaces must have distinct
TF prefixes. For example, `/follower/left` and `/follower_left` conflict.

Sibling IDs such as `follower/left` and `follower/right` are independent.
To place an object under a configured `follower`, use ID `left` with
`parent: follower`. Defining both `follower` and `follower/left` as world
children would create unintended USD parenting and is rejected.

Joint topics are `sim/joint_states` and `sim/joint_commands`. Cameras publish
`image_raw` and `camera_info` under `wrist_camera/` or `front_camera/` with
simulation time and the corresponding prefixed optical frame. Both graphs
inherit Isaac's 1280 × 720 render-product default.

### TF and bringup

Start one ROS 2 follower bringup per robot with the same namespace, DOF,
gripper and wrist mount as the task. The minimal task uses `follower`.
The advanced task uses `robot_1` (6 DOF, compliant) and `robot_2` (5 DOF,
follower). Its object IDs `follower/left` and `follower/right` are USD paths,
not the bringup namespaces.

Isaac publishes base and external camera transforms on the shared `/tf`
topic using simulation time. ROS 2 `robot_state_publisher` owns the chain
from each base through its joints to the wrist optical frame. Keep the
wrist mount in the description even when image publication is disabled.
Avoid adding another broadcaster for these edges.

During advanced task playback, check the two bases, the front camera
relative to the left base, and the complete wrist chain.

```bash
ros2 run tf2_ros tf2_echo world robot_1_base_link
ros2 run tf2_ros tf2_echo world robot_2_base_link
ros2 run tf2_ros tf2_echo robot_1_base_link robot_1_front_camera_optical_frame
ros2 run tf2_ros tf2_echo world robot_1_wrist_camera_optical_frame
```

### Poses and manual edits

- `parent` defaults to `world`. It places the object ID under the parent's USD
  path for persistent transform inheritance. Physical attachment between
  articulations requires a separate physics constraint. Existing `prim_path`
  objects retain their hierarchy. If another configured `prim_path` is an
  ancestor, declare the nearest configured ancestor as `parent`. For example,
  a camera at `/World/rig/camera` needs `parent: rig` when `rig` selects
  `/World/rig`, even with `pose.relative_to: world`.
- `pose.relative_to` defaults to the parent. It selects the reference frame
  for the initial pose only. For nested existing prims, the builder converts
  that pose to the actual USD parent space. Omitting both fields uses
  `world`. Dependencies are resolved automatically.
- `pose.translation` defaults to `[0, 0, 0]` metres. `pose.rotation` is a unit
  quaternion in `[x, y, z, w]` order, defaulting to `[0, 0, 0, 1]`.
- `pose.overwrite: false` initializes a new pose once and preserves saved
  poses, including identity and existing environment placements. Set it to
  `true` to reapply that object's YAML pose on each build.
- In Isaac Sim, select **task.usda** as the edit target and save it before
  rebuilding. Keep this root layer and `task.yaml`. The builder regenerates
  `layers/robots.usda`, `layers/cameras.usda` and `layers/assets.usda`.
- Removing or renaming an ID drops the old generated definition. Manual
  root opinions remain at their original paths and can take effect again
  if those paths are reused. Move or remove obsolete opinions in Isaac Sim.

### Help and offline tests

```bash
docker compose run --rm motion-converter --help
docker compose run --rm isaac-builder -m lerobot_isaac_assets.robot --help
docker compose run --rm isaac-builder -m lerobot_isaac_assets.task --help
docker compose run --rm isaac-builder -m unittest discover \
    -s /app/src/lesim/lerobot_isaac_assets/tests -v
```
