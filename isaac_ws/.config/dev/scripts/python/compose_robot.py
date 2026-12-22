"""Compose or check a self-contained SO-101 prim using Isaac's OpenUSD."""

import argparse
import os
from contextlib import contextmanager
from pathlib import Path
from shutil import copy2
from tempfile import NamedTemporaryFile

from pxr import Sdf, Usd, UsdGeom, UsdPhysics, UsdShade, UsdUtils

USD = Path("/app/usd")
GRAPHS = USD / "ros2_action_graphs"
ROBOTS = USD / "robots/so101"
ROOT = "/Robot"
ARM = ROOT + "/Arm"
JOINT = ROOT + "/joint_states"
CAMERA = ROOT + "/camera"
MATERIAL = ROOT + "/gripper_material"
TOPICS = {
    JOINT + "/PublisherJointState": "/sim/joint_states",
    JOINT + "/SubscriberJointState": "/sim/joint_commands",
    CAMERA + "/CameraInfoPublish": "/wrist_camera/camera_info",
    CAMERA + "/RGBPublish": "/wrist_camera/image_raw",
}


def arguments(task=False):
    parser = argparse.ArgumentParser(description="Compose an SO-101 task or robot.")
    parser.add_argument("--dof", required=True, choices=("5", "6"))
    parser.add_argument("--gripper-type", required=True, choices=("follower", "compliant"))
    if task:
        parser.add_argument("--task", required=True, type=Path)
    else:
        parser.add_argument("--validate", action="store_true")
    return parser.parse_args()


def paths(args):
    folder = f"{args.dof}dof"
    name = f"so101_{folder}"
    asset = Path("/app/src/lemodel/so101_description/usd") / folder / args.gripper_type
    return (asset / name / f"{name}.usda", ROBOTS / folder / f"robot_{args.gripper_type}.usda")


def relative(stage, path):
    return os.path.relpath(path, Path(stage.GetRootLayer().realPath).parent)


@contextmanager
def candidate(path, args, edit=False):
    # Keep the same resolver anchor, including when editing layered tasks.
    with NamedTemporaryFile(dir=path.parent, suffix=path.suffix, delete=False) as file:
        temp = Path(file.name)
    try:
        if edit:
            copy2(path, temp)
            stage = Usd.Stage.Open(str(temp))
        else:
            stage = Usd.Stage.CreateNew(str(temp))
        yield stage
        require(stage.GetRootLayer().Save(), f"Failed to save {path}")
        validate(stage, args, task=edit)
        if path.parent.stat().st_gid in os.getgroups():
            os.chown(temp, -1, path.parent.stat().st_gid)
            temp.chmod(0o664 if not edit else (path.stat().st_mode & 0o777) | 0o060)
        temp.replace(path)
    finally:
        temp.unlink(missing_ok=True)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def one(items, description):
    matches = list(items)
    require(len(matches) == 1, f"Expected one {description}, found {len(matches)}")
    return matches[0]


def components(stage, gripper):
    root = stage.GetPrimAtPath(ARM)
    require(root and root.HasPayload() and root.IsLoaded(), f"Missing payload at {ARM}")
    prims = list(Usd.PrimRange(root, Usd.TraverseInstanceProxies()))
    articulation = one(
        (p for p in prims if p.HasAPI(UsdPhysics.ArticulationRootAPI)), "articulation root"
    )
    frame = one(
        (p for p in prims if p.GetName() == "wrist_camera_optical_frame"),
        "wrist camera optical frame",
    )
    names = (
        {"wrist_roll_follower_so101", "moving_jaw_so101"}
        if gripper == "follower"
        else {"flex_blades"}
    )
    colliders = [p for p in prims if p.GetName() in names and p.HasAPI(UsdPhysics.CollisionAPI)]
    require(
        {p.GetName() for p in colliders} == names and len(colliders) >= 2,
        "Missing gripper colliders",
    )
    return articulation.GetPath(), frame.GetPath().AppendChild("wrist_camera"), colliders


def targets(stage, articulation, camera):
    for node, name, path in (
        (JOINT + "/ReadJointState", "inputs:prim", articulation),
        (JOINT + "/ArticulationController", "inputs:targetPrim", articulation),
        (CAMERA + "/RenderProduct", "inputs:cameraPrim", camera),
    ):
        prim = stage.GetPrimAtPath(node)
        require(prim and prim.GetRelationship(name), f"Missing {node}.{name}")
        yield prim.GetRelationship(name), path


def reference(stage, dest, layer, source):
    prim = stage.DefinePrim(dest)
    prim.GetReferences().AddReference(relative(stage, layer), source)


def add_camera(stage, camera):
    # Copy only the calibrated camera spec, without the legacy stage's globals.
    layer = Sdf.Layer.FindOrOpen(str(ROBOTS / "6dof/ros2_so101_follower_wrist_camera.usda"))
    cameras = []
    layer.Traverse(
        "/", lambda p: cameras.append(p) if p.IsPrimPath() and p.name == "wrist_camera" else None
    )
    root = stage.GetRootLayer()
    Sdf.CreatePrimInLayer(root, camera.GetParentPath())
    Sdf.CopySpec(layer, one(cameras, "camera template"), root, camera)


def compose(stage, asset, gripper):
    stage.SetDefaultPrim(UsdGeom.Xform.Define(stage, ROOT).GetPrim())
    UsdGeom.SetStageUpAxis(stage, UsdGeom.Tokens.z)
    UsdGeom.SetStageMetersPerUnit(stage, 1)
    stage.SetTimeCodesPerSecond(60)
    stage.DefinePrim(ARM).GetPayloads().AddPayload(relative(stage, asset))
    articulation, camera, colliders = components(stage, gripper)
    add_camera(stage, camera)
    reference(stage, JOINT, GRAPHS / "joint_control.usda", "/Graph/joint_states")
    reference(stage, CAMERA, GRAPHS / "wrist_camera.usda", "/Graph/camera")
    for rel, path in targets(stage, articulation, camera):
        rel.SetTargets([path])
    for node in (CAMERA + "/CameraInfoPublish", CAMERA + "/RGBPublish"):
        prim = stage.GetPrimAtPath(node)
        prim.GetAttribute("inputs:topicName").Set(TOPICS[node])
        prim.GetAttribute("inputs:useSystemTime").Set(True)
    info = stage.GetPrimAtPath(CAMERA + "/CameraInfoPublish")
    info.GetAttribute("inputs:frameId").Set("wrist_camera_link")
    info.GetAttribute("inputs:frameIdRight").Set("wrist_camera_link_right")

    reference(stage, MATERIAL, USD / "physics/gripper_material.usda", "/Root/gripper_material")
    material = UsdShade.Material.Get(stage, MATERIAL)
    for path in [p.GetPath() for p in colliders]:
        collider = stage.GetPrimAtPath(path)
        if collider.IsInstanceProxy():
            collider.GetParent().SetInstanceable(False)
        UsdShade.MaterialBindingAPI.Apply(stage.GetPrimAtPath(path)).Bind(
            material, materialPurpose="physics"
        )


def globals_in(stage):
    scenes = [p for p in stage.Traverse() if p.IsA(UsdPhysics.Scene)]
    clocks = [
        p
        for p in stage.Traverse()
        if p.GetAttribute("node:type").Get() == "isaacsim.ros2.bridge.ROS2PublishClock"
    ]
    return scenes, clocks


def validate(stage, args, task=False):
    errors = stage.GetCompositionErrors()
    require(not errors, f"USD composition errors: {errors}")
    missing = UsdUtils.ComputeAllDependencies(stage.GetRootLayer().identifier)[2]
    require(not missing, f"Unresolved USD dependencies: {missing}")
    articulation, camera, colliders = components(stage, args.gripper_type)
    asset, _ = paths(args)
    for node, kind in (
        (JOINT + "/ReadJointState", "isaacsim.sensors.physics.IsaacReadJointState"),
        (JOINT + "/ArticulationController", "isaacsim.core.nodes.IsaacArticulationController"),
    ):
        matches = (p for p in stage.Traverse() if p.GetAttribute("node:type").Get() == kind)
        require(one(matches, kind).GetPath() == node, f"Expected {kind} at {node}")
    if not task:
        require(stage.GetDefaultPrim() == stage.GetPrimAtPath(ROOT), "Expected default /Robot")
    layers = [Path(spec.layer.realPath) for spec in stage.GetPrimAtPath(ARM).GetPrimStack()]
    require(asset in layers, f"Expected payload {asset}")
    require(UsdGeom.Camera.Get(stage, camera), f"Missing camera {camera}")
    for graph in (JOINT, CAMERA):
        prim = stage.GetPrimAtPath(graph)
        require(prim and prim.GetTypeName() == "OmniGraph", f"Missing graph {graph}")
    for rel, path in targets(stage, articulation, camera):
        require(rel.GetTargets() == [path], f"{rel.GetPath()} must target {path}")
    for node, topic in TOPICS.items():
        prim = stage.GetPrimAtPath(node)
        require(
            prim
            and prim.GetAttribute("inputs:topicName").Get() == topic
            and prim.GetAttribute("inputs:nodeNamespace").Get() == "follower",
            f"Expected follower namespace and topic {topic} at {node}",
        )
    for collider in colliders:
        material, _ = UsdShade.MaterialBindingAPI(collider).ComputeBoundMaterial("physics")
        require(
            material
            and material.GetPath() == MATERIAL
            and material.GetPrim().HasAPI(UsdPhysics.MaterialAPI),
            f"Invalid physics binding at {collider.GetPath()}",
        )
    validate_links(stage, stage.GetPrimAtPath(ROOT))
    scenes, clocks = globals_in(stage)
    require(
        len(scenes) == len(clocks) == int(task),
        f"Found {len(scenes)} physics scenes and {len(clocks)} clocks",
    )
    if task:
        validate_links(stage, clocks[0])


def validate_links(stage, root):
    for prim in Usd.PrimRange(root):
        for rel in prim.GetRelationships():
            for target in rel.GetTargets():
                require(stage.GetObjectAtPath(target), f"Dangling {rel.GetPath()} -> {target}")
        for attr in prim.GetAttributes():
            for source in attr.GetConnections():
                require(stage.GetObjectAtPath(source), f"Dangling {attr.GetPath()} <- {source}")


if __name__ == "__main__":
    args = arguments()
    asset, robot = paths(args)
    if args.validate:
        validate(Usd.Stage.Open(str(robot)), args)
    else:
        with candidate(robot, args) as stage:
            compose(stage, asset, args.gripper_type)
    print(f"Validated {robot}")
