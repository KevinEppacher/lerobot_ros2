"""Insert one SO-101 into a saved task without flattening its layer stack."""

from pathlib import Path

from compose_robot import (
    GRAPHS,
    ROOT,
    USD,
    arguments,
    candidate,
    globals_in,
    paths,
    reference,
    require,
    validate,
)
from pxr import Usd, UsdGeom


def add_robot(path, args):
    _, robot = paths(args)
    path = path.resolve()
    require(path.is_file() and path.is_relative_to(USD.parent), "Expected a saved task under /app")
    for folder in (USD / "robots", GRAPHS, USD / "physics", USD.parent / "src"):
        require(not path.is_relative_to(folder), f"Cannot edit shared assets in {folder}")
    validate(Usd.Stage.Open(str(robot)), args)
    with candidate(path, args, edit=True) as stage:
        require(not stage.GetCompositionErrors(), "Task has unresolved composition errors")
        if not stage.HasAuthoredMetadata("upAxis"):
            UsdGeom.SetStageUpAxis(stage, UsdGeom.Tokens.z)
        if not stage.HasAuthoredMetadata("metersPerUnit"):
            UsdGeom.SetStageMetersPerUnit(stage, 1)
        require(
            UsdGeom.GetStageUpAxis(stage) == "Z" and UsdGeom.GetStageMetersPerUnit(stage) == 1,
            "Expected a Z-up task in meters",
        )

        existing = stage.GetPrimAtPath(ROOT)
        for layer in stage.GetUsedLayers():
            source = Path(layer.realPath)
            if source.is_relative_to(USD.parent / "src/lemodel/so101_description/usd"):
                require(existing, "Task already includes an SO-101 outside /Robot")
        if existing:
            require(
                any(spec.layer.realPath == str(robot) for spec in existing.GetPrimStack()),
                f"{ROOT} already exists with different content",
            )
        else:
            reference(stage, ROOT, robot, ROOT)
        scenes, clocks = globals_in(stage)
        if not scenes:
            require(not stage.GetPrimAtPath("/PhysicsScene"), "Occupied /PhysicsScene")
            reference(stage, "/PhysicsScene", USD / "physics/physics.usda", "/PhysicsScene")
        if not clocks:
            require(not stage.GetPrimAtPath("/Clock"), "Occupied /Clock")
            reference(stage, "/Clock", GRAPHS / "clock.usda", "/Graph/clock")


if __name__ == "__main__":
    args = arguments(task=True)
    add_robot(args.task, args)
    print(f"Validated {args.task}")
