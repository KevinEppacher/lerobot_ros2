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

#include <thread>

#include "gtest/gtest.h"
#include "lerobot_ros2_control/hardware_health_monitor.hpp"

namespace lerobot_ros2_control
{
namespace
{

using namespace std::chrono_literals;
using Time = HardwareHealthMonitor::Clock::time_point;

TEST(HardwareHealthMonitorTest, OnlyCompleteFeedbackRefreshesHealth)
{
    HardwareHealthMonitor monitor;
    const Time start{};
    EXPECT_EQ(monitor.snapshot(start).communication_status, CommunicationStatus::UNKNOWN);
    monitor.recordConnection();
    EXPECT_TRUE(monitor.snapshot(start).connection_established);
    EXPECT_FALSE(monitor.snapshot(start).last_successful_read);
    monitor.setLifecycle(3, true, start);
    EXPECT_EQ(monitor.snapshot(start + 499ms).communication_status, CommunicationStatus::UNKNOWN);
    EXPECT_EQ(monitor.snapshot(start + 500ms).communication_status, CommunicationStatus::STALE);
    monitor.recordFeedback(start + 500ms);
    monitor.recordFeedback(start + 800ms);
    EXPECT_EQ(monitor.snapshot(start + 1000ms).last_successful_read, start + 800ms);
    EXPECT_EQ(monitor.snapshot(start + 1000ms).communication_status, CommunicationStatus::HEALTHY);
    EXPECT_EQ(monitor.snapshot(start + 1300ms).communication_status, CommunicationStatus::STALE);
    monitor.setLifecycle(2, false, start + 1300ms);
    EXPECT_EQ(monitor.snapshot(start + 2s).communication_status, CommunicationStatus::UNKNOWN);
}

TEST(HardwareHealthMonitorTest, RetainsFailureAcrossLifecycleAndReconfiguration)
{
    HardwareHealthMonitor monitor;
    const Time start{};
    monitor.recordConnection();
    monitor.recordFailure({
        lerobot::ErrorCode::COMMUNICATION_ERROR, 4,
        lerobot::NativeError{"driver", 7, "INVALID_HEADER"}, "Invalid header."}, start);
    monitor.setLifecycle(1, false, start + 1s);
    monitor.recordFeedback(start + 1s);
    monitor.recordFailure({}, start + 1s);
    const auto fault = monitor.snapshot(start + 1s);
    ASSERT_TRUE(fault.last_error);
    ASSERT_TRUE(fault.last_error->native_error);
    EXPECT_EQ(fault.last_error->native_error->name, "INVALID_HEADER");
    EXPECT_EQ(fault.last_error->motor_id, 4u);
    EXPECT_EQ(fault.last_error->detail, "Invalid header.");
    EXPECT_EQ(fault.last_error_time, start);
    EXPECT_TRUE(fault.fault_latched);
    EXPECT_TRUE(fault.connection_established);
    EXPECT_EQ(fault.last_successful_read, start + 1s);
    EXPECT_EQ(fault.communication_status, CommunicationStatus::ERROR);

    monitor.recordConnection();
    const auto reconfigured = monitor.snapshot(start + 2s);
    EXPECT_FALSE(reconfigured.fault_latched);
    EXPECT_FALSE(reconfigured.last_successful_read);
    EXPECT_EQ(reconfigured.last_error_time, start);
    monitor.reset();
    EXPECT_FALSE(monitor.snapshot().last_error);
    EXPECT_FALSE(monitor.snapshot().connection_established);
}

TEST(HardwareHealthMonitorTest, DisconnectionClearsFeedbackAndItsExpectation)
{
    HardwareHealthMonitor monitor;
    const Time start{};
    monitor.recordConnection();
    monitor.setLifecycle(3, true, start);
    monitor.recordFeedback(start);
    monitor.recordDisconnection();

    const auto disconnected = monitor.snapshot(start + 1s);
    EXPECT_FALSE(disconnected.connection_established);
    EXPECT_FALSE(disconnected.last_successful_read);
    EXPECT_EQ(disconnected.communication_status, CommunicationStatus::UNKNOWN);
}

TEST(HardwareHealthMonitorTest, FailedReconfigurationRetainsErrorAfterDisconnection)
{
    HardwareHealthMonitor monitor;
    const Time start{};
    monitor.recordConnection();
    monitor.recordFeedback(start);
    monitor.recordDisconnection();
    monitor.recordFailure({
        lerobot::ErrorCode::COMMUNICATION_TIMEOUT, 4,
        lerobot::NativeError{"driver", 2, "RESPONSE_TIMEOUT"}, "No response."}, start + 1s);
    monitor.recordDisconnection();

    const auto failed = monitor.snapshot(start + 2s);
    EXPECT_FALSE(failed.connection_established);
    EXPECT_FALSE(failed.last_successful_read);
    EXPECT_TRUE(failed.fault_latched);
    EXPECT_EQ(failed.communication_status, CommunicationStatus::ERROR);
    ASSERT_TRUE(failed.last_error);
    ASSERT_TRUE(failed.last_error->native_error);
    EXPECT_EQ(failed.last_error->code, lerobot::ErrorCode::COMMUNICATION_TIMEOUT);
    EXPECT_EQ(failed.last_error->motor_id, 4u);
    EXPECT_EQ(failed.last_error->native_error->name, "RESPONSE_TIMEOUT");
    EXPECT_EQ(failed.last_error->detail, "No response.");
    EXPECT_EQ(failed.last_error_time, start + 1s);
}

TEST(HardwareHealthMonitorTest, ConcurrentSnapshotsKeepErrorFieldsTogether)
{
    HardwareHealthMonitor monitor;
    const Time start{};
    std::jthread writer([&]() {
        for (uint32_t i = 0; i < 1000; ++i) {
            monitor.recordFeedback(start + i * 1ms);
            monitor.recordFailure({
                lerobot::ErrorCode::COMMUNICATION_ERROR, i,
                lerobot::NativeError{"driver", i, "TEST"}, std::to_string(i)}, start + i * 1ms);
        }
    });
    for (int i = 0; i < 1000; ++i) {
        const auto snapshot = monitor.snapshot(start + 1s);
        if (!snapshot.last_error) {
            continue;
        }
        const auto & error = *snapshot.last_error;
        ASSERT_TRUE(error.motor_id);
        ASSERT_TRUE(error.native_error);
        EXPECT_EQ(error.native_error->code, *error.motor_id);
        EXPECT_EQ(error.detail, std::to_string(*error.motor_id));
        EXPECT_EQ(snapshot.last_error_time, start + *error.motor_id * 1ms);
        EXPECT_TRUE(snapshot.fault_latched);
    }
}

}  // namespace
}  // namespace lerobot_ros2_control
