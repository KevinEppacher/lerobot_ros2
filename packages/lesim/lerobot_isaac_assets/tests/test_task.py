import math
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import yaml
from lerobot_isaac_assets import robot, task
from pxr import Gf, Usd, UsdGeom, UsdPhysics


class TaskTests(unittest.TestCase):
    def setUp(self) -> None:
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "task.yaml"
        self.output = self.path.with_suffix(".usda")

    def build(self, config: task.Config) -> None:
        self.path.write_text(
            yaml.safe_dump({"name": "test", **config}, sort_keys=False)
        )
        task.build(self.path)

    def stage(self) -> Usd.Stage:
        return Usd.Stage.Open(str(self.output), load=Usd.Stage.LoadNone)

    def snapshot(self) -> dict[Path, bytes]:
        return {p: p.read_bytes() for p in self.path.parent.rglob("*.usda")}

    def test_examples(self) -> None:
        sources = list(robot.ROBOTS.glob("*/*/robot.usda")) + [
            robot.USD / "environments/kitchen/kitchen.usda"
        ]
        before = {p: p.read_bytes() for p in sources}
        for name in ("minimal", "advanced"):
            with self.subTest(name=name):
                config = yaml.safe_load(
                    (robot.USD / "tasks/examples" / name / "task.yaml").read_text()
                )
                self.build(config)
                files = self.snapshot()
                self.assertEqual(len(files), 4)
                self.build(config)
                self.assertEqual(files, self.snapshot())
                stage = self.stage()
                self.assertFalse(stage.GetCompositionErrors())
                self.assertTrue(stage.GetPrimAtPath("/World/banana"))
                self.assertEqual(
                    sum(p.IsA(UsdPhysics.Scene) for p in stage.Traverse()), 1
                )
                self.assertEqual(
                    sum(
                        p.GetAttribute("node:type").Get()
                        == "isaacsim.ros2.bridge.ROS2PublishClock"
                        for p in stage.Traverse()
                    ),
                    1,
                )
                if name == "advanced":
                    left = "/World/follower/left"
                    stage.Load(left + "/Arm")
                    graph = stage.GetPrimAtPath(left + "/Graphs")
                    for node in ("PublisherJointState", "SubscriberJointState"):
                        pub = graph.GetChild("joint_states").GetChild(node)
                        self.assertEqual(
                            pub.GetAttribute("inputs:nodeNamespace").Get(), "/robot_1"
                        )
                    wrist = graph.GetChild("wrist_camera").GetChild("RGBPublish")
                    self.assertEqual(
                        wrist.GetAttribute("inputs:frameId").Get(),
                        "robot_1_wrist_camera_optical_frame",
                    )
                    self.assertFalse(
                        stage.GetPrimAtPath(
                            "/World/follower/right/Graphs/wrist_camera"
                        ).IsActive()
                    )
                    camera = stage.GetPrimAtPath(left + "/front_camera")
                    self.assertTrue(camera.IsA(UsdGeom.Camera))
                    self.assertAlmostEqual(
                        UsdGeom.XformCache()
                        .GetLocalToWorldTransform(camera)
                        .ExtractTranslation()[2],
                        1.58,
                    )
                    joint = stage.GetPrimAtPath(left + "/Arm/Physics/gripper")
                    for attr in (
                        "state:angular:physics:position",
                        "drive:angular:physics:targetPosition",
                    ):
                        self.assertAlmostEqual(
                            joint.GetAttribute(attr).Get(), math.degrees(0.3), places=5
                        )
                del stage
        self.assertEqual(before, {p: p.read_bytes() for p in sources})

    def test_pose_and_manual_edits(self) -> None:
        item: task.Config = {"dof": 5}
        config = {"robots": {"arm": item}}
        self.build(config)
        item["pose"] = {"translation": [1, 2, 3]}
        self.build(config)
        stage = self.stage()
        arm = stage.GetPrimAtPath("/World/arm")
        xform = UsdGeom.Xformable(arm)
        self.assertEqual(xform.GetLocalTransformation(), Gf.Matrix4d(1))
        xform.MakeMatrixXform().Set(Gf.Matrix4d(1).SetTranslate(Gf.Vec3d(4, 5, 6)))
        arm.SetDocumentation("Keep this")
        stage.DefinePrim("/World/Manual", "Camera")
        stage.GetRootLayer().Save()
        del stage
        self.build(config)
        stage = self.stage()
        self.assertEqual(
            UsdGeom.Xformable(stage.GetPrimAtPath("/World/arm"))
            .GetLocalTransformation()
            .ExtractTranslation(),
            Gf.Vec3d(4, 5, 6),
        )
        del stage
        item["pose"]["overwrite"] = True
        self.build({**config, "cameras": {"view": {"prim_path": "/World/Manual"}}})
        stage = self.stage()
        arm = stage.GetPrimAtPath("/World/arm")
        self.assertEqual(arm.GetDocumentation(), "Keep this")
        self.assertEqual(
            UsdGeom.Xformable(arm).GetLocalTransformation().ExtractTranslation(),
            Gf.Vec3d(1, 2, 3),
        )
        self.assertTrue(stage.GetPrimAtPath("/World/Manual/Graphs/front_camera"))
        del stage
        self.build({})
        stage = self.stage()
        self.assertTrue(stage.GetPrimAtPath("/World/Manual"))
        self.assertFalse(stage.GetPrimAtPath("/World/arm").IsDefined())

    def test_relative_pose_and_namespace(self) -> None:
        self.build(
            {
                "robots": {
                    "arms/a": {
                        "dof": 5,
                        "pose": {"relative_to": "arms/b", "translation": [1, 0, 0]},
                    },
                    "arms/b": {
                        "dof": 5,
                        "pose": {"translation": [3, 0, 0], "rotation": [0, 0, 1, 0]},
                    },
                }
            }
        )
        stage = self.stage()
        a = stage.GetPrimAtPath("/World/arms/a")
        self.assertEqual(
            UsdGeom.XformCache().GetLocalToWorldTransform(a).ExtractTranslation(),
            Gf.Vec3d(2, 0, 0),
        )
        pub = stage.GetPrimAtPath(
            "/World/arms/a/Graphs/joint_states/PublisherJointState"
        )
        self.assertEqual(pub.GetAttribute("inputs:nodeNamespace").Get(), "/arms/a")

    def test_existing_simulation(self) -> None:
        self.build({"simulation": {"physics": False, "publish_ros2_sim_clock": False}})
        stage = self.stage()
        self.assertFalse(stage.GetPrimAtPath("/PhysicsScene"))
        self.assertFalse(stage.GetPrimAtPath("/Graph/clock"))
        UsdPhysics.Scene.Define(stage, "/World/ManualScene")
        stage.DefinePrim("/World/ManualClock").GetReferences().AddReference(
            str(robot.GRAPHS / "clock.usda"), "/Graph/clock"
        )
        stage.GetRootLayer().Save()
        del stage
        self.build({})
        stage = self.stage()
        self.assertFalse(stage.GetPrimAtPath("/PhysicsScene"))
        self.assertFalse(stage.GetPrimAtPath("/Graph/clock"))
        self.assertTrue(stage.GetPrimAtPath("/World/ManualScene"))

    def test_invalid_input_preserves_task(self) -> None:
        self.build({"robots": {"arm": {"dof": 5}}})
        before = self.snapshot()
        cases: list[tuple[str, task.Config]] = [
            ("unknown", {"unknown": True}),
            ("parent", {"robots": {"a": {"dof": 5, "parent": "bad"}}}),
            (
                "cycle",
                {
                    "robots": {
                        "a": {"dof": 6, "parent": "b"},
                        "b": {"dof": 5, "pose": {"relative_to": "a"}},
                    }
                },
            ),
            (
                "namespace",
                {"robots": {"a": {"dof": 6}, "b": {"dof": 5, "namespace": "/a"}}},
            ),
            (
                "initial_joint_positions",
                {"robots": {"a": {"dof": 5, "initial_joint_positions": [0] * 7}}},
            ),
            (
                "limits",
                {"robots": {"a": {"dof": 6, "initial_joint_positions": [5] * 7}}},
            ),
            ("prim_path", {"assets": {"bad": {"prim_path": "/World/missing"}}}),
            ("rotation", {"cameras": {"bad": {"pose": {"rotation": [0, 0, 0, 0]}}}}),
            ("camera_type", {"cameras": {"bad": {"camera_type": "depth"}}}),
        ]
        for field, config in cases:
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, field):
                self.build(config)
            self.assertEqual(before, self.snapshot())
        self.path.write_text("name: test\nrobots:\n  a: {dof: 5}\n  a: {dof: 6}\n")
        with self.assertRaisesRegex(ValueError, "duplicate"):
            task.build(self.path)

    def test_tf_targets_and_namespaces(self) -> None:
        self.build(
            {
                "robots": {
                    "follower/left": {
                        "dof": 6,
                        "namespace": "robot_1",
                        "pose": {"translation": [2, 0, 0]},
                    },
                    "follower/right": {"dof": 5},
                },
                "cameras": {
                    "front": {
                        "parent": "follower/left",
                        "namespace": "robot_1",
                        "pose": {"translation": [0, 0, 1]},
                    }
                },
            }
        )
        stage = self.stage()
        task.load_local_payloads(stage)
        cache = UsdGeom.XformCache()
        left = "/World/follower/left"
        publishers = [p for p in stage.Traverse() if p.GetName() == "PublishTF"]
        self.assertEqual(len(publishers), 3)
        for publisher in publishers:
            self.assertEqual(publisher.GetAttribute("inputs:topicName").Get(), "/tf")
            self.assertTrue(publisher.GetAttribute("inputs:timeStamp").GetConnections())
            robot.validate_connections(publisher.GetParent())
        for path, ns in (
            (left, "/robot_1"),
            ("/World/follower/right", "/follower/right"),
        ):
            graphs = stage.GetPrimAtPath(path + "/Graphs")
            tf = graphs.GetChild("tf").GetChild("PublishTF")
            self.assertFalse(tf.GetRelationship("inputs:parentPrim").GetTargets())
            (target,) = tf.GetRelationship("inputs:targetPrims").GetTargets()
            prefix = ns[1:].replace("/", "_")
            self.assertEqual(target.name, prefix + "_base_link")
            base = stage.GetPrimAtPath(target)
            self.assertFalse(base.HasAPI(UsdPhysics.ArticulationRootAPI))
            self.assertEqual(
                cache.GetLocalToWorldTransform(base),
                cache.GetLocalToWorldTransform(stage.GetPrimAtPath(path)),
            )
            for node in Usd.PrimRange(graphs):
                namespace = node.GetAttribute("inputs:nodeNamespace")
                if namespace:
                    self.assertEqual(namespace.Get(), ns)
                frame = node.GetAttribute("inputs:frameId")
                if frame:
                    self.assertEqual(
                        frame.Get(), prefix + "_wrist_camera_optical_frame"
                    )
        graphs = stage.GetPrimAtPath(left + "/front/Graphs")
        tf = graphs.GetChild("tf").GetChild("PublishTF")
        (parent,) = tf.GetRelationship("inputs:parentPrim").GetTargets()
        (target,) = tf.GetRelationship("inputs:targetPrims").GetTargets()
        self.assertEqual(parent.name, "robot_1_base_link")
        self.assertEqual(target.name, "robot_1_front_camera_optical_frame")
        for name in ("RGBPublish", "CameraInfoPublish"):
            pub = graphs.GetChild("front_camera").GetChild(name)
            self.assertEqual(pub.GetAttribute("inputs:frameId").Get(), target.name)
        optical = cache.GetLocalToWorldTransform(stage.GetPrimAtPath(target))
        self.assertEqual(optical.ExtractTranslation(), Gf.Vec3d(2, 0, 1))
        self.assertAlmostEqual(optical.TransformDir(Gf.Vec3d(0, 0, 1))[2], -1)

    def test_collisions(self) -> None:
        with self.assertRaisesRegex(ValueError, "TF prefix"):
            self.build(
                {"robots": {"follower/left": {"dof": 6}, "follower_left": {"dof": 5}}}
            )
        for keys in (("follower", "follower/left"), ("follower/left", "follower")):
            with self.assertRaisesRegex(ValueError, "parent"):
                self.build({"robots": {k: {"dof": 5, "parent": "world"} for k in keys}})

    def test_nested_existing_pose_defaults(self) -> None:
        self.build({})
        stage = self.stage()
        rig = UsdGeom.Xform.Define(stage, "/World/rig")
        rig.AddTranslateOp().Set((10, 0, 0))
        rig.AddRotateZOp().Set(180)
        obj = UsdGeom.Xform.Define(stage, "/World/rig/part")
        obj.GetPrim().SetDocumentation("manual")
        stage.GetRootLayer().Save()
        del stage
        for parent, expected in (("world", 2), ("rig", 8)):
            for explicit in (False, True):
                pose: task.Config = {"translation": [2, 0, 0], "overwrite": True}
                if explicit:
                    pose["relative_to"] = parent
                item = {"prim_path": "/World/rig/part", "pose": pose}
                assets = {"part": item}
                if parent == "rig":
                    assets["rig"] = {"prim_path": "/World/rig"}
                    item["parent"] = "rig"
                elif explicit:
                    item["parent"] = "world"
                self.build({"assets": assets})
                stage = self.stage()
                part = stage.GetPrimAtPath("/World/rig/part")
                self.assertEqual(part.GetDocumentation(), "manual")
                world = UsdGeom.XformCache().GetLocalToWorldTransform(part)
                self.assertAlmostEqual(world.ExtractTranslation()[0], expected)
                del stage

    def test_missing_local_payload_preserves_output(self) -> None:
        self.build({})
        folder = self.path.parent
        for name, dependency in (("asset", "inner"), ("inner", "missing")):
            stage = Usd.Stage.CreateNew(
                str(folder / f"{name}.usda"), load=Usd.Stage.LoadNone
            )
            root = stage.DefinePrim("/Root", "Xform")
            stage.SetDefaultPrim(root)
            payloads = stage.DefinePrim("/Root/Child").GetPayloads()
            payloads.AddPayload(f"./{dependency}.usda")
            if name == "asset":
                payloads.AddPayload("https://example.invalid/deferred.usd")
            stage.GetRootLayer().Save()
            del stage
        before = self.snapshot()
        with (
            patch.object(robot, "USD", folder),
            self.assertRaisesRegex(ValueError, "missing.usda"),
        ):
            self.build(
                {
                    "assets": {"object": {"path": "asset.usda"}},
                    "simulation": {"physics": False, "publish_ros2_sim_clock": False},
                }
            )
        self.assertEqual(before, self.snapshot())

    def test_existing_camera_requires_configured_rig_parent(self) -> None:
        self.build({})
        stage = self.stage()
        UsdGeom.Xform.Define(stage, "/World/rig")
        camera = UsdGeom.Camera.Define(stage, "/World/rig/camera")
        camera.GetPrim().SetDocumentation("manual camera")
        stage.GetRootLayer().Save()
        del stage
        before = self.snapshot()

        front: task.Config = {
            "prim_path": "/World/rig/camera",
            "pose": {
                "relative_to": "world",
                "translation": [0, 0, 1.5],
                "overwrite": True,
            },
        }
        rig = {
            "prim_path": "/World/rig",
            "pose": {"translation": [2, 0, 0], "overwrite": True},
        }
        config = {"cameras": {"front": front}, "assets": {"rig": rig}}
        for order in (config, dict(reversed(config.items()))):
            with self.assertRaisesRegex(ValueError, "cameras.front.parent.*rig"):
                self.build(order)
            self.assertEqual(self.snapshot(), before)

        front["parent"] = "rig"
        for order in (config, dict(reversed(config.items()))):
            self.build(order)
            stage = self.stage()
            prim = stage.GetPrimAtPath("/World/rig/camera")
            self.assertEqual(prim.GetDocumentation(), "manual camera")
            world = UsdGeom.XformCache().GetLocalToWorldTransform(prim)
            self.assertEqual(world.ExtractTranslation(), Gf.Vec3d(0, 0, 1.5))
            local = UsdGeom.Xformable(prim).GetLocalTransformation()
            self.assertEqual(local.ExtractTranslation(), Gf.Vec3d(-2, 0, 1.5))
            del stage

    def test_existing_prim_requires_nearest_configured_ancestor(self) -> None:
        config = {
            "name": "test",
            "assets": {
                "rig": {"prim_path": "/World/rig"},
                "mount": {"prim_path": "/World/rig/mount", "parent": "rig"},
                "part": {
                    "prim_path": "/World/rig/mount/bracket/part",
                    "parent": "rig",
                    "pose": {"relative_to": "mount"},
                },
            },
        }
        with self.assertRaisesRegex(ValueError, "assets.part.parent.*mount"):
            task.validate(config)
