"""Compose or check a self-contained SO-101 prim using Isaac's OpenUSD."""

import os
from contextlib import contextmanager
from pathlib import Path
from shutil import copy2
from tempfile import NamedTemporaryFile

from pxr import Sdf, Usd, UsdGeom, UsdPhysics, UsdShade

USD = Path("/app/usd")
GRAPHS = USD / "ros2_action_graphs"
ROBOTS = USD / "robots/so101"
ROOT = "/Robot"
ARM = ROOT + "/Arm"
JOINT = ROOT + "/joint_states"
CAMERA = ROOT + "/camera"
MATERIAL = ROOT + "/gripper_material"
TOPICS = {
    JOINT + "/PublisherJointState": "sim/joint_states",
    JOINT + "/SubscriberJointState": "sim/joint_commands",
    CAMERA + "/CameraInfoPublish": "wrist_camera/camera_info",
    CAMERA + "/RGBPublish": "wrist_camera/image_raw",
}


def paths(args):
    folder = f"{args.dof}dof"
    name = f"so101_{folder}"
    asset = Path("/app/src/lemodel/so101_description/usd") / folder / args.gripper_type
    return (
        asset / name / f"{name}.usda",
        ROBOTS / folder / args.gripper_type / "robot.usda",
    )


def relative(stage, path):
    return os.path.relpath(path, Path(stage.GetRootLayer().realPath).parent)


@contextmanager
def candidate(path, check, edit=False, create=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    # Keep the same resolver anchor, including when editing layered tasks.
    with NamedTemporaryFile(dir=path.parent, suffix=path.suffix, delete=False) as file:
        temp = Path(file.name)
    try:
        if edit:
            copy2(path, temp)
            stage = Usd.Stage.Open(str(temp), load=Usd.Stage.LoadNone)
        else:
            stage = Usd.Stage.CreateNew(str(temp), load=Usd.Stage.LoadNone)
        yield stage
        require(stage.GetRootLayer().Save(), f"Failed to save {path}")
        check(stage)
        if not edit:
            temp.chmod(0o664)
        if create:
            os.link(temp, path)
        else:
            temp.replace(path)
    finally:
        temp.unlink(missing_ok=True)


def frame(namespace):
    return (
        namespace.replace("/", "_") + "_" if namespace else ""
    ) + "wrist_camera_optical_frame"


def configure(stage, namespace):
    for node, topic in TOPICS.items():
        prim = stage.GetPrimAtPath(node)
        prim.GetAttribute("inputs:nodeNamespace").Set(namespace)
        prim.GetAttribute("inputs:topicName").Set(topic)
        if node.startswith(CAMERA):
            prim.GetAttribute("inputs:frameId").Set(frame(namespace))
            prim.GetAttribute("inputs:useSystemTime").Set(False)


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
        (p for p in prims if p.HasAPI(UsdPhysics.ArticulationRootAPI)),
        "articulation root",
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
    colliders = [
        p for p in prims if p.GetName() in names and p.HasAPI(UsdPhysics.CollisionAPI)
    ]
    require(
        {p.GetName() for p in colliders} == names and len(colliders) >= 2,
        "Missing gripper colliders",
    )
    return (
        articulation.GetPath(),
        frame.GetPath().AppendChild("wrist_camera"),
        colliders,
    )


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
    layer = Sdf.Layer.FindOrOpen(
        str(ROBOTS / "6dof/ros2_so101_follower_wrist_camera.usda")
    )
    cameras = []
    layer.Traverse(
        "/",
        lambda p: (
            cameras.append(p) if p.IsPrimPath() and p.name == "wrist_camera" else None
        ),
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
    stage.Load(ARM)
    articulation, camera, colliders = components(stage, gripper)
    add_camera(stage, camera)
    reference(stage, JOINT, GRAPHS / "joint_control.usda", "/Graph/joint_states")
    reference(stage, CAMERA, GRAPHS / "wrist_camera.usda", "/Graph/camera")
    for rel, path in targets(stage, articulation, camera):
        rel.SetTargets([path])
    configure(stage, "")
    reference(
        stage, MATERIAL, USD / "physics/gripper_material.usda", "/Root/gripper_material"
    )
    material = UsdShade.Material.Get(stage, MATERIAL)
    for path in [p.GetPath() for p in colliders]:
        collider = stage.GetPrimAtPath(path)
        if collider.IsInstanceProxy():
            collider.GetParent().SetInstanceable(False)
        UsdShade.MaterialBindingAPI.Apply(stage.GetPrimAtPath(path)).Bind(
            material, materialPurpose="physics"
        )
