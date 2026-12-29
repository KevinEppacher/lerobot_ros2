import argparse
from itertools import product
from os.path import relpath
from pathlib import Path
from tempfile import NamedTemporaryFile

from pxr import Usd, UsdGeom, UsdPhysics, UsdShade, UsdUtils

ASSETS = Path("/app/src/lemodel/so101_description/usd")
ROBOTS = Path("/app/usd/robots/so101")
USD = Path("/app/usd")
GRAPHS = USD / "ros2_action_graphs"
TEMPLATE = GRAPHS / "joint_control.usda"
CALIBRATION = USD / "sensors/wrist_camera.usda"
WRIST = "/Robot/Graphs/wrist_camera"
GRAPH = "/Robot/Graphs/joint_states"
TARGETS = (
    ("ReadJointState", "inputs:prim"),
    ("ArticulationController", "inputs:targetPrim"),
)
TOPICS = (
    ("PublisherJointState", "sim/joint_states"),
    ("SubscriberJointState", "sim/joint_commands"),
)


def find_articulation_root(robot: Usd.Prim) -> Usd.Prim:
    roots = [
        prim
        for prim in Usd.PrimRange(robot)
        if prim.HasAPI(UsdPhysics.ArticulationRootAPI)
    ]
    if len(roots) != 1:
        raise RuntimeError(
            f"Expected exactly one articulation root, found {len(roots)}"
        )
    return roots[0]


def frame_prefix(namespace: str) -> str:
    return namespace.strip("/").replace("/", "_")


def configure_camera(
    graph: Usd.Prim, camera: Usd.Prim, name: str, namespace: str
) -> None:
    graph.GetChild("RenderProduct").GetRelationship("inputs:cameraPrim").SetTargets(
        [camera.GetPath()]
    )
    prefix = frame_prefix(namespace)
    frame = f"{prefix}_{name}_optical_frame" if prefix else f"{name}_optical_frame"
    for node, topic in (
        ("CameraInfoPublish", "camera_info"),
        ("RGBPublish", "image_raw"),
    ):
        publisher = graph.GetChild(node)
        publisher.GetAttribute("inputs:frameId").Set(frame)
        publisher.GetAttribute("inputs:nodeNamespace").Set(namespace)
        publisher.GetAttribute("inputs:topicName").Set(f"{name}/{topic}")
        publisher.GetAttribute("inputs:useSystemTime").Set(False)


def add_wrist_camera(stage: Usd.Stage, arm: Usd.Prim, output: Path) -> None:
    frames = [
        p for p in Usd.PrimRange(arm) if p.GetName() == "wrist_camera_optical_frame"
    ]
    if len(frames) != 1:
        raise RuntimeError("Expected one wrist camera optical frame")
    path = frames[0].GetPath().AppendChild("wrist_camera")
    camera = stage.DefinePrim(path)
    camera.GetReferences().AddReference(relpath(CALIBRATION, output.parent))
    graph = stage.DefinePrim(WRIST)
    graph.GetReferences().AddReference(
        relpath(GRAPHS / "wrist_camera.usda", output.parent), "/Graph/camera"
    )
    configure_camera(graph, camera, "wrist_camera", "")


def bind_gripper(stage: Usd.Stage, arm: Usd.Prim, output: Path) -> None:
    UsdGeom.Scope.Define(stage, "/Robot/Materials")
    prim = stage.DefinePrim("/Robot/Materials/gripper_material")
    prim.GetReferences().AddReference(
        relpath(USD / "physics/gripper_material.usda", output.parent),
        "/Root/gripper_material",
    )
    material = UsdShade.Material(prim)
    names = {"flex_blades", "wrist_roll_follower_so101", "moving_jaw_so101"}
    paths = [
        p.GetPath()
        for p in Usd.PrimRange(arm, Usd.TraverseInstanceProxies())
        if p.GetName() in names and p.HasAPI(UsdPhysics.CollisionAPI)
    ]
    if sorted(p.name for p in paths) not in (
        ["flex_blades"] * 4,
        ["moving_jaw_so101", "wrist_roll_follower_so101"],
    ):
        raise RuntimeError(f"Unexpected gripper colliders: {paths}")
    for path in paths:
        # Only the mesh instances needing local bindings must be editable.
        stage.GetPrimAtPath(path.GetParentPath()).SetInstanceable(False)
        collider = stage.GetPrimAtPath(path)
        UsdShade.MaterialBindingAPI.Apply(collider).Bind(
            material, materialPurpose="physics"
        )


def write_robot(asset: Path, output: Path) -> None:
    source = Usd.Stage.Open(str(asset))
    if not source.GetDefaultPrim():
        raise RuntimeError(f"Missing default prim in {asset}")

    stage = Usd.Stage.CreateNew(str(output))
    UsdGeom.SetStageUpAxis(stage, UsdGeom.GetStageUpAxis(source))
    UsdGeom.SetStageMetersPerUnit(stage, UsdGeom.GetStageMetersPerUnit(source))
    robot = UsdGeom.Xform.Define(stage, "/Robot").GetPrim()
    stage.SetDefaultPrim(robot)
    arm = stage.DefinePrim("/Robot/Arm")
    arm.GetReferences().AddReference(relpath(asset, output.parent))
    root = find_articulation_root(arm)

    UsdGeom.Scope.Define(stage, "/Robot/Graphs")
    graph = stage.DefinePrim(GRAPH)
    graph.GetReferences().AddReference(
        relpath(TEMPLATE, output.parent), "/Graph/joint_states"
    )
    for name, relationship in TARGETS:
        graph.GetChild(name).GetRelationship(relationship).SetTargets([root.GetPath()])
    for name, topic in TOPICS:
        node = graph.GetChild(name)
        node.GetAttribute("inputs:nodeNamespace").Set("")
        node.GetAttribute("inputs:topicName").Set(topic)
    add_wrist_camera(stage, arm, output)
    bind_gripper(stage, arm, output)
    stage.SetTimeCodesPerSecond(60)
    stage.GetRootLayer().Save()


def validate_robot(path: Path) -> None:
    stage = Usd.Stage.Open(str(path))
    robot = stage.GetDefaultPrim()
    if not robot or robot.GetPath() != "/Robot":
        raise RuntimeError(f"Expected /Robot as default prim in {path}")
    root = find_articulation_root(robot)
    graph = stage.GetPrimAtPath(GRAPH)
    if not graph or graph.GetTypeName() != "OmniGraph":
        raise RuntimeError(f"Missing joint control graph at {GRAPH}")
    for name, relationship in TARGETS:
        rel = graph.GetChild(name).GetRelationship(relationship)
        if rel.GetTargets() != [root.GetPath()]:
            raise RuntimeError(f"{rel.GetPath()} must target {root.GetPath()}")

    wrist = stage.GetPrimAtPath(WRIST)
    targets = (
        wrist.GetChild("RenderProduct")
        .GetRelationship("inputs:cameraPrim")
        .GetTargets()
    )
    if len(targets) != 1 or not UsdGeom.Camera.Get(stage, targets[0]):
        raise RuntimeError("Invalid wrist camera target")
    validate_connections(graph)
    validate_connections(wrist)

    _, _, missing = UsdUtils.ComputeAllDependencies(str(path))
    if missing or stage.GetCompositionErrors():
        raise RuntimeError(
            f"USD dependencies failed: {missing or stage.GetCompositionErrors()}"
        )


def validate_connections(graph: Usd.Prim) -> None:
    stage = graph.GetStage()
    for node in graph.GetChildren():
        for attr in node.GetAttributes():
            for source in attr.GetConnections():
                if not source.HasPrefix(
                    graph.GetPath()
                ) or not stage.GetAttributeAtPath(source):
                    raise RuntimeError(
                        f"Invalid connection from {source} to {attr.GetPath()}"
                    )


def compose_robot(asset_path: Path, output_path: Path) -> None:
    output_path.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(
        dir=output_path.parent,
        suffix=".usda",
        delete=False,
    ) as file:
        temporary = Path(file.name)
    try:
        write_robot(asset_path, temporary)
        validate_robot(temporary)
        temporary.chmod(0o644)
        temporary.replace(output_path)
    finally:
        temporary.unlink(missing_ok=True)
    print(f"Generated robot asset: {output_path}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Compose SO-101 Isaac robot assets.")
    dofs = (5, 6)
    grippers = ("follower", "compliant")
    parser.add_argument("--dof", type=int, choices=dofs)
    parser.add_argument("--gripper-type", choices=grippers)
    parser.add_argument("--all", action="store_true", help="Compose all four variants")
    args = parser.parse_args()
    if args.all and not (args.dof or args.gripper_type):
        variants = list(product(dofs, grippers))
    elif args.dof and args.gripper_type and not args.all:
        variants = [(args.dof, args.gripper_type)]
    else:
        parser.error("Specify --all or both --dof and --gripper-type")

    for dof, gripper in variants:
        folder = Path(f"{dof}dof") / gripper
        name = f"so101_{dof}dof"
        compose_robot(
            ASSETS / folder / name / f"{name}.usda", ROBOTS / folder / "robot.usda"
        )


if __name__ == "__main__":
    main()
