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

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lerobot
{

enum class ErrorCode : uint8_t
{
    NONE = 0,
    UNKNOWN_ERROR,
    COMMUNICATION_TIMEOUT,
    CONNECTION_FAILED,
    CONNECTION_LOST,
    COMMUNICATION_ERROR,
    DEVICE_ERROR,
    COUNT  ///< Keep last. Counts operational error codes for registry validation.
};

struct ErrorMetadata
{
    // Empty only for fallback metadata, whose lookup key may be any unrecognized value.
    std::optional<ErrorCode> code;
    std::string_view name;
    std::string_view description;
    std::string_view troubleshooting;
};

namespace detail
{

inline constexpr std::array kErrorRegistry{
    ErrorMetadata{ErrorCode::NONE, "NONE", "Operation successful.", ""},
    ErrorMetadata{
        ErrorCode::UNKNOWN_ERROR, "UNKNOWN_ERROR",
        "An unclassified hardware error occurred.",
        "Check the hardware connection and communication settings."},
    ErrorMetadata{
        ErrorCode::COMMUNICATION_TIMEOUT, "COMMUNICATION_TIMEOUT",
        "The hardware did not respond within the expected time.",
        "Check hardware power, communication wiring, and the configured device ID."},
    ErrorMetadata{
        ErrorCode::CONNECTION_FAILED, "CONNECTION_FAILED",
        "The hardware connection could not be established.",
        "Check the configured communication interface, access permissions, and connection "
        "settings."},
    ErrorMetadata{
        ErrorCode::CONNECTION_LOST, "CONNECTION_LOST",
        "The hardware connection was lost.",
        "Check the communication interface and physical connection."},
    ErrorMetadata{
        ErrorCode::COMMUNICATION_ERROR, "COMMUNICATION_ERROR",
        "An error occurred during hardware communication.",
        "Check the communication interface and hardware communication settings."},
    ErrorMetadata{
        ErrorCode::DEVICE_ERROR, "DEVICE_ERROR",
        "The hardware reported an internal device error.",
        "Inspect the native device error information and hardware condition."}
};

inline constexpr ErrorMetadata kUnrecognizedErrorMetadata{
    std::nullopt, "UNRECOGNIZED_ERROR", "An unrecognized hardware error occurred.",
    "Inspect the native error information and hardware configuration."};

constexpr bool isErrorRegistryValid() noexcept
{
    if (kErrorRegistry.size() != static_cast<std::size_t>(ErrorCode::COUNT)) {
        return false;
    }

    for (std::size_t i = 0; i < kErrorRegistry.size(); ++i) {
        const auto & entry = kErrorRegistry[i];
        if (!entry.code || static_cast<std::size_t>(*entry.code) != i ||
            entry.name.empty() || entry.description.empty())
        {
            return false;
        }
    }
    return true;
}

static_assert(isErrorRegistryValid());

}  // namespace detail

[[nodiscard]] constexpr const ErrorMetadata & getErrorMetadata(ErrorCode code) noexcept
{
    const auto index = static_cast<std::size_t>(code);
    if (index < detail::kErrorRegistry.size()) {
        return detail::kErrorRegistry[index];
    }
    return detail::kUnrecognizedErrorMetadata;
}

[[nodiscard]] constexpr std::string_view errorCodeToString(ErrorCode code) noexcept
{
    return getErrorMetadata(code).name;
}

struct NativeError
{
    std::string source;
    uint32_t code;
    std::string name;
};

struct Result
{
    ErrorCode code{ErrorCode::NONE};
    std::optional<uint32_t> motor_id{};
    std::optional<NativeError> native_error{};
    std::string detail{};  ///< Optional operation-specific error context.

    [[nodiscard]] bool success() const noexcept {return code == ErrorCode::NONE;}
    [[nodiscard]] explicit operator bool() const noexcept {return success();}
};

}  // namespace lerobot
