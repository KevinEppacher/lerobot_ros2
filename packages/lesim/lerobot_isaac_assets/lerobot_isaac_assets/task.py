"""Preserve local opinions while assembling a single robot task."""

import re
from argparse import Namespace
from pathlib import Path

from pxr import Ar, Usd, UsdGeom, UsdPhysics

from .robot import (
    ARM,
    GRAPHS,
    JOINT,
    ROBOTS,
    ROOT,
    USD,
    candidate,
    configure,
    paths,
    relative,
    require,
)
from .validation import dependencies, globals_in, validate, validate_links


def file(folder, name):
    base = USD / folder
    require(name, "Missing USD file name")
    path = (base / name).resolve()
    require(
        path.is_relative_to(base) and path.suffix in (".usd", ".usda", ".usdc"),
        "Invalid USD path",
    )
    return path


def namespace(value):
    require(
        value
        and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*(/[A-Za-z_][A-Za-z0-9_]*)*", value),
        "Invalid ROS namespace",
    )
    return value


def layers(stage):
    root = stage.GetRootLayer()
    files = [
        (Path(root.realPath).parent / name).resolve() for name in root.subLayerPaths
    ]
    require(len(files) == len(set(files)), "Duplicate sublayer")
    return files


def robot_layer(stage):
    robots = [f for f in layers(stage) if f.is_relative_to(ROBOTS)]
    require(len(robots) <= 1, "Multiple robot layers are unsupported")
    if robots:
        path = robots[0]
        require(
            path.name == "robot.usda",
            "Legacy robot layer. Create a new task from the environment.",
        )
        return path
    require(
        not stage.GetPrimAtPath(ROOT),
        "Legacy robot reference or occupied /Robot. Create a fresh task and transfer local overrides.",
    )
    return None


def load_local(stage):
    # Load each local payload once, stopping at remote SimReady boundaries.
    visited = set()
    while pending := set(stage.FindLoadable()) - visited:
        for path in sorted(pending):
            visited.add(path)
            prim = stage.GetPrimAtPath(path)
            payload = prim.GetMetadata("payload")
            if payload and not any(
                item.assetPath.startswith("https://")
                and not Ar.GetResolver().Resolve(item.assetPath)
                for item in payload.GetAppliedItems()
            ):
                stage.Load(path, Usd.LoadWithoutDescendants)


def check(stage):
    load_local(stage)
    path = robot_layer(stage)
    require(
        UsdGeom.GetStageUpAxis(stage) == "Z"
        and UsdGeom.GetStageMetersPerUnit(stage) == 1,
        "Expected Z-up and meters",
    )
    if path:
        args = Namespace(
            dof=path.parents[1].name.removesuffix("dof"), gripper_type=path.parent.name
        )
        require(paths(args)[1] == path, "Unexpected robot layer")
        stage.Load(ARM)
        require(
            not stage.GetPrimAtPath(ROOT).HasAuthoredReferences(),
            "Remove legacy /Robot reference before using sublayers",
        )
        publisher = stage.GetPrimAtPath(JOINT + "/PublisherJointState")
        require(publisher, "Missing joint publisher")
        validate(
            stage, args, namespace(publisher.GetAttribute("inputs:nodeNamespace").Get())
        )
    else:
        dependencies(stage)
        require(
            all(len(group) <= 1 for group in globals_in(stage)),
            "Duplicate physics or clock",
        )
    validate_links(stage, stage.GetPseudoRoot())


def add(stage, args):
    robot = paths(args)[1]
    require(robot.is_file(), "Run robot build for this variant first")
    load_local(stage)
    existing = robot_layer(stage)
    root = stage.GetRootLayer()
    if not existing:
        require(
            not any(
                stage.GetPrimAtPath(name)
                for name in ("/Graph/joint_states", "/Graph/camera")
            ),
            "Conflicting robot Action Graph",
        )
    if existing:
        require(existing == robot, "Another robot is already present")
        current = stage.GetPrimAtPath(JOINT + "/PublisherJointState")
        require(
            current
            and current.GetAttribute("inputs:nodeNamespace").Get() == args.namespace,
            "Another namespace is already present",
        )
    else:
        require(
            not any(
                p.HasAPI(UsdPhysics.ArticulationRootAPI)
                or p.GetName().startswith("so101_")
                for p in stage.Traverse()
            ),
            "Task already contains a robot",
        )
        root.subLayerPaths.append(relative(stage, robot))
        configure(stage, namespace(args.namespace))
    scenes, clocks = globals_in(stage)
    for found, dest, layer in [
        (scenes, "/PhysicsScene", USD / "physics/physics.usda"),
        (clocks, "/Graph/clock", GRAPHS / "clock.usda"),
    ]:
        if not found:
            require(not stage.GetPrimAtPath(dest), f"Occupied {dest}")
            root.subLayerPaths.append(relative(stage, layer))


def run(args):
    path = file("tasks", args.task)
    if args.action == "validate-task":
        check(Usd.Stage.Open(str(path), load=Usd.Stage.LoadNone))
    else:
        create = args.action == "create"
        with candidate(path, check, edit=not create, create=create) as stage:
            if create:
                env = file("environments", args.environment)
                require(env.is_file(), "Environment not found")
                stage.GetRootLayer().subLayerPaths.append(relative(stage, env))
                source = Usd.Stage.Open(str(env), load=Usd.Stage.LoadNone)
                for key in (
                    "defaultPrim",
                    "upAxis",
                    "metersPerUnit",
                    "timeCodesPerSecond",
                    "startTimeCode",
                    "endTimeCode",
                ):
                    if source.HasAuthoredMetadata(key):
                        stage.SetMetadata(key, source.GetMetadata(key))
            else:
                add(stage, args)
            if not stage.HasAuthoredMetadata("upAxis"):
                UsdGeom.SetStageUpAxis(stage, "Z")
            if not stage.HasAuthoredMetadata("metersPerUnit"):
                UsdGeom.SetStageMetersPerUnit(stage, 1)
    print(f"Validated {args.task}")
