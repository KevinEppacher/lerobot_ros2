# Isaac Builder

Run these commands from the checkout. The converter needs the Jazzy Motion
development image and a built workspace with `motion_ws/install/setup.bash`.
Build the workspace once with the SO-101 description available. The Isaac
image is large and requires acceptance of NVIDIA's license terms.

```bash
docker compose -f docker/dev/compose.yaml build motion_container
docker compose -f docker/dev/compose.yaml build motion-converter
docker compose -f docker/dev/compose.yaml pull isaac-builder
pixi install --locked --manifest-path host/pixi.toml
pixi shell --manifest-path host/pixi.toml
lerobot-isaac --install-completion
```

Restart the shell and activate Pixi again. For the current Bash session use
`eval "$(lerobot-isaac --show-completion)"`. Help (`-h`, `--help`), lists and
completion work locally. The editable install finds this checkout from any directory.

## Workflow

```bash
lerobot-isaac robot list
lerobot-isaac robot build --dof 6 --gripper-type follower
lerobot-isaac robot build --all
lerobot-isaac robot validate --all
lerobot-isaac environment list
lerobot-isaac task create --environment kitchen/kitchen.usda --name my_pick
lerobot-isaac task add-robot --task my_pick.usda --dof 6 --gripper-type compliant --namespace robot_1
lerobot-isaac task validate --task my_pick.usda
```

Robot commands accept `--all` or both `--dof 5|6` and
`--gripper-type follower|compliant`. Use `robot convert` or `robot compose`
to replace just one pipeline output. Prefer `build` for coordinated updates.
It mounts candidates at their final container paths, checks them, publishes
each pair and checks again. Failure rolls back that variant. Earlier successful
variants remain published. Avoid concurrent builds or editing open stages.
After a hard interruption inspect hidden `.previous` backups before retrying.

## Layers and paths

Under `isaac_ws/usd`, `assets/` holds individual objects and `environments/`
holds reusable worlds. Task and environment arguments resolve under `tasks/`
and `environments/` respectively, including nested or absolute paths inside
the matching directory. Supported extensions are .usd, .usda and .usdc.
Creation requires a new name and writes USDA.

The task root keeps manual overrides above the environment, canonical
`robots/so101/<N>dof/<gripper>/robot.usda`, physics and clock sublayers.
Existing scenes and clocks are reused. The robot payload resolves through
the shared model mount into `packages/lemodel/so101_description/usd`.
Open saved tasks under the Isaac workspace mount. Use Z-up and meters.
For legacy reference-based tasks such as my_task.usda, create a fresh task
and transfer the local overrides manually. Only one robot is supported.

The task sets the namespace (default `follower`) and relative joint topics
`sim/joint_states`, `sim/joint_commands` and camera topics
`wrist_camera/image_raw`, `wrist_camera/camera_info`. Both camera publishers
use simulation time and the bringup optical frame prefix. For instance,
`lab/robot_1` uses `lab_robot_1_wrist_camera_optical_frame`.

## Execution and tests

The [host CLI](../host/src/lerobot_isaac_builder) runs disposable
`motion-converter` and `isaac-builder` services without starting simulation.
The [converter](../packages/lemodel/so101_description/scripts/urdf_to_usd.py)
uses the optional development importer. The [USD package](../packages/lesim/lerobot_isaac_assets)
uses Isaac's Python without GPU or network access. Local validation defers
NVIDIA HTTPS payloads to Kit. The kitchen needs access to those remote assets
or an existing cache. Offline validation cannot confirm live ROS traffic,
physics behavior or compliant gripper tuning.

Run from the checkout in Pixi after building the variants.

```bash
python -m unittest discover host/src/lerobot_isaac_builder/tests
docker compose -f docker/dev/compose.yaml run --rm --no-deps -T isaac-builder \
  -m unittest discover /app/src/lesim/lerobot_isaac_assets/tests
```
