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

#include <string>
#include <vector>

#include "lerobot_cpp/error.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "rclcpp/logger.hpp"

namespace lerobot_ros2_control
{

/// Formats hardware connection failures and reports them through the caller's logger.
class HardwareErrorReporter
{
public:
    void reportConnectionFailure(
        const rclcpp::Logger & logger,
        const lerobot::Result & result,
        const std::string & hardware_name,
        const std::string & port,
        const std::vector<JointCalibration> & joints) const;
};

}  // namespace lerobot_ros2_control
