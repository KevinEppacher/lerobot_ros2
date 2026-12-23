"""One-off services share the development images and workspace mounts."""

import os
import subprocess

import typer

from .paths import ROOT

MODEL = "/app/src/lemodel/so101_description"
SOURCE = """
if ! test -r /app/install/setup.bash; then
    echo 'Build the Motion workspace first (missing motion_ws/install/setup.bash).' >&2
    exit 1
fi
source /opt/ros/jazzy/setup.bash
source /app/install/setup.bash
python3 -c 'import xacro, isaacsim.asset.importer.urdf' || {
    echo 'Rebuild motion-converter with docker compose -f docker/dev/compose.yaml build motion-converter' >&2
    exit 1
}
python3 "$@" 2> /tmp/import.log || {
    code=$?
    cat /tmp/import.log >&2
    exit "$code"
}
grep -v '^Status:' /tmp/import.log >&2 || true
"""


def run(service, *args, mounts=()):
    command = [
        "docker",
        "compose",
        "-f",
        str(ROOT / "docker/dev/compose.yaml"),
        "run",
        "--rm",
        "--no-deps",
        "-T",
    ]
    for volume in mounts:
        command.extend(["-v", volume])
    env = dict(
        os.environ,
        HOST_UID=str(os.getuid()),
        HOST_GID=str(os.getgid()),
        COMPOSE_IGNORE_ORPHANS="true",
    )
    try:
        result = subprocess.run([*command, service, *args], env=env)
    except OSError as error:
        typer.echo(f"Cannot run Docker Compose: {error}", err=True)
        raise typer.Exit(1) from error
    if result.returncode:
        typer.echo(f"{service} failed (exit {result.returncode})", err=True)
        raise typer.Exit(result.returncode)


def run_motion(*args, mounts=()):
    run(
        "motion-converter",
        SOURCE,
        "motion",
        f"{MODEL}/scripts/urdf_to_usd.py",
        *args,
        mounts=mounts,
    )


def run_isaac_builder(*args, mounts=()):
    run("isaac-builder", "-m", "lerobot_isaac_assets.cli", *args, mounts=mounts)
