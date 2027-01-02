"""Check actual controller ownership in headless Gazebo."""

import os
import subprocess
import unittest
from pathlib import Path
from typing import Any

import launch_testing.actions
import rclpy
from ament_index_python.packages import get_package_share_directory
from controller_manager_msgs.srv import ListControllers, ListHardwareInterfaces
from launch import LaunchContext, LaunchDescription
from launch.actions import (
    GroupAction,
    IncludeLaunchDescription,
    RegisterEventHandler,
    SetEnvironmentVariable,
)
from launch.event_handlers import OnShutdown
from launch.events import Shutdown
from launch.launch_description_sources import PythonLaunchDescriptionSource
from lerobot_interfaces.srv import SetControlMode


def generate_test_description() -> LaunchDescription:
    share = Path(get_package_share_directory("lerobot_bringup"))

    def bringup(backend: str, namespace: str, dof: str) -> IncludeLaunchDescription:
        return IncludeLaunchDescription(
            PythonLaunchDescriptionSource(
                str(share / "launch/so101_bringup.launch.py")
            ),
            launch_arguments={
                "backend": backend,
                "gz_gui": "false",
                "use_wrist_camera": "false",
                "dof": dof,
                "namespace": namespace,
            }.items(),
        )

    partition = f"so101_test_{os.getpid()}"

    def stop_server(event: Shutdown, context: LaunchContext) -> None:
        # The gz launcher may exit without forwarding SIGINT to the server.
        subprocess.run(
            [
                "gz",
                "service",
                "-s",
                "/server_control",
                "--reqtype",
                "gz.msgs.ServerControl",
                "--reptype",
                "gz.msgs.Boolean",
                "--timeout",
                "2000",
                "--req",
                "stop: true",
            ],
            env={**os.environ, "GZ_PARTITION": partition},
            timeout=5,
            check=False,
        )

    return LaunchDescription(
        [
            SetEnvironmentVariable("GZ_PARTITION", partition),
            RegisterEventHandler(OnShutdown(on_shutdown=stop_server)),
            # Exercise Isaac's ROS topic hardware with Gazebo's clock, without a GPU.
            GroupAction(actions=[bringup("isaac", "topic_test", "5")]),
            GroupAction(actions=[bringup("gazebo", "gz_test", "6")]),
            launch_testing.actions.ReadyToTest(),
        ]
    )


class TestGazeboModes(unittest.TestCase):
    def test_round_trip(self) -> None:
        rclpy.init()
        self.addCleanup(rclpy.shutdown)
        node = rclpy.create_node("observer", namespace="gz_test")
        self.addCleanup(node.destroy_node)

        def call(service: type, name: str, request: object) -> Any:
            client = node.create_client(service, name)
            self.assertTrue(client.wait_for_service(timeout_sec=75), name)
            future = client.call_async(request)
            rclpy.spin_until_future_complete(node, future, timeout_sec=15)
            self.assertTrue(future.done(), name)
            return future.result()

        def verify(namespace: str, dof: int, trajectory: bool) -> None:
            arm = {f"joint_{i}/position" for i in range(1, dof + 1)}
            grip = {"gripper/position"}
            manager = f"/{namespace}/controller_manager"
            controllers = call(
                ListControllers,
                f"{manager}/list_controllers",
                ListControllers.Request(),
            )
            actual = {
                c.name: (c.state, set(c.claimed_interfaces))
                for c in controllers.controller
            }
            inactive: tuple[str, set[str]] = ("inactive", set())
            self.assertEqual(
                actual,
                {
                    "joint_state_broadcaster": ("active", set()),
                    "position_controller": inactive
                    if trajectory
                    else ("active", arm | grip),
                    "manipulator_controller": ("active", arm)
                    if trajectory
                    else inactive,
                    "gripper_controller": ("active", grip) if trajectory else inactive,
                },
            )
            hardware = call(
                ListHardwareInterfaces,
                f"{manager}/list_hardware_interfaces",
                ListHardwareInterfaces.Request(),
            )
            self.assertEqual(
                {
                    i.name
                    for i in hardware.command_interfaces
                    if i.is_available and i.is_claimed
                },
                arm | grip,
            )

        robots = {"gz_test": 6, "topic_test": 5}
        for namespace, dof in robots.items():
            ready = node.create_client(SetControlMode, f"/{namespace}/set_control_mode")
            self.assertTrue(ready.wait_for_service(timeout_sec=75), namespace)
            verify(namespace, dof, False)

        for target in robots:
            for mode in (
                SetControlMode.Request.TRAJECTORY,
                SetControlMode.Request.TELEOP,
            ):
                result = call(
                    SetControlMode,
                    f"/{target}/set_control_mode",
                    SetControlMode.Request(mode=mode),
                )
                self.assertTrue(result.success, result.message)
                for namespace, dof in robots.items():
                    verify(
                        namespace,
                        dof,
                        namespace == target
                        and mode == SetControlMode.Request.TRAJECTORY,
                    )
