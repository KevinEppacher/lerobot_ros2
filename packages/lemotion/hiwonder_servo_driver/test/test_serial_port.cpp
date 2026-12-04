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
#include <stdlib.h>
#include <unistd.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "hiwonder_servo_driver/error.hpp"
#include "hiwonder_servo_driver/serial_port.hpp"

namespace
{

using hiwonder::ErrorCode;
using hiwonder::SerialError;
using hiwonder::SerialPort;

template<typename Operation>
void expectSerialError(Operation operation, ErrorCode code, std::string_view message)
{
  try {
    operation();
    FAIL() << "Expected SerialError";
  } catch (const SerialError & error) {
    EXPECT_EQ(error.code(), code);
    EXPECT_NE(std::string_view(error.what()).find(message), std::string_view::npos);
  }
}

class VirtualSerialTest : public testing::Test
{
protected:
  void SetUp() override
  {
    master_ = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    ASSERT_GE(master_, 0);
    ASSERT_EQ(grantpt(master_), 0);
    ASSERT_EQ(unlockpt(master_), 0);
    const char * slave = ptsname(master_);
    ASSERT_NE(slave, nullptr);
    path_ = slave;
  }

  void TearDown() override
  {
    if (master_ >= 0) {
      close(master_);
    }
  }

  int master_{-1};
  std::string path_;
};

TEST(SerialPortTest, MissingDeviceReportsOpenFailure)
{
  SerialPort serial("/dev/null/nonexistent");
  expectSerialError([&]() {serial.open();}, ErrorCode::PORT_OPEN_FAILED, "/dev/null/nonexistent");
  EXPECT_FALSE(serial.isOpen());
}

TEST(SerialPortTest, NonTerminalReportsConfigurationFailure)
{
  SerialPort serial("/dev/null");
  expectSerialError([&]() {serial.open();}, ErrorCode::PORT_CONFIGURATION_FAILED, "tcgetattr");
  EXPECT_FALSE(serial.isOpen());
}

TEST_F(VirtualSerialTest, UnsupportedBaudClosesDescriptor)
{
  SerialPort serial(path_, 12345);
  expectSerialError(
    [&]() {serial.open();}, ErrorCode::PORT_CONFIGURATION_FAILED, "Unsupported baud rate: 12345");
  EXPECT_FALSE(serial.isOpen());
}

TEST_F(VirtualSerialTest, HangupAndWriteFailureHaveDifferentClassifications)
{
  SerialPort serial(path_);
  ASSERT_NO_THROW(serial.open());
  ASSERT_EQ(close(master_), 0);
  master_ = -1;

  uint8_t byte{};
  expectSerialError(
    [&]() {serial.read(&byte, 1, 50);}, ErrorCode::SERIAL_DISCONNECTED, "disconnected");
  expectSerialError(
    [&]() {serial.write(&byte, 1);}, ErrorCode::SERIAL_IO_ERROR, "Serial write failed:");
}

}  // namespace
