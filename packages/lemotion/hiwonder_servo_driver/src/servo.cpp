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

#include "hiwonder_servo_driver/servo.hpp"

#include <array>

#include "hiwonder_servo_driver/registers.hpp"

namespace hiwonder
{

Servo::Servo(HiwonderBus & bus, uint8_t id)
: bus_(bus),
  id_(id)
{
}

uint8_t Servo::id() const noexcept
{
  return id_;
}

bool Servo::ping()
{
  return bus_.ping(id_).success();
}

Result Servo::writePersistent(uint8_t address, const uint8_t * data, uint8_t length)
{
  const std::array<uint8_t, 1> unlock{0};
  const std::array<uint8_t, 1> lock{1};
  auto result = bus_.write(id_, reg::kNvsLock, unlock);
  if (result) {
    result = bus_.write(id_, address, std::span(data, length));
    if (!result) {
      result.detail = "Persistent write failed. " + result.detail;
    }
  } else {
    result.detail = "NVS unlock failed. " + result.detail;
  }

  auto relock = bus_.write(id_, reg::kNvsLock, lock);
  if (!relock) {
    relock.detail = "NVS relock failed (" + std::string(errorCodeToString(relock.code)) +
      "). " + relock.detail;
    if (result) {
      return relock;
    }
    result.detail += " " + relock.detail;
  }
  return result;
}

bool Servo::setId(uint8_t new_id)
{
  if (new_id == id_) {
    return true;
  }

  constexpr uint8_t unlock = 0;
  constexpr uint8_t lock = 1;

  if (!bus_.write(
                id_,
                reg::kNvsLock,
                std::span<const uint8_t>(&unlock, 1)).success())
  {
    return false;
  }

        /*
        * The servo starts using the new ID after this write.
        * Subsequent packets must therefore address new_id.
        */
  if (!bus_.write(
                id_,
                reg::kId,
                std::span<const uint8_t>(&new_id, 1)).success())
  {
    return false;
  }

  id_ = new_id;

  if (!bus_.write(
                id_,
                reg::kNvsLock,
                std::span<const uint8_t>(&lock, 1)).success())
  {
    return false;
  }

  return bus_.ping(id_).success();
}

bool Servo::setMaxTorque(uint16_t permille)
{
  if (permille > 1000) {
    return false;
  }

  const uint8_t data[2]{
    static_cast<uint8_t>(permille & 0xFF),
    static_cast<uint8_t>((permille >> 8) & 0xFF)
  };

  return writePersistent(
            reg::kMaxTorque,
            data,
            2).success();
}

Result Servo::setTorqueEnabled(bool enabled)
{
  const uint8_t value = enabled ? 1 : 0;
  return bus_.write(id_, reg::kTorqueEnable, std::span<const uint8_t>(&value, 1));
}

Result Servo::readProtectionMask(uint8_t & mask)
{
  return bus_.read(id_, reg::kProtectionControl, std::span(&mask, 1));
}

Result Servo::readTorqueDisabled(bool & disabled)
{
  uint8_t torque{};
  const auto result = bus_.read(id_, reg::kTorqueEnable, std::span(&torque, 1));
  disabled = result && torque == 0;
  return result;
}

Result Servo::readProtectionConfiguration(ProtectionConfiguration & configuration)
{
  constexpr auto first = reg::kTemperatureLimit;
  std::array<uint8_t, reg::kOvercurrentProtectionTime - first + 1> data{};
  const auto result = bus_.read(id_, first, data);
  if (!result) {
    return result;
  }

  constexpr auto current = reg::kOvercurrentLimit - first;
  configuration = {
    .mask = data[reg::kProtectionControl - first],
    .min_voltage = data[reg::kUndervoltageLimit - first] / 10.0,
    .max_voltage = data[reg::kOvervoltageLimit - first] / 10.0,
    .max_temperature = data[reg::kTemperatureLimit - first],
    .max_current = (data[current] | (data[current + 1] << 8)) / 1000.0,
    .current_delay = data[reg::kOvercurrentProtectionTime - first] / 100.0,
    .overload_threshold_percent = data[reg::kOverloadTorqueThreshold - first],
    .overload_delay = data[reg::kOverloadTriggerTime - first] / 100.0,
    .overload_output_percent = data[reg::kOverloadTorqueLimit - first]};
  return {};
}

Result Servo::setProtection(uint8_t selected, bool enabled)
{
  if (id_ > 253 || selected == 0 || (selected & ~kDocumentedProtectionMask) != 0) {
    return {ErrorCode::UNKNOWN_ERROR, id_, "Invalid servo ID or protection selection."};
  }

  uint8_t current{};
  auto result = readProtectionMask(current);
  if (!result) {
    return result;
  }
  const auto requested = static_cast<uint8_t>(enabled ? current | selected : current & ~selected);
  if (current == requested) {
    return {};
  }

  bool disabled{};
  result = readTorqueDisabled(disabled);
  if (!result) {
    result.detail = "Could not verify torque is disabled. " + result.detail;
    return result;
  }
  if (!disabled) {
    return {ErrorCode::UNKNOWN_ERROR, id_, "Torque is not disabled."};
  }

  result = writePersistent(reg::kProtectionControl, &requested, 1);
  if (!result) {
    return result;
  }
  result = readProtectionMask(current);
  if (!result) {
    result.detail = "Protection verification read failed. " + result.detail;
    return result;
  }
  if (current != requested) {
    return {ErrorCode::UNKNOWN_ERROR, id_, "Protection verification mismatch. Expected " +
      std::to_string(requested) + ", read " + std::to_string(current) + "."};
  }
  return {};
}

}  // namespace hiwonder
