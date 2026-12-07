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

#include "lerobot_ros2_control/robot_hardware.hpp"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lerobot_ros2_control
{

JointFeedback JointFeedback::fromRaw(
    const lerobot::JointState & raw, const JointConversion & conversion)
{
    constexpr auto unavailable = std::numeric_limits<double>::quiet_NaN();
    return {
        conversion.toPosition(raw.position),
        raw.velocity ? conversion.toVelocity(*raw.velocity) : unavailable,
        raw.current ? JointConversion::toCurrent(*raw.current) : unavailable,
        raw.temperature.value_or(unavailable),
        raw.voltage.value_or(unavailable),
        raw.load.value_or(unavailable)};
}

lerobot::Result RobotHardware::configureAndConnect(
    const std::string & plugin_name, lerobot::RobotConfig config,
    const std::vector<JointCalibration> & calibration)
{
    cleanup();
    try {
        loader_ = std::make_unique<pluginlib::ClassLoader<lerobot::Robot>>(
            "lerobot_cpp", "lerobot::Robot");
        robot_ = loader_->createUniqueInstance(plugin_name);
        config.motor_ids = servoIds(calibration);
        if (!robot_->configure(config)) {
            throw std::runtime_error("failed to configure robot plugin");
        }
        if (robot_->motorCount() != calibration.size()) {
            throw std::runtime_error("robot motor count does not match configured joints");
        }

        initializeJointBuffers(calibration);
        auto result = robot_->connect();
        if (!result) {
            cleanup();
        }
        return result;
    } catch (const std::exception &) {
        cleanup();
        throw;
    }
}

void RobotHardware::initializeJointBuffers(const std::vector<JointCalibration> & calibration)
{
    conversions_.reserve(calibration.size());
    for (const auto & joint : calibration) {
        conversions_.emplace_back(joint);
    }

    raw_states_.reserve(calibration.size());
    raw_positions_.reserve(calibration.size());
    raw_commands_.resize(calibration.size());
}

void RobotHardware::cleanup()
{
    if (robot_) {
        robot_->disconnect();
    }
    robot_.reset();
    loader_.reset();
    guiding_mode_active_ = false;

    conversions_.clear();
    raw_states_.clear();
    raw_positions_.clear();
    raw_commands_.clear();
}

std::span<const lerobot::JointProtectionConfiguration>
RobotHardware::protectionConfiguration() const noexcept
{
    return robot_ ? robot_->protectionConfiguration() :
           std::span<const lerobot::JointProtectionConfiguration>{};
}

bool RobotHardware::isConnected() const noexcept
{
    return robot_ && robot_->isConnected();
}

lerobot::Result RobotHardware::setTorqueEnabled(bool enabled)
{
    auto result = applyTorque(enabled);
    if (result) {
        guiding_mode_active_ = false;
    }
    return result;
}

lerobot::Result RobotHardware::setGuidingMode(bool active)
{
    auto result = applyTorque(!active);
    if (result) {
        guiding_mode_active_ = active;
    }
    return result;
}

lerobot::Result RobotHardware::applyTorque(bool enabled)
{
    if (!robot_) {
        return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not configured."};
    }
    return robot_->setTorqueEnabled(enabled);
}

lerobot::Result RobotHardware::readStates(
    std::vector<JointFeedback> & states)
{
    if (!isConnected()) {
        return {
            .code = lerobot::ErrorCode::UNKNOWN_ERROR,
            .detail = "Robot is not connected."
        };
    }

    raw_states_.clear();
    auto result = robot_->readStates(raw_states_);
    if (!result) {
        return result;
    }
    if (raw_states_.size() != conversions_.size()) {
        return {
            .code = lerobot::ErrorCode::UNKNOWN_ERROR,
            .detail = "Robot returned " + std::to_string(raw_states_.size()) +
                " states but hardware expects " + std::to_string(conversions_.size()) + '.'
        };
    }

    states.resize(conversions_.size());
    for (std::size_t i = 0; i < conversions_.size(); ++i) {
        states[i] = JointFeedback::fromRaw(raw_states_[i], conversions_[i]);
    }
    return {};
}

lerobot::Result RobotHardware::readPositions(
    std::vector<double> & positions)
{
    if (!isConnected()) {
        return {
            .code = lerobot::ErrorCode::UNKNOWN_ERROR,
            .detail = "Robot is not connected."
        };
    }

    raw_positions_.clear();
    auto result = robot_->readPositions(raw_positions_);
    if (!result) {
        return result;
    }
    if (raw_positions_.size() != conversions_.size()) {
        return {
            .code = lerobot::ErrorCode::UNKNOWN_ERROR,
            .detail = "Robot returned " + std::to_string(raw_positions_.size()) +
                " positions but hardware expects " + std::to_string(conversions_.size()) + '.'
        };
    }

    positions.resize(conversions_.size());
    for (std::size_t i = 0; i < conversions_.size(); ++i) {
        positions[i] = conversions_[i].toPosition(raw_positions_[i]);
    }
    return {};
}

PositionWriteResult RobotHardware::writePositions(const std::vector<double> & positions)
{
    if (!robot_ || positions.size() != conversions_.size()) {
        return {PositionWriteOutcome::FAILED,
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR,
                .detail = robot_ ? "Position count mismatch." : "Robot is not configured."}};
    }
    for (std::size_t i = 0; i < conversions_.size(); ++i) {
        raw_commands_[i] = conversions_[i].toRawPosition(positions[i]);
    }
    if (!robot_->validatePositions(raw_commands_)) {
        return {PositionWriteOutcome::REJECTED};
    }

    auto result = robot_->writePositions(raw_commands_);
    const auto outcome = result ? PositionWriteOutcome::WRITTEN : PositionWriteOutcome::FAILED;
    return {outcome, std::move(result)};
}

}  // namespace lerobot_ros2_control
