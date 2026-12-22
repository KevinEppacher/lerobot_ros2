import unittest
from contextlib import chdir
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from lerobot_isaac_builder import cli
from typer.testing import CliRunner


class BuilderTests(unittest.TestCase):
    def setUp(self):
        self.runner = CliRunner()
        self.variant = ["--dof", "6", "--gripper-type", "follower"]
        patcher = patch.object(cli, "subprocess", autospec=True)
        self.run = patcher.start().run
        self.addCleanup(patcher.stop)
        self.run.return_value.returncode = 0

    def test_bad_options(self):
        for args in (
            [],
            ["--dof", "7", "--gripper-type", "follower"],
            ["--dof", "5", "--gripper-type", "unknown"],
        ):
            result = self.runner.invoke(cli.app, ["robot", "build", *args])
            self.assertEqual(result.exit_code, 2)
        self.run.assert_not_called()

    def test_build(self):
        result = self.runner.invoke(cli.app, ["robot", "build", *self.variant])
        self.assertEqual(result.exit_code, 0, result.output)
        motion, isaac = [call.args[0] for call in self.run.call_args_list]
        self.assertEqual(
            motion[:4], ["docker", "compose", "-f", str(cli.ROOT / "docker/dev/compose.yaml")]
        )
        self.assertIn("motion_container", motion)
        self.assertIn("isaac-sim", isaac)
        self.assertEqual(motion[-5:], [cli.SCRIPTS + "/urdf_to_usd.py", *self.variant])
        self.assertEqual(isaac[-5:], [cli.SCRIPTS + "/compose_robot.py", *self.variant])

    def test_convert_failure(self):
        self.run.return_value.returncode = 17
        result = self.runner.invoke(cli.app, ["robot", "build", *self.variant])
        self.assertEqual(result.exit_code, 17)
        self.run.assert_called_once()

    def test_task_path(self):
        with TemporaryDirectory() as folder, chdir(folder):
            with patch.object(cli, "WORKSPACE", Path.cwd()):
                Path("my task.usda").touch()
                result = self.runner.invoke(
                    cli.app, ["task", "add-robot", *self.variant, "--task", "my task.usda"]
                )
                self.assertEqual(result.exit_code, 0, result.output)
                self.assertEqual(self.run.call_args.args[0][-2:], ["--task", "/app/my task.usda"])
