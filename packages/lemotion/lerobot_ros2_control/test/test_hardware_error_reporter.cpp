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
#include <string_view>
#include <vector>

#include "lerobot_cpp/error.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "lerobot_ros2_control/hardware_error_reporter.hpp"
#include "lerobot_ros2_control/robot_hardware.hpp"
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

static_assert(static_cast<uint8_t>(ErrorCode::CONNECTION_FAILED) == 3);
static_assert(static_cast<uint8_t>(ErrorCode::CONNECTION_LOST) == 4);
static_assert(static_cast<uint8_t>(ErrorCode::COMMUNICATION_ERROR) == 5);
static_assert(errorCodeToString(ErrorCode::CONNECTION_FAILED) == "CONNECTION_FAILED");
static_assert(errorCodeToString(ErrorCode::CONNECTION_LOST) == "CONNECTION_LOST");
static_assert(errorCodeToString(ErrorCode::COMMUNICATION_ERROR) == "COMMUNICATION_ERROR");

std::string reportFailure(
    const Result & result, const std::vector<JointCalibration> & joints,
    std::string_view operation = "connect")
{
    const HardwareErrorReporter reporter;
    testing::internal::CaptureStderr();
    reporter.reportFailure(
        rclcpp::get_logger("hardware_reporter_test"), operation, result, "leader_so101",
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

TEST_F(HardwareErrorReporterTest, ReportsRuntimeReadWithNativeFailure)
{
    const Result result{
        ErrorCode::UNKNOWN_ERROR, 4,
        lerobot::NativeError{"hiwonder_servo_driver", 1, "UNKNOWN_ERROR"}};
    const std::vector<JointCalibration> joints{{"joint_4", 0, 100, -1.0, 1.0, 4}};
    const auto log = reportFailure(result, joints, "read states from");
    EXPECT_NE(log.find(
        "Failed to read states from robot hardware 'leader_so101' on /dev/ttyACM0 [UNKNOWN_ERROR]. "
        "Motor ID 4 (joint 'joint_4'). An unclassified hardware error occurred. "
        "Native error: hiwonder_servo_driver/UNKNOWN_ERROR (1). "
        "Check the hardware connection and communication settings."), std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsPositionReadWithAdapterDetail)
{
    const auto log = reportFailure(
        {
            .code = ErrorCode::UNKNOWN_ERROR,
            .detail = "Robot returned 1 positions but hardware expects 2."
        }, {}, "read positions from");
    EXPECT_NE(log.find(
        "Failed to read positions from robot hardware 'leader_so101' on /dev/ttyACM0 "
        "[UNKNOWN_ERROR]. An unclassified hardware error occurred. "
        "Robot returned 1 positions but hardware expects 2. "
        "Check the hardware connection and communication settings."), std::string::npos);
}

TEST(ResultTest, DefaultAndExistingAggregateInitializationHaveEmptyDetail)
{
    const Result success{};
    const Result failure{
        ErrorCode::COMMUNICATION_TIMEOUT, 4,
        lerobot::NativeError{"hiwonder_servo_driver", 2, "RESPONSE_TIMEOUT"}};

    EXPECT_TRUE(success.success());
    EXPECT_TRUE(success.detail.empty());
    EXPECT_FALSE(failure.success());
    EXPECT_EQ(failure.motor_id, 4U);
    ASSERT_TRUE(failure.native_error);
    EXPECT_EQ(failure.native_error->name, "RESPONSE_TIMEOUT");
    EXPECT_TRUE(failure.detail.empty());
}

TEST_F(HardwareErrorReporterTest, PropagatesAdapterDetailThroughResult)
{
    lerobot_ros2_control::RobotHardware hardware;
    std::vector<lerobot_ros2_control::CalibratedJointState> states;
    const auto result = hardware.readStates(states);

    EXPECT_EQ(result.code, ErrorCode::UNKNOWN_ERROR);
    EXPECT_EQ(result.detail, "Robot is not connected.");
    const auto log = reportFailure(result, {}, "read states from");
    EXPECT_NE(log.find(
        "An unclassified hardware error occurred. Robot is not connected. "
        "Check the hardware connection and communication settings."), std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsConnectionLossUsingRegistryAndNativeDetail)
{
    const Result result{
        ErrorCode::CONNECTION_LOST, 4,
        lerobot::NativeError{"hiwonder_servo_driver", 5, "SERIAL_DISCONNECTED"},
        "Serial device disconnected."};
    const std::vector<JointCalibration> joints{{"joint_4", 0, 100, -1.0, 1.0, 4}};

    const auto log = reportFailure(result, joints, "read states from");
    EXPECT_NE(log.find(
        "[CONNECTION_LOST]. Motor ID 4 (joint 'joint_4'). The hardware connection was lost. "
        "Serial device disconnected. Native error: hiwonder_servo_driver/SERIAL_DISCONNECTED (5). "
        "Check the communication interface and physical connection."), std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsTorqueFailureWithServoStatus)
{
    const Result result{
        ErrorCode::DEVICE_ERROR, 4,
        lerobot::NativeError{"hiwonder_servo_driver", 13, "SERVO_ERROR"},
        "Servo reported status error 0x04."};
    const std::vector<JointCalibration> joints{{"joint_4", 0, 100, -1.0, 1.0, 4}};

    const auto log = reportFailure(result, joints, "disable torque on");
    EXPECT_NE(log.find(
        "Failed to disable torque on robot hardware 'leader_so101' on /dev/ttyACM0 [DEVICE_ERROR]. "
        "Motor ID 4 (joint 'joint_4'). The hardware reported an internal device error. "
        "Servo reported status error 0x04. Native error: hiwonder_servo_driver/SERVO_ERROR (13)."),
        std::string::npos);
}

TEST_F(HardwareErrorReporterTest, ReportsBroadcastTransportFailureWithoutMotor)
{
    const Result result{
        ErrorCode::COMMUNICATION_ERROR, {},
        lerobot::NativeError{"hiwonder_servo_driver", 6, "SERIAL_IO_ERROR"},
        "Failed to flush serial input: Input/output error"};
    const auto log = reportFailure(result, {}, "write positions to");
    EXPECT_NE(log.find(
        "Failed to write positions to robot hardware 'leader_so101' on /dev/ttyACM0 "
        "[COMMUNICATION_ERROR]. An error occurred during hardware communication."),
        std::string::npos);
    EXPECT_EQ(log.find("Motor ID"), std::string::npos);
}

}  // namespace
