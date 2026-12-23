"""Internal one-off container commands."""

import argparse

from pxr import Tf, Usd

from .robot import candidate, compose, paths, require
from .validation import validate


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "action",
        choices=["compose", "validate", "create", "add-robot", "validate-task"],
    )
    parser.add_argument("--dof", choices=["5", "6"])
    parser.add_argument("--gripper-type", choices=["follower", "compliant"])
    parser.add_argument("--namespace", default="follower")
    parser.add_argument("--task")
    parser.add_argument("--environment")
    args = parser.parse_args()
    if args.action in ("compose", "validate", "add-robot"):
        require(args.dof and args.gripper_type, "Specify DOF and gripper")
        asset, robot = paths(args)
    if args.action == "compose":
        require(asset.is_file(), "Run robot convert first")
        with candidate(robot, lambda stage: validate(stage, args)) as stage:
            compose(stage, asset, args.gripper_type)
    elif args.action == "validate":
        require(robot.is_file(), "Run robot build first")
        validate(Usd.Stage.Open(str(robot)), args)
    else:
        from .task import run

        run(args)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, Tf.ErrorException) as error:
        raise SystemExit(str(error)) from None
