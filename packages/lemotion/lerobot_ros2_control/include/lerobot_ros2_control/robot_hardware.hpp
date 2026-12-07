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
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "lerobot_cpp/robot.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "lerobot_ros2_control/joint_conversion.hpp"
#include "pluginlib/class_loader.hpp"

namespace lerobot_ros2_control
{

struct JointFeedback
{
    double position{};
    double velocity{std::numeric_limits<double>::quiet_NaN()};
    double current{std::numeric_limits<double>::quiet_NaN()};
    double temperature{std::numeric_limits<double>::quiet_NaN()};
    double voltage{std::numeric_limits<double>::quiet_NaN()};
    double load{std::numeric_limits<double>::quiet_NaN()};

    /// Converts complete backend feedback, representing unavailable measurements as NaN.
    [[nodiscard]] static JointFeedback fromRaw(
        const lerobot::JointState & raw, const JointConversion & conversion);
};

enum class PositionWriteOutcome
{
    WRITTEN,
    REJECTED,
    FAILED
};

/// A rejected command has no hardware error and is never transmitted.
struct PositionWriteResult
{
    PositionWriteOutcome outcome;
    lerobot::Result result{};
};

/// Owns the robot backend and translates between raw and calibrated joint values.
/// Calls are serialized by the system interface lifecycle and control loop.
class RobotHardware
{
public:
    RobotHardware() = default;
    RobotHardware(const RobotHardware &) = delete;
    RobotHardware & operator=(const RobotHardware &) = delete;

    /// Configures and connects a fresh backend. Motor IDs come from the calibration order.
    /// Releases the backend on failure. Plugin setup errors may throw.
    [[nodiscard]] lerobot::Result configureAndConnect(
        const std::string & plugin_name, lerobot::RobotConfig config,
        const std::vector<JointCalibration> & calibration);
    void cleanup();

    [[nodiscard]] bool isConnected() const noexcept;
    /// Sets lifecycle torque and clears active guiding mode on success.
    [[nodiscard]] lerobot::Result setTorqueEnabled(bool enabled);
    [[nodiscard]] lerobot::Result setGuidingMode(bool active);
    [[nodiscard]] bool isGuidingModeActive() const noexcept {return guiding_mode_active_;}

    [[nodiscard]] lerobot::Result readStates(
        std::vector<JointFeedback> & states);
    [[nodiscard]] lerobot::Result readPositions(
        std::vector<double> & positions);

    /// Expects a connected backend and one finite command per configured joint.
    [[nodiscard]] PositionWriteResult writePositions(
        const std::vector<double> & positions);

    /// Returns cached protection limits in joint order when the backend supports them.
    [[nodiscard]] std::span<const lerobot::JointProtectionConfiguration>
    protectionConfiguration() const noexcept;

private:
    [[nodiscard]] lerobot::Result applyTorque(bool enabled);
    void initializeJointBuffers(const std::vector<JointCalibration> & calibration);

    // The plugin must be destroyed before its loader, including on destruction.
    std::unique_ptr<pluginlib::ClassLoader<lerobot::Robot>> loader_;
    pluginlib::UniquePtr<lerobot::Robot> robot_;

    // Records the last completed guiding transition, independent of physical torque feedback.
    bool guiding_mode_active_{false};
    std::vector<JointConversion> conversions_;
    std::vector<lerobot::JointState> raw_states_;
    std::vector<int16_t> raw_positions_;
    std::vector<int16_t> raw_commands_;
};

}  // namespace lerobot_ros2_control
