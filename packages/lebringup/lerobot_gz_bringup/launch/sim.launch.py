#!/usr/bin/env python3
import os
from shlex import join, quote, split

from ament_index_python.packages import get_package_share_directory
from launch import Action, LaunchContext, LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    IncludeLaunchDescription,
    LogInfo,
    OpaqueFunction,
    SetEnvironmentVariable,
)
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import LaunchConfiguration


def _numeric_argument(context: LaunchContext, name: str, default: str) -> str:
    value: str = LaunchConfiguration(name, default=default).perform(context).strip()
    if (value or default) and not (value.isascii() and value.isdecimal()):
        raise ValueError(f"{name} must be a non-negative integer")
    if name == "verbose" and value and int(value) > 4:
        raise ValueError("verbose must be between 0 and 4")
    return value


def _build_and_launch(context: LaunchContext) -> list[Action]:
    # --- Read launch args ---
    gui = LaunchConfiguration("gui").perform(context).lower()
    verbose = _numeric_argument(context, "verbose", "")
    gz_version = _numeric_argument(context, "gz_version", "8")
    ign_version = _numeric_argument(context, "ign_version", "")
    # Jazzy's upstream launcher passes these arguments through a shell.
    ign_args = join(split(LaunchConfiguration("ign_args", default="").perform(context)))
    world_path = LaunchConfiguration("world_path").perform(context).strip()
    res_path_arg = LaunchConfiguration("gz_sim_resource_path").perform(context).strip()
    plugin_path_arg = LaunchConfiguration("gz_sim_plugin_path").perform(context).strip()
    run_on_start = LaunchConfiguration("run_on_start").perform(context).lower()

    if gui not in ("true", "false"):
        raise ValueError("gui must be true or false")
    if run_on_start not in ("true", "false"):
        raise ValueError("run_on_start must be true or false")

    # --- Build gz_args ---
    gz_args_parts = []
    if run_on_start == "true":
        gz_args_parts.append("-r")
    if verbose:
        gz_args_parts.extend(["-v", verbose])
    # If GUI is disabled -> server-only mode (-s)
    if gui == "false":
        gz_args_parts.append("-s")
    # World path last
    if world_path:
        gz_args_parts.append(quote(os.path.expanduser(world_path)))

    gz_args = " ".join(gz_args_parts)

    env_actions = []
    for name, extra_paths in (
        ("GZ_SIM_RESOURCE_PATH", res_path_arg),
        ("GZ_SIM_SYSTEM_PLUGIN_PATH", plugin_path_arg),
    ):
        if extra_paths:
            paths = [context.environment.get(name, ""), extra_paths]
            value = os.pathsep.join(
                path for paths_ in paths for path in paths_.split(os.pathsep) if path
            )
            env_actions.append(SetEnvironmentVariable(name=name, value=value))

    # --- Include ros_gz_sim's launcher ---
    ros_gz_sim_pkg = get_package_share_directory("ros_gz_sim")
    gz_launch_path = os.path.join(ros_gz_sim_pkg, "launch", "gz_sim.launch.py")

    include_gz = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(gz_launch_path),
        launch_arguments={
            "gz_args": gz_args,
            "gz_version": gz_version,
            "ign_version": ign_version,
            "ign_args": ign_args,
            "on_exit_shutdown": "true",
        }.items(),
    )

    info_nodes = [
        LogInfo(
            msg=f"[gazebo_ros2] gui={gui}, verbose={verbose}, "
            f"run_on_start={run_on_start}"
        ),
        LogInfo(msg=f"[gazebo_ros2] world_path={world_path or '(none)'}"),
        LogInfo(
            msg=f"[gazebo_ros2] GZ_SIM_RESOURCE_PATH += {res_path_arg or '(none)'}"
        ),
        LogInfo(
            msg="[gazebo_ros2] GZ_SIM_SYSTEM_PLUGIN_PATH += "
            f"{plugin_path_arg or '(none)'}"
        ),
        LogInfo(msg=f"[gazebo_ros2] gz_args = {gz_args}"),
    ]

    return [*env_actions, *info_nodes, include_gz]


def generate_launch_description() -> LaunchDescription:
    # --- Declare launch args (strings/bools as strings) ---
    declare_args = [
        DeclareLaunchArgument(
            "gui",
            default_value="true",
            description='Enable GUI (true/false). If false, adds "-s" (server-only).',
        ),
        DeclareLaunchArgument(
            "verbose",
            default_value="3",
            description='Verbosity level 0..4 for "gz sim" (-v N). '
            "Empty string to skip.",
        ),
        DeclareLaunchArgument(
            "world_path",
            default_value="",
            description="Absolute path to a .world/.sdf file. If empty, starts blank.",
        ),
        DeclareLaunchArgument(
            "gz_sim_resource_path",
            default_value="",
            description="Extra resource path(s) for Gazebo (models/worlds), "
            "colon-separated.",
        ),
        DeclareLaunchArgument(
            "gz_sim_plugin_path",
            default_value="",
            description="Extra system plugin path(s) for Gazebo, colon-separated.",
        ),
        DeclareLaunchArgument(
            "run_on_start",
            default_value="true",
            description="Start simulation immediately (-r).",
        ),
    ]

    return LaunchDescription(
        declare_args + [OpaqueFunction(function=_build_and_launch)]
    )
