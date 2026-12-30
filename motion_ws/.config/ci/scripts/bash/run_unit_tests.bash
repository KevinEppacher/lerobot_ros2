#!/usr/bin/env bash
set -euo pipefail

pixi install --locked
pixi run build

available=$(pixi run colcon list --base-paths src --names-only)
log_file=$(mktemp)
trap 'rm -f "$log_file"' EXIT

run_colcon_tests() {
    local package="$1"
    if ! grep -Fxq "$package" <<< "$available"; then
        echo "Missing CI package: $package" >&2
        return 1
    fi

    if pixi run test --packages-select "$package" --event-handlers console_direct+ >"$log_file" 2>&1; then
        printf '\033[32m✓ %s\033[0m\n' "$package"
    else
        cat "$log_file" >&2
        pixi run test-result --test-result-base "build/$package"
        return 1
    fi
}

run_colcon_tests hiwonder_lerobot_cpp
run_colcon_tests hiwonder_servo_driver
run_colcon_tests lerobot_bringup
run_colcon_tests lerobot_control
run_colcon_tests lerobot_cpp
run_colcon_tests lerobot_environment_description
run_colcon_tests lerobot_gz_bringup
run_colcon_tests lerobot_interfaces
run_colcon_tests lerobot_moveit_config
run_colcon_tests lerobot_ros2_control
run_colcon_tests lerobot_teleop
run_colcon_tests lerobot_workcell_bringup
run_colcon_tests lerobot_workcell_description
run_colcon_tests so101_description

pixi run test-result
