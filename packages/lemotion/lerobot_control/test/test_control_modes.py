# Copyright 2026 Kevin Eppacher
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.


"""Exercise the manager with a stopped ROS clock and mock lifecycle services."""

import unittest

from controller_manager_msgs.msg import ControllerState
from controller_manager_msgs.srv import ListControllers, SwitchController
from launch import LaunchDescription
from launch_ros.actions import Node
import launch_testing.actions
from lerobot_interfaces.srv import SetControlMode
import rclpy
from rclpy.callback_groups import ReentrantCallbackGroup


def generate_test_description():
    return LaunchDescription([
        Node(package='lerobot_control', executable='control_mode_manager',
             namespace='mode_test', parameters=[{
                 'use_sim_time': True, 'service_timeout': 0.5,
                 'controller_manager': 'custom',
             }]),
        launch_testing.actions.ReadyToTest(),
    ])


class TestControlModes(unittest.TestCase):

    def test_lifecycle(self):
        rclpy.init()
        self.addCleanup(rclpy.shutdown)
        node = rclpy.create_node('mock', namespace='mode_test')
        self.addCleanup(node.destroy_node)
        client = node.create_client(SetControlMode, 'set_control_mode')
        states = {
            'joint_state_broadcaster': 'active', 'position_controller': 'active',
            'manipulator_controller': 'inactive', 'gripper_controller': 'unconfigured',
        }
        first_query = rclpy.task.Future()
        switches = []
        behavior = 'apply'

        def list_states(request, response):
            response.controller = [
                ControllerState(name=k, state=v) for k, v in states.items()]
            if not first_query.done():
                first_query.set_result(True)
            return response

        gate = rclpy.task.Future()

        async def switch(request, response):
            if behavior == 'timeout':
                await gate
            switches.append(request)
            self.assertEqual(request.strictness, SwitchController.Request.STRICT)
            self.assertNotIn('joint_state_broadcaster', request.deactivate_controllers)
            response.ok = behavior != 'reject'
            if behavior == 'apply':
                for name in request.deactivate_controllers:
                    states[name] = 'inactive'
                for name in request.activate_controllers:
                    states[name] = 'active'
            return response

        def check(mode, success=True):
            future = client.call_async(SetControlMode.Request(mode=mode))
            rclpy.spin_until_future_complete(node, future, timeout_sec=4)
            self.assertTrue(future.done())
            result = future.result()
            self.assertEqual(result.success, success, result.message)
            self.assertTrue(result.message)
            return result.message

        self.assertFalse(client.wait_for_service(timeout_sec=0.5))
        node.create_service(
            SwitchController, 'custom/switch_controller', switch,
            callback_group=ReentrantCallbackGroup())
        listing = node.create_service(ListControllers, 'custom/list_controllers', list_states)
        rclpy.spin_until_future_complete(node, first_query, timeout_sec=4)
        self.assertTrue(first_query.done())
        self.assertFalse(client.wait_for_service(timeout_sec=0.2))
        states['gripper_controller'] = 'inactive'
        for _ in range(40):
            if client.service_is_ready():
                break
            rclpy.spin_once(node, timeout_sec=0.1)
        self.assertTrue(client.service_is_ready())
        other = node.create_client(SetControlMode, '/other_test/set_control_mode')
        self.assertFalse(other.service_is_ready())

        teleop = SetControlMode.Request.TELEOP
        trajectory = SetControlMode.Request.TRAJECTORY
        check(teleop)
        check(255, False)
        del states['gripper_controller']
        self.assertIn('gripper_controller', check(teleop, False))
        states['gripper_controller'] = 'inactive'
        states['joint_state_broadcaster'] = 'inactive'
        check(trajectory, False)
        states['joint_state_broadcaster'] = 'active'
        self.assertFalse(switches)
        behavior = 'reject'
        check(trajectory, False)
        behavior = 'ignore'
        self.assertIn('expected', check(trajectory, False))
        behavior = 'apply'
        check(trajectory)
        check(trajectory)
        self.assertEqual(len(switches), 3)
        check(teleop)
        check(SetControlMode.Request.IDLE)
        self.assertEqual([k for k, v in states.items() if v == 'active'],
                         ['joint_state_broadcaster'])
        check(teleop)
        behavior = 'timeout'
        self.assertIn('timed out', check(trajectory, False))
        self.assertIn('pending', check(teleop, False))
        gate.set_result(True)
        for _ in range(20):
            rclpy.spin_once(node, timeout_sec=0.05)
            future = client.call_async(SetControlMode.Request(mode=teleop))
            rclpy.spin_until_future_complete(node, future, timeout_sec=2)
            if future.result().success:
                break
        check(teleop)
        node.destroy_service(listing)
        check(trajectory, False)
