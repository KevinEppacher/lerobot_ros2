"""Run the SO-101 asset pipeline in the development Compose services."""

import subprocess
from enum import StrEnum
from pathlib import Path
from typing import Annotated

import typer

ROOT = Path(__file__).resolve().parents[4]
WORKSPACE = ROOT / "isaac_ws"
SCRIPTS = "/app/.config/dev/scripts/python"
app = typer.Typer(help=__doc__, no_args_is_help=True)
robot = typer.Typer(help="Generate and check SO-101 assets.")
task = typer.Typer(help="Edit saved USD environments.")
app.add_typer(robot, name="robot")
app.add_typer(task, name="task")


class Dof(StrEnum):
    FIVE = "5"
    SIX = "6"


class Gripper(StrEnum):
    FOLLOWER = "follower"
    COMPLIANT = "compliant"


Arm = Annotated[Dof, typer.Option(help="Arm degrees of freedom.")]
Tool = Annotated[Gripper, typer.Option(help="SO-101 gripper model.")]


def run(script, dof, gripper, *args):
    command = [
        "docker",
        "compose",
        "-f",
        str(ROOT / "docker/dev/compose.yaml"),
        "--profile",
        "isaac",
        "exec",
        "-T",
    ]
    if script == "urdf_to_usd":
        command += [
            "motion_container",
            "bash",
            "-ec",
            'source /opt/ros/jazzy/setup.bash && source /app/install/setup.bash && exec python3 "$@"',
            "motion",
        ]
    else:
        command += ["isaac-sim", "bash", "/app/.config/dev/scripts/bash/usd_python.sh"]
    command += [f"{SCRIPTS}/{script}.py", "--dof", dof, "--gripper-type", gripper, *args]
    try:
        result = subprocess.run(command)
    except OSError as error:
        typer.echo(f"Cannot run Docker Compose: {error}", err=True)
        raise typer.Exit(1) from error
    if result.returncode:
        typer.echo(f"{script} failed (exit {result.returncode})", err=True)
        raise typer.Exit(result.returncode)


@robot.command()
def convert(dof: Arm, gripper_type: Tool):
    """Expand Xacro and convert the selected robot to USD."""
    run("urdf_to_usd", dof, gripper_type)


@robot.command()
def compose(dof: Arm, gripper_type: Tool):
    """Attach the ROS graphs, wrist camera and gripper material."""
    run("compose_robot", dof, gripper_type)


@robot.command()
def build(dof: Arm, gripper_type: Tool):
    """Convert, compose and validate one robot."""
    convert(dof, gripper_type)
    compose(dof, gripper_type)


@robot.command()
def validate(dof: Arm, gripper_type: Tool):
    """Check a saved robot composition without modifying it."""
    run("compose_robot", dof, gripper_type, "--validate")


def complete_task(incomplete: str):
    directory, _, prefix = incomplete.rpartition("/")
    folder = Path(directory or ("/" if incomplete.startswith("/") else "."))
    if folder.is_dir():
        for path in folder.iterdir():
            if path.name.startswith(prefix):
                if path.is_dir():
                    yield str(path) + "/"
                elif path.suffix in {".usd", ".usda", ".usdc"}:
                    yield str(path)


@task.command()
def add_robot(
    dof: Arm,
    gripper_type: Tool,
    task: Annotated[
        Path,
        typer.Option(
            autocompletion=complete_task,
            exists=True,
            dir_okay=False,
            resolve_path=True,
            help="Saved USD file under isaac_ws.",
        ),
    ],
):
    """Add the selected robot to an existing environment."""
    if not task.is_relative_to(WORKSPACE) or task.suffix not in {".usd", ".usda", ".usdc"}:
        raise typer.BadParameter("Expected a .usd, .usda or .usdc file inside isaac_ws")
    run("compose_task", dof, gripper_type, "--task", str("/app" / task.relative_to(WORKSPACE)))
