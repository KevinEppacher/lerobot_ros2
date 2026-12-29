#!/usr/bin/env bash
set -e
cd /app
source /opt/ros/jazzy/setup.bash
PACKAGE_NAME="so101_description"
PACKAGE_PATH="$(colcon list --base-paths src --packages-select "$PACKAGE_NAME" --paths-only)"
if [[ -z "$PACKAGE_PATH" ]]; then
    echo "Package not found: $PACKAGE_NAME" >&2
    exit 1
fi
PACKAGE_PATH="$(realpath "$PACKAGE_PATH")"
echo "Building $PACKAGE_NAME..."
colcon build --symlink-install --packages-select "$PACKAGE_NAME"
source /app/install/setup.bash
echo "Converting URDF to USD..."
exec ros2 run "$PACKAGE_NAME" urdf-to-usd --output-dir "$PACKAGE_PATH/usd" "$@"
