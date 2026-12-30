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

run_colcon_tests lerobot_vision_bringup

pixi run test-result
