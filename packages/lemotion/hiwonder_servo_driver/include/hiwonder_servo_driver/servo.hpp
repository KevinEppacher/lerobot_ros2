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

/// Documented bits in the persistent protection control register.
enum class Protection : uint8_t
{
  VOLTAGE = 1U << 0,
  SENSOR = 1U << 1,
  TEMPERATURE = 1U << 2,
  CURRENT = 1U << 3,
  ANGLE = 1U << 4,
  OVERLOAD = 1U << 5
};

constexpr uint8_t kDocumentedProtectionMask = 0x3F;

/// Protection configuration in engineering units, independent of the enable bits.
struct ProtectionConfiguration
{
  uint8_t mask{};
  double min_voltage{};
  double max_voltage{};
  uint8_t max_temperature{};
  double max_current{};
  double current_delay{};
  uint8_t overload_threshold_percent{};
  double overload_delay{};
  uint8_t overload_output_percent{};
};

/**
 * @brief Provides a high-level interface for a single HiWonder servo.
 */
class Servo
{
public:
  /**
   * @brief Constructs a servo interface.
   *
   * @param bus HiWonder bus used for communication.
   * @param id Servo ID.
   */
  Servo(HiwonderBus & bus, uint8_t id);

  /**
   * @brief Returns the current servo ID.
   *
   * @return Servo ID.
   */
  [[nodiscard]] uint8_t id() const noexcept;

  /**
   * @brief Checks whether the servo responds on the bus.
   *
   * @return True if the servo responds, otherwise false.
   */
  bool ping();

  /**
   * @brief Changes the persistent servo ID.
   *
   * @param new_id New servo ID.
   * @return True if the ID is changed successfully, otherwise false.
   */
  bool setId(uint8_t new_id);

  /**
   * @brief Sets the persistent maximum servo torque.
   *
   * @param permille Maximum torque in permille.
   * @return True if the configuration is written successfully, otherwise false.
   */
  bool setMaxTorque(uint16_t permille);

  /**
   * @brief Enables or disables servo torque.
   *
   * @param enabled True to enable torque, false to disable torque.
   * @return The write result, including the servo ID and available error detail on failure.
   */
  [[nodiscard]] Result setTorqueEnabled(bool enabled);

  /// Reads the raw protection mask, including undocumented bits.
  [[nodiscard]] Result readProtectionMask(uint8_t & mask);

  /// Reads the configured thresholds and delays, including the protection mask.
  [[nodiscard]] Result readProtectionConfiguration(ProtectionConfiguration & configuration);

  /// Reads whether the torque register explicitly reports disabled (zero).
  [[nodiscard]] Result readTorqueDisabled(bool & disabled);

  /**
   * @brief Applies and verifies selected protection bits with torque disabled.
   * @param selected Documented bits to change.
   * @param enabled Whether to enable or disable the selected bits.
   * @return Structured result with verification and relock errors when applicable.
   */
  [[nodiscard]] Result setProtection(uint8_t selected, bool enabled);

private:
  HiwonderBus & bus_;
  uint8_t id_;

  /**
   * @brief Writes data to a persistent servo register.
   *
   * The non-volatile register area is unlocked before writing and locked again
   * after the operation.
   *
   * @param address Start address of the persistent register.
   * @param data Pointer to the data to write.
   * @param length Number of bytes to write.
   * @return Structured result, including a relock failure if one occurs.
   */
  Result writePersistent(
    uint8_t address,
    const uint8_t * data,
    uint8_t length);
};

}  // namespace hiwonder
