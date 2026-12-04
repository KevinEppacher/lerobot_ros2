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

#include "hiwonder_servo_driver/hiwonder_bus.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string>

namespace hiwonder
{

namespace
{

/// @brief Formats a protocol byte as a two-digit hexadecimal value.
std::string hexByte(uint8_t value)
{
  std::array<char, 5> buffer{};
  std::snprintf(buffer.data(), buffer.size(), "0x%02X", static_cast<unsigned int>(value));
  return buffer.data();
}

/// @brief Reports a short read in a named portion of the response.
Result incompleteResponse(
  uint8_t id, const char * section, std::size_t expected,
  std::size_t received)
{
  return {ErrorCode::INCOMPLETE_RESPONSE, id,
    std::string("Incomplete response ") + section + ": expected " + std::to_string(expected) +
    " bytes, received " + std::to_string(received) + '.'};
}

}  // namespace

HiwonderBus::HiwonderBus(SerialPort & serial)
: serial_(serial)
{
}

uint8_t HiwonderBus::checksum(
  std::span<const uint8_t> data)
{
  uint16_t sum = 0;

  for (const uint8_t byte : data) {
    sum += byte;
  }

  return static_cast<uint8_t>(~sum & 0xFF);
}

std::size_t HiwonderBus::buildPacket(
  std::span<uint8_t> output,
  uint8_t id,
  uint8_t instruction,
  std::span<const uint8_t> parameters)
{
  if (parameters.size() > kMaxParameterCount) {
    return 0;
  }

  const std::size_t packet_size =
    kPacketOverhead + parameters.size();

  if (output.size() < packet_size) {
    return 0;
  }

  const std::size_t protocol_length = parameters.size() + 2;

  if (protocol_length > std::numeric_limits<uint8_t>::max()) {
    return 0;
  }

  const uint8_t length =
    static_cast<uint8_t>(protocol_length);

  output[0] = kHeader;
  output[1] = kHeader;
  output[2] = id;
  output[3] = length;
  output[4] = instruction;

  std::copy(
        parameters.begin(),
        parameters.end(),
        output.begin() + 5);

  output[5 + parameters.size()] = checksum(
        output.subspan(
            2,
            3 + parameters.size()));

  return packet_size;
}

ErrorCode HiwonderBus::receiveHeader(Deadline deadline)
{
  bool received_byte = false;
  bool first_header_received = false;

  while (std::chrono::steady_clock::now() < deadline) {
    uint8_t byte = 0;
    if (serial_.read(&byte, 1, 5) == 0) {
      continue;
    }

    received_byte = true;
    if (first_header_received && byte == kHeader) {
      return ErrorCode::NONE;
    }

    first_header_received = (byte == kHeader);
  }

  if (first_header_received) {
    return ErrorCode::INCOMPLETE_RESPONSE;
  }

  if (received_byte) {
    return ErrorCode::INVALID_HEADER;
  }

  return ErrorCode::RESPONSE_TIMEOUT;
}

std::size_t HiwonderBus::readExact(std::span<uint8_t> data, Deadline deadline)
{
  const auto expected = data.size();
  while (!data.empty() && std::chrono::steady_clock::now() < deadline) {
    data = data.subspan(serial_.read(data.data(), data.size(), 5));
  }
  return expected - data.size();
}

Result HiwonderBus::receivePayload(
  uint8_t id, uint8_t length, std::span<uint8_t> parameters, Deadline deadline)
{
  // Read ERROR + PARAMETERS + CHECKSUM.
  std::array<uint8_t, kPacketBufferSize> payload{};
  const auto received = readExact(std::span(payload).first(length), deadline);
  if (received != length) {
    return incompleteResponse(id, "payload", length, received);
  }

  std::array<uint8_t, kPacketBufferSize> checksum_data{id, length};
  std::copy_n(payload.begin(), length - 1, checksum_data.begin() + 2);
  const auto expected_checksum = checksum(std::span(checksum_data).first(length + 1));
  const auto received_checksum = payload[length - 1];
  if (received_checksum != expected_checksum) {
    return {ErrorCode::INVALID_CHECKSUM, id,
      "Expected checksum " + hexByte(expected_checksum) + ", received " +
      hexByte(received_checksum) + '.'};
  }
  if (payload[0] != 0) {
    return {ErrorCode::SERVO_ERROR, id, "Servo reported status error " + hexByte(payload[0]) + '.'};
  }

  std::copy_n(payload.begin() + 1, parameters.size(), parameters.begin());
  return {};
}

Result HiwonderBus::receiveStatusPacket(
  uint8_t expected_id, std::span<uint8_t> parameters, uint32_t timeout_ms)
{
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  const auto header_result = receiveHeader(deadline);
  if (header_result == ErrorCode::INVALID_HEADER) {
    return {header_result, expected_id, "Received data without a valid packet header."};
  }
  if (header_result == ErrorCode::INCOMPLETE_RESPONSE) {
    return incompleteResponse(expected_id, "header", 2, 1);
  }
  if (header_result != ErrorCode::NONE) {
    return {header_result, expected_id};
  }

  std::array<uint8_t, 2> header{};
  const auto received = readExact(header, deadline);
  if (received != header.size()) {
    return incompleteResponse(expected_id, "header", header.size(), received);
  }

  const auto [id, length] = header;
  if (id != expected_id) {
    return {ErrorCode::UNEXPECTED_SERVO_ID, expected_id,
      "Expected servo ID " + std::to_string(expected_id) + ", received " +
      std::to_string(id) + '.'};
  }
  if (length < 2) {
    return {ErrorCode::INVALID_PACKET_LENGTH, id,
      "Received invalid packet length: " + std::to_string(length) + '.'};
  }
  const auto parameter_count = static_cast<std::size_t>(length - 2);
  if (parameter_count != parameters.size()) {
    return {ErrorCode::INVALID_PARAMETER_COUNT, id,
      "Expected " + std::to_string(parameters.size()) + " parameters, received " +
      std::to_string(parameter_count) + '.'};
  }
  return receivePayload(id, length, parameters, deadline);
}

Result HiwonderBus::ping(uint8_t id)
{
  std::array<uint8_t, 8> packet{};
  const std::size_t packet_size = buildPacket(packet, id, kPingInstruction, {});
  if (packet_size == 0) {
    return {ErrorCode::UNKNOWN_ERROR, id};
  }

  try {
    serial_.flushInput();
    serial_.write(packet.data(), packet_size);
    return receiveStatusPacket(id, {}, 50);
  } catch (const SerialError & error) {
    return {error.code(), id, error.what()};
  } catch (const std::exception &) {
    return {ErrorCode::UNKNOWN_ERROR, id};
  }
}

Result HiwonderBus::read(
  uint8_t id, uint8_t address, std::span<uint8_t> data)
{
  if (data.empty() || data.size() > std::numeric_limits<uint8_t>::max()) {
    return {ErrorCode::UNKNOWN_ERROR, id};
  }

  const std::array<uint8_t, 2> parameters{address, static_cast<uint8_t>(data.size())};
  std::array<uint8_t, 16> packet{};
  const std::size_t packet_size = buildPacket(packet, id, kReadInstruction, parameters);
  if (packet_size == 0) {
    return {ErrorCode::UNKNOWN_ERROR, id};
  }

  try {
    serial_.flushInput();
    serial_.write(packet.data(), packet_size);
    return receiveStatusPacket(id, data, 50);
  } catch (const SerialError & error) {
    return {error.code(), id, error.what()};
  } catch (const std::runtime_error &) {
    return {ErrorCode::UNKNOWN_ERROR, id};
  }
}

Result HiwonderBus::readWord(uint8_t id, uint8_t address, uint16_t & value)
{
  std::array<uint8_t, 2> data{};
  const auto result = read(id, address, data);
  if (!result) {
    return result;
  }

  value = static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
  return {};
}

bool HiwonderBus::write(
  uint8_t id,
  uint8_t address,
  std::span<const uint8_t> data)
{
  if (data.empty()) {
    return false;
  }

  if (data.size() + 1 > kMaxParameterCount) {
    return false;
  }

  std::array<uint8_t, kMaxParameterCount> parameters{};

  parameters[0] = address;

  std::copy(
        data.begin(),
        data.end(),
        parameters.begin() + 1);

  const std::size_t parameter_count = data.size() + 1;

  std::array<uint8_t, kPacketBufferSize> packet{};

  const std::size_t packet_size = buildPacket(
        packet,
        id,
        kWriteInstruction,
        std::span<const uint8_t>(
            parameters.data(),
            parameter_count));

  if (packet_size == 0) {
    return false;
  }

  serial_.flushInput();
  serial_.write(packet.data(), packet_size);

  return receiveStatusPacket(
        id,
    {},
        50).success();
}

bool HiwonderBus::writeWord(
  uint8_t id,
  uint8_t address,
  uint16_t value)
{
  const std::array<uint8_t, 2> data{
    static_cast<uint8_t>(value & 0xFF),
    static_cast<uint8_t>((value >> 8) & 0xFF)
  };

  return write(
        id,
        address,
        data);
}

bool HiwonderBus::syncWrite(
  uint8_t address,
  uint8_t data_length,
  std::span<const uint8_t> ids,
  std::span<const uint8_t> data)
{
  if (
    data_length == 0 ||
    ids.empty() ||
    data.empty())
  {
    return false;
  }

    // Each servo must have exactly data_length bytes of data.
    //
    // Example:
    //   6 servos * 6 bytes per servo = 36 data bytes.
  const std::size_t expected_data_size =
    ids.size() * static_cast<std::size_t>(data_length);

  if (data.size() != expected_data_size) {
    return false;
  }

    // SYNC_WRITE parameters are encoded as:
    //
    //   [address] [data_length]
    //   [id_1] [data_1 ...]
    //   [id_2] [data_2 ...]
    //   ...
    //
    // The first 2 bytes contain address and data_length.
    // Each servo then requires 1 byte for its ID plus
    // data_length bytes of payload.
    //
    // Therefore:
    //   parameter_count = 2 + servo_count * (1 + data_length)
  const std::size_t parameter_count =
    2 +
    ids.size() *
    (1 + static_cast<std::size_t>(data_length));

    // The complete packet must fit into kPacketBufferSize.
    // kMaxParameterCount accounts for the packet overhead:
    //
    //   FF FF ID LENGTH INSTRUCTION PARAMETERS... CHECKSUM
    //
    // For a 256-byte packet buffer, 6 bytes are reserved for
    // the header, ID, length, instruction, and checksum, leaving
    // at most 250 bytes for parameters.
  if (parameter_count > kMaxParameterCount) {
    return false;
  }

  std::array<uint8_t, kMaxParameterCount> parameters{};

  std::size_t index = 0;

    // SYNC_WRITE parameter header.
  parameters[index++] = address;
  parameters[index++] = data_length;

    // Append one ID followed by data_length bytes for each servo.
  for (std::size_t i = 0; i < ids.size(); ++i) {
    parameters[index++] = ids[i];

    for (std::size_t j = 0; j < data_length; ++j) {
      parameters[index++] =
        data[i * data_length + j];
    }
  }

  std::array<uint8_t, kPacketBufferSize> packet{};

  const std::size_t packet_size = buildPacket(
        packet,
        kBroadcastId,
        kSyncWriteInstruction,
        std::span<const uint8_t>(
            parameters.data(),
            index));

  if (packet_size == 0) {
    return false;
  }

  serial_.flushInput();
  serial_.write(packet.data(), packet_size);

    // SYNC_WRITE uses the broadcast ID, so no status packet is returned.
  return true;
}

}  // namespace hiwonder
