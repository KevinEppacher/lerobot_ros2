# Isaac Builder

Run from the checkout with Docker Compose, a built Jazzy motion workspace
(`motion_ws/install/setup.bash`) and the [development services](../docker/dev/compose.yaml).
The Isaac service requires an NVIDIA GPU and the Isaac Sim image. The host
uses the editable Pixi package and needs no Isaac Python dependencies.

```bash
docker compose -f docker/dev/compose.yaml --profile isaac up -d motion_container isaac-sim
pixi install --locked --manifest-path host/pixi.toml
pixi shell --manifest-path host/pixi.toml
lerobot-isaac --install-completion
```

Restart the shell and activate the Pixi environment again. For just the
current Bash session, run `eval "$(lerobot-isaac --show-completion)"`.

## Build a robot

```bash
lerobot-isaac robot build --dof 6 --gripper-type follower
lerobot-isaac robot validate --dof 6 --gripper-type follower
```

`build` runs `convert` then `compose`. Use either command separately with
the same options. Motion imports into `packages/lemodel/so101_description/usd`.
The [converter](../motion_ws/.config/dev/scripts/python/urdf_to_usd.py)
also accepts `--all` inside the sourced motion container.
Isaac writes `isaac_ws/usd/robots/so101/6dof/robot_follower.usda` with
a single referenceable `/Robot`. Rebuilding replaces the selected generated
asset and composition. Keep manual edits in task layers.

Both arm lengths (`5`, `6`) support `follower` and `compliant`.
Compliant contact tuning is experimental. Validation checks the shared
graphs' follower namespace and `/sim/joint_states` and `/sim/joint_commands`
inputs against the [Isaac hardware interface](../packages/lemodel/so101_description/urdf/control/position_joint_interface.xacro).
It does not start simulation or verify ROS traffic.

## Add to a saved task

Save and close a Z-up, meter-scale environment under `isaac_ws`. The file
and directory must be accessible to the Isaac service, including directory
write permission for replacement. Use the actual path from your shell.

```bash
lerobot-isaac task add-robot --task isaac_ws/usd/tasks/my_task.usda --dof 6 --gripper-type follower
```

The builder edits the root layer of a local USD, USDA or USDC file.
It sets missing axis and unit metadata, reuses existing physics and clock
publishers, and validates a temporary copy before replacement. Repeat the
command for the same robot safely. Only one robot is supported. Keep
the relative folder structure and open the task inside Isaac under
`/app/usd/tasks` so the model mount resolves. Files replaced by the
container can acquire the Isaac user's ownership.

## Tests

Run the host tests from the activated environment at the repository root.

```bash
python -m unittest discover host/src/lerobot_isaac_builder/tests
```

The offline integration tests use both imported follower assets.

```bash
docker compose -f docker/dev/compose.yaml --profile isaac exec -T isaac-sim \
  bash /app/.config/dev/scripts/bash/usd_python.sh /app/.config/dev/scripts/python/test_builder.py
```
