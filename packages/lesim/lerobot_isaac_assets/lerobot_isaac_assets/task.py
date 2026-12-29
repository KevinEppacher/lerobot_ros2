"""Compose an editable Isaac task from YAML and existing USD assets."""

import argparse
import math
import re
from graphlib import CycleError, TopologicalSorter
from os.path import relpath
from pathlib import Path
from shutil import copy2
from tempfile import NamedTemporaryFile, TemporaryDirectory
from typing import Any

import yaml
from pxr import Gf, Sdf, Usd, UsdGeom, UsdPhysics

from . import robot

GROUPS = ("robots", "cameras", "assets")
Config = dict[str, Any]


def fields(value: Any, allowed: str, field: str) -> Config:
    if not isinstance(value, dict):
        raise TypeError(f"{field}: expected a mapping")
    for key in value:
        if key not in allowed.split():
            raise ValueError(f"{field}.{key}: unknown field")
    if "description" in value and not isinstance(value["description"], str):
        raise ValueError(f"{field}.description: expected a string")
    return value


def usd_path(value: Any, field: str) -> Path:
    if not isinstance(value, str) or Path(value).is_absolute():
        raise ValueError(f"{field}: expected a path relative to {robot.USD}")
    path = (robot.USD / value).resolve()
    if (
        not path.is_relative_to(robot.USD)
        or not path.is_file()
        or path.suffix not in (".usd", ".usda", ".usdc")
    ):
        raise ValueError(f"{field}: invalid USD file {value}")
    return path


def vector(value: Any, size: int, field: str) -> list[float]:
    if (
        not isinstance(value, list)
        or len(value) != size
        or any(type(x) not in (int, float) or not math.isfinite(x) for x in value)
    ):
        raise ValueError(f"{field}: expected {size} finite numbers")
    return value


def validate_object(group: str, field: str, value: Any) -> None:
    if group == "robots":
        item = fields(
            value,
            "description dof model robot_type gripper_type parent pose "
            "namespace wrist_camera initial_joint_positions",
            field,
        )
        for option, choices in (
            ("model", ("so101",)),
            ("robot_type", ("follower",)),
            ("gripper_type", ("follower", "compliant")),
        ):
            if item.get(option, choices[0]) not in choices:
                raise ValueError(f"{field}.{option}: expected one of {choices}")
        if type(item.get("dof")) is not int or item["dof"] not in (5, 6):
            raise ValueError(f"{field}.dof: expected 5 or 6")
        wrist = fields(item.get("wrist_camera", {}), "enabled", field + ".wrist_camera")
        if type(wrist.get("enabled", True)) is not bool:
            raise ValueError(f"{field}.wrist_camera.enabled: expected a boolean")
    elif group == "assets":
        item = fields(value, "description path prim_path parent pose", field)
        if ("path" in item) == ("prim_path" in item):
            raise ValueError(f"{field}: specify exactly one of path or prim_path")
        if "path" in item:
            usd_path(item["path"], field + ".path")
    else:
        item = fields(
            value,
            "description camera_type namespace parent pose prim_path",
            field,
        )
        if item.get("camera_type", "rgb") != "rgb":
            raise ValueError(f"{field}.camera_type: only rgb is supported")
    pose = fields(
        item.get("pose", {}),
        "relative_to translation rotation overwrite",
        field + ".pose",
    )
    vector(pose.get("translation", [0, 0, 0]), 3, field + ".pose.translation")
    rotation = vector(pose.get("rotation", [0, 0, 0, 1]), 4, field + ".pose.rotation")
    if not math.isclose(math.hypot(*rotation), 1, abs_tol=1e-5):
        raise ValueError(f"{field}.pose.rotation: expected a unit quaternion")
    if type(pose.get("overwrite", False)) is not bool:
        raise ValueError(f"{field}.pose.overwrite: expected a boolean")
    if "prim_path" in item:
        path = item["prim_path"]
        if (
            not isinstance(path, str)
            or not path.startswith("/")
            or not Sdf.Path.IsValidPathString(path)
            or not Sdf.Path(path).IsPrimPath()
        ):
            raise ValueError(f"{field}.prim_path: expected an absolute USD prim path")


def validate(config: Config) -> dict[str, str]:
    fields(
        config, "name description simulation environment robots cameras assets", "task"
    )
    if not isinstance(config.get("name"), str) or not config["name"].strip():
        raise ValueError("name: expected a nonempty string")
    sim = fields(
        config.get("simulation", {}), "physics publish_ros2_sim_clock", "simulation"
    )
    for key, value in sim.items():
        if type(value) is not bool:
            raise ValueError(f"simulation.{key}: expected a boolean")
    if "environment" in config:
        env = fields(config["environment"], "path description", "environment")
        usd_path(env.get("path"), "environment.path")
    namespaces: set[tuple[str, str]] = set()
    prefixes: dict[str, str] = {}
    objects: dict[str, str] = {}
    existing: dict[Sdf.Path, str] = {}
    for group in GROUPS:
        entries = config.get(group, {})
        if not isinstance(entries, dict):
            raise TypeError(f"{group}: expected a mapping")
        for key, item in entries.items():
            field = f"{group}.{key}"
            if (
                not isinstance(key, str)
                or key == "world"
                or key in objects
                or not re.fullmatch(r"[a-zA-Z_]\w*(/[a-zA-Z_]\w*)*", key, re.ASCII)
            ):
                raise ValueError(f"{field}: invalid or duplicate object ID")
            objects[key] = group
            validate_object(group, field, item)
            if "prim_path" in item:
                existing[Sdf.Path(item["prim_path"])] = key
            if group != "assets":
                ns = item.get("namespace", key)
                if not isinstance(ns, str) or not re.fullmatch(
                    r"/?[a-zA-Z_]\w*(/[a-zA-Z_]\w*)*", ns, re.ASCII
                ):
                    raise ValueError(f"{field}.namespace: invalid ROS namespace")
                ns = "/" + ns.lstrip("/")
                if (group, ns) in namespaces:
                    raise ValueError(f"{field}.namespace: duplicate {ns}")
                namespaces.add((group, ns))
                prefix = robot.frame_prefix(ns)
                other = prefixes.setdefault(prefix, ns)
                if other != ns:
                    raise ValueError(
                        f"{field}.namespace: TF prefix conflicts with {other}"
                    )

    # Check the nearest configured ancestor after collecting all object IDs.
    for path, key in existing.items():
        group = objects[key]
        for ancestor in reversed(path.GetParentPath().GetPrefixes()):
            if ancestor in existing:
                parent = existing[ancestor]
                if config[group][key].get("parent") != parent:
                    raise ValueError(
                        f"{group}.{key}.parent: explicitly set parent: {parent} "
                        f"because {path} is under {ancestor}"
                    )
                break

    dependencies: dict[str, set[str]] = {}
    for key, group in objects.items():
        item = config[group][key]
        deps = set()
        for field, ref in (
            ("parent", item.get("parent", "world")),
            ("pose.relative_to", item.get("pose", {}).get("relative_to", "world")),
        ):
            if ref != "world":
                if not isinstance(ref, str) or ref not in objects:
                    raise ValueError(f"{group}.{key}.{field}: unknown object {ref}")
                deps.add(ref)
        dependencies[key] = deps
    try:
        return {
            key: objects[key] for key in TopologicalSorter(dependencies).static_order()
        }
    except CycleError as exc:
        raise ValueError(f"parent or pose.relative_to cycle: {exc.args[1]}") from exc


def add_simulation(stage: Usd.Stage, simulation: Config) -> None:
    physics = [p for p in stage.Traverse() if p.IsA(UsdPhysics.Scene)]
    clocks = [
        p
        for p in stage.Traverse()
        if p.GetAttribute("node:type").Get() == "isaacsim.ros2.bridge.ROS2PublishClock"
    ]
    if len(physics) > 1 or len(clocks) > 1:
        raise ValueError("simulation: multiple physics scenes or clock publishers")
    folder = Path(stage.GetEditTarget().GetLayer().realPath).parent
    if simulation.get("physics", True) and not physics:
        stage.DefinePrim("/PhysicsScene").GetReferences().AddReference(
            relpath(robot.USD / "physics/physics.usda", folder), "/PhysicsScene"
        )
    if simulation.get("publish_ros2_sim_clock", True) and not clocks:
        graph = stage.DefinePrim("/Graph/clock")
        graph.GetReferences().AddReference(
            relpath(robot.GRAPHS / "clock.usda", folder), "/Graph/clock"
        )
        robot.validate_connections(graph)


def initial_positions(prim: Usd.Prim, item: Config, field: str) -> None:
    dof = item["dof"]
    values = vector(item["initial_joint_positions"], dof + 1, field)
    names = [f"joint_{i + 1}" for i in range(dof)] + ["gripper"]
    physics = prim.GetChild("Arm").GetChild("Physics")
    for index, name in enumerate(names):
        joint = physics.GetChild(name)
        angle = math.degrees(values[index])
        if not joint or not joint.IsA(UsdPhysics.RevoluteJoint):
            raise ValueError(f"{field}: missing revolute joint {name}")
        if (
            not joint.GetAttribute("physics:lowerLimit").Get()
            <= angle
            <= joint.GetAttribute("physics:upperLimit").Get()
        ):
            raise ValueError(f"{field}[{index}]: outside {name} limits")
        # Isaac's PhysicsJointStateAPI is applied by the converted USD.
        joint.CreateAttribute(
            "state:angular:physics:position", Sdf.ValueTypeNames.Float, custom=False
        ).Set(angle)
        UsdPhysics.DriveAPI.Get(joint, "angular").GetTargetPositionAttr().Set(angle)


def configure_robot(prim: Usd.Prim, item: Config, namespace: str) -> None:
    root = robot.find_articulation_root(prim)
    graphs = prim.GetChild("Graphs")
    joints = graphs.GetChild("joint_states")
    for node, attr in robot.TARGETS:
        if joints.GetChild(node).GetRelationship(attr).GetTargets() != [root.GetPath()]:
            raise ValueError(f"{prim.GetPath()}: invalid articulation target")
    for name, _ in robot.TOPICS:
        joints.GetChild(name).GetAttribute("inputs:nodeNamespace").Set(namespace)
    robot.validate_connections(joints)
    wrist = graphs.GetChild("wrist_camera")
    if item.get("wrist_camera", {}).get("enabled", True):
        target = (
            wrist.GetChild("RenderProduct")
            .GetRelationship("inputs:cameraPrim")
            .GetTargets()[0]
        )
        camera = prim.GetStage().GetPrimAtPath(target)
        if (
            not camera
            or not camera.IsA(UsdGeom.Camera)
            or not target.HasPrefix(prim.GetPath())
        ):
            raise ValueError(f"{prim.GetPath()}: invalid wrist camera target")
        robot.configure_camera(wrist, camera, "wrist_camera", namespace)
        robot.validate_connections(wrist)
    else:
        wrist.SetActive(False)


def apply_pose(prim: Usd.Prim, item: Config, paths: dict[str, str]) -> None:
    stage = prim.GetStage()
    pose = item.get("pose", {})
    saved = stage.GetRootLayer().GetPrimAtPath(prim.GetPath())
    if not pose.get("overwrite", False):
        if saved and any(prop.name.startswith("xformOp") for prop in saved.properties):
            return
        if (
            "prim_path" in item
            and prim.GetAttribute("xformOpOrder").HasAuthoredValueOpinion()
        ):
            return
    x, y, z, w = pose.get("rotation", [0, 0, 0, 1])
    matrix = Gf.Matrix4d(1).SetRotate(Gf.Quatd(w, x, y, z).GetNormalized())
    matrix.SetTranslateOnly(Gf.Vec3d(*pose.get("translation", [0, 0, 0])))
    cache = UsdGeom.XformCache()
    reference = pose.get("relative_to", item.get("parent", "world"))
    frame = stage.GetPrimAtPath(paths[reference])
    # USD uses row vectors. Convert the initial world pose into parent space.
    matrix = (
        matrix
        * cache.GetLocalToWorldTransform(frame)
        * cache.GetParentToWorldTransform(prim).GetInverse()
    )
    xform = UsdGeom.Xformable(prim)
    scales = [
        op
        for op in xform.GetOrderedXformOps()
        if op.GetOpType() == UsdGeom.XformOp.TypeScale
    ]
    transform = xform.MakeMatrixXform()
    transform.Set(matrix)
    if scales:
        xform.SetXformOpOrder([transform, *scales])


def load_local_payloads(stage: Usd.Stage) -> None:
    # A local layer may reveal further payloads. Leave remote meshes deferred.
    checked: set[Sdf.Path] = set()
    while pending := set(stage.FindLoadable()) - set(stage.GetLoadSet()) - checked:
        checked.update(pending)
        for path in pending:
            prim = stage.GetPrimAtPath(path)
            payloads = prim.GetMetadata("payload").GetAppliedItems()
            if all("://" not in p.assetPath for p in payloads):
                stage.Load(path, Usd.LoadWithoutDescendants)


def validate_dependencies(stage: Usd.Stage) -> None:
    if errors := stage.GetCompositionErrors():
        raise ValueError("Invalid task composition: " + "\n".join(map(str, errors)))
    # USD loads payload lists as a unit. Check local files even when a remote
    # payload on the same prim prevented loading it in the offline stage.
    pending = list(stage.GetUsedLayers())
    visited = set(pending)
    while pending:
        layer = pending.pop()
        for ref in layer.GetExternalReferences():
            if not ref or "://" in ref:
                continue
            dependency = Sdf.Layer.FindOrOpenRelativeToLayer(layer, ref)
            if not dependency:
                raise ValueError(f"Missing USD dependency {ref} in {layer.identifier}")
            if dependency not in visited:
                visited.add(dependency)
                pending.append(dependency)


def publish_tf(prim: Usd.Prim, namespace: str, parent: Sdf.Path | None) -> Sdf.Path:
    stage = prim.GetStage()
    camera = prim.IsA(UsdGeom.Camera)
    source = prim if camera else robot.find_articulation_root(prim)
    suffix = "front_camera_optical_frame" if camera else "base_link"
    name = f"{robot.frame_prefix(namespace)}_{suffix}"
    # A plain Xform target avoids publishing the articulation owned by ROS bringup.
    frame = UsdGeom.Xform.Define(stage, source.GetPath().AppendChild(name))
    if camera:
        # USD cameras look along -Z with +Y up. ROS optical frames use +Z and -Y.
        frame.AddRotateXOp().Set(180.0)
    graph = stage.DefinePrim(prim.GetPath().AppendPath("Graphs/tf"))
    folder = Path(stage.GetEditTarget().GetLayer().realPath).parent
    graph.GetReferences().AddReference(relpath(robot.GRAPHS / "tf.usda", folder))
    publisher = graph.GetChild("PublishTF")
    publisher.GetAttribute("inputs:nodeNamespace").Set(namespace)
    publisher.GetRelationship("inputs:targetPrims").SetTargets([frame.GetPath()])
    if parent:
        publisher.GetRelationship("inputs:parentPrim").SetTargets([parent])
    robot.validate_connections(graph)
    return frame.GetPath()


def compose(
    stage: Usd.Stage,
    layers: dict[str, Sdf.Layer],
    config: Config,
    objects: dict[str, str],
) -> None:
    paths = {"world": "/World"}
    frames: dict[str, Sdf.Path | None] = {"world": None}
    folder = Path(layers["assets"].realPath).parent
    for key, group in objects.items():
        item = config[group][key]
        parent_id = item.get("parent", "world")
        parent = paths[parent_id]
        path = item.get("prim_path", parent + "/" + key)
        if path in paths.values():
            raise ValueError(f"{group}.{key}: duplicate USD path {path}")
        if "prim_path" in item:
            if parent_id != "world" and not path.startswith(parent + "/"):
                raise ValueError(f"{group}.{key}.parent: cannot reparent {path}")
        else:
            for other in paths.values():
                if path.startswith(other + "/") and not Sdf.Path(parent).HasPrefix(
                    other
                ):
                    raise ValueError(f"{group}.{key}.parent: implicit parent {other}")
                if other.startswith(path + "/"):
                    raise ValueError(f"{group}.{key}.parent: overlaps {other}")
        paths[key] = path
        with Usd.EditContext(stage, layers[group]):
            if "prim_path" in item:
                prim = stage.GetPrimAtPath(path)
                if not prim or not prim.IsDefined():
                    raise ValueError(f"{group}.{key}.prim_path: missing {path}")
            else:
                existing = stage.GetPrimAtPath(path)
                if existing and existing.IsDefined():
                    raise ValueError(f"{group}.{key}: path already defined at {path}")
                prim = stage.DefinePrim(path)
                if group == "robots":
                    asset = (
                        robot.ROBOTS
                        / f"{item['dof']}dof"
                        / item.get("gripper_type", "follower")
                        / "robot.usda"
                    )
                    if not asset.is_file():
                        raise ValueError(f"robots.{key}: missing {asset}")
                    prim.GetReferences().AddReference(relpath(asset, folder))
                elif group == "assets":
                    asset = usd_path(item["path"], f"assets.{key}.path")
                    prim.GetReferences().AddReference(relpath(asset, folder))
                else:
                    prim.GetReferences().AddReference(
                        relpath(robot.GRAPHS / "front_camera.usda", folder),
                        "/World/front_camera",
                    )
            namespace = "/" + item.get("namespace", key).lstrip("/")
            if group == "robots":
                stage.Load(path + "/Arm")
                configure_robot(prim, item, namespace)
                if "initial_joint_positions" in item:
                    initial_positions(
                        prim, item, f"robots.{key}.initial_joint_positions"
                    )
            elif group == "cameras":
                if not prim.IsA(UsdGeom.Camera):
                    raise ValueError(
                        f"cameras.{key}.prim_path: expected a Camera at {path}"
                    )
                graph = stage.DefinePrim(path + "/Graphs/front_camera")
                graph.GetReferences().AddReference(
                    relpath(
                        robot.GRAPHS / "front_camera.usda",
                        folder,
                    ),
                    "/Graph/front_camera",
                )
                graph.GetChild("DepthPublish").SetActive(False)
                robot.configure_camera(graph, prim, "front_camera", namespace)
                robot.validate_connections(graph)
            frames[key] = frames[parent_id]
            if group in ("robots", "cameras"):
                frames[key] = publish_tf(prim, namespace, frames[parent_id])
        apply_pose(prim, item, paths)
    load_local_payloads(stage)
    with Usd.EditContext(stage, layers["assets"]):
        add_simulation(stage, config.get("simulation", {}))


def check_keys(node: yaml.Node | None, field: str) -> None:
    # PyYAML otherwise silently discards earlier objects with the same ID.
    if isinstance(node, yaml.MappingNode):
        seen: set[str] = set()
        for key, value in node.value:
            if not isinstance(key, yaml.ScalarNode) or key.value in seen:
                raise ValueError(f"{field}.{key.value}: invalid or duplicate key")
            seen.add(key.value)
            check_keys(value, f"{field}.{key.value}")


def publish(candidate: Path, output: Path, tmp: Path) -> None:
    directory = output.parent
    (directory / "layers").mkdir(exist_ok=True)
    replaced: list[Path] = []
    try:
        for group in GROUPS:
            dest = directory / "layers" / f"{group}.usda"
            if dest.exists():
                copy2(dest, tmp / (dest.name + ".old"))
            (tmp / dest.name).replace(dest)
            replaced.append(dest)
        candidate.replace(output)
    except OSError:
        for dest in replaced:
            backup = tmp / (dest.name + ".old")
            if backup.exists():
                backup.replace(dest)
            else:
                dest.unlink()
        raise


def build(path: Path) -> None:
    text = path.read_text()
    check_keys(yaml.compose(text, Loader=yaml.SafeLoader), "task")
    config = yaml.safe_load(text)
    objects = validate(config)
    directory = path.resolve().parent
    output = directory / "task.usda"
    with (
        TemporaryDirectory(dir=directory) as tmp,
        NamedTemporaryFile(dir=directory, suffix=".usda", delete=False) as file,
    ):
        candidate = Path(file.name)
        try:
            root = Sdf.Layer.CreateNew(str(candidate))
            if output.exists():
                root.TransferContent(Sdf.Layer.OpenAsAnonymous(str(output)))
            layers = {
                g: Sdf.Layer.CreateNew(str(Path(tmp) / f"{g}.usda")) for g in GROUPS
            }
            if "environment" in config:
                env = usd_path(config["environment"]["path"], "environment.path")
                layers["assets"].subLayerPaths = [relpath(env, tmp)]
            generated = [f"layers/{g}.usda" for g in GROUPS]
            # The temporary directory and layers/ have the same relative depth.
            manual = [p for p in root.subLayerPaths if str(Path(p)) not in generated]
            root.subLayerPaths = manual + [
                relpath(layer.realPath, directory) for layer in layers.values()
            ]
            stage = Usd.Stage.Open(root, load=Usd.Stage.LoadNone)
            load_local_payloads(stage)
            world = stage.GetPrimAtPath("/World")
            if not world or not world.IsDefined():
                UsdGeom.Xform.Define(stage, "/World")
            if not output.exists():
                stage.SetDefaultPrim(stage.GetPrimAtPath("/World"))
                UsdGeom.SetStageUpAxis(stage, UsdGeom.Tokens.z)
                UsdGeom.SetStageMetersPerUnit(stage, 1)
                stage.SetTimeCodesPerSecond(60)
            compose(stage, layers, config, objects)
            validate_dependencies(stage)
            for layer in layers.values():
                if not layer.Save():
                    raise OSError(f"Could not save {layer.realPath}")
            del stage
            root.subLayerPaths = manual + generated
            if not root.Save():
                raise OSError(f"Could not save {output}")
            candidate.chmod(0o664)
            publish(candidate, output, Path(tmp))
        finally:
            candidate.unlink(missing_ok=True)


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Compose an editable Isaac simulation task."
    )
    parser.add_argument("yaml", type=Path, help="Task YAML file")
    args = parser.parse_args()
    try:
        build(args.yaml)
    except (TypeError, ValueError, RuntimeError, OSError, yaml.YAMLError) as exc:
        parser.error(str(exc))
    print(f"Built {args.yaml.parent / 'task.usda'}")


if __name__ == "__main__":
    main()
