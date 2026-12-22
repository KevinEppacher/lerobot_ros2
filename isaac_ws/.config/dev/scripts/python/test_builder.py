"""Offline integration tests using the repository's imported assets."""

import unittest
from argparse import Namespace
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import compose_robot as robot
from compose_task import add_robot
from pxr import Usd, UsdGeom


class BuilderTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(dir=robot.USD / "tasks")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.args = Namespace(dof="6", gripper_type="follower")
        self.task = self.folder / "room.usda"
        self.task.write_text('#usda 1.0\n(defaultPrim = "Room")\ndef Xform "Room" {}\n')
        self.output = self.folder / "robot.usda"
        self.asset = robot.paths(self.args)[0]
        self.build()

    def build(self):
        with robot.candidate(self.output, self.args) as stage:
            robot.compose(stage, self.asset, self.args.gripper_type)

    def test_robot_targets(self):
        for dof in ("5", "6"):
            self.args.dof = dof
            self.asset = robot.paths(self.args)[0]
            self.build()
            stage = Usd.Stage.Open(str(self.output))
            robot.validate(stage, self.args)
            for path in stage.GetRootLayer().GetExternalReferences():
                self.assertFalse(Path(path).is_absolute())
            camera = stage.GetPrimAtPath("/Robot/camera/RenderProduct").GetRelationship(
                "inputs:cameraPrim"
            )
            self.assertTrue(UsdGeom.Camera.Get(stage, camera.GetTargets()[0]))
            read = stage.GetPrimAtPath("/Robot/joint_states/ReadJointState")
            read.GetRelationship("inputs:prim").SetTargets(["/Robot"])
            with self.assertRaisesRegex(ValueError, "must target"):
                robot.validate(stage, self.args)
            del stage

    def test_binary_task_with_existing_globals(self):
        path = self.folder / "room.usdc"
        stage = Usd.Stage.CreateNew(str(path))
        stage.DefinePrim("/Room/Scene", "PhysicsScene")
        robot.reference(stage, "/Room/Time", robot.GRAPHS / "clock.usda", "/Graph/clock")
        stage.SetEndTimeCode(420)
        stage.GetRootLayer().Save()
        del stage
        with patch("compose_task.paths", return_value=(self.asset, self.output)):
            add_robot(path, self.args)
        stage = Usd.Stage.Open(str(path))
        self.assertEqual(stage.GetEndTimeCode(), 420)
        self.assertTrue(stage.GetPrimAtPath("/Room/Scene"))
        self.assertTrue(stage.GetPrimAtPath("/Room/Time"))
        robot.validate(stage, self.args, task=True)

    def test_repeat_and_reject_duplicate_scene(self):
        with patch("compose_task.paths", return_value=(self.asset, self.output)):
            add_robot(self.task, self.args)
            before = self.task.read_bytes()
            add_robot(self.task, self.args)
            self.assertEqual(before, self.task.read_bytes())
            stage = Usd.Stage.Open(str(self.task))
            self.assertEqual(stage.GetDefaultPrim().GetName(), "Room")
            robot.validate(stage, self.args, task=True)
            self.assertEqual(
                stage.GetRootLayer()
                .GetPrimAtPath("/Robot")
                .referenceList.prependedItems[0]
                .assetPath,
                "robot.usda",
            )
            stage.DefinePrim("/SecondScene", "PhysicsScene")
            stage.GetRootLayer().Save()
            before = self.task.read_bytes()
            with self.assertRaisesRegex(ValueError, "2 physics scenes"):
                add_robot(self.task, self.args)
            self.assertEqual(before, self.task.read_bytes())


if __name__ == "__main__":
    unittest.main()
