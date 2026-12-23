import unittest
from argparse import Namespace
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory

from lerobot_isaac_assets import robot as r
from lerobot_isaac_assets.validation import validate
from pxr import Usd, UsdShade


class RobotTests(unittest.TestCase):
    def test_variants(self):
        for dof, gripper in product("56", ("follower", "compliant")):
            with self.subTest(dof=dof, gripper=gripper), TemporaryDirectory() as tmp:
                args = Namespace(dof=dof, gripper_type=gripper)
                asset, output = r.paths(args)
                self.assertEqual(
                    output, r.ROBOTS / f"{dof}dof" / gripper / "robot.usda"
                )
                stage = Usd.Stage.CreateNew(str(Path(tmp) / "robot.usda"))
                r.compose(stage, asset, gripper)
                stage.GetRootLayer().Save()
                validate(stage, args)
                self.assertTrue(
                    all(
                        not Path(path).is_absolute()
                        for path in stage.GetRootLayer().GetExternalReferences()
                    )
                )
                _, camera, colliders = r.components(stage, gripper)
                self.assertEqual(
                    camera.GetParentPath().name, "wrist_camera_optical_frame"
                )
                for prim in colliders:
                    self.assertTrue(
                        UsdShade.MaterialBindingAPI(prim).ComputeBoundMaterial(
                            "physics"
                        )[0]
                    )
                    spec = stage.GetRootLayer().GetPrimAtPath(prim.GetPath())
                    self.assertNotIn("material:binding", spec.properties)
                rel = stage.GetPrimAtPath(r.JOINT + "/ReadJointState").GetRelationship(
                    "inputs:prim"
                )
                rel.SetTargets(["/Missing"])
                with self.assertRaisesRegex(ValueError, "must target"):
                    validate(stage, args)
