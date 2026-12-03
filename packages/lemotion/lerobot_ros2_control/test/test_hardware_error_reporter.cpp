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

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "lerobot_cpp/error.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "lerobot_ros2_control/hardware_error_reporter.hpp"
#include "rclcpp/logger.hpp"
#include "rclcpp/utilities.hpp"

namespace
{

using lerobot::ErrorCode;
using lerobot::errorCodeToString;
using lerobot::Result;
using lerobot_ros2_control::HardwareErrorReporter;
using lerobot_ros2_control::JointCalibration;

static_assert(static_cast<uint8_t>(ErrorCode::NONE) == 0);
static_assert(static_cast<uint8_t>(ErrorCode::UNKNOWN_ERROR) == 1);
static_assert(static_cast<uint8_t>(ErrorCode::COMMUNICATION_TIMEOUT) == 2);
static_assert(lerobot::getErrorMetadata(ErrorCode::NONE).troubleshooting.empty());
static_assert(!lerobot::getErrorMetadata(static_cast<ErrorCode>(255)).code.has_value());
static_assert(errorCodeToString(ErrorCode::NONE) == "NONE");
static_assert(errorCodeToString(ErrorCode::UNKNOWN_ERROR) == "UNKNOWN_ERROR");
static_assert(errorCodeToString(ErrorCode::COMMUNICATION_TIMEOUT) == "COMMUNICATION_TIMEOUT");
static_assert(errorCodeToString(ErrorCode::COUNT) == "UNRECOGNIZED_ERROR");
static_assert(!lerobot::getErrorMetadata(ErrorCode::COUNT).code.has_value());
static_assert(errorCodeToString(static_cast<ErrorCode>(255)) == "UNRECOGNIZED_ERROR");

std::string reportFailure(const Result & result, const std::vector<JointCalibration> & joints)
{
    const HardwareErrorReporter reporter;
    testing::internal::CaptureStderr();
    reporter.reportConnectionFailure(
        rclcpp::get_logger("hardware_reporter_test"), result, "leader_so101",
        "/dev/ttyACM0", joints);
    return testing::internal::GetCapturedStderr();
}

class HardwareErrorReporterTest : public testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        rclcpp::init(0, nullptr);
    }

    static void TearDownTestSuite()
    {
        rclcpp::shutdown();
    }
};

TEST_F(HardwareErrorReporterTest, ReportsTimeoutWithMotorJointAndNativeError)
{
    const Result result{
        ErrorCode::COMMUNICATION_TIMEOUT, 1,
        lerobot::NativeError{"hiwonder_servo_driver", 2, "RESPONSE_TIMEOUT"}};
    const std::vector<JointCalibration> joints{{"joint_1", 0, 100, -1.0, 1.0, 1}};

    const auto log = reportFailure(result, joints);
    EXPECT_NE(log.find("[hardware_reporter_test]"), std::string::npos);
    EXPECT_NE(log.find(
        "Failed to connect robot hardware 'leader_so101' on /dev/ttyACM0 [COMMUNICATION_TIMEOUT]. "
        "Motor ID 1 (joint 'joint_1'). The hardware did not respond within the expected time. "
        "Native error: hiwonder_servo_driver/RESPONSE_TIMEOUT (2). "
        "Check hardware power, communication wiring, and the configured device ID."),
        std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsUnmappedMotorWithoutInventingJointOrNativeError)
{
    const std::vector<JointCalibration> joints{{"joint_1", 0, 100, -1.0, 1.0, 1}};
    const auto log = reportFailure({ErrorCode::UNKNOWN_ERROR, 2}, joints);
    EXPECT_NE(log.find(
        "[UNKNOWN_ERROR]. Motor ID 2. An unclassified hardware error occurred. "
        "Check the hardware connection and communication settings."),
        std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsFailureWithoutMotorOrNativeError)
{
    const auto log = reportFailure({ErrorCode::UNKNOWN_ERROR}, {});
    EXPECT_NE(log.find(
        "[UNKNOWN_ERROR]. An unclassified hardware error occurred. "
        "Check the hardware connection and communication settings."),
        std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsUnrecognizedGenericCodeByNumericValue)
{
    const auto log = reportFailure({static_cast<ErrorCode>(250)}, {});
    EXPECT_NE(log.find(
        "[UNRECOGNIZED_ERROR (250)]. An unrecognized hardware error occurred. "
        "Inspect the native error information and hardware configuration."), std::string::npos);
}

}  // namespace
