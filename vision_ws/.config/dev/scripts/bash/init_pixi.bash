#!/usr/bin/env bash
# Sourced by interactive Bash, including terminals opened after startup.
if [[ ${CONDA_PREFIX:-} != /app/.pixi/envs/default || ${PIXI_PROJECT_ROOT:-} != /app ]]; then
    pixi install --manifest-path /app/pixi.toml --locked || return 1
    activation=$(pixi shell-hook --manifest-path /app/pixi.toml --shell bash --locked) || return 1
    eval "$activation" || return 1
    unset activation
elif [[ -f /app/install/setup.bash && ":${AMENT_PREFIX_PATH:-}:" != *:/app/install/* ]]; then
    # A parent shell may have activated Pixi before the first build.
    source /app/install/setup.bash
fi

if [[ -n ${PIXI_PROMPT:-} && ${PS1:-} != *"$PIXI_PROMPT"* ]]; then
    PS1="${PIXI_PROMPT}${PS1:-}"
fi

completion=/app/install/lerobot_vision_bringup/share/bash-completion/completions/lerobot-list-cameras
if [[ -f "$completion" ]]; then
    source "$completion"
fi
unset completion
