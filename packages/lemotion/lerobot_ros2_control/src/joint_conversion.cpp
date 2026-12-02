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

#include "lerobot_ros2_control/joint_conversion.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "lerobot_ros2_control/calibration.hpp"

namespace lerobot_ros2_control
{

JointConversion::JointConversion(const JointCalibration & calibration)
: raw_lower_(calibration.lower_position),
    raw_range_(static_cast<double>(calibration.upper_position) - raw_lower_),
    raw_min_(std::min(calibration.lower_position, calibration.upper_position)),
    raw_max_(std::max(calibration.lower_position, calibration.upper_position)),
    lower_limit_(calibration.lower_limit),
    upper_limit_(calibration.upper_limit),
    joint_range_(upper_limit_ - lower_limit_)
{
}

double JointConversion::toPosition(int16_t raw) const
{
    if (raw_range_ == 0.0) {
        throw std::invalid_argument("Calibration range is zero");
    }
    const double normalized = (static_cast<double>(raw) - raw_lower_) / raw_range_;
    return lower_limit_ + normalized * joint_range_;
}

double JointConversion::toVelocity(int16_t raw) const
{
    // The existing conversion treats backend velocity as signed ticks per second.
    return static_cast<double>(raw) * joint_range_ / raw_range_;
}

double JointConversion::toCurrent(uint16_t raw)
{
    // The existing conversion treats backend current as milliamps.
    constexpr double kMilliampsToAmps = 0.001;
    return static_cast<double>(raw) * kMilliampsToAmps;
}

int16_t JointConversion::toRawPosition(double position) const
{
    const double clamped_position = std::clamp(position, lower_limit_, upper_limit_);
    const double normalized = (clamped_position - lower_limit_) / joint_range_;
    const double raw = raw_lower_ + normalized * raw_range_;
    return static_cast<int16_t>(std::lround(std::clamp(raw, raw_min_, raw_max_)));
}

double rawToPosition(const JointCalibration & joint, int16_t raw_position)
{
    return JointConversion(joint).toPosition(raw_position);
}

int16_t positionToRaw(const JointCalibration & joint, double position)
{
    return JointConversion(joint).toRawPosition(position);
}

double rawToVelocity(const JointCalibration & joint, int16_t raw_velocity)
{
    return JointConversion(joint).toVelocity(raw_velocity);
}

double rawToCurrent(uint16_t raw_current)
{
    return JointConversion::toCurrent(raw_current);
}

}  // namespace lerobot_ros2_control
