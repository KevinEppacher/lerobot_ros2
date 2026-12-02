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

#include <cstdint>
#include <string>
#include <vector>

namespace YAML
{
class Node;
}

namespace lerobot_ros2_control
{

/**
 * @brief Calibration data for mapping raw motor positions to joint positions.
 */
struct JointCalibration
{
    std::string name;
    int16_t lower_position;
    int16_t upper_position;
    double lower_limit;
    double upper_limit;
    uint8_t servo_id{0};
};

/// Highest valid HiWonder servo ID (0xFE is broadcast, 0xFF is reserved).
inline constexpr int kMaxServoId = 253;

/**
 * @brief Looks up a joint's calibration after removing its configured prefix.
 *
 * @throws std::invalid_argument If the prefix or calibration entry is missing.
 */
[[nodiscard]] YAML::Node calibrationForJoint(
    const YAML::Node & calibration,
    const std::string & joint_name,
    const std::string & joint_prefix);

/**
 * @brief Reads and validates the servo ID of a joint calibration entry.
 *
 * @param joint_calibration YAML node of a single joint.
 * @return Validated servo ID.
 * @throws std::invalid_argument If servo_id is missing or out of range.
 */
[[nodiscard]] uint8_t readServoId(
    const YAML::Node & joint_calibration);

/**
 * @brief Verifies that no two joints share the same servo ID.
 *
 * @param joints Joint calibrations.
 * @throws std::invalid_argument If a servo ID is used more than once.
 */
void validateUniqueServoIds(
    const std::vector<JointCalibration> & joints);

/**
 * @brief Returns the servo IDs in the order of the given joints.
 *
 * @param joints Joint calibrations.
 * @return Servo IDs, one per joint.
 */
[[nodiscard]] std::vector<uint8_t> servoIds(
    const std::vector<JointCalibration> & joints);

[[nodiscard]] YAML::Node loadCalibrationFile(const std::string & path);

[[nodiscard]] JointCalibration loadJointCalibration(
    const YAML::Node & entry, const std::string & name,
    const std::string & lower_limit, const std::string & upper_limit);

[[nodiscard]] std::string formatJointCalibration(
    const std::string & calibration_file, const std::vector<JointCalibration> & joints);

}  // namespace lerobot_ros2_control
