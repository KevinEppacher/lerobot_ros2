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

#include "hiwonder_lerobot_cpp/robot.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>

#include "error_mapping.hpp"
#include "hiwonder_servo_driver/registers.hpp"
#include "pluginlib/class_list_macros.hpp"

namespace hiwonder
{

bool LeRobot::configure(
  const lerobot::RobotConfig & config)
{
  if (isConnected()) {
    return false;
  }

  if (config.motor_ids.empty()) {
    return false;
  }

  std::vector<uint8_t> seen_ids;
  seen_ids.reserve(config.motor_ids.size());

  for (const uint8_t id : config.motor_ids) {
    // 0xFE is the broadcast ID and 0xFF is reserved.
    if (id > kMaxServoId) {
      return false;
    }

    if (std::find(seen_ids.begin(), seen_ids.end(), id) != seen_ids.end()) {
      return false;
    }

    seen_ids.push_back(id);
  }

  port_ = config.port;
  baud_rate_ = config.baud_rate;
  motor_ids_ = config.motor_ids;
  return true;
}

lerobot::Result LeRobot::connect()
{
  if (isConnected()) {
    return {};
  }

  try {
    serial_ = std::make_unique<SerialPort>(port_, baud_rate_);
    serial_->open();
    bus_ = std::make_unique<HiwonderBus>(*serial_);

    motors_.clear();
    for (const uint8_t id : motor_ids_) {
      motors_.push_back(std::make_unique<Motor>(id, *bus_));
    }

    for (const auto & motor : motors_) {
      const auto result = motor->ping();
      if (!result) {
        disconnect();
        return detail::mapError(result);
      }
    }
    cacheProtectionConfiguration();
    return {};
  } catch (const SerialError & error) {
    disconnect();
    return detail::mapError({.code = error.code(), .detail = error.what()});
  } catch (...) {
    disconnect();
    return {lerobot::ErrorCode::UNKNOWN_ERROR};
  }
}

void LeRobot::cacheProtectionConfiguration()
{
  protection_configuration_.resize(motors_.size());
  for (std::size_t i = 0; i < motors_.size(); ++i) {
    MotorProtectionRegisters raw{};
    const auto result = motors_[i]->readProtectionRegisters(raw);
    if (!result) {
      protection_configuration_[i] = {.read_result = detail::mapError(result)};
      continue;
    }
    protection_configuration_[i] = {.limits = convertProtectionLimits(raw)};
  }
}

lerobot::JointProtectionLimits LeRobot::convertProtectionLimits(
  const MotorProtectionRegisters & raw)
{
  constexpr auto kMaxTemperatureCelsius = 120;
  constexpr auto kMaxVoltageRegister = 254;
  constexpr auto kMaxCurrentMilliamps = 6000;
  constexpr auto kMaxOverloadPercent = 100;
  constexpr double kVoltageCountsPerVolt = 10.0;
  constexpr double kMilliampsPerAmp = 1000.0;
  constexpr double kPercentPerUnit = 100.0;

  lerobot::JointProtectionLimits limits;
  if (raw.temperature <= kMaxTemperatureCelsius) {
    limits.max_temperature = raw.temperature;
  }
  const bool min_valid = raw.undervoltage <= kMaxVoltageRegister;
  const bool max_valid = raw.overvoltage <= kMaxVoltageRegister;
  const bool valid_range = !min_valid || !max_valid || raw.undervoltage < raw.overvoltage;
  if (valid_range && min_valid) {
    limits.min_voltage = raw.undervoltage / kVoltageCountsPerVolt;
  }
  if (valid_range && max_valid) {
    limits.max_voltage = raw.overvoltage / kVoltageCountsPerVolt;
  }
  if (raw.overcurrent <= kMaxCurrentMilliamps) {
    limits.max_current = raw.overcurrent / kMilliampsPerAmp;
  }
  if (raw.overload <= kMaxOverloadPercent) {
    limits.max_load = raw.overload / kPercentPerUnit;
  }
  return limits;
}

std::span<const lerobot::JointProtectionConfiguration>
LeRobot::protectionConfiguration() const noexcept
{
  return protection_configuration_;
}

void LeRobot::disconnect()
{
  protection_configuration_.clear();
  motors_.clear();

  bus_.reset();

  if (serial_) {
    serial_->close();
    serial_.reset();
  }
}

bool LeRobot::isConnected() const noexcept
{
  return
    serial_ &&
    serial_->isOpen() &&
    bus_;
}

Motor & LeRobot::motor(
  std::size_t index)
{
  if (index >= motors_.size()) {
    throw std::out_of_range(
            "Motor index out of range");
  }

  return *motors_[index];
}

const Motor & LeRobot::motor(
  std::size_t index) const
{
  if (index >= motors_.size()) {
    throw std::out_of_range(
            "Motor index out of range");
  }

  return *motors_[index];
}

std::size_t LeRobot::motorCount() const noexcept
{
  return motor_ids_.size();
}

lerobot::Result LeRobot::setTorqueEnabled(bool enabled)
{
  if (!isConnected()) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not connected."};
  }

  for (const auto & motor : motors_) {
    const auto result = motor->setTorqueEnabled(enabled);
    if (!result) {
      return detail::mapError(result);
    }
  }

  return {};
}

bool LeRobot::isValidCommandPosition(
  int16_t position) noexcept
{
  return
    position >= kMinCommandPosition &&
    position <= kMaxCommandPosition;
}

lerobot::Result LeRobot::writePositions(
  const std::vector<int16_t> & positions)
{
  return writePositions(positions, 0, 0);
}

lerobot::Result LeRobot::writePositions(
  const std::vector<int16_t> & positions, uint16_t move_time_ms, uint16_t move_speed)
{
  if (!isConnected()) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not connected."};
  }
  if (positions.size() != motors_.size()) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Position count mismatch."};
  }
  if (!validatePositions(positions)) {
    return {
      .code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Position outside supported range."};
  }

  constexpr std::size_t kBytesPerMotor = 6;
  std::vector<uint8_t> ids;
  std::vector<uint8_t> data(motors_.size() * kBytesPerMotor);
  ids.reserve(motors_.size());

  for (std::size_t i = 0; i < motors_.size(); ++i) {
    ids.push_back(motors_[i]->id());
    const auto raw = static_cast<uint16_t>(positions[i]);
    const auto offset = i * kBytesPerMotor;
    data[offset] = static_cast<uint8_t>(raw & 0xFFU);
    data[offset + 1] = static_cast<uint8_t>(raw >> 8);
    data[offset + 2] = static_cast<uint8_t>(move_time_ms & 0xFFU);
    data[offset + 3] = static_cast<uint8_t>(move_time_ms >> 8);
    data[offset + 4] = static_cast<uint8_t>(move_speed & 0xFFU);
    data[offset + 5] = static_cast<uint8_t>(move_speed >> 8);
  }

  return detail::mapError(bus_->syncWrite(reg::kTargetPosition, kBytesPerMotor, ids, data));
}

lerobot::Result LeRobot::readPositions(
  std::vector<int16_t> & positions)
{
  if (!isConnected()) {
    positions.clear();
    return {lerobot::ErrorCode::UNKNOWN_ERROR};
  }

  positions.resize(motors_.size());

  for (std::size_t i = 0; i < motors_.size(); ++i) {
    const auto result = motors_[i]->readPosition(positions[i]);
    if (!result) {
      positions.clear();
      return detail::mapError(result);
    }
  }

  return {};
}

bool LeRobot::validatePositions(
  const std::vector<int16_t> & positions) const
{
  return std::all_of(
    positions.begin(),
    positions.end(),
    isValidCommandPosition);
}

lerobot::Result LeRobot::readStates(
  std::vector<lerobot::JointState> & states)
{
  if (!isConnected()) {
    states.clear();
    return {lerobot::ErrorCode::UNKNOWN_ERROR};
  }

  states.resize(motors_.size());

  for (std::size_t i = 0; i < motors_.size(); ++i) {
    MotorState motor_state;

    const auto result = motors_[i]->readState(motor_state);
    if (!result) {
      states.clear();
      return detail::mapError(result);
    }

    states[i].position = motor_state.position;
    states[i].velocity = motor_state.velocity;
    states[i].current = motor_state.current;
    states[i].temperature = static_cast<double>(motor_state.temperature);
    states[i].voltage = motor_state.voltage / 10.0;
    states[i].load = motor_state.load / 1000.0;
  }

  return {};
}

lerobot::Result LeRobot::writePosition(uint8_t motor_id, int16_t position)
{
  if (!isConnected()) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not connected."};
  }
  if (!isValidCommandPosition(position)) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .motor_id = motor_id,
      .detail = "Position outside supported range."};
  }

  const auto it = std::find_if(
    motors_.begin(), motors_.end(), [motor_id](const auto & motor) {
      return motor->id() == motor_id;
    });
  if (it == motors_.end()) {
    return {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .motor_id = motor_id,
      .detail = "Motor ID is not configured."};
  }
  return detail::mapError((*it)->writePosition(position));
}

}  // namespace hiwonder

PLUGINLIB_EXPORT_CLASS(hiwonder::LeRobot, lerobot::Robot)
