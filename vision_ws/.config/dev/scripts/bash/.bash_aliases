# Dependency management
alias pdi='pixi-ros init --distro jazzy --platform linux-64 --dev && pixi install'

# Workspace management
alias cclean='pixi run clean'
alias s='source install/setup.bash'

# Build
alias cb='pixi run build'
alias cbs='pixi run build && source install/setup.bash'
alias cbps='pixi run build --packages-select'

# Test
alias ct='pixi run test'
alias ctps='pixi run test --packages-select'
alias ctr='pixi run test-result'
