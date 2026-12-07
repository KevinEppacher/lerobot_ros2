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

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "hiwonder_servo_driver/error.hpp"
#include "hiwonder_servo_driver/hiwonder_bus.hpp"
#include "hiwonder_servo_driver/motor.hpp"
#include "hiwonder_servo_driver/serial_port.hpp"
#include "hiwonder_servo_driver/servo.hpp"

namespace
{

using hiwonder::ErrorCode;
using hiwonder::errorCodeToString;

static_assert(static_cast<uint8_t>(ErrorCode::NONE) == 0);
static_assert(static_cast<uint8_t>(ErrorCode::UNKNOWN_ERROR) == 1);
static_assert(static_cast<uint8_t>(ErrorCode::RESPONSE_TIMEOUT) == 2);
static_assert(errorCodeToString(ErrorCode::NONE) == "NONE");
static_assert(errorCodeToString(ErrorCode::UNKNOWN_ERROR) == "UNKNOWN_ERROR");
static_assert(errorCodeToString(ErrorCode::RESPONSE_TIMEOUT) == "RESPONSE_TIMEOUT");
static_assert(errorCodeToString(static_cast<ErrorCode>(255)) == "UNRECOGNIZED_ERROR");

static_assert(static_cast<uint8_t>(ErrorCode::PORT_OPEN_FAILED) == 3);
static_assert(static_cast<uint8_t>(ErrorCode::PORT_CONFIGURATION_FAILED) == 4);
static_assert(static_cast<uint8_t>(ErrorCode::SERIAL_DISCONNECTED) == 5);
static_assert(static_cast<uint8_t>(ErrorCode::SERIAL_IO_ERROR) == 6);
static_assert(errorCodeToString(ErrorCode::PORT_OPEN_FAILED) == "PORT_OPEN_FAILED");
static_assert(
  errorCodeToString(ErrorCode::PORT_CONFIGURATION_FAILED) == "PORT_CONFIGURATION_FAILED");
static_assert(errorCodeToString(ErrorCode::SERIAL_DISCONNECTED) == "SERIAL_DISCONNECTED");
static_assert(errorCodeToString(ErrorCode::SERIAL_IO_ERROR) == "SERIAL_IO_ERROR");

class FakeSerialPort : public hiwonder::SerialPort
{
public:
  FakeSerialPort()
  : SerialPort("/dev/null")
  {
  }

  std::vector<std::vector<uint8_t>> writes;

  void flushInput() override
  {
    ++flush_count_;
  }

  void write(
    const uint8_t * data,
    std::size_t size) override
  {
    if (write_error) {
      throw hiwonder::SerialError(*write_error, "Serial write failed: Input/output error");
    }
    if (fail_write) {
      throw std::runtime_error("Serial write failed");
    }
    written_data_.assign(
            data,
            data + size);
    writes.push_back(written_data_);
  }

  std::size_t read(
    uint8_t * data,
    std::size_t size,
    uint32_t) override
  {
    if (read_error) {
      throw hiwonder::SerialError(*read_error, "Transport failed.");
    }
    if (fail_read) {
      throw std::runtime_error("Serial device disconnected");
    }
    const std::size_t remaining =
      read_data_.size() - read_index_;

    const std::size_t bytes_to_read =
      std::min(size, remaining);

    std::copy_n(
            read_data_.begin() +
            static_cast<std::ptrdiff_t>(read_index_),
            bytes_to_read,
            data);

    read_index_ += bytes_to_read;

    return bytes_to_read;
  }

  void setReadData(
    const std::vector<uint8_t> & data)
  {
    read_data_ = data;
    read_index_ = 0;
  }

  [[nodiscard]] const std::vector<uint8_t> & writtenData() const
  {
    return written_data_;
  }

  [[nodiscard]] std::size_t flushCount() const
  {
    return flush_count_;
  }

  bool fail_write{false};
  std::optional<ErrorCode> write_error{};
  bool fail_read{false};
  std::optional<ErrorCode> read_error{};

private:
  std::vector<uint8_t> written_data_;
  std::vector<uint8_t> read_data_;

  std::size_t read_index_{0};
  std::size_t flush_count_{0};
};

TEST(HiwonderBusTest, PingTimeoutPreservesServoId)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  const auto result = bus.ping(7);
  EXPECT_EQ(result.code, hiwonder::ErrorCode::RESPONSE_TIMEOUT);
  EXPECT_EQ(result.servo_id, 7);
}

TEST(HiwonderBusTest, PingDistinguishesInvalidHeaderFromSilence)
{
  FakeSerialPort serial;
  serial.setReadData({0x11, 0xFF, 0x12});
  hiwonder::HiwonderBus bus(serial);
  const auto result = bus.ping(7);
  EXPECT_EQ(result.code, ErrorCode::INVALID_HEADER);
  EXPECT_EQ(result.servo_id, 7);
  EXPECT_EQ(result.detail, "Received data without a valid packet header.");
}

TEST(HiwonderBusTest, PingReportsTrailingHeaderByteAsIncomplete)
{
  FakeSerialPort serial;
  serial.setReadData({0x11, 0xFF, 0x12, 0xFF});
  hiwonder::HiwonderBus bus(serial);
  const auto result = bus.ping(7);
  EXPECT_EQ(result.code, ErrorCode::INCOMPLETE_RESPONSE);
  EXPECT_EQ(result.servo_id, 7);
  EXPECT_EQ(result.detail, "Incomplete response header: expected 2 bytes, received 1.");
}

TEST(HiwonderBusTest, PingReportsIncompleteHeaderFields)
{
  FakeSerialPort serial;
  serial.setReadData({0xFF, 0xFF, 0x07});
  hiwonder::HiwonderBus bus(serial);
  const auto result = bus.ping(7);
  EXPECT_EQ(result.code, ErrorCode::INCOMPLETE_RESPONSE);
  EXPECT_EQ(result.servo_id, 7);
  EXPECT_EQ(result.detail, "Incomplete response header: expected 2 bytes, received 1.");
}

TEST(HiwonderBusTest, PingDistinguishesLengthAndParameterCount)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  serial.setReadData({0xFF, 0xFF, 7, 1});
  const auto invalid_length = bus.ping(7);
  EXPECT_EQ(invalid_length.code, ErrorCode::INVALID_PACKET_LENGTH);
  EXPECT_EQ(invalid_length.servo_id, 7);
  EXPECT_EQ(invalid_length.detail, "Received invalid packet length: 1.");

  serial.setReadData({0xFF, 0xFF, 7, 3});
  const auto invalid_count = bus.ping(7);
  EXPECT_EQ(invalid_count.code, ErrorCode::INVALID_PARAMETER_COUNT);
  EXPECT_EQ(invalid_count.servo_id, 7);
  EXPECT_EQ(invalid_count.detail, "Expected 0 parameters, received 1.");
}

TEST(HiwonderBusTest, PingTransportFailuresAreUnknown)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  serial.fail_write = true;
  EXPECT_EQ(bus.ping(7).code, hiwonder::ErrorCode::UNKNOWN_ERROR);

  serial.fail_write = false;
  serial.fail_read = true;
  const auto result = bus.ping(7);
  EXPECT_EQ(result.code, hiwonder::ErrorCode::UNKNOWN_ERROR);
  EXPECT_EQ(result.servo_id, 7);

  hiwonder::SerialPort closed_port("/dev/null");
  hiwonder::HiwonderBus closed_bus(closed_port);
  EXPECT_EQ(closed_bus.ping(7).code, ErrorCode::SERIAL_IO_ERROR);
}

TEST(HiwonderBusTest, PingWritesCorrectPacket)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    // Valid status packet for servo ID 1:
    // FF FF ID LENGTH ERROR CHECKSUM
    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x02,
      0x00,
      0xFC
    });

    ASSERT_EQ(bus.ping(0x01).code, hiwonder::ErrorCode::NONE);

    const std::vector<uint8_t> expected{
    0xFF,
    0xFF,
    0x01,
    0x02,
    0x01,
    0xFB
    };

    EXPECT_EQ(
        serial.writtenData(),
        expected);

    EXPECT_EQ(
        serial.flushCount(),
        1U);
}

TEST(HiwonderBusTest, PingFailsForWrongServoId)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    // Valid status packet, but returned by servo ID 2.
    serial.setReadData({
      0xFF,
      0xFF,
      0x02,
      0x02,
      0x00,
      0xFB
    });

    const auto result = bus.ping(0x01);
    EXPECT_EQ(result.code, ErrorCode::UNEXPECTED_SERVO_ID);
    EXPECT_EQ(result.servo_id, 1);
    EXPECT_EQ(result.detail, "Expected servo ID 1, received 2.");
}

TEST(HiwonderBusTest, PingFailsForInvalidChecksum)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x02,
      0x00,
      0x00
    });

    const auto result = bus.ping(0x01);
    EXPECT_EQ(result.code, ErrorCode::INVALID_CHECKSUM);
    EXPECT_EQ(result.servo_id, 1);
    EXPECT_EQ(result.detail, "Expected checksum 0xFC, received 0x00.");
}

TEST(HiwonderBusTest, PingFailsForServoError)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    // ID + LENGTH + ERROR = 0x01 + 0x02 + 0x01
    // Checksum = 0xFB
    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x02,
      0x01,
      0xFB
    });

    const auto result = bus.ping(0x01);
    EXPECT_EQ(result.code, ErrorCode::SERVO_ERROR);
    EXPECT_EQ(result.servo_id, 1);
    EXPECT_EQ(result.detail, "Servo reported status error 0x01.");
}

TEST(HiwonderBusTest, ReadReturnsServoData)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    // Status packet:
    // ID         = 1
    // LENGTH     = 4
    // ERROR      = 0
    // PARAMETERS = 0xE9 0x07
    //
    // 0x07E9 = 2025
    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x04,
      0x00,
      0xE9,
      0x07,
      0x0A
    });

    std::array<uint8_t, 2> data{};

    ASSERT_EQ(bus.read(0x01, 0x38, data).code, ErrorCode::NONE);

    EXPECT_EQ(data[0], 0xE9);
    EXPECT_EQ(data[1], 0x07);

    const std::vector<uint8_t> expected{
    0xFF,
    0xFF,
    0x01,
    0x04,
    0x02,
    0x38,
    0x02,
    0xBE
    };

    EXPECT_EQ(
        serial.writtenData(),
        expected);
}

TEST(HiwonderBusTest, ReadWordDecodesLittleEndian)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x04,
      0x00,
      0xE9,
      0x07,
      0x0A
    });

    uint16_t value = 0;

    ASSERT_EQ(bus.readWord(0x01, 0x38, value).code, ErrorCode::NONE);

    EXPECT_EQ(value, 2025);
}

TEST(HiwonderBusTest, ReadRejectsEmptyBuffer)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    std::span<uint8_t> data{};

    EXPECT_EQ(bus.read(0x01, 0x38, data).code, ErrorCode::UNKNOWN_ERROR);

    EXPECT_TRUE(
        serial.writtenData().empty());
}

TEST(HiwonderBusTest, ReadTimeoutPreservesServoIdAndWord)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  uint16_t value = 42;

  const auto result = bus.readWord(7, 0x38, value);
  EXPECT_EQ(result.code, ErrorCode::RESPONSE_TIMEOUT);
  EXPECT_EQ(result.servo_id, 7);
  EXPECT_EQ(value, 42);
  EXPECT_EQ(serial.flushCount(), 1U);
}

TEST(HiwonderBusTest, ReadRejectsBadChecksumAndIncompleteResponse)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  std::array<uint8_t, 1> data{42};

  serial.setReadData({0xFF, 0xFF, 7, 3, 0, 1, 0});
  EXPECT_EQ(bus.read(7, 0x38, data).code, ErrorCode::INVALID_CHECKSUM);
  serial.setReadData({0xFF, 0xFF, 7, 3, 0});
  const auto result = bus.read(7, 0x38, data);
  EXPECT_EQ(result.code, ErrorCode::INCOMPLETE_RESPONSE);
  EXPECT_EQ(result.servo_id, 7);
  EXPECT_EQ(result.detail, "Incomplete response payload: expected 3 bytes, received 1.");
  EXPECT_EQ(data.front(), 42);
}

TEST(HiwonderBusTest, PingAndReadPreserveTypedTransportErrors)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  std::array<uint8_t, 1> data{};

  serial.read_error = ErrorCode::SERIAL_DISCONNECTED;
  const auto ping = bus.ping(7);
  EXPECT_EQ(ping.code, ErrorCode::SERIAL_DISCONNECTED);
  EXPECT_EQ(ping.servo_id, 7);
  EXPECT_EQ(ping.detail, "Transport failed.");

  serial.read_error = ErrorCode::SERIAL_IO_ERROR;
  const auto read = bus.read(9, 0x38, data);
  EXPECT_EQ(read.code, ErrorCode::SERIAL_IO_ERROR);
  EXPECT_EQ(read.servo_id, 9);
  EXPECT_EQ(read.detail, "Transport failed.");
}

TEST(HiwonderBusTest, ReadTransportExceptionsPreserveServoId)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  std::array<uint8_t, 1> data{};

  serial.fail_write = true;
  const auto write_failure = bus.read(7, 0x38, data);
  EXPECT_EQ(write_failure.code, ErrorCode::UNKNOWN_ERROR);
  EXPECT_EQ(write_failure.servo_id, 7);

  serial.fail_write = false;
  serial.fail_read = true;
  const auto read_failure = bus.read(7, 0x38, data);
  EXPECT_EQ(read_failure.code, ErrorCode::UNKNOWN_ERROR);
  EXPECT_EQ(read_failure.servo_id, 7);
}

TEST(HiwonderBusTest, MotorReadsAndDecodesOneFeedbackBlock)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);
    hiwonder::Motor motor(1, bus);
    hiwonder::MotorState state{};
    serial.setReadData({
      0xFF, 0xFF, 1, 17, 0, 20, 0x80, 3, 0x80, 0xF4, 5, 121, 30,
      0, 0, 0, 0xAB, 0xCD, 0x34, 0x92, 0x08});

    ASSERT_TRUE(motor.readState(state));
    EXPECT_EQ(state.position, -20);
    EXPECT_EQ(state.velocity, -3);
    EXPECT_EQ(state.current, 0x9234);
    EXPECT_EQ(state.load, -500);
    EXPECT_EQ(state.voltage, 121);
    EXPECT_EQ(state.temperature, 30);
    EXPECT_EQ(serial.flushCount(), 1U);
    EXPECT_EQ(serial.writtenData(), (std::vector<uint8_t>{0xFF, 0xFF, 1, 4, 2, 0x38, 15, 0xB1}));
}

TEST(HiwonderBusTest, MotorFeedbackFailureLeavesStateUnchanged)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);
    hiwonder::Motor motor(9, bus);
    hiwonder::MotorState state{4, 5, 6, 7, 8, 9};
    serial.setReadData({0xFF, 0xFF, 9, 17, 0, 20});

    const auto result = motor.readState(state);
    EXPECT_EQ(result.code, ErrorCode::INCOMPLETE_RESPONSE);
    EXPECT_EQ(result.servo_id, 9);
    EXPECT_EQ(state.position, 4);
    EXPECT_EQ(state.velocity, 5);
    EXPECT_EQ(state.current, 6);
    EXPECT_EQ(state.load, 7);
    EXPECT_EQ(state.voltage, 8);
    EXPECT_EQ(state.temperature, 9);
    EXPECT_EQ(serial.flushCount(), 1U);
}

TEST(HiwonderBusTest, WritePreservesStatusPacketFailures)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  const auto timeout = bus.writeWord(7, 0x2A, 100);
  EXPECT_EQ(timeout.code, ErrorCode::RESPONSE_TIMEOUT);
  EXPECT_EQ(timeout.servo_id, 7);

  serial.setReadData({0xFF, 0xFF, 7, 2, 4, 0});
  const auto checksum = bus.writeWord(7, 0x2A, 100);
  EXPECT_EQ(checksum.code, ErrorCode::INVALID_CHECKSUM);
  EXPECT_EQ(checksum.servo_id, 7);
  EXPECT_EQ(checksum.detail, "Expected checksum 0xF2, received 0x00.");

  serial.setReadData({0xFF, 0xFF, 7, 2, 4, 0xF2});
  const auto status = bus.writeWord(7, 0x2A, 100);
  EXPECT_EQ(status.code, ErrorCode::SERVO_ERROR);
  EXPECT_EQ(status.servo_id, 7);
  EXPECT_EQ(status.detail, "Servo reported status error 0x04.");
}

void appendProtectionReply(
  std::vector<uint8_t> & stream, uint8_t status, std::span<const uint8_t> data = {})
{
  const auto start = stream.size();
  stream.insert(stream.end(), {0xFF, 0xFF, 7, static_cast<uint8_t>(data.size() + 2), status});
  stream.insert(stream.end(), data.begin(), data.end());
  stream.push_back(hiwonder::HiwonderBus::checksum(std::span(stream).subspan(start + 2)));
}

TEST(HiwonderBusTest, ReadsProtectionConfigurationWithDocumentedUnits)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  hiwonder::Servo servo(bus, 7);
  std::array<uint8_t, 26> data{};
  data[0] = 70;
  data[1] = 140;
  data[2] = 45;
  data[6] = 0x3F;
  data[15] = 0xB8;
  data[16] = 0x0B;
  data[21] = 20;
  data[22] = 200;
  data[23] = 80;
  data[25] = 150;
  std::vector<uint8_t> replies;
  appendProtectionReply(replies, 0, data);
  serial.setReadData(replies);

  hiwonder::ProtectionConfiguration configuration;
  ASSERT_TRUE(servo.readProtectionConfiguration(configuration));
  EXPECT_EQ(configuration.mask, 0x3F);
  EXPECT_EQ(configuration.max_temperature, 70);
  EXPECT_DOUBLE_EQ(configuration.min_voltage, 4.5);
  EXPECT_DOUBLE_EQ(configuration.max_voltage, 14.0);
  EXPECT_DOUBLE_EQ(configuration.max_current, 3.0);
  EXPECT_DOUBLE_EQ(configuration.current_delay, 1.5);
  EXPECT_EQ(configuration.overload_threshold_percent, 80);
  EXPECT_DOUBLE_EQ(configuration.overload_delay, 2.0);
  EXPECT_EQ(configuration.overload_output_percent, 20);
  EXPECT_EQ(servo.readProtectionConfiguration(configuration).code, ErrorCode::RESPONSE_TIMEOUT);
  EXPECT_EQ(configuration.mask, 0x3F);
}

TEST(HiwonderBusTest, ProtectionChangesPreserveBitsAndRelockBeforeVerification)
{
  for (const bool enabled : {false, true}) {
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);
    hiwonder::Servo servo(bus, 7);
    const std::array<uint8_t, 1> before{static_cast<uint8_t>(enabled ? 0x81 : 0xBD)};
    const std::array<uint8_t, 1> after{static_cast<uint8_t>(enabled ? 0xAD : 0x91)};
    const std::array<uint8_t, 1> torque_off{0};
    std::vector<uint8_t> replies;
    appendProtectionReply(replies, 0, before);
    appendProtectionReply(replies, 0, torque_off);
    for (int i = 0; i < 3; ++i) {
      appendProtectionReply(replies, 0);
    }
    appendProtectionReply(replies, 0, after);
    serial.setReadData(replies);

    ASSERT_TRUE(servo.setProtection(0x2C, enabled));
    ASSERT_EQ(serial.writes.size(), 6U);
    EXPECT_EQ(serial.writes[2][5], 0x37);
    EXPECT_EQ(serial.writes[2][6], 0);
    EXPECT_EQ(serial.writes[3][5], 0x13);
    EXPECT_EQ(serial.writes[3][6], after[0]);
    EXPECT_EQ(serial.writes[4][5], 0x37);
    EXPECT_EQ(serial.writes[4][6], 1);
    EXPECT_EQ(serial.writes[5][4], 2);
    EXPECT_EQ(serial.writes[5][5], 0x13);
  }
}

TEST(HiwonderBusTest, ProtectionRejectsUnsafeTorqueAndSkipsUnchangedMasks)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  hiwonder::Servo servo(bus, 7);
  const std::array<uint8_t, 1> mask{1};
  std::vector<uint8_t> replies;
  appendProtectionReply(replies, 0, mask);
  serial.setReadData(replies);
  EXPECT_TRUE(servo.setProtection(1, true));
  EXPECT_EQ(serial.writes.size(), 1U);

  serial.setReadData(replies);
  EXPECT_EQ(servo.setProtection(1, false).code, ErrorCode::RESPONSE_TIMEOUT);
  appendProtectionReply(replies, 0, mask);
  serial.setReadData(replies);
  EXPECT_EQ(servo.setProtection(1, false).code, ErrorCode::UNKNOWN_ERROR);
  for (const auto & request : serial.writes) {
    EXPECT_EQ(request[4], 2);
  }
}

TEST(HiwonderBusTest, ProtectionPreservesWriteRelockAndVerificationFailures)
{
  for (const bool fail_write : {false, true}) {
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);
    hiwonder::Servo servo(bus, 7);
    const std::array<uint8_t, 1> zero{0};
    std::vector<uint8_t> replies;
    appendProtectionReply(replies, 0, zero);
    appendProtectionReply(replies, 0, zero);
    appendProtectionReply(replies, 0);
    appendProtectionReply(replies, fail_write ? 4 : 0);
    appendProtectionReply(replies, fail_write ? 2 : 0);
    if (!fail_write) {
      appendProtectionReply(replies, 0, zero);
    }
    serial.setReadData(replies);

    const auto result = servo.setProtection(1, true);
    EXPECT_EQ(result.servo_id, 7);
    ASSERT_GE(serial.writes.size(), 5U);
    EXPECT_EQ(serial.writes[4][5], 0x37);
    EXPECT_EQ(serial.writes[4][6], 1);
    if (fail_write) {
      EXPECT_EQ(result.code, ErrorCode::SERVO_ERROR);
      EXPECT_NE(result.detail.find("0x04"), std::string::npos);
      EXPECT_NE(result.detail.find("NVS relock failed"), std::string::npos);
      EXPECT_NE(result.detail.find("0x02"), std::string::npos);
    } else {
      EXPECT_EQ(result.code, ErrorCode::UNKNOWN_ERROR);
      EXPECT_NE(result.detail.find("verification mismatch"), std::string::npos);
    }
  }
}

TEST(HiwonderBusTest, ServoTorquePreservesProtocolAndTransportFailures)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  hiwonder::Servo servo(bus, 7);
  serial.setReadData({0xFF, 0xFF, 7, 2, 4, 0xF2});

  const auto status = servo.setTorqueEnabled(true);
  EXPECT_EQ(status.code, ErrorCode::SERVO_ERROR);
  EXPECT_EQ(status.servo_id, 7);
  EXPECT_EQ(status.detail, "Servo reported status error 0x04.");

  serial.write_error = ErrorCode::SERIAL_IO_ERROR;
  const auto transport = servo.setTorqueEnabled(false);
  EXPECT_EQ(transport.code, ErrorCode::SERIAL_IO_ERROR);
  EXPECT_EQ(transport.servo_id, 7);
  EXPECT_EQ(transport.detail, "Serial write failed: Input/output error");
}

TEST(HiwonderBusTest, WriteTransportFailureAttributesOnlyIndividualWrites)
{
  FakeSerialPort serial;
  hiwonder::HiwonderBus bus(serial);
  serial.write_error = ErrorCode::SERIAL_IO_ERROR;
  const auto individual = bus.writeWord(7, 0x2A, 100);
  EXPECT_EQ(individual.code, ErrorCode::SERIAL_IO_ERROR);
  EXPECT_EQ(individual.servo_id, 7);
  EXPECT_EQ(individual.detail, "Serial write failed: Input/output error");

  const std::array<uint8_t, 1> ids{7};
  const std::array<uint8_t, 2> data{100, 0};
  const auto broadcast = bus.syncWrite(0x2A, 2, ids, data);
  EXPECT_EQ(broadcast.code, ErrorCode::SERIAL_IO_ERROR);
  EXPECT_FALSE(broadcast.servo_id);
  EXPECT_EQ(broadcast.detail, individual.detail);
}

TEST(HiwonderBusTest, WriteCreatesCorrectPacket)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    // Empty successful status packet from servo ID 1.
    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x02,
      0x00,
      0xFC
    });

    const std::array<uint8_t, 1> data{
    0x01
    };

    ASSERT_TRUE(
        bus.write(
            0x01,
            0x28,
            data));

    // WRITE:
    // ID          = 0x01
    // LENGTH      = 0x04
    // INSTRUCTION = 0x03
    // ADDRESS     = 0x28
    // DATA        = 0x01
    //
    // Checksum = ~(01 + 04 + 03 + 28 + 01) = 0xCE
    const std::vector<uint8_t> expected{
    0xFF,
    0xFF,
    0x01,
    0x04,
    0x03,
    0x28,
    0x01,
    0xCE
    };

    EXPECT_EQ(
        serial.writtenData(),
        expected);
}

TEST(HiwonderBusTest, WriteWordEncodesLittleEndian)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    serial.setReadData({
      0xFF,
      0xFF,
      0x01,
      0x02,
      0x00,
      0xFC
    });

    ASSERT_TRUE(
        bus.writeWord(
            0x01,
            0x2A,
            0x1234));

    const std::vector<uint8_t> expected{
    0xFF,
    0xFF,
    0x01,
    0x05,
    0x03,
    0x2A,
    0x34,
    0x12,
    0x86
    };

    EXPECT_EQ(
        serial.writtenData(),
        expected);
}

TEST(HiwonderBusTest, SyncWriteCreatesCorrectBroadcastPacket)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    const std::array<uint8_t, 2> ids{
    0x01,
    0x02
    };

    const std::array<uint8_t, 4> data{
    0xE8,
    0x03,
    0xD0,
    0x07
    };

    ASSERT_TRUE(
        bus.syncWrite(
            0x2A,
            2,
            ids,
            data));

    // SYNC_WRITE packet:
    //
    // FF FF FE 0A 83 2A 02 01 E8 03 02 D0 07 83
    //
    // FE       Broadcast ID
    // 0A       Protocol length
    // 83       SYNC_WRITE instruction
    // 2A       Start address
    // 02       Two data bytes per servo
    // 01       First servo ID
    // E8 03    First servo data
    // 02       Second servo ID
    // D0 07    Second servo data
    // 83       Checksum
    const std::vector<uint8_t> expected{
    0xFF,
    0xFF,
    0xFE,
    0x0A,
    0x83,
    0x2A,
    0x02,
    0x01,
    0xE8,
    0x03,
    0x02,
    0xD0,
    0x07,
    0x83
    };

    EXPECT_EQ(
        serial.writtenData(),
        expected);
}

TEST(HiwonderBusTest, SyncWriteRejectsMismatchedDataSize)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    const std::array<uint8_t, 2> ids{
    0x01,
    0x02
    };

    // Two servos with two bytes each would require four bytes.
    const std::array<uint8_t, 3> data{
    0x01,
    0x02,
    0x03
    };

    EXPECT_FALSE(
        bus.syncWrite(
            0x2A,
            2,
            ids,
            data));

    EXPECT_TRUE(
        serial.writtenData().empty());
}

TEST(HiwonderBusTest, SyncWriteRejectsZeroDataLength)
{
    FakeSerialPort serial;
    hiwonder::HiwonderBus bus(serial);

    const std::array<uint8_t, 1> ids{
    0x01
    };

    const std::array<uint8_t, 1> data{
    0x00
    };

    EXPECT_FALSE(
        bus.syncWrite(
            0x2A,
            0,
            ids,
            data));

    EXPECT_TRUE(
        serial.writtenData().empty());
}

}  // namespace
