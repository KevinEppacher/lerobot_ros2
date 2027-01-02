"""Initialize the controllers declared by the backend's SO-101 configuration."""

from launch import Action, LaunchContext, LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    EmitEvent,
    OpaqueFunction,
    RegisterEventHandler,
)
from launch.event_handlers import OnProcessExit
from launch.events import Shutdown
from launch.events.process import ProcessExited
from launch.logging import get_logger
from launch_ros.actions import Node


def _initialize(context: LaunchContext) -> list[Action]:
    # Capture the namespace before delayed handlers leave the robot's launch scope.
    args = context.launch_configurations
    namespace = args["robot_namespace"]
    manager = args["controller_manager"]

    def spawner(*controllers: str) -> Node:
        return Node(
            package="controller_manager",
            executable="spawner",
            namespace=namespace,
            arguments=[
                *controllers,
                "--controller-manager",
                manager,
                "--controller-manager-timeout",
                args["manager_timeout"],
                "--switch-timeout",
                args["switch_timeout"],
                "--service-call-timeout",
                args["service_call_timeout"],
            ],
            output="screen",
        )

    def after(process: Node, following: Node) -> RegisterEventHandler:
        def on_exit(event: ProcessExited, context: LaunchContext) -> list[Action]:
            if context.is_shutdown:
                return []
            if event.returncode == 0:
                return [following]
            reason = f"{namespace}: {event.process_name} exited with {event.returncode}"
            get_logger("controllers").error(reason)
            return [EmitEvent(event=Shutdown(reason=reason))]

        return RegisterEventHandler(
            OnProcessExit(target_action=process, on_exit=on_exit)
        )

    broadcaster = spawner("joint_state_broadcaster")
    position = spawner("position_controller")
    trajectory = spawner("manipulator_controller", "gripper_controller", "--inactive")
    modes = Node(
        package="lerobot_control",
        executable="control_mode_manager",
        namespace=namespace,
        output="screen",
        parameters=[
            {
                "controller_manager": manager,
                "use_sim_time": args["controller_use_sim_time"].lower() == "true",
                "service_timeout": float(args["service_timeout"]),
            }
        ],
    )
    return [
        after(broadcaster, position),
        after(position, trajectory),
        after(trajectory, modes),
        broadcaster,
    ]


def generate_launch_description() -> LaunchDescription:
    return LaunchDescription(
        [
            DeclareLaunchArgument("robot_namespace"),
            DeclareLaunchArgument(
                "controller_manager", default_value="controller_manager"
            ),
            DeclareLaunchArgument("controller_use_sim_time", default_value="false"),
            DeclareLaunchArgument("manager_timeout", default_value="60"),
            DeclareLaunchArgument("switch_timeout", default_value="60"),
            DeclareLaunchArgument("service_call_timeout", default_value="65"),
            DeclareLaunchArgument("service_timeout", default_value="5"),
            OpaqueFunction(function=_initialize),
        ]
    )
