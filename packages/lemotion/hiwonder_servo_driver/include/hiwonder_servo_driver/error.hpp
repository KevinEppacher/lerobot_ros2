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

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace hiwonder
{

enum class ErrorCode : uint8_t
{
  NONE = 0,
  UNKNOWN_ERROR,
  RESPONSE_TIMEOUT,
  PORT_OPEN_FAILED,
  PORT_CONFIGURATION_FAILED,
  SERIAL_DISCONNECTED,
  SERIAL_IO_ERROR,
  INVALID_HEADER,
  INCOMPLETE_RESPONSE,
  UNEXPECTED_SERVO_ID,
  INVALID_PACKET_LENGTH,
  INVALID_PARAMETER_COUNT,
  INVALID_CHECKSUM,
  SERVO_ERROR
};

[[nodiscard]] constexpr std::string_view errorCodeToString(ErrorCode code) noexcept
{
  switch (code) {
    case ErrorCode::NONE:
      return "NONE";
    case ErrorCode::UNKNOWN_ERROR:
      return "UNKNOWN_ERROR";
    case ErrorCode::RESPONSE_TIMEOUT:
      return "RESPONSE_TIMEOUT";
    case ErrorCode::PORT_OPEN_FAILED:
      return "PORT_OPEN_FAILED";
    case ErrorCode::PORT_CONFIGURATION_FAILED:
      return "PORT_CONFIGURATION_FAILED";
    case ErrorCode::SERIAL_DISCONNECTED:
      return "SERIAL_DISCONNECTED";
    case ErrorCode::SERIAL_IO_ERROR:
      return "SERIAL_IO_ERROR";
    case ErrorCode::INVALID_HEADER:
      return "INVALID_HEADER";
    case ErrorCode::INCOMPLETE_RESPONSE:
      return "INCOMPLETE_RESPONSE";
    case ErrorCode::UNEXPECTED_SERVO_ID:
      return "UNEXPECTED_SERVO_ID";
    case ErrorCode::INVALID_PACKET_LENGTH:
      return "INVALID_PACKET_LENGTH";
    case ErrorCode::INVALID_PARAMETER_COUNT:
      return "INVALID_PARAMETER_COUNT";
    case ErrorCode::INVALID_CHECKSUM:
      return "INVALID_CHECKSUM";
    case ErrorCode::SERVO_ERROR:
      return "SERVO_ERROR";
  }

  return "UNRECOGNIZED_ERROR";
}

struct Result
{
  ErrorCode code{ErrorCode::NONE};
  std::optional<uint8_t> servo_id{};
  std::string detail{};

  [[nodiscard]] bool success() const noexcept
  {
    return code == ErrorCode::NONE;
  }

  [[nodiscard]] explicit operator bool() const noexcept
  {
    return success();
  }
};

/// A failure reported by the serial transport.
class SerialError : public std::runtime_error
{
public:
  /**
   * @brief Constructs an exception for a classified serial transport failure.
   *
   * @param code Native error classification for the failure.
   * @param message Description of the failed operation, including OS error text when available.
   */
  SerialError(ErrorCode code, const std::string & message)
  : std::runtime_error(message), code_(code)
  {
  }

  /// @return The native error classification assigned by the serial transport.
  [[nodiscard]] ErrorCode code() const noexcept {return code_;}

private:
  ErrorCode code_;
};

}  // namespace hiwonder
