"""Generate SO-101 assets and compose saved Isaac Sim tasks."""

import re
from typing import Annotated

import typer

from . import docker, paths, robot
from .robot import Dof, Gripper

BUILD = "lerobot-isaac robot build --dof 6 --gripper-type follower"
CREATE = (
    "lerobot-isaac task create --environment kitchen/kitchen.usda --name pick_banana"
)
ADD = "lerobot-isaac task add-robot --task pick_banana.usda --dof 6 --gripper-type compliant --namespace follower"
CHECK = "lerobot-isaac task validate --task pick_banana.usda"
LIST = "lerobot-isaac environment list"


def examples(*commands):
    return "Examples\n\n" + "\n\n".join(commands)


app = typer.Typer(
    help=__doc__,
    context_settings={"help_option_names": ["-h", "--help"]},
    epilog=examples(
        BUILD,
        "lerobot-isaac robot build --all",
        "lerobot-isaac robot list",
        LIST,
        CREATE,
        ADD,
        CHECK,
    ),
)
robots = typer.Typer(
    help="Manage generated SO-101 variants.",
    epilog=examples(BUILD, "lerobot-isaac robot build --all"),
)
environment = typer.Typer(help="Browse reusable environments.", epilog=examples(LIST))
task = typer.Typer(
    help="Compose tasks from saved USD layers.", epilog=examples(CREATE, ADD, CHECK)
)
app.add_typer(robots, name="robot")
app.add_typer(environment, name="environment")
app.add_typer(task, name="task")


@app.callback(invoke_without_command=True)
def main(ctx: typer.Context):
    if ctx.invoked_subcommand is None:
        typer.echo(ctx.get_help())


def robot_command(name, action, help_text):
    @robots.command(
        name,
        help=help_text,
        epilog=examples(
            BUILD.replace("build", name), f"lerobot-isaac robot {name} --all"
        ),
    )
    def command(
        dof: Dof | None = None,
        gripper_type: Gripper | None = None,
        all_variants: Annotated[
            bool, typer.Option("--all", help="Process all four variants.")
        ] = False,
    ):
        for arm, tool in robot.variants(dof, gripper_type, all_variants):
            typer.echo(f"{name.capitalize()} SO-101 {arm}-DOF {tool}")
            action(arm, tool)


robot_command("convert", robot.convert_robot, "Convert Xacro to a PhysX robot asset.")
robot_command(
    "compose",
    robot.compose_robot,
    "Compose an imported asset with sensors, graphs and materials.",
)
robot_command(
    "build",
    robot.build_robot,
    "Convert, compose and validate before replacing a variant.",
)
robot_command(
    "validate", robot.validate_robot, "Check saved robot layers without editing them."
)


@robots.command("list", epilog=examples("lerobot-isaac robot list"))
def list_robots():
    """Show which variants have an imported asset and a composition."""
    for dof, gripper in robot.variants(None, None, True):
        model, composition = robot.outputs(dof, gripper)
        imported = (model / f"{model.name}.usda").is_file()
        typer.echo(
            f"{dof}-DOF {gripper}: imported={imported} composed={composition.is_file()}"
        )


@environment.command("list", epilog=examples(LIST))
def list_environments():
    """List saved USD paths relative to environments/."""
    for name in paths.files("environments"):
        typer.echo(name)


Task = Annotated[
    str,
    typer.Option(
        "--task",
        autocompletion=paths.task_completion,
        help="Saved USD path relative to tasks/.",
    ),
]


@task.command(epilog=examples(CREATE))
def create(
    environment: Annotated[
        str,
        typer.Option(
            autocompletion=paths.environment_completion,
            help="USD path relative to environments/.",
        ),
    ],
    name: Annotated[str, typer.Option(help="New task name without extension.")],
):
    """Create a new USDA task with an environment sublayer."""
    if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
        raise typer.BadParameter(
            "Use letters, numbers, underscores or hyphens for --name"
        )
    source = paths.asset("environments", environment)
    output = paths.asset("tasks", name + ".usda", create=True)
    docker.run_isaac_builder("create", "--environment", source, "--task", output)


@task.command(epilog=examples(ADD))
def add_robot(
    task: Task,
    dof: Annotated[Dof, typer.Option()],
    gripper_type: Annotated[Gripper, typer.Option()],
    namespace: str = "follower",
):
    """Add one robot with task-local ROS settings, physics and clock."""
    namespace = namespace.strip("/")
    if not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*(/[A-Za-z_][A-Za-z_0-9]*)*", namespace):
        raise typer.BadParameter("Use a ROS namespace such as follower or lab/robot_1")
    docker.run_isaac_builder(
        "add-robot",
        "--task",
        paths.asset("tasks", task),
        *robot.options(dof, gripper_type),
        "--namespace",
        namespace,
    )


@task.command(epilog=examples(CHECK))
def validate(task: Task):
    """Validate a saved task and its configured layers."""
    docker.run_isaac_builder("validate-task", "--task", paths.asset("tasks", task))
