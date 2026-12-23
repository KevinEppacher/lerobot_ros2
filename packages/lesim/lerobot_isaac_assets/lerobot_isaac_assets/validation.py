from pathlib import Path

from pxr import Ar, Usd, UsdGeom, UsdPhysics, UsdShade, UsdUtils

from .robot import (
    ARM,
    CAMERA,
    JOINT,
    MATERIAL,
    ROOT,
    TOPICS,
    components,
    frame,
    one,
    paths,
    require,
    targets,
)


def simulation_time(node):
    source = one(
        node.GetAttribute("inputs:timeStamp").GetConnections(), "simulation timestamp"
    )
    attr = node.GetStage().GetAttributeAtPath(source)
    require(
        attr
        and attr.GetName() == "outputs:simulationTime"
        and attr.GetPrim().GetAttribute("node:type").Get()
        == "isaacsim.core.nodes.IsaacReadSimulationTime",
        "Invalid simulation time source",
    )


def globals_in(stage):
    scenes = [p for p in stage.Traverse() if p.IsA(UsdPhysics.Scene)]
    clocks = [
        p
        for p in stage.Traverse()
        if p.GetAttribute("node:type").Get() == "isaacsim.ros2.bridge.ROS2PublishClock"
    ]
    return scenes, clocks


def dependencies(stage):
    errors = stage.GetCompositionErrors()
    # Audit local dependencies even in unloaded branches. Kit resolves NVIDIA HTTPS payloads.
    pending = [Path(stage.GetRootLayer().realPath)]
    seen = set()
    remote = set()
    while pending:
        path = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        layers, refs, payloads = UsdUtils.ExtractExternalReferences(str(path))
        for ref in layers + refs + payloads:
            if ref in payloads and ref.startswith(
                "https://omniverse-content-production.s3-us-west-2.amazonaws.com/Assets/Isaac/"
            ):
                resolved = Ar.GetResolver().Resolve(ref)
                if resolved:
                    pending.append(Path(str(resolved)))
                else:
                    remote.add(ref)
                continue
            target = (path.parent / ref).resolve()
            require(target.is_file(), f"Missing dependency {ref} in {path.name}")
            if target.suffix in (".usd", ".usda", ".usdc"):
                pending.append(target)
    require(not errors, f"USD composition errors: {list(map(str, errors))}")
    if not remote:
        missing = UsdUtils.ComputeAllDependencies(stage.GetRootLayer().identifier)[2]
        require(not missing, f"Unresolved USD dependencies: {missing}")
    if remote:
        print(
            f"Offline check deferred {len(remote)} NVIDIA HTTPS payloads to Isaac Sim."
        )


def validate(stage, args, namespace=""):
    dependencies(stage)
    task = bool(namespace)
    articulation, camera, colliders = components(stage, args.gripper_type)
    asset, _ = paths(args)
    for node, kind in (
        (JOINT + "/ReadJointState", "isaacsim.sensors.physics.IsaacReadJointState"),
        (
            JOINT + "/ArticulationController",
            "isaacsim.core.nodes.IsaacArticulationController",
        ),
    ):
        matches = (
            p for p in stage.Traverse() if p.GetAttribute("node:type").Get() == kind
        )
        require(one(matches, kind).GetPath() == node, f"Expected {kind} at {node}")
    if not task:
        require(
            stage.GetDefaultPrim() == stage.GetPrimAtPath(ROOT),
            "Expected default /Robot",
        )
    layers = [
        Path(spec.layer.realPath) for spec in stage.GetPrimAtPath(ARM).GetPrimStack()
    ]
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
            and prim.GetAttribute("inputs:nodeNamespace").Get() == namespace,
            f"Expected {namespace} namespace and topic {topic} at {node}",
        )
        if node.startswith(CAMERA):
            require(
                prim.GetAttribute("inputs:frameId").Get() == frame(namespace)
                and prim.GetAttribute("inputs:useSystemTime").Get() is False,
                f"Invalid optical frame or timestamp at {node}",
            )
    simulation_time(stage.GetPrimAtPath(JOINT + "/PublisherJointState"))
    for name, kind in (
        (JOINT + "/PublisherJointState", "isaacsim.ros2.bridge.ROS2PublishJointState"),
        (
            JOINT + "/SubscriberJointState",
            "isaacsim.ros2.bridge.ROS2SubscribeJointState",
        ),
        (CAMERA + "/CameraInfoPublish", "isaacsim.ros2.bridge.ROS2CameraInfoHelper"),
        (CAMERA + "/RGBPublish", "isaacsim.ros2.bridge.ROS2CameraHelper"),
        (CAMERA + "/RenderProduct", "isaacsim.core.nodes.IsaacCreateRenderProduct"),
    ):
        require(
            stage.GetPrimAtPath(name).GetAttribute("node:type").Get() == kind,
            f"Expected {kind} at {name}",
        )
    for collider in colliders:
        material, _ = UsdShade.MaterialBindingAPI(collider).ComputeBoundMaterial(
            "physics"
        )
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
        require(
            not clocks[0].GetAttribute("inputs:nodeNamespace").Get()
            and clocks[0].GetAttribute("inputs:topicName").Get()
            in (None, "", "clock", "/clock"),
            "Expected global /clock",
        )
        simulation_time(clocks[0])
        validate_links(stage, clocks[0])


def validate_links(stage, root):
    for prim in Usd.PrimRange(root):
        for rel in prim.GetRelationships():
            for target in rel.GetTargets():
                require(
                    stage.GetObjectAtPath(target),
                    f"Dangling {rel.GetPath()} -> {target}",
                )
        for attr in prim.GetAttributes():
            for source in attr.GetConnections():
                require(
                    stage.GetObjectAtPath(source),
                    f"Dangling {attr.GetPath()} <- {source}",
                )
