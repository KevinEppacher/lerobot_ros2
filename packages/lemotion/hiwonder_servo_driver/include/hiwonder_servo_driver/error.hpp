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
#include <string_view>

namespace hiwonder
{

enum class ErrorCode : uint8_t
{
  NONE = 0,
  UNKNOWN_ERROR,
  RESPONSE_TIMEOUT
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
  }

  return "UNRECOGNIZED_ERROR";
}

struct Result
{
  ErrorCode code{ErrorCode::NONE};
  std::optional<uint8_t> servo_id;

  [[nodiscard]] bool success() const noexcept
  {
    return code == ErrorCode::NONE;
  }

  [[nodiscard]] explicit operator bool() const noexcept
  {
    return success();
  }
};

}  // namespace hiwonder
