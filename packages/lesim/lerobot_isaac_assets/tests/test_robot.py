import unittest
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from lerobot_isaac_assets import robot
from pxr import Usd, UsdGeom, UsdPhysics, UsdShade


class RobotTests(unittest.TestCase):
    def test_variants(self) -> None:
        template = Usd.Stage.Open(str(robot.TEMPLATE))
        original = template.GetPrimAtPath("/Graph/joint_states")
        with TemporaryDirectory() as tmp, patch.object(robot, "ROBOTS", Path(tmp)):
            with patch("sys.argv", ["robot", "--all"]):
                robot.main()
                robot.main()
            self.assertEqual(len(list(Path(tmp).rglob("*.usda"))), 4)
            for dof, gripper in product("56", ("follower", "compliant")):
                with self.subTest(dof=dof, gripper=gripper):
                    folder = Path(f"{dof}dof") / gripper
                    name = f"so101_{dof}dof"
                    source = Usd.Stage.Open(
                        str(robot.ASSETS / folder / name / f"{name}.usda")
                    )
                    stage = Usd.Stage.Open(str(Path(tmp) / folder / "robot.usda"))
                    self.assertEqual(stage.GetDefaultPrim().GetPath(), "/Robot")
                    for getter in (
                        UsdGeom.GetStageMetersPerUnit,
                        UsdGeom.GetStageUpAxis,
                    ):
                        self.assertEqual(getter(stage), getter(source))
                    refs = stage.GetRootLayer().GetExternalReferences()
                    self.assertEqual(len(refs), 5)
                    self.assertFalse(any(Path(ref).is_absolute() for ref in refs))
                    arm = stage.GetPrimAtPath("/Robot/Arm")
                    root = robot.find_articulation_root(arm)
                    graph = stage.GetPrimAtPath("/Robot/Graphs/joint_states")
                    for node, rel in robot.TARGETS:
                        targets = graph.GetChild(node).GetRelationship(rel).GetTargets()
                        self.assertEqual(targets, [root.GetPath()])
                    for node, topic in robot.TOPICS:
                        prim = graph.GetChild(node)
                        self.assertEqual(
                            prim.GetAttribute("inputs:nodeNamespace").Get(), ""
                        )
                        self.assertEqual(
                            prim.GetAttribute("inputs:topicName").Get(), topic
                        )
                    bound = [
                        p
                        for p in Usd.PrimRange(arm)
                        if p.GetRelationship("material:binding:physics")
                    ]
                    self.assertEqual(len(bound), 4 if gripper == "compliant" else 2)
                    for collider in bound:
                        self.assertTrue(collider.HasAPI(UsdPhysics.CollisionAPI))
                        material, _ = UsdShade.MaterialBindingAPI(
                            collider
                        ).ComputeBoundMaterial("physics")
                        self.assertEqual(
                            material.GetPath(), "/Robot/Materials/gripper_material"
                        )
                        self.assertNotIn(
                            "material:binding",
                            stage.GetRootLayer()
                            .GetPrimAtPath(collider.GetPath())
                            .properties,
                        )
                    wrist = stage.GetPrimAtPath(robot.WRIST)
                    target = (
                        wrist.GetChild("RenderProduct")
                        .GetRelationship("inputs:cameraPrim")
                        .GetTargets()[0]
                    )
                    self.assertEqual(
                        target.GetParentPath().name, "wrist_camera_optical_frame"
                    )
                    self.assertAlmostEqual(
                        UsdGeom.Camera.Get(stage, target).GetFocalLengthAttr().Get(),
                        18.147562,
                        places=5,
                    )
                    self.assert_connections(original, graph)
                    camera_template = Usd.Stage.Open(
                        str(robot.GRAPHS / "wrist_camera.usda")
                    )
                    self.assert_connections(
                        camera_template.GetPrimAtPath("/Graph/camera"), wrist
                    )
                    for name in ("RGBPublish", "CameraInfoPublish"):
                        pub = wrist.GetChild(name)
                        self.assertFalse(pub.GetAttribute("inputs:useSystemTime").Get())
                        self.assertEqual(
                            pub.GetAttribute("inputs:nodeNamespace").Get(), ""
                        )

    def assert_connections(self, original: Usd.Prim, graph: Usd.Prim) -> None:
        for child in original.GetChildren():
            copy = graph.GetChild(child.GetName())
            for attr in child.GetAttributes():
                expected = [
                    path.ReplacePrefix(original.GetPath(), graph.GetPath())
                    for path in attr.GetConnections()
                ]
                self.assertEqual(
                    copy.GetAttribute(attr.GetName()).GetConnections(),
                    expected,
                )

    def test_articulation_count(self) -> None:
        stage = Usd.Stage.CreateInMemory()
        arm = stage.DefinePrim("/Arm")
        with self.assertRaisesRegex(RuntimeError, "found 0"):
            robot.find_articulation_root(arm)
        for name in ("A", "B"):
            UsdPhysics.ArticulationRootAPI.Apply(stage.DefinePrim(f"/Arm/{name}"))
        with self.assertRaisesRegex(RuntimeError, "found 2"):
            robot.find_articulation_root(arm)

    def test_preserve_output(self) -> None:
        asset = robot.ASSETS / "6dof/compliant/so101_6dof/so101_6dof.usda"
        with TemporaryDirectory() as tmp:
            output = Path(tmp) / "robot.usda"
            robot.compose_robot(asset, output)
            before = output.read_bytes()
            with (
                patch.object(robot, "validate_robot", side_effect=RuntimeError),
                self.assertRaises(RuntimeError),
            ):
                robot.compose_robot(asset, output)
            self.assertEqual(output.read_bytes(), before)
            manual = before + b"\n# Manual edits\n"
            output.write_bytes(manual)
            robot.compose_robot(asset, output)
            self.assertEqual(output.read_bytes(), before)
            self.assertEqual(output.stat().st_mode & 0o777, 0o644)
            self.assertEqual(list(output.parent.iterdir()), [output])
