#!/usr/bin/env bash
set -e
cd /app
pixi run --locked build --packages-select so101_description
exec pixi run --locked ros2 run so101_description urdf-to-usd \
    --output-dir /packages/lemodel/so101_description/usd "$@"
