import unittest
from contextlib import chdir
from subprocess import CompletedProcess
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from lerobot_isaac_builder import cli, paths, robot
from typer.testing import CliRunner


class BuilderTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        for folder in ("tasks", "environments/kitchen"):
            (self.base / folder).mkdir(parents=True)
        for file in (
            "tasks/my task.usda",
            "tasks/my.usdc",
            "tasks/notes.txt",
            "environments/kitchen/k.usd",
        ):
            (self.base / file).touch()
        for attr in ("USD", "MODELS"):
            patcher = patch.object(paths, attr, self.base)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = patch("lerobot_isaac_builder.docker.subprocess.run")
        self.run = patcher.start()
        self.addCleanup(patcher.stop)
        self.run.return_value.returncode = 0
        self.runner = CliRunner()
        self.variant = ["--dof", "6", "--gripper-type", "follower"]

    def invoke(self, *args):
        return self.runner.invoke(cli.app, list(args))

    def test_help(self):
        self.assertIn("robot build --all", self.invoke().output)
        for group in (
            [],
            ["robot"],
            ["task"],
            ["environment"],
            ["task", "create"],
            ["robot", "build"],
        ):
            for flag in ("-h", "--help"):
                self.assertIn("Examples", self.invoke(*group, flag).output)
        self.run.assert_not_called()

    def test_options(self):
        for args in (
            [],
            ["--all", *self.variant],
            ["--dof", "7"],
            ["--gripper-type", "unknown"],
        ):
            self.assertEqual(self.invoke("robot", "build", *args).exit_code, 2)
        for ns in ("", "/", "2foo", "bad-name", "a//b"):
            self.assertEqual(
                self.invoke(
                    "task",
                    "add-robot",
                    "--task",
                    "my.usdc",
                    *self.variant,
                    "--namespace",
                    ns,
                ).exit_code,
                2,
            )
        self.run.assert_not_called()

    def test_local_completion(self):
        self.assertEqual(paths.environment_completion("kitchen/k"), ["kitchen/k.usd"])
        self.assertEqual(paths.task_completion("my"), ["my task.usda", "my.usdc"])
        self.assertEqual(paths.task_completion("k"), [])
        self.run.assert_not_called()

    def test_paths_and_docker(self):
        with chdir(self.base):
            for name in ("my task.usda", str(self.base / "tasks/my task.usda")):
                self.assertEqual(
                    self.invoke("task", "validate", "--task", name).exit_code, 0
                )
                cmd = self.run.call_args.args[0]
                self.assertEqual(
                    cmd[4:9], ["run", "--rm", "--no-deps", "-T", "isaac-builder"]
                )
                self.assertEqual(cmd[-1], "my task.usda")
            self.assertEqual(
                self.invoke(
                    "task", "validate", "--task", "../environments/kitchen/k.usd"
                ).exit_code,
                2,
            )

    def test_compose_failure_does_not_publish(self):
        model, composition = robot.outputs("6", "follower")
        model.mkdir(parents=True)
        composition.parent.mkdir(parents=True)
        composition.write_text("manual override")
        self.run.side_effect = [CompletedProcess([], code) for code in (0, 12)]
        result = self.invoke("robot", "build", *self.variant)
        self.assertEqual(result.exit_code, 12)
        self.assertTrue(model.exists())
        self.assertEqual(composition.read_text(), "manual override")

    def test_convert_failure(self):
        self.run.return_value.returncode = 17
        self.assertEqual(self.invoke("robot", "build", *self.variant).exit_code, 17)
        self.run.assert_called_once()
        self.assertIn("motion-converter", self.run.call_args.args[0])

    def test_rollback(self):
        pairs = []
        for name in ("model", "composition"):
            old = self.base / name
            old.write_text("original")
            new = self.base / (name + ".new")
            new.write_text("updated")
            pairs.append((new, old))

        def fail():
            raise ValueError("invalid after publish")

        with self.assertRaises(ValueError):
            robot.publish(pairs, fail)
        for _, old in pairs:
            self.assertEqual(old.read_text(), "original")
