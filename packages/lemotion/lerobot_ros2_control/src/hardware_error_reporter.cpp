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

#include "lerobot_ros2_control/hardware_error_reporter.hpp"

#include <algorithm>
#include <sstream>

#include "rclcpp/logging.hpp"

namespace lerobot_ros2_control
{

namespace
{

void appendMotorContext(
    std::ostringstream & message, const lerobot::Result & result,
    const std::vector<JointCalibration> & joints)
{
    if (!result.motor_id) {
        return;
    }

    message << " Motor ID " << *result.motor_id;
    const auto joint = std::find_if(joints.begin(), joints.end(), [&](const auto & item) {
        return item.servo_id == *result.motor_id;
    });
    if (joint != joints.end() && !joint->name.empty()) {
        message << " (joint '" << joint->name << "')";
    }
    message << '.';
}

void appendNativeError(std::ostringstream & message, const lerobot::Result & result)
{
    if (result.native_error) {
        const auto & native = *result.native_error;
        message << " Native error: " << native.source << '/' << native.name
                << " (" << native.code << ").";
    }
}

}  // namespace

void HardwareErrorReporter::reportFailure(
    const rclcpp::Logger & logger,
    std::string_view operation,
    const lerobot::Result & result,
    const std::string & hardware_name,
    const std::string & port,
    const std::vector<JointCalibration> & joints) const
{
    const auto & metadata = lerobot::getErrorMetadata(result.code);
    std::ostringstream message;
    message << "Failed to " << operation << " robot hardware '" << hardware_name << "' on "
            << port << " [" << metadata.name;
    if (!metadata.code) {
        message << " (" << static_cast<unsigned int>(result.code) << ')';
    }
    message << "].";
    appendMotorContext(message, result, joints);
    message << ' ' << metadata.description;
    if (!result.detail.empty()) {
        message << ' ' << result.detail;
    }
    appendNativeError(message, result);
    if (!metadata.troubleshooting.empty()) {
        message << ' ' << metadata.troubleshooting;
    }

    RCLCPP_ERROR(logger, "%s", message.str().c_str());
}

}  // namespace lerobot_ros2_control
