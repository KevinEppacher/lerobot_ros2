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

#include "hiwonder_servo_driver/hiwonder_bus.hpp"

namespace hiwonder
{

struct MotorState
{
  int16_t position{};
  int16_t velocity{};
  uint16_t current{};
  int16_t load{};  ///< Signed output load in thousandths of full scale.
  uint8_t voltage{};  ///< Supply voltage in tenths of a volt.
  uint8_t temperature{};  ///< Internal motor temperature in degrees Celsius.
};

/// Raw protection thresholds from persistent servo configuration.
struct MotorProtectionRegisters
{
  uint8_t temperature{};
  uint8_t overvoltage{};
  uint8_t undervoltage{};
  uint16_t overcurrent{};
  uint8_t overload{};
};

/**
 * @brief Provides access to a single HiWonder bus servo.
 */
class Motor
{
public:
  /**
   * @brief Constructs a motor interface.
   *
   * @param id Servo ID.
   * @param bus HiWonder bus used for communication with the servo.
   */
  Motor(
    uint8_t id,
    HiwonderBus & bus);

  ~Motor() = default;

  /**
   * @brief Returns the servo ID.
   *
   * @return Servo ID.
   */
  [[nodiscard]] uint8_t id() const noexcept;

  /**
   * @brief Checks whether the servo responds on the bus.
   *
   * @return Result of the ping attempt.
   */
  [[nodiscard]] Result ping();

  /**
   * @brief Reads the current servo position.
   *
   * @param position Reference receiving the decoded position.
   * @return Read result. The output is updated only on success.
   */
  [[nodiscard]] Result readPosition(
    int16_t & position);

  /**
   * @brief Writes a target position to the servo.
   *
   * @param position Decoded target position.
   * @return The register write and servo response result.
   */
  [[nodiscard]] Result writePosition(
    int16_t position);

  /**
   * @brief Encodes a signed position using the servo sign-magnitude format.
   *
   * @param position Signed servo position.
   * @return Encoded 16-bit register value.
   */
  [[nodiscard]] static uint16_t encodePosition(
    int16_t position);

  /**
   * @brief Decodes a servo sign-magnitude position.
   *
   * @param raw_position Encoded 16-bit register value.
   * @return Decoded signed servo position.
   */
  [[nodiscard]] static int16_t decodePosition(
    uint16_t raw_position);

  /**
   * @brief Enables or disables servo torque.
   *
   * @param enabled True to enable torque, false to disable it.
   * @return The register write and servo response result.
   */
  [[nodiscard]] Result setTorqueEnabled(
    bool enabled);

  /**
   * @brief Decodes a servo sign-magnitude velocity.
   *
   * @param raw_velocity Encoded 16-bit register value.
   * @return Decoded signed servo velocity in ticks/second.
   */
  [[nodiscard]] static int16_t decodeVelocity(uint16_t raw_velocity);

  /**
   * @brief Decodes the signed motor load from its register value.
   *
   * @param raw_load Encoded 16-bit register value.
   * @return Signed motor load in thousandths of full scale.
   */
  [[nodiscard]] static int16_t decodeLoad(uint16_t raw_load);

  /**
   * @brief Reads a complete feedback block from the servo.
   * @param state Reference receiving the decoded servo state.
   * @return Read result. The output is updated only on success.
   */
  [[nodiscard]] Result readState(
    MotorState & state);

  /// Reads the configured thresholds together. Updates registers only on success.
  [[nodiscard]] Result readProtectionRegisters(MotorProtectionRegisters & registers);

private:
  uint8_t id_;
  HiwonderBus & bus_;
};

}  // namespace hiwonder
