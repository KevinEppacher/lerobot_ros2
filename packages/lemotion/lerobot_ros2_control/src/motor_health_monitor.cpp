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

#include "lerobot_ros2_control/motor_health_monitor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "lerobot_ros2_control/robot_hardware.hpp"

namespace lerobot_ros2_control
{
namespace
{

constexpr auto kUnavailable = std::numeric_limits<double>::quiet_NaN();

std::optional<double> validLimit(std::optional<double> value)
{
    if (value && std::isfinite(*value) && *value >= 0.0) {
        return value;
    }
    return std::nullopt;
}

// Allow one representable step for rounding at inclusive warning/recovery boundaries.
double inclusiveThreshold(double threshold, bool above)
{
    if (threshold == 0.0) {
        return threshold;
    }
    const auto infinity = std::numeric_limits<double>::infinity();
    return std::nextafter(threshold, above ? -infinity : infinity);
}

}  // namespace

std::string_view measurementName(MotorMeasurement measurement) noexcept
{
    constexpr std::array names{
        "temperature", "current", "absolute_load", "undervoltage", "overvoltage"};
    static_assert(names.size() == static_cast<std::size_t>(MotorMeasurement::COUNT));
    const auto index = static_cast<std::size_t>(measurement);
    return index < names.size() ? names[index] : "unknown";
}

std::string_view measurementUnit(MotorMeasurement measurement) noexcept
{
    constexpr std::array units{"C", "A", "fraction", "V", "V"};
    static_assert(units.size() == static_cast<std::size_t>(MotorMeasurement::COUNT));
    const auto index = static_cast<std::size_t>(measurement);
    return index < units.size() ? units[index] : "";
}

MotorHealthMonitor::JointLimits MotorHealthMonitor::prepareLimits(
    const lerobot::JointProtectionLimits & limits, const MotorMonitoringConfig & config)
{
    const auto upperLimit = [&config](std::optional<double> input) -> Limit {
        const auto limit = validLimit(input);
        if (!limit) {
            return {};
        }
        return {limit, inclusiveThreshold(config.warning_ratio * *limit, true),
            inclusiveThreshold(config.recovery_ratio * *limit, false)};
    };

    auto load = validLimit(limits.max_load);
    if (load && *load > 1.0) {
        load.reset();
    }
    auto low = validLimit(limits.min_voltage);
    auto high = validLimit(limits.max_voltage);
    Limit low_limit{low, {}, {}}, high_limit{high, {}, {}};
    if (low && high) {
        if (*low < *high) {
            const double range = *high - *low;
            const double warning_margin = config.voltage_warning_margin * range;
            const double recovery_margin = config.voltage_recovery_margin * range;
            low_limit.warning = inclusiveThreshold(*low + warning_margin, false);
            high_limit.warning = inclusiveThreshold(*high - warning_margin, true);
            low_limit.recovery = inclusiveThreshold(*low + recovery_margin, true);
            high_limit.recovery = inclusiveThreshold(*high - recovery_margin, false);
        } else {
            low_limit = {};
            high_limit = {};
        }
    }
    return {upperLimit(limits.max_temperature), upperLimit(limits.max_current),
        upperLimit(load), low_limit, high_limit};
}

void MotorHealthMonitor::configure(
    std::size_t joint_count, std::span<const lerobot::JointProtectionConfiguration> limits,
    const MotorMonitoringConfig & config)
{
    recordDisconnection();
    limits_.resize(joint_count);
    transitions_.reserve(joint_count * kMeasurementCount);
    std::size_t monitored_motors = 0;
    if (limits.size() == joint_count) {
        for (std::size_t i = 0; i < joint_count; ++i) {
            if (limits[i].read_result) {
                limits_[i] = prepareLimits(limits[i].limits, config);
                monitored_motors += std::ranges::any_of(limits_[i],
                    [](const Limit & limit) {return limit.value.has_value();});
            }
        }
    }
    const std::lock_guard lock(history_mutex_);
    diagnostics_.violations.resize(joint_count * kMeasurementCount);
    diagnostics_.monitored_motors = monitored_motors;
}

void MotorHealthMonitor::recordDisconnection()
{
    limits_.clear();
    torque_enabled_ = false;
    invalidateFeedback();
}

void MotorHealthMonitor::setTorqueEnabled(bool known_enabled)
{
    torque_enabled_ = known_enabled;
    if (!known_enabled) {
        for (std::size_t i = 0; i < limits_.size(); ++i) {
            observe(i, MotorMeasurement::LOAD, kUnavailable, {});
        }
    }
}

void MotorHealthMonitor::invalidateFeedback()
{
    const std::lock_guard lock(history_mutex_);
    if (limits_.empty()) {
        diagnostics_.monitored_motors = 0;
    }
    for (auto & joint : limits_) {
        for (auto & limit : joint) {
            limit.state = MotorLimitState::UNAVAILABLE;
        }
    }
    for (auto & entry : diagnostics_.violations) {
        entry.active = false;
    }
    transitions_.clear();
}

void MotorHealthMonitor::observe(
    std::size_t joint, MotorMeasurement measurement, double value, Clock::time_point now)
{
    const auto slot = static_cast<std::size_t>(measurement);
    auto & limit = limits_[joint][slot];
    auto state = MotorLimitState::UNAVAILABLE;
    if (limit.value && std::isfinite(value)) {
        const bool lower = measurement == MotorMeasurement::UNDERVOLTAGE;
        const bool violation = lower ? value < *limit.value : value > *limit.value;
        const bool enters_warning = limit.warning &&
            (lower ? value <= *limit.warning : value >= *limit.warning);
        const bool was_alert = limit.state == MotorLimitState::WARNING ||
            limit.state == MotorLimitState::VIOLATION;
        const bool retains_warning = was_alert && limit.recovery &&
            (lower ? value < *limit.recovery : value > *limit.recovery);
        const bool warning = enters_warning || retains_warning;
        state = violation ? MotorLimitState::VIOLATION :
            (warning ? MotorLimitState::WARNING : MotorLimitState::NORMAL);
    }

    const auto previous = limit.state;
    if (previous == state) {
        return;
    }
    limit.state = state;
    if (state != MotorLimitState::UNAVAILABLE &&
        (state != MotorLimitState::NORMAL || previous != MotorLimitState::UNAVAILABLE))
    {
        transitions_.push_back({{joint, measurement, value, *limit.value, now}, state});
    }

    const bool active = state == MotorLimitState::VIOLATION;
    if (active || previous == MotorLimitState::VIOLATION) {
        const std::lock_guard lock(history_mutex_);
        auto & entry = diagnostics_.violations[joint * kMeasurementCount + slot];
        entry.active = active;
        if (active) {
            entry.last = MotorLimitObservation{joint, measurement, value, *limit.value, now};
            if (!entry.pending) {
                entry.pending = entry.last;
            }
        }
    }
}

std::span<const MotorLimitTransition> MotorHealthMonitor::evaluate(
    std::span<const JointFeedback> feedback, Clock::time_point now)
{
    transitions_.clear();
    if (limits_.empty()) {
        return {};
    }
    if (feedback.size() != limits_.size()) {
        invalidateFeedback();
        return {};
    }
    for (std::size_t i = 0; i < feedback.size(); ++i) {
        const auto & joint = feedback[i];
        observe(i, MotorMeasurement::TEMPERATURE, joint.temperature, now);
        observe(i, MotorMeasurement::CURRENT, joint.current, now);
        const auto load = torque_enabled_ ? std::abs(joint.load) : kUnavailable;
        observe(i, MotorMeasurement::LOAD, load, now);
        observe(i, MotorMeasurement::UNDERVOLTAGE, joint.voltage, now);
        observe(i, MotorMeasurement::OVERVOLTAGE, joint.voltage, now);
    }
    return transitions_;
}

MotorDiagnosticSnapshot MotorHealthMonitor::takeDiagnosticSnapshot()
{
    const std::lock_guard lock(history_mutex_);
    auto copy = diagnostics_;
    for (auto & entry : diagnostics_.violations) {
        entry.pending.reset();
    }
    return copy;
}

}  // namespace lerobot_ros2_control
