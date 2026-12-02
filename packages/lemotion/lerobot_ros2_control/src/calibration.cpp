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

#include "lerobot_ros2_control/calibration.hpp"

#include <cstddef>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

#include "yaml-cpp/yaml.h"

namespace lerobot_ros2_control
{

namespace
{

int16_t checkedRawPosition(int position)
{
    if (position < std::numeric_limits<int16_t>::min() ||
        position > std::numeric_limits<int16_t>::max())
    {
        throw std::runtime_error("Calibration position is outside the int16_t range");
    }
    return static_cast<int16_t>(position);
}

void validateCalibrationRange(const JointCalibration & joint)
{
    if (joint.lower_position == joint.upper_position) {
        throw std::invalid_argument("Calibration range for joint '" + joint.name + "' is zero");
    }
    if (joint.lower_limit >= joint.upper_limit) {
        std::ostringstream message;
        message << "Invalid position limits for joint '" << joint.name << "': " <<
            std::fixed << std::setprecision(6) << joint.lower_limit << " >= " << joint.upper_limit;
        throw std::invalid_argument(message.str());
    }
}

}  // namespace

YAML::Node loadCalibrationFile(const std::string & path)
{
    try {
        return YAML::LoadFile(path);
    } catch (const std::exception & exception) {
        throw std::runtime_error(
            "Failed to load calibration file '" + path + "': " + exception.what());
    }
}

JointCalibration loadJointCalibration(
    const YAML::Node & entry, const std::string & name,
    const std::string & lower_limit, const std::string & upper_limit)
{
    JointCalibration joint;
    joint.name = name;
    try {
        joint.servo_id = readServoId(entry);
        const int lower_position = entry["lower_position"].as<int>();
        const int upper_position = entry["upper_position"].as<int>();
        joint.lower_position = checkedRawPosition(lower_position);
        joint.upper_position = checkedRawPosition(upper_position);
        joint.lower_limit = std::stod(lower_limit);
        joint.upper_limit = std::stod(upper_limit);
    } catch (const std::exception & exception) {
        throw std::invalid_argument(
            "Invalid configuration for joint '" + name + "': " + exception.what());
    }
    validateCalibrationRange(joint);
    return joint;
}

YAML::Node calibrationForJoint(
    const YAML::Node & calibration,
    const std::string & joint_name,
    const std::string & joint_prefix)
{
    if (joint_name.compare(0, joint_prefix.size(), joint_prefix) != 0) {
        throw std::invalid_argument(
            "Joint '" + joint_name + "' does not start with joint_prefix '" + joint_prefix + "'");
    }

    const std::string key = joint_name.substr(joint_prefix.size());
    const YAML::Node entry = calibration[key];
    if (!entry) {
        throw std::invalid_argument(
            "Calibration for joint '" + joint_name + "' (key '" + key + "') is missing");
    }
    return entry;
}

uint8_t readServoId(const YAML::Node & joint_calibration)
{
    const YAML::Node servo_id = joint_calibration["servo_id"];
    if (!servo_id) {
        throw std::invalid_argument("servo_id is missing");
    }

    int value = 0;
    try {
        value = servo_id.as<int>();
    } catch (const YAML::Exception &) {
        throw std::invalid_argument("servo_id must be an integer");
    }

    if (value < 0 || value > kMaxServoId) {
        throw std::invalid_argument(
            "servo_id " + std::to_string(value) + " is outside the valid range 0-" +
            std::to_string(kMaxServoId));
    }

    return static_cast<uint8_t>(value);
}

void validateUniqueServoIds(const std::vector<JointCalibration> & joints)
{
    for (std::size_t i = 0; i < joints.size(); ++i) {
        for (std::size_t j = i + 1; j < joints.size(); ++j) {
            if (joints[i].servo_id == joints[j].servo_id) {
                throw std::invalid_argument(
                    "Joints '" + joints[i].name + "' and '" + joints[j].name +
                    "' share servo_id " + std::to_string(joints[i].servo_id));
            }
        }
    }
}

std::vector<uint8_t> servoIds(const std::vector<JointCalibration> & joints)
{
    std::vector<uint8_t> ids;
    ids.reserve(joints.size());
    for (const auto & joint : joints) {
        ids.push_back(joint.servo_id);
    }
    return ids;
}

std::string formatJointCalibration(
    const std::string & calibration_file, const std::vector<JointCalibration> & joints)
{
    std::ostringstream table;
    table << "Loaded calibration from: " << calibration_file << '\n'
          << std::left << std::setw(12) << "Joint" << std::right
          << " | " << std::setw(8) << "Servo ID"
          << " | " << std::setw(10) << "Lower Pos"
          << " | " << std::setw(10) << "Upper Pos"
          << " | " << std::setw(12) << "Lower Limit"
          << " | " << std::setw(12) << "Upper Limit";

    table << std::fixed << std::setprecision(4);
    for (const auto & joint : joints) {
        table << '\n' << std::left << std::setw(12) << joint.name << std::right
              << " | " << std::setw(8) << static_cast<unsigned int>(joint.servo_id)
              << " | " << std::setw(10) << joint.lower_position
              << " | " << std::setw(10) << joint.upper_position
              << " | " << std::setw(12) << joint.lower_limit
              << " | " << std::setw(12) << joint.upper_limit;
    }
    return table.str();
}

}  // namespace lerobot_ros2_control
