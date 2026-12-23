"""Build each variant in isolation with its final container paths."""

from enum import StrEnum
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory

import typer

from . import docker, paths


class Dof(StrEnum):
    FIVE = "5"
    SIX = "6"


class Gripper(StrEnum):
    FOLLOWER = "follower"
    COMPLIANT = "compliant"


def variants(dof, gripper, all_variants):
    if all_variants and not (dof or gripper):
        return product(Dof, Gripper)
    if not all_variants and dof and gripper:
        return [(dof, gripper)]
    raise typer.BadParameter("Choose --all or both --dof and --gripper-type")


def options(dof, gripper):
    return ["--dof", dof, "--gripper-type", gripper]


def convert_robot(dof, gripper):
    docker.run_motion(*options(dof, gripper))


def compose_robot(dof, gripper):
    docker.run_isaac_builder("compose", *options(dof, gripper))


def validate_robot(dof, gripper):
    docker.run_isaac_builder("validate", *options(dof, gripper))


def outputs(dof, gripper):
    variant = Path(f"{dof}dof") / gripper
    return (
        paths.MODELS / variant / f"so101_{dof}dof",
        paths.USD / "robots/so101" / variant / "robot.usda",
    )


def publish(pairs, check):
    # Backups live outside the temporary directories to survive a hard interruption.
    moved = []
    try:
        for candidate, final in pairs:
            backup = final.with_name(f".{final.name}.previous")
            if backup.exists():
                raise typer.BadParameter(f"Recover interrupted build first: {backup}")
            if final.exists():
                final.rename(backup)
            moved.append((candidate, final, backup))
            candidate.rename(final)
        check()
    except BaseException:
        for candidate, final, backup in reversed(moved):
            if final.exists():
                final.rename(candidate)
            if backup.exists():
                backup.rename(final)
        raise
    for candidate, _, backup in moved:
        if backup.exists():
            backup.rename(candidate)


def build_robot(dof, gripper):
    model, robot = outputs(dof, gripper)
    for path in (model, robot):
        path.parent.mkdir(parents=True, exist_ok=True)
    variant = f"{dof}dof/{gripper}"
    with (
        TemporaryDirectory(dir=model.parent) as imported,
        TemporaryDirectory(dir=robot.parent) as composed,
    ):
        # Both containers see the candidate at its canonical location. Relative
        # USD arcs therefore stay valid after the host publishes the two outputs.
        model_mount = f"{imported}:{docker.MODEL}/usd/{variant}"
        docker.run_motion(*options(dof, gripper), mounts=[model_mount])
        docker.run_isaac_builder(
            "compose",
            *options(dof, gripper),
            mounts=[model_mount + ":ro", f"{composed}:/app/usd/robots/so101/{variant}"],
        )
        publish(
            [
                (Path(imported) / model.name, model),
                (Path(composed) / robot.name, robot),
            ],
            lambda: validate_robot(dof, gripper),
        )
