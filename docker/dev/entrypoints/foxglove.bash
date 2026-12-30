#!/usr/bin/env bash
set -e
cd /app
pixi run --locked build --packages-select lerobot_environment_description so101_description lerobot_workcell_description
exec pixi run --locked ros2 launch foxglove_bridge foxglove_bridge_launch.xml port:=8765
