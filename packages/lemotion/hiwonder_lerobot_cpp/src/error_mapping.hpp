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
#include <string>

#include "hiwonder_servo_driver/error.hpp"
#include "lerobot_cpp/error.hpp"

namespace hiwonder::detail
{

[[nodiscard]] constexpr lerobot::ErrorCode mapErrorCode(ErrorCode code) noexcept
{
  switch (code) {
    case ErrorCode::NONE:
      return lerobot::ErrorCode::NONE;
    case ErrorCode::UNKNOWN_ERROR:
      return lerobot::ErrorCode::UNKNOWN_ERROR;
    case ErrorCode::RESPONSE_TIMEOUT:
      return lerobot::ErrorCode::COMMUNICATION_TIMEOUT;
    case ErrorCode::PORT_OPEN_FAILED:
    case ErrorCode::PORT_CONFIGURATION_FAILED:
      return lerobot::ErrorCode::CONNECTION_FAILED;
    case ErrorCode::SERIAL_DISCONNECTED:
      return lerobot::ErrorCode::CONNECTION_LOST;
    case ErrorCode::SERIAL_IO_ERROR:
    case ErrorCode::INVALID_HEADER:
    case ErrorCode::INCOMPLETE_RESPONSE:
    case ErrorCode::UNEXPECTED_SERVO_ID:
    case ErrorCode::INVALID_PACKET_LENGTH:
    case ErrorCode::INVALID_PARAMETER_COUNT:
    case ErrorCode::INVALID_CHECKSUM:
      return lerobot::ErrorCode::COMMUNICATION_ERROR;
    case ErrorCode::SERVO_ERROR:
      return lerobot::ErrorCode::DEVICE_ERROR;
  }

  return lerobot::ErrorCode::UNKNOWN_ERROR;
}

[[nodiscard]] inline lerobot::Result mapError(const Result & result)
{
  if (result.success()) {
    return {};
  }

  return {
    mapErrorCode(result.code),
    result.servo_id,
    lerobot::NativeError{
      "hiwonder_servo_driver", static_cast<uint32_t>(result.code),
      std::string(errorCodeToString(result.code))},
    result.detail};
}

}  // namespace hiwonder::detail
