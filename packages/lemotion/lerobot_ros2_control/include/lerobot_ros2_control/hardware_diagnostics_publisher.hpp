// Copyright 2026 Kevin Eppacher
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "diagnostic_updater/diagnostic_updater.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "lerobot_ros2_control/hardware_health_monitor.hpp"
#include "lerobot_ros2_control/motor_health_monitor.hpp"
#include "rclcpp/node.hpp"

namespace lerobot_ros2_control
{

/// Publishes one periodic diagnostic task on the framework-managed node.
class HardwareDiagnosticsPublisher
{
public:
    /// Registers the task with the standard updater, using cached health and configuration.
    HardwareDiagnosticsPublisher(
        const rclcpp::Node::SharedPtr & node,
        std::shared_ptr<const HardwareHealthMonitor> monitor,
        std::string hardware_name, std::string port, std::vector<JointCalibration> joints,
        std::shared_ptr<MotorHealthMonitor> motor_monitor = {});

    /// Removes the task while allowing an in-flight updater callback to finish safely.
    ~HardwareDiagnosticsPublisher();

    HardwareDiagnosticsPublisher(const HardwareDiagnosticsPublisher &) = delete;
    HardwareDiagnosticsPublisher & operator=(const HardwareDiagnosticsPublisher &) = delete;

private:
    std::shared_ptr<diagnostic_updater::Updater> updater_;
    rclcpp::TimerBase::SharedPtr timer_;
};

}  // namespace lerobot_ros2_control
