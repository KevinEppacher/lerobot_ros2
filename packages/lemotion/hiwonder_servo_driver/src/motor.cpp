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

#include "hiwonder_servo_driver/motor.hpp"

#include <array>
#include <cstdint>

#include "hiwonder_servo_driver/registers.hpp"

namespace hiwonder
{

Motor::Motor(
  uint8_t id,
  HiwonderBus & bus)
: id_(id),
  bus_(bus)
{
}

uint8_t Motor::id() const noexcept
{
  return id_;
}

Result Motor::ping()
{
  return bus_.ping(id_);
}

Result Motor::readPosition(int16_t & position)
{
  uint16_t raw_position{};
  const auto result = bus_.readWord(id_, reg::kCurrentPosition, raw_position);
  if (!result) {
    return result;
  }

  position = decodePosition(raw_position);
  return {};
}

Result Motor::writePosition(
  int16_t position)
{
  return bus_.writeWord(
    id_,
    reg::kTargetPosition,
    encodePosition(position));
}

uint16_t Motor::encodePosition(
  int16_t position)
{
  const uint16_t magnitude =
    static_cast<uint16_t>(
    position < 0 ?
    -static_cast<int32_t>(position) :
    static_cast<int32_t>(position));

  return position < 0 ?
         static_cast<uint16_t>(0x8000U | magnitude) :
         magnitude;
}

int16_t Motor::decodeVelocity(uint16_t raw_velocity)
{
  constexpr uint16_t kDirectionBit = 0x8000;
  constexpr uint16_t kSpeedMask = 0x7FFF;

  const int16_t speed =
    static_cast<int16_t>(raw_velocity & kSpeedMask);

  if ((raw_velocity & kDirectionBit) != 0) {
    return -speed;
  }

  return speed;
}

int16_t Motor::decodePosition(
  uint16_t raw_position)
{
  const auto magnitude =
    static_cast<int16_t>(
    raw_position & 0x7FFFU);

  return (raw_position & 0x8000U) != 0U ?
         -magnitude :
         magnitude;
}

Result Motor::setTorqueEnabled(
  bool enabled)
{
  const std::array<uint8_t, 1> data{
    static_cast<uint8_t>(enabled ? 1 : 0)
  };

  return bus_.write(
    id_,
    reg::kTorqueEnable,
    data);
}

int16_t Motor::decodeLoad(uint16_t raw_load)
{
  constexpr uint16_t kDirectionBit = 0x0400;
  constexpr uint16_t kMagnitudeMask = 0x03FF;

  const auto magnitude = static_cast<int16_t>(raw_load & kMagnitudeMask);
  return (raw_load & kDirectionBit) != 0 ? -magnitude : magnitude;
}

Result Motor::readProtectionRegisters(MotorProtectionRegisters & registers)
{
  constexpr auto first = reg::kTemperatureLimit;
  std::array<uint8_t, reg::kOverloadTorqueThreshold - first + 1> data{};
  const auto result = bus_.read(id_, first, data);
  if (!result) {
    return result;
  }

  constexpr auto current = reg::kOvercurrentLimit - first;
  registers = {
    .temperature = data[reg::kTemperatureLimit - first],
    .overvoltage = data[reg::kOvervoltageLimit - first],
    .undervoltage = data[reg::kUndervoltageLimit - first],
    .overcurrent = static_cast<uint16_t>(data[current] | (data[current + 1] << 8)),
    .overload = data[reg::kOverloadTorqueThreshold - first]};
  return {};
}

Result Motor::readState(MotorState & state)
{
  constexpr auto kFeedbackSize = reg::kCurrentCurrent - reg::kCurrentPosition + 2;
  std::array<uint8_t, kFeedbackSize> feedback{};
  const auto result = bus_.read(id_, reg::kCurrentPosition, feedback);
  if (!result) {
    return result;
  }

  const auto word = [&feedback](uint8_t address) -> uint16_t {
      const auto offset = address - reg::kCurrentPosition;
      return feedback[offset] | (static_cast<uint16_t>(feedback[offset + 1]) << 8);
    };
  state = {
    .position = decodePosition(word(reg::kCurrentPosition)),
    .velocity = decodeVelocity(word(reg::kCurrentSpeed)),
    .current = word(reg::kCurrentCurrent),
    .load = decodeLoad(word(reg::kCurrentLoad)),
    .voltage = feedback[reg::kCurrentVoltage - reg::kCurrentPosition],
    .temperature = feedback[reg::kCurrentTemperature - reg::kCurrentPosition]};
  return {};
}

}  // namespace hiwonder
