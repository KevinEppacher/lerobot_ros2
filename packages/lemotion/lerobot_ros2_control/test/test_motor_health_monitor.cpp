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

#include <cmath>
#include <limits>

#include "gtest/gtest.h"
#include "lerobot_ros2_control/motor_health_monitor.hpp"
#include "lerobot_ros2_control/robot_hardware.hpp"

namespace lerobot_ros2_control
{
namespace
{

constexpr lerobot::JointProtectionLimits kLimits{70.0, 4.5, 14.0, 3.0, 0.8};
constexpr auto kNaN = std::numeric_limits<double>::quiet_NaN();

TEST(MotorHealthMonitorTest, WarnsAtInclusiveBoundariesAndViolatesOnlyBeyondLimits)
{
    MotorHealthMonitor monitor;
    const std::array config{lerobot::JointProtectionConfiguration{kLimits}};
    monitor.configure(1, config);
    monitor.setTorqueEnabled(true);
    std::array feedback{JointFeedback{}};
    feedback[0].temperature = 56.0;
    feedback[0].current = 2.4;
    feedback[0].load = -0.64;
    feedback[0].voltage = 5.45;
    auto transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 4U);
    for (const auto & transition : transitions) {
        EXPECT_EQ(transition.state, MotorLimitState::WARNING);
    }

    feedback[0].temperature = 70.0;
    feedback[0].current = 3.0;
    feedback[0].load = 0.8;
    feedback[0].voltage = 4.5;
    EXPECT_TRUE(monitor.evaluate(feedback).empty());

    feedback[0].temperature = 71.0;
    feedback[0].current = 3.01;
    feedback[0].load = -0.81;
    feedback[0].voltage = 4.4;
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 4U);
    for (const auto & transition : transitions) {
        EXPECT_EQ(transition.state, MotorLimitState::VIOLATION);
    }
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
}

TEST(MotorHealthMonitorTest, HoldsWarningsThroughNoiseAndRecoversInclusively)
{
    MotorHealthMonitor monitor;
    const std::array config{lerobot::JointProtectionConfiguration{kLimits}};
    monitor.configure(1, config);
    monitor.setTorqueEnabled(true);
    std::array feedback{JointFeedback{
        .current = 2.4, .temperature = 56.0, .voltage = 5.45, .load = 0.664}};
    ASSERT_EQ(monitor.evaluate(feedback).size(), 4U);
    feedback[0] = {.current = 2.30, .temperature = 55.0, .voltage = 5.6, .load = 0.629};
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
    feedback[0].load = 0.685;
    EXPECT_TRUE(monitor.evaluate(feedback).empty());

    feedback[0] = {.current = 2.25, .temperature = 52.5, .voltage = 5.925, .load = -0.60};
    const auto recovered = monitor.evaluate(feedback);
    ASSERT_EQ(recovered.size(), 4U);
    for (const auto & transition : recovered) {
        EXPECT_EQ(transition.state, MotorLimitState::NORMAL);
    }

    feedback[0].voltage = 13.05;
    ASSERT_EQ(monitor.evaluate(feedback).size(), 1U);
    feedback[0].voltage = 12.8;
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
    feedback[0].voltage = 12.575;
    const auto recovered_high = monitor.evaluate(feedback);
    ASSERT_EQ(recovered_high.size(), 1U);
    EXPECT_EQ(recovered_high.front().state, MotorLimitState::NORMAL);
}

TEST(MotorHealthMonitorTest, AppliesCustomThresholdsAndKeepsStrictViolationBoundary)
{
    MotorHealthMonitor monitor;
    const std::array limits{lerobot::JointProtectionConfiguration{kLimits}};
    monitor.configure(1, limits, {.warning_ratio = 0.9, .recovery_ratio = 0.7,
        .voltage_warning_margin = 0.2, .voltage_recovery_margin = 0.25});
    std::array feedback{JointFeedback{.temperature = 60.0, .voltage = 6.4}};
    auto transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().observation.measurement, MotorMeasurement::UNDERVOLTAGE);
    feedback[0] = {.temperature = std::nextafter(70.0, 71.0), .voltage = 6.875};
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 2U);
    EXPECT_EQ(transitions[0].state, MotorLimitState::VIOLATION);
    EXPECT_EQ(transitions[1].state, MotorLimitState::NORMAL);

    feedback[0].temperature = 60.0;
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().state, MotorLimitState::WARNING);

    feedback[0].temperature = 71.0;
    ASSERT_EQ(monitor.evaluate(feedback).size(), 1U);
    feedback[0].temperature = 49.0;
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().state, MotorLimitState::NORMAL);
}

TEST(MotorHealthMonitorTest, CountsOnlyUsableConfigurationsInCurrentSession)
{
    MotorHealthMonitor monitor;
    EXPECT_EQ(monitor.takeDiagnosticSnapshot().monitored_motors, 0U);
    monitor.configure(3, {});
    EXPECT_EQ(monitor.takeDiagnosticSnapshot().monitored_motors, 0U);
    const std::array config{
        lerobot::JointProtectionConfiguration{kLimits},
        lerobot::JointProtectionConfiguration{.limits = {.max_temperature = kNaN}},
        lerobot::JointProtectionConfiguration{
            .limits = kLimits, .read_result = {lerobot::ErrorCode::COMMUNICATION_TIMEOUT}}};
    monitor.configure(3, config);
    EXPECT_EQ(monitor.takeDiagnosticSnapshot().monitored_motors, 1U);
    const std::array high{JointFeedback{.temperature = 71.0}, JointFeedback{}, JointFeedback{}};
    ASSERT_EQ(monitor.evaluate(high).size(), 1U);
    monitor.recordDisconnection();
    auto disconnected = monitor.takeDiagnosticSnapshot();
    EXPECT_EQ(disconnected.monitored_motors, 0U);
    EXPECT_FALSE(disconnected.violations.front().active);
    EXPECT_TRUE(disconnected.violations.front().pending);
    EXPECT_TRUE(monitor.evaluate(high).empty());
    monitor.configure(3, config);
    EXPECT_EQ(monitor.takeDiagnosticSnapshot().monitored_motors, 1U);
}

TEST(MotorHealthMonitorTest, UsesStableDiagnosticNamesAndHandlesInvalidValues)
{
    EXPECT_EQ(measurementName(MotorMeasurement::TEMPERATURE), "temperature");
    EXPECT_EQ(measurementName(MotorMeasurement::CURRENT), "current");
    EXPECT_EQ(measurementName(MotorMeasurement::LOAD), "absolute_load");
    EXPECT_EQ(measurementName(MotorMeasurement::UNDERVOLTAGE), "undervoltage");
    EXPECT_EQ(measurementName(MotorMeasurement::OVERVOLTAGE), "overvoltage");
    EXPECT_EQ(measurementName(MotorMeasurement::COUNT), "unknown");
    EXPECT_TRUE(measurementUnit(static_cast<MotorMeasurement>(-1)).empty());
}

TEST(MotorHealthMonitorTest, UsesBothVoltageBoundsOnlyForWarnings)
{
    MotorHealthMonitor monitor;
    const std::array config{lerobot::JointProtectionConfiguration{kLimits}};
    monitor.configure(1, config);
    std::array feedback{JointFeedback{.voltage = 13.05}};
    auto transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().observation.measurement, MotorMeasurement::OVERVOLTAGE);
    EXPECT_EQ(transitions.front().state, MotorLimitState::WARNING);
    feedback[0].voltage = 14.0;
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
    feedback[0].voltage = 14.1;
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().state, MotorLimitState::VIOLATION);

    const std::array upper_only{lerobot::JointProtectionConfiguration{.limits = {
        .max_voltage = 14.0}}};
    monitor.configure(1, upper_only);
    feedback[0].voltage = 13.9;
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
    feedback[0].voltage = 14.1;
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().state, MotorLimitState::VIOLATION);
}

TEST(MotorHealthMonitorTest, SuppressesLoadUntilTorqueIsKnownEnabled)
{
    MotorHealthMonitor monitor;
    const std::array config{lerobot::JointProtectionConfiguration{kLimits}};
    const std::array feedback{JointFeedback{.temperature = 71.0, .load = 0.9}};
    monitor.configure(1, config);
    auto transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().observation.measurement, MotorMeasurement::TEMPERATURE);

    monitor.setTorqueEnabled(true);
    transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().observation.measurement, MotorMeasurement::LOAD);
    monitor.setTorqueEnabled(false);
    EXPECT_TRUE(monitor.evaluate(feedback).empty());
    const auto history = monitor.takeDiagnosticSnapshot();
    EXPECT_TRUE(history.violations[0].active);
    EXPECT_FALSE(history.violations[2].active);
    ASSERT_TRUE(history.violations[2].pending);
    EXPECT_DOUBLE_EQ(history.violations[2].pending->value, 0.9);
}

TEST(MotorHealthMonitorTest, RetainsConcurrentTransientViolationsAcrossReconnection)
{
    MotorHealthMonitor monitor;
    const std::array config{
        lerobot::JointProtectionConfiguration{kLimits},
        lerobot::JointProtectionConfiguration{kLimits}};
    monitor.configure(2, config);
    const auto time = MotorHealthMonitor::Clock::time_point{};
    std::array feedback{
        JointFeedback{.current = 3.1, .temperature = 71.0},
        JointFeedback{.temperature = 72.0}};
    ASSERT_EQ(monitor.evaluate(feedback, time).size(), 3U);
    feedback[0].temperature = 40.0;
    feedback[0].current = kNaN;
    feedback[1].temperature = std::numeric_limits<double>::infinity();
    const auto recovery = monitor.evaluate(feedback);
    ASSERT_EQ(recovery.size(), 1U);
    EXPECT_EQ(recovery.front().state, MotorLimitState::NORMAL);

    monitor.invalidateFeedback();
    monitor.configure(2, config);
    const auto snapshot = monitor.takeDiagnosticSnapshot();
    for (const auto slot : {0U, 1U, 5U}) {
        EXPECT_FALSE(snapshot.violations[slot].active);
        ASSERT_TRUE(snapshot.violations[slot].pending);
        EXPECT_EQ(snapshot.violations[slot].pending->time, time);
    }
    const auto next = monitor.takeDiagnosticSnapshot();
    EXPECT_FALSE(next.violations[0].pending);
    ASSERT_TRUE(next.violations[0].last);
    EXPECT_DOUBLE_EQ(next.violations[0].last->value, 71.0);
    ASSERT_TRUE(next.violations[5].last);
    EXPECT_DOUBLE_EQ(next.violations[5].last->value, 72.0);
}

TEST(MotorHealthMonitorTest, RejectsInvalidLimitsAndPreservesZeroAsAConfiguredLimit)
{
    MotorHealthMonitor monitor;
    const std::array feedback{
        JointFeedback{.current = 0.1, .temperature = 100.0, .voltage = 20.0, .load = 2.0}};
    monitor.configure(1, {});
    EXPECT_TRUE(monitor.evaluate(feedback).empty());

    const std::array config{lerobot::JointProtectionConfiguration{.limits = {
        .max_temperature = kNaN, .min_voltage = 14.0, .max_voltage = 4.5,
        .max_current = 0.0, .max_load = 1.5}}};
    monitor.configure(1, config);
    monitor.setTorqueEnabled(true);
    const auto transitions = monitor.evaluate(feedback);
    ASSERT_EQ(transitions.size(), 1U);
    EXPECT_EQ(transitions.front().observation.measurement, MotorMeasurement::CURRENT);
    EXPECT_EQ(transitions.front().state, MotorLimitState::VIOLATION);
}

}  // namespace
}  // namespace lerobot_ros2_control
