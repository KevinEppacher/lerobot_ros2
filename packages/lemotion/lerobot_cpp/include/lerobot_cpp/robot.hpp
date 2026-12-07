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

#include <span>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lerobot_cpp/error.hpp"

namespace lerobot
{

/**
 * @brief Represents the feedback of a single joint in the units below.
 *
 * Backends supply position in their native position ticks and velocity, if
 * available, in those same ticks per second. Convert device-specific current
 * and telemetry to the documented units before returning this state.
 * Leave unavailable optional measurements as std::nullopt.
 */
struct JointState
{
  int16_t position{};  ///< Required position in native position ticks.
  std::optional<int16_t> velocity{};  ///< Velocity in raw position ticks per second.
  std::optional<uint16_t> current{};  ///< Current in milliamps.
  std::optional<double> temperature{};  ///< Internal motor temperature in degrees Celsius.
  std::optional<double> voltage{};  ///< Supply voltage in volts.
  /// Signed motor output as a dimensionless fraction of full scale (0.25 = 25%).
  /// This field describes reported motor output, not measured joint torque or current.
  std::optional<double> load{};
};

/// Optional configured host monitoring limits in physical units.
struct JointProtectionLimits
{
  std::optional<double> max_temperature{};    ///< Internal motor temperature in degrees Celsius.
  std::optional<double> min_voltage{};    ///< Minimum supply voltage in volts.
  std::optional<double> max_voltage{};    ///< Maximum supply voltage in volts.
  std::optional<double> max_current{};    ///< Maximum current in amps.
  std::optional<double> max_load{};    ///< Maximum absolute fraction of full-scale motor output.
};

/// Cached configuration and its retrieval result for one motor.
struct JointProtectionConfiguration
{
  JointProtectionLimits limits{};
  Result read_result{};
};

/**
 * @brief Configuration parameters for a LeRobot backend.
 */
struct RobotConfig
{
  /// Serial port used for communication with the robot.
  std::string port;

  /// Serial communication baud rate.
  uint32_t baud_rate{1000000};

  /// Ordered motor IDs; the number of motors is motor_ids.size().
  std::vector<uint8_t> motor_ids;
};

/**
 * @brief Defines the generic interface for LeRobot hardware backends.
 */
class Robot
{
public:
  Robot() = default;
  virtual ~Robot() = default;

  /**
   * @brief Configures the robot backend.
   *
   * @param config Backend configuration parameters.
   * @return True if the configuration is valid, otherwise false.
   */
  virtual bool configure(
    const RobotConfig & config) = 0;

  /**
   * @brief Connects to the robot hardware.
   *
   * @return Connection result with any available motor and backend error context.
   */
  [[nodiscard]] virtual Result connect() = 0;

  /**
   * @brief Disconnects from the robot hardware.
   */
  virtual void disconnect() = 0;

  /**
   * @brief Checks whether the robot is connected.
   *
   * @return True if the robot is connected, otherwise false.
   */
  [[nodiscard]] virtual bool isConnected() const noexcept = 0;

  /**
   * @brief Returns the number of configured motors.
   *
   * @return Number of motors.
   */
  [[nodiscard]] virtual std::size_t motorCount() const noexcept = 0;

  /**
   * @brief Enables or disables torque for all motors.
   *
   * @param enabled True to enable torque, false to disable it.
   * @return Torque result. Failure may leave earlier motors updated.
   */
  [[nodiscard]] virtual Result setTorqueEnabled(
    bool enabled) = 0;

  /**
   * @brief Reads the current raw positions of all motors.
   *
   * @param positions Vector receiving the motor raw positions (ticks).
   * @return Read result. The output vector is usable only on success.
   */
  [[nodiscard]] virtual Result readPositions(
    std::vector<int16_t> & positions) = 0;

  /**
   * @brief Writes raw target positions to all motors.
   *
   * @param positions Target positions for all motors.
   * @return The result of writing target positions.
   */
  [[nodiscard]] virtual Result writePositions(
    const std::vector<int16_t> & positions) = 0;

  /**
   * @brief Validates whether the given raw positions are within the supported range.
   * @param positions Raw positions to validate.
   * @return True if all positions are valid, otherwise false.
   */
  virtual bool validatePositions(
    const std::vector<int16_t> & positions) const = 0;

  /**
   * @brief Reads the current joint feedback from all motors.
   * @param states Vector receiving motor feedback. Only position is required for each motor.
   * @return Read result. The output vector is usable only on success.
   */
  [[nodiscard]] virtual Result readStates(
    std::vector<JointState> & states) = 0;

  /**
   * @brief Returns cached protection configuration in configured motor order.
   * @return Empty for unsupported backends. The view is valid until reconfiguration or disconnect.
   * Failed entries may omit limits and carry a structured error. Limits do not imply that
   * internal firmware protection is enabled.
   */
  [[nodiscard]] virtual std::span<const JointProtectionConfiguration>
  protectionConfiguration() const noexcept
  {
    return {};
  }
};

}  // namespace lerobot
