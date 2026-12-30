# Pixi sets PIXI_PROJECT_ROOT before running activation scripts.
if [[ -f "$PIXI_PROJECT_ROOT/install/setup.bash" ]]; then
    source "$PIXI_PROJECT_ROOT/install/setup.bash"
fi
