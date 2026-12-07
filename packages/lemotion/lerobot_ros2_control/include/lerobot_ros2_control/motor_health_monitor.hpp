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

#include <span>

#include <array>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

#include "lerobot_cpp/robot.hpp"

namespace lerobot_ros2_control
{

struct JointFeedback;

enum class MotorMeasurement {TEMPERATURE, CURRENT, LOAD, UNDERVOLTAGE, OVERVOLTAGE, COUNT};
enum class MotorLimitState {UNAVAILABLE, NORMAL, WARNING, VIOLATION};

struct MotorLimitObservation
{
    std::size_t joint_index{};
    MotorMeasurement measurement{};
    double value{};
    double limit{};
    std::chrono::steady_clock::time_point time{};
};

struct MotorLimitTransition
{
    MotorLimitObservation observation;
    MotorLimitState state{};
};

struct MotorViolationHistory
{
    bool active{};
    std::optional<MotorLimitObservation> last;
    std::optional<MotorLimitObservation> pending;
};

/**
 * @brief Sets the inclusive warning entry and recovery boundaries.
 *
 * Ratios apply to the upper limit for temperature, current, and absolute load.
 * Voltage margins are fractions of the permitted voltage range measured inward
 * from either bound. Hysteresis applies only to warnings. Violations use the
 * configured limits directly.
 */
struct MotorMonitoringConfig
{
    double warning_ratio{0.80};  ///< Enter at or above this fraction of the upper limit.
    double recovery_ratio{0.75};  ///< Recover at or below this fraction of the upper limit.
    double voltage_warning_margin{0.10};  ///< Enter within this fraction of either bound.
    double voltage_recovery_margin{0.15};  ///< Recover at the inner edge of this margin.
};

/// Session availability and retained violation history captured under the same lock.
struct MotorDiagnosticSnapshot
{
    std::size_t monitored_motors{};  ///< Motors with at least one usable limit this session.
    std::vector<MotorViolationHistory> violations;  ///< Slots in joint and measurement order.
};

/// Returns the lowercase diagnostic key, or "unknown" for an invalid measurement.
[[nodiscard]] std::string_view measurementName(MotorMeasurement measurement) noexcept;

/// Returns the unit, or an empty view for an invalid measurement.
[[nodiscard]] std::string_view measurementUnit(MotorMeasurement measurement) noexcept;

/// Evaluates cached motor limits. The control thread owns updates and diagnostics consumes history.
class MotorHealthMonitor
{
public:
    using Clock = std::chrono::steady_clock;

    /**
     * @brief Installs limits for a new connection and precomputes the hysteresis boundaries.
     * @param joint_count Number of configured joints.
     * @param limits Cached protection configurations in joint order. An empty view indicates
     * unsupported monitoring.
     * @param config Validated warning and recovery settings.
     *
     * Historical violations are retained at the same joint indices.
     */
    void configure(
        std::size_t joint_count, std::span<const lerobot::JointProtectionConfiguration> limits,
        const MotorMonitoringConfig & config = {});

    /// Clears session availability and feedback while retaining violation history.
    void recordDisconnection();

    /// Sets whether torque is known enabled. False immediately invalidates load.
    void setTorqueEnabled(bool known_enabled);

    /// Marks all current observations unavailable while retaining history and pending events.
    void invalidateFeedback();

    /// Evaluates a complete read and returns transitions valid until the next update.
    [[nodiscard]] std::span<const MotorLimitTransition> evaluate(
        std::span<const JointFeedback> feedback, Clock::time_point now = Clock::now());

    /**
     * @brief Copies session availability and violation history for the next heartbeat.
     * @return Snapshot including events pending since the previous call.
     *
     * Taking a snapshot consumes the pending events and retains historical observations.
     */
    [[nodiscard]] MotorDiagnosticSnapshot takeDiagnosticSnapshot();

private:
    static constexpr auto kMeasurementCount = static_cast<std::size_t>(MotorMeasurement::COUNT);

    struct Limit
    {
        std::optional<double> value;
        std::optional<double> warning;
        std::optional<double> recovery;
        MotorLimitState state{MotorLimitState::UNAVAILABLE};
    };

    using JointLimits = std::array<Limit, kMeasurementCount>;

    /// Validates limits and precomputes warning and recovery thresholds.
    [[nodiscard]] static JointLimits prepareLimits(
        const lerobot::JointProtectionLimits & limits, const MotorMonitoringConfig & config);

    /// Processes a single measurement and retains independent violation observations.
    void observe(std::size_t joint, MotorMeasurement measurement, double value,
        Clock::time_point now);

    std::vector<JointLimits> limits_;
    std::vector<MotorLimitTransition> transitions_;
    bool torque_enabled_{};

    std::mutex history_mutex_;
    MotorDiagnosticSnapshot diagnostics_;
};

}  // namespace lerobot_ros2_control
