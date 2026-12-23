import unittest
from argparse import Namespace
from pathlib import Path
from tempfile import TemporaryDirectory

from lerobot_isaac_assets import robot as r
from lerobot_isaac_assets import task
from pxr import Usd


class TaskTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(dir=r.USD / "tasks")
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "room.usda"
        self.args = Namespace(
            action="create",
            environment="kitchen/kitchen.usda",
            task=str(self.path),
            dof="6",
            gripper_type="compliant",
            namespace="lab/robot_1",
        )

    def test_kitchen(self):
        kitchen = r.USD / "environments" / self.args.environment
        original = kitchen.read_bytes()
        task.run(self.args)
        self.args.action = "add-robot"
        task.run(self.args)
        before = self.path.read_bytes()
        task.run(self.args)
        self.assertEqual(before, self.path.read_bytes())
        self.assertEqual(original, kitchen.read_bytes())
        stage = Usd.Stage.Open(str(self.path), load=Usd.Stage.LoadNone)
        self.assertEqual(
            task.layers(stage),
            [
                kitchen,
                r.paths(self.args)[1],
                r.USD / "physics/physics.usda",
                r.GRAPHS / "clock.usda",
            ],
        )
        for node in ("CameraInfoPublish", "RGBPublish"):
            prim = stage.GetPrimAtPath(r.CAMERA + "/" + node)
            self.assertEqual(
                prim.GetAttribute("inputs:frameId").Get(),
                "lab_robot_1_wrist_camera_optical_frame",
            )
            self.assertFalse(prim.GetAttribute("inputs:useSystemTime").Get())
        self.args.namespace = "other"
        with self.assertRaises(ValueError):
            task.run(self.args)
        self.assertEqual(before, self.path.read_bytes())
        stage.GetRootLayer().subLayerPaths.append(
            "../" + self.path.parent.name + "/" + stage.GetRootLayer().subLayerPaths[0]
        )
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            task.check(stage)

    def test_invalid_relationship_and_legacy_robot(self):
        self.path.write_text(
            '#usda 1.0\n(upAxis="Z"\n metersPerUnit=1)\ndef "Thing" {\n custom rel target = </Missing>\n}'
        )
        stage = Usd.Stage.Open(str(self.path))
        with self.assertRaisesRegex(ValueError, "Dangling"):
            task.check(stage)
        stage.DefinePrim("/Robot")
        with self.assertRaisesRegex(ValueError, "Legacy"):
            task.check(stage)

    def test_existing_globals(self):
        path = self.path.with_suffix(".usdc")
        stage = Usd.Stage.CreateNew(str(path))
        stage.DefinePrim("/Room/Scene", "PhysicsScene")
        r.reference(stage, "/Room/Time", r.GRAPHS / "clock.usda", "/Graph/clock")
        stage.SetEndTimeCode(420)
        stage.GetRootLayer().Save()
        del stage
        self.args.action = "add-robot"
        self.args.task = str(path)
        task.run(self.args)
        stage = Usd.Stage.Open(str(path))
        self.assertEqual(stage.GetEndTimeCode(), 420)
        self.assertEqual(len(task.layers(stage)), 1)
        stage.DefinePrim("/Second", "PhysicsScene")
        stage.GetRootLayer().Save()
        before = path.read_bytes()
        with self.assertRaisesRegex(ValueError, "2 physics scenes"):
            task.run(self.args)
        self.assertEqual(before, path.read_bytes())

    def test_missing_dependency(self):
        self.path.write_text(
            '#usda 1.0\n(upAxis="Z"\n metersPerUnit=1)\ndef "Thing" (prepend payload=@missing.usda@) {}'
        )
        with self.assertRaisesRegex(ValueError, "Missing dependency"):
            task.check(Usd.Stage.Open(str(self.path), load=Usd.Stage.LoadNone))
