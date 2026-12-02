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

namespace lerobot_ros2_control
{

struct JointCalibration;

/// Converts between backend units and physical units using one joint's calibration.
class JointConversion
{
public:
    explicit JointConversion(const JointCalibration & calibration);

    [[nodiscard]] double toPosition(int16_t raw) const;
    [[nodiscard]] double toVelocity(int16_t raw) const;
    [[nodiscard]] static double toCurrent(uint16_t raw);
    [[nodiscard]] int16_t toRawPosition(double position) const;

private:
    double raw_lower_;
    double raw_range_;
    double raw_min_;
    double raw_max_;
    double lower_limit_;
    double upper_limit_;
    double joint_range_;
};

/**
 * @brief Converts a raw motor position to a calibrated joint position.
 *
 * @param joint Joint calibration data.
 * @param raw_position Raw motor position.
 * @return Joint position in radians.
 */
[[nodiscard]] double rawToPosition(
    const JointCalibration & joint,
    int16_t raw_position);

/**
 * @brief Converts a joint position to a raw motor position.
 *
 * @param joint Joint calibration data.
 * @param position Joint position in radians.
 * @return Raw motor position.
 */
[[nodiscard]] int16_t positionToRaw(
    const JointCalibration & joint,
    double position);

/**
 * @brief Converts a raw motor velocity to a calibrated joint velocity.
 *
 * @param joint Joint calibration data.
 * @param raw_velocity Raw motor velocity.
 * @return Joint velocity in radians per second.
 */
[[nodiscard]] double rawToVelocity(
    const JointCalibration & joint,
    int16_t raw_velocity);

/**
 * @brief Converts a raw motor current to a calibrated joint current.
 *
 * @param raw_current Raw motor current (mA).
 * @return Joint current (A).
 */
[[nodiscard]] double rawToCurrent(uint16_t raw_current);

}  // namespace lerobot_ros2_control
