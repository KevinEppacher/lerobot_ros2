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

#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <pluginlib/class_loader.hpp>

#include "error_mapping.hpp"
#include "hiwonder_lerobot_cpp/robot.hpp"
#include "lerobot_cpp/robot.hpp"

static_assert(hiwonder::detail::mapErrorCode(hiwonder::ErrorCode::PORT_OPEN_FAILED) ==
  lerobot::ErrorCode::CONNECTION_FAILED);
static_assert(hiwonder::detail::mapErrorCode(hiwonder::ErrorCode::PORT_CONFIGURATION_FAILED) ==
  lerobot::ErrorCode::CONNECTION_FAILED);
static_assert(hiwonder::detail::mapErrorCode(hiwonder::ErrorCode::SERIAL_DISCONNECTED) ==
  lerobot::ErrorCode::CONNECTION_LOST);
static_assert(hiwonder::detail::mapErrorCode(hiwonder::ErrorCode::SERIAL_IO_ERROR) ==
  lerobot::ErrorCode::COMMUNICATION_ERROR);

TEST(RobotErrorMappingTest, PreservesProtocolClassificationAndDetail)
{
  const auto checksum = hiwonder::detail::mapError(
    {hiwonder::ErrorCode::INVALID_CHECKSUM, 7, "Expected checksum 0xA3, received 0xB4."});
  EXPECT_EQ(checksum.code, lerobot::ErrorCode::COMMUNICATION_ERROR);
  EXPECT_EQ(checksum.motor_id, 7U);
  ASSERT_TRUE(checksum.native_error);
  EXPECT_EQ(checksum.native_error->name, "INVALID_CHECKSUM");
  EXPECT_EQ(checksum.detail, "Expected checksum 0xA3, received 0xB4.");

  const auto status = hiwonder::detail::mapError(
    {hiwonder::ErrorCode::SERVO_ERROR, 7, "Servo reported status error 0x01."});
  EXPECT_EQ(status.code, lerobot::ErrorCode::DEVICE_ERROR);
  ASSERT_TRUE(status.native_error);
  EXPECT_EQ(status.native_error->name, "SERVO_ERROR");
  EXPECT_EQ(status.detail, "Servo reported status error 0x01.");
}

TEST(RobotErrorMappingTest, PreservesTransportDetailsAndMotorId)
{
  const auto result = hiwonder::detail::mapError(
    {hiwonder::ErrorCode::SERIAL_DISCONNECTED, 7, "Serial device disconnected."});
  EXPECT_EQ(result.code, lerobot::ErrorCode::CONNECTION_LOST);
  EXPECT_EQ(result.motor_id, 7U);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->code, 5U);
  EXPECT_EQ(result.native_error->name, "SERIAL_DISCONNECTED");
  EXPECT_EQ(result.detail, "Serial device disconnected.");
}

TEST(RobotErrorMappingTest, MapsSuccessWithoutFailureContext)
{
  const auto result = hiwonder::detail::mapError({});
  EXPECT_TRUE(result.success());
  EXPECT_FALSE(result.motor_id.has_value());
  EXPECT_FALSE(result.native_error.has_value());
}

TEST(RobotErrorMappingTest, MapsNativeUnknownError)
{
  const auto result = hiwonder::detail::mapError({hiwonder::ErrorCode::UNKNOWN_ERROR, 17});
  EXPECT_EQ(result.code, lerobot::ErrorCode::UNKNOWN_ERROR);
  EXPECT_EQ(result.motor_id, 17U);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->source, "hiwonder_servo_driver");
  EXPECT_EQ(result.native_error->name, "UNKNOWN_ERROR");
  EXPECT_EQ(result.native_error->code, 1U);
}

TEST(RobotErrorMappingTest, PreservesUnrecognizedNativeErrorValue)
{
  const auto result = hiwonder::detail::mapError({static_cast<hiwonder::ErrorCode>(250), 21});
  EXPECT_EQ(result.code, lerobot::ErrorCode::UNKNOWN_ERROR);
  EXPECT_EQ(result.motor_id, 21U);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->name, "UNRECOGNIZED_ERROR");
  EXPECT_EQ(result.native_error->code, 250U);
}

// Verify that LeRobot satisfies the generic Robot interface.
TEST(RobotInterfaceTest, LeRobotImplementsRobotInterface)
{
  static_assert(
    std::is_base_of_v<lerobot::Robot, hiwonder::LeRobot>);

  static_assert(
    std::is_default_constructible_v<hiwonder::LeRobot>);
}

// Ensure Robot instances can be safely destroyed through the base class.
TEST(RobotInterfaceTest, RobotHasVirtualDestructor)
{
  static_assert(
    std::has_virtual_destructor_v<lerobot::Robot>);
}

namespace
{

using RobotLoader = pluginlib::ClassLoader<lerobot::Robot>;

lerobot::RobotConfig makeConfig(std::vector<uint8_t> ids)
{
  lerobot::RobotConfig config;
  config.port = "/dev/null_lerobot_test";
  config.motor_ids = std::move(ids);
  return config;
}

}  // namespace

class RobotPluginTest : public ::testing::TestWithParam<const char *>
{
protected:
  RobotLoader loader_{"lerobot_cpp", "lerobot::Robot"};
};

// Verify that pluginlib can discover and instantiate the unified plugin.
TEST_P(RobotPluginTest, LoadsPluginWithoutMotors)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_NE(robot, nullptr);
  EXPECT_EQ(robot->motorCount(), 0U);
  EXPECT_FALSE(robot->isConnected());
}

TEST_P(RobotPluginTest, RejectsEmptyMotorList)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  EXPECT_FALSE(robot->configure(makeConfig({})));
  EXPECT_EQ(robot->motorCount(), 0U);
}

TEST_P(RobotPluginTest, ConfiguresSixMotors)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_TRUE(robot->configure(makeConfig({1, 2, 3, 4, 5, 6})));
  EXPECT_EQ(robot->motorCount(), 6U);
  EXPECT_FALSE(robot->isConnected());
}

TEST_P(RobotPluginTest, ConfiguresSevenMotors)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_TRUE(robot->configure(makeConfig({1, 2, 3, 4, 5, 6, 7})));
  EXPECT_EQ(robot->motorCount(), 7U);
}

TEST_P(RobotPluginTest, AcceptsNonConsecutiveIds)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_TRUE(robot->configure(makeConfig({10, 3, 200, 0, 253})));
  EXPECT_EQ(robot->motorCount(), 5U);
}

TEST_P(RobotPluginTest, RejectsDuplicateIds)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  EXPECT_FALSE(robot->configure(makeConfig({1, 2, 3, 2})));
  EXPECT_EQ(robot->motorCount(), 0U);
}

TEST_P(RobotPluginTest, RejectsReservedServoIds)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  EXPECT_FALSE(robot->configure(makeConfig({1, 0xFE})));
  EXPECT_FALSE(robot->configure(makeConfig({1, 0xFF})));
  EXPECT_EQ(robot->motorCount(), 0U);
}

TEST_P(RobotPluginTest, RepeatedConfigurationReplacesMotors)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_TRUE(robot->configure(makeConfig({1, 2, 3, 4, 5, 6})));
  ASSERT_TRUE(robot->configure(makeConfig({1, 2, 3, 4, 5, 6, 7})));
  EXPECT_EQ(robot->motorCount(), 7U);

  ASSERT_TRUE(robot->configure(makeConfig({4, 5})));
  EXPECT_EQ(robot->motorCount(), 2U);
}

TEST_P(RobotPluginTest, InvalidConfigurationKeepsPreviousState)
{
  auto robot = loader_.createUniqueInstance(GetParam());

  ASSERT_TRUE(robot->configure(makeConfig({1, 2, 3})));

  EXPECT_FALSE(robot->configure(makeConfig({})));
  EXPECT_FALSE(robot->configure(makeConfig({7, 8, 7})));
  EXPECT_FALSE(robot->configure(makeConfig({7, 255})));
  EXPECT_EQ(robot->motorCount(), 3U);
}

TEST_P(RobotPluginTest, ConnectTimeoutPreservesNativeErrorAfterPluginRelease)
{
  const int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(master, 0);
  const auto close_port = [](const int * fd) {close(*fd);};
  const std::unique_ptr<const int, decltype(close_port)> port(&master, close_port);
  ASSERT_EQ(grantpt(master), 0);
  ASSERT_EQ(unlockpt(master), 0);
  const char * slave = ptsname(master);
  ASSERT_NE(slave, nullptr);

  auto robot = loader_.createUniqueInstance(GetParam());
  auto config = makeConfig({17});
  config.port = slave;
  ASSERT_TRUE(robot->configure(config));
  const auto result = robot->connect();
  EXPECT_FALSE(robot->isConnected());
  robot.reset();

  EXPECT_EQ(result.code, lerobot::ErrorCode::COMMUNICATION_TIMEOUT);
  EXPECT_EQ(result.motor_id, 17U);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->source, "hiwonder_servo_driver");
  EXPECT_EQ(result.native_error->name, "RESPONSE_TIMEOUT");
  EXPECT_EQ(result.native_error->code, 2U);
}

namespace
{

struct ServoExchange
{
  std::vector<uint8_t> request_body;
  std::vector<uint8_t> reply_data;
  bool respond{true};
  uint8_t status{0};
};

std::vector<uint8_t> packet(std::vector<uint8_t> body)
{
  const auto checksum = hiwonder::HiwonderBus::checksum(body);
  body.insert(body.begin(), {0xFF, 0xFF});
  body.push_back(checksum);
  return body;
}

bool runServoScript(int master, const std::vector<ServoExchange> & script)
{
  pollfd descriptor{master, POLLIN, 0};
  for (const auto & exchange : script) {
    const auto expected = packet(exchange.request_body);
    std::vector<uint8_t> received(expected.size());
    std::size_t offset = 0;
    while (offset < received.size()) {
      if (poll(&descriptor, 1, 200) != 1) {
        return false;
      }
      const auto count = read(master, received.data() + offset, received.size() - offset);
      if (count <= 0) {
        return false;
      }
      offset += static_cast<std::size_t>(count);
    }
    if (received != expected) {
      return false;
    }
    if (exchange.respond) {
      std::vector<uint8_t> body{
        exchange.request_body.front(), static_cast<uint8_t>(exchange.reply_data.size() + 2),
        exchange.status};
      body.insert(body.end(), exchange.reply_data.begin(), exchange.reply_data.end());
      const auto response = packet(std::move(body));
      const auto count = write(master, response.data(), response.size());
      if (count != static_cast<ssize_t>(response.size())) {
        return false;
      }
    }
  }
  return poll(&descriptor, 1, 120) == 0;
}

ServoExchange protectionRead(uint8_t id, bool respond = true)
{
  std::vector<uint8_t> data(24);
  data[0] = 70;
  data[1] = 140;
  data[2] = 45;
  data[15] = 0xB8;
  data[16] = 0x0B;
  data[23] = 80;
  return {{id, 4, 2, 0x0D, 24}, data, respond};
}

std::vector<ServoExchange> readScript(const std::vector<uint8_t> & ids)
{
  std::vector<ServoExchange> script;
  for (const auto id : ids) {
    script.push_back({{id, 2, 1}, {}});
  }
  for (const auto id : ids) {
    auto exchange = protectionRead(id, id != ids[1]);
    if (id == ids[2]) {
      exchange.reply_data[0] = 121;
      exchange.reply_data[1] = 255;
      exchange.reply_data[15] = 0x71;
      exchange.reply_data[16] = 0x17;
      exchange.reply_data[23] = 0;
    }
    script.push_back(std::move(exchange));
  }
  for (const auto id : ids) {
    script.push_back({{id, 4, 2, 0x38, 2}, {id, 0x80}});
  }
  const auto feedback = [](uint8_t id) {
      return ServoExchange{
      {id, 4, 2, 0x38, 15},
      {id, 0x80, 3, 0x80, 0xF4, 5, 121, 30, 0, 0, 0, 0xAB, 0xCD, 0x34, 0x12}};
    };
  for (const auto id : ids) {
    script.push_back(feedback(id));
  }
  script.push_back(feedback(ids[0]));
  script.push_back({{ids[1], 4, 2, 0x38, 15}, {}, false});
  return script;
}

}  // namespace

TEST_P(RobotPluginTest, ReadsFeedbackAndStopsAtFirstFailedMotorOperation)
{
  const int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(master, 0);
  const auto close_port = [](const int * fd) {close(*fd);};
  const std::unique_ptr<const int, decltype(close_port)> port(&master, close_port);
  ASSERT_EQ(grantpt(master), 0);
  ASSERT_EQ(unlockpt(master), 0);
  const char * slave = ptsname(master);
  ASSERT_NE(slave, nullptr);
  const int slave_fd = open(slave, O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(slave_fd, 0);
  const std::unique_ptr<const int, decltype(close_port)> slave_port(&slave_fd, close_port);

  auto robot = loader_.createUniqueInstance(GetParam());
  auto config = makeConfig({1, 4, 7});
  config.port = slave;
  ASSERT_TRUE(robot->configure(config));

  const auto script = readScript(config.motor_ids);
  bool script_ok = false;
  std::jthread servo([&]() {script_ok = runServoScript(master, script);});

  ASSERT_TRUE(robot->connect());
  const auto cached = robot->protectionConfiguration();
  ASSERT_EQ(cached.size(), 3U);
  EXPECT_EQ(cached[0].limits.max_temperature, 70.0);
  EXPECT_EQ(cached[0].limits.min_voltage, 4.5);
  EXPECT_EQ(cached[0].limits.max_voltage, 14.0);
  EXPECT_EQ(cached[0].limits.max_current, 3.0);
  EXPECT_EQ(cached[0].limits.max_load, 0.80);
  EXPECT_FALSE(cached[1].limits.max_current);
  EXPECT_EQ(cached[1].read_result.code, lerobot::ErrorCode::COMMUNICATION_TIMEOUT);
  EXPECT_EQ(cached[1].read_result.motor_id, 4U);
  EXPECT_TRUE(cached[2].read_result);
  EXPECT_FALSE(cached[2].limits.max_temperature);
  EXPECT_EQ(cached[2].limits.min_voltage, 4.5);
  EXPECT_FALSE(cached[2].limits.max_voltage);
  EXPECT_FALSE(cached[2].limits.max_current);
  EXPECT_EQ(cached[2].limits.max_load, 0.0);
  std::vector<int16_t> positions;
  ASSERT_TRUE(robot->readPositions(positions));
  EXPECT_EQ(positions, (std::vector<int16_t>{-1, -4, -7}));

  std::vector<lerobot::JointState> states;
  ASSERT_TRUE(robot->readStates(states));
  ASSERT_EQ(states.size(), positions.size());
  for (std::size_t i = 0; i < states.size(); ++i) {
    EXPECT_EQ(states[i].position, positions[i]);
    EXPECT_EQ(states[i].velocity, -3);
    EXPECT_EQ(states[i].current, 0x1234);
    EXPECT_EQ(states[i].temperature, 30.0);
    EXPECT_EQ(states[i].voltage, 12.1);
    EXPECT_EQ(states[i].load, -0.5);
  }

  const auto failure = robot->readStates(states);
  EXPECT_EQ(failure.code, lerobot::ErrorCode::COMMUNICATION_TIMEOUT);
  EXPECT_EQ(failure.motor_id, 4U);
  ASSERT_TRUE(failure.native_error);
  EXPECT_EQ(failure.native_error->source, "hiwonder_servo_driver");
  EXPECT_EQ(failure.native_error->name, "RESPONSE_TIMEOUT");
  EXPECT_EQ(failure.native_error->code, 2U);
  EXPECT_TRUE(states.empty());
  servo.join();
  EXPECT_TRUE(script_ok);
  robot->disconnect();
  EXPECT_TRUE(robot->protectionConfiguration().empty());
}

TEST(RobotWritesTest, PropagatesTorqueProtocolFailureAndBroadcastTransportFailure)
{
  int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(master, 0);
  const auto close_port = [](const int * fd) {
      if (*fd >= 0) {
        close(*fd);
      }
    };
  const std::unique_ptr<const int, decltype(close_port)> port(&master, close_port);
  ASSERT_EQ(grantpt(master), 0);
  ASSERT_EQ(unlockpt(master), 0);
  const char * slave = ptsname(master);
  ASSERT_NE(slave, nullptr);
  const int slave_fd = open(slave, O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(slave_fd, 0);
  const std::unique_ptr<const int, decltype(close_port)> slave_port(&slave_fd, close_port);

  hiwonder::LeRobot robot;
  auto config = makeConfig({1, 4, 7});
  config.port = slave;
  ASSERT_TRUE(robot.configure(config));
  const std::vector<ServoExchange> script{
    {{1, 2, 1}, {}}, {{4, 2, 1}, {}}, {{7, 2, 1}, {}},
    protectionRead(1), protectionRead(4), protectionRead(7),
    {{1, 5, 3, 0x2A, 100, 0}, {}},
    {{0xFE, 25, 0x83, 0x2A, 6, 1, 100, 0, 0, 0, 0, 0,
      4, 200, 0, 0, 0, 0, 0, 7, 44, 1, 0, 0, 0, 0}, {}, false},
    {{1, 4, 3, 0x28, 1}, {}}, {{4, 4, 3, 0x28, 1}, {}}, {{7, 4, 3, 0x28, 1}, {}},
    {{1, 4, 3, 0x28, 0}, {}}, {{4, 4, 3, 0x28, 0}, {}, true, 4}};
  bool script_ok = false;
  std::jthread servo([&]() {script_ok = runServoScript(master, script);});

  ASSERT_TRUE(robot.connect());
  EXPECT_TRUE(robot.writePosition(1, 100));
  EXPECT_TRUE(robot.writePositions({100, 200, 300}));
  EXPECT_TRUE(robot.setTorqueEnabled(true));
  const auto torque = robot.setTorqueEnabled(false);
  servo.join();
  ASSERT_TRUE(script_ok);
  EXPECT_EQ(torque.code, lerobot::ErrorCode::DEVICE_ERROR);
  EXPECT_EQ(torque.motor_id, 4U);
  ASSERT_TRUE(torque.native_error);
  EXPECT_EQ(torque.native_error->name, "SERVO_ERROR");
  EXPECT_EQ(torque.detail, "Servo reported status error 0x04.");

  ASSERT_EQ(close(master), 0);
  master = -1;
  const auto broadcast = robot.writePositions({100, 200, 300});
  EXPECT_EQ(broadcast.code, lerobot::ErrorCode::COMMUNICATION_ERROR);
  EXPECT_FALSE(broadcast.motor_id);
  ASSERT_TRUE(broadcast.native_error);
  EXPECT_EQ(broadcast.native_error->name, "SERIAL_IO_ERROR");
  EXPECT_NE(broadcast.detail.find("Failed to flush serial input:"), std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(
  Plugins,
  RobotPluginTest,
  ::testing::Values("hiwonder_lerobot_cpp/Robot"));

// Motor order must follow the configured IDs and must not be sorted.
TEST(RobotConfigurationTest, PreservesMotorOrder)
{
  const std::vector<uint8_t> ids{6, 2, 9, 1};

  hiwonder::LeRobot robot;
  ASSERT_TRUE(robot.configure(makeConfig(ids)));
  EXPECT_EQ(robot.motorCount(), ids.size());
  EXPECT_EQ(robot.motorIds(), ids);
}

// An unreachable port must fail to connect without hardware and without
// changing the configured motors.
TEST(RobotConfigurationTest, ConnectFailureKeepsConfiguration)
{
  hiwonder::LeRobot robot;
  ASSERT_TRUE(robot.configure(makeConfig({1, 2, 3})));

  const auto result = robot.connect();
  EXPECT_EQ(result.code, lerobot::ErrorCode::CONNECTION_FAILED);
  EXPECT_FALSE(result.motor_id);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->name, "PORT_OPEN_FAILED");
  EXPECT_FALSE(result.detail.empty());
  EXPECT_FALSE(robot.isConnected());
  EXPECT_EQ(robot.motorCount(), 3U);
  EXPECT_TRUE(robot.configure(makeConfig({4, 5})));
}

TEST(RobotConfigurationTest, SerialConfigurationFailureHasNoMotorId)
{
  hiwonder::LeRobot robot;
  auto config = makeConfig({17});
  config.port = "/dev/null";
  ASSERT_TRUE(robot.configure(config));

  const auto result = robot.connect();
  EXPECT_EQ(result.code, lerobot::ErrorCode::CONNECTION_FAILED);
  EXPECT_FALSE(result.motor_id);
  ASSERT_TRUE(result.native_error);
  EXPECT_EQ(result.native_error->name, "PORT_CONFIGURATION_FAILED");
  EXPECT_NE(result.detail.find("tcgetattr failed:"), std::string::npos);
  EXPECT_FALSE(robot.isConnected());
}
