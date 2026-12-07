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

#include <span>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "hiwonder_servo_driver/servo.hpp"

namespace
{

using hiwonder::Protection;
using hiwonder::Result;

constexpr uint32_t kBaudRate = 1000000;
constexpr uint8_t kMinServoId = 1;
constexpr uint8_t kMaxServoId = 20;
constexpr uint8_t kMaxValidServoId = 253;

struct Mechanism
{
  std::string_view name;
  Protection bit;
};

constexpr std::array kMechanisms{
  Mechanism{"voltage", Protection::VOLTAGE},
  Mechanism{"sensor", Protection::SENSOR},
  Mechanism{"temperature", Protection::TEMPERATURE},
  Mechanism{"current", Protection::CURRENT},
  Mechanism{"angle", Protection::ANGLE},
  Mechanism{"overload", Protection::OVERLOAD}
};

void printUsage()
{
  std::cout <<
    "Usage:\n"
    "  hiwonder-protection <port> list\n"
    "  hiwonder-protection <port> get --id <id>\n"
    "  hiwonder-protection <port> <enable|disable> "
    "<--id <id>|--all> <protection>...\n\n"
    "Protection mechanisms:\n"
    "  voltage sensor temperature current angle overload all\n\n"
    "Examples:\n"
    "  hiwonder-protection /dev/ttyACM0 list\n"
    "  hiwonder-protection /dev/ttyACM0 get --id 2\n"
    "  hiwonder-protection /dev/ttyACM0 enable --id 2 temperature\n"
    "  hiwonder-protection /dev/ttyACM0 enable --all all\n"
    "  hiwonder-protection /dev/ttyACM0 disable --all all\n\n"
    "--all scans servo IDs 1 to 20.\n"
    "Stop all other serial applications before using this tool.\n";
}

uint8_t parseId(std::string_view text)
{
  unsigned value{};
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);

  if (result.ec != std::errc{} ||
    result.ptr != end ||
    value > kMaxValidServoId)
  {
    throw std::invalid_argument("Invalid servo ID: " + std::string(text));
  }

  return static_cast<uint8_t>(value);
}

uint8_t parseProtectionMask(std::span<char *> names)
{
  if (names.size() == 1 && std::string_view(names.front()) == "all") {
    return hiwonder::kDocumentedProtectionMask;
  }

  uint8_t mask{};

  for (const std::string_view name : names) {
    const auto mechanism = std::ranges::find(
            kMechanisms, name, &Mechanism::name);

    if (mechanism == kMechanisms.end()) {
      throw std::invalid_argument(
                "Unknown protection mechanism: " + std::string(name));
    }

    mask |= static_cast<uint8_t>(mechanism->bit);
  }

  if (mask == 0) {
    throw std::invalid_argument("No protection mechanism selected.");
  }

  return mask;
}

void reportError(uint8_t id, const Result & result)
{
  std::cerr
        << "Servo " << static_cast<unsigned>(id)
        << " [" << hiwonder::errorCodeToString(result.code) << "] "
        << result.detail << '\n';
}

const char * protectionState(uint8_t mask, Protection protection)
{
  return (mask & static_cast<uint8_t>(protection)) != 0 ?
         "ON" : "OFF";
}

std::vector<uint8_t> scanServos(hiwonder::HiwonderBus & bus)
{
  std::vector<uint8_t> ids;

  for (uint8_t id = kMinServoId; id <= kMaxServoId; ++id) {
    const auto result = bus.ping(id);

    if (result) {
      ids.push_back(id);
    } else if (result.code != hiwonder::ErrorCode::RESPONSE_TIMEOUT) {
      reportError(id, result);
      throw std::runtime_error("Servo discovery failed.");
    }
  }

  if (ids.empty()) {
    throw std::runtime_error("No servos detected.");
  }

  return ids;
}

bool listProtections(hiwonder::HiwonderBus & bus)
{
  const auto ids = scanServos(bus);
  bool success = true;

  std::cout << std::left << std::setw(5) << "ID";

  for (const auto & mechanism : kMechanisms) {
    std::cout << std::setw(14) << mechanism.name;
  }

  std::cout << '\n';

  for (const auto id : ids) {
    hiwonder::Servo servo(bus, id);

    uint8_t mask{};
    const auto result = servo.readProtectionMask(mask);

    std::cout << std::setw(5) << static_cast<unsigned>(id);

    for (const auto & mechanism : kMechanisms) {
      std::cout       << std::setw(14)
                      << (result ? protectionState(mask, mechanism.bit) : "N/A");
    }

    std::cout << '\n';

    if (!result) {
      reportError(id, result);
      success = false;
    }
  }

  std::cout << "\nFound " << ids.size() << " servo(s).\n";

  return success;
}

bool printConfiguration(hiwonder::Servo & servo)
{
  hiwonder::ProtectionConfiguration config{};

  const auto result = servo.readProtectionConfiguration(config);

  if (!result) {
    reportError(servo.id(), result);
    return false;
  }

  std::cout
        << "Servo ID: " << static_cast<unsigned>(servo.id()) << '\n'
        << "Protection mask: 0x"
        << std::hex << std::uppercase
        << static_cast<unsigned>(config.mask)
        << std::dec << "\n\n";

  for (const auto & mechanism : kMechanisms) {
    std::cout
            << std::left << std::setw(14) << mechanism.name
            << protectionState(config.mask, mechanism.bit) << '\n';
  }

  std::cout
        << "\nConfigured limits:\n"
        << "  Voltage:         "
        << config.min_voltage << " - " << config.max_voltage << " V\n"
        << "  Temperature:     "
        << static_cast<unsigned>(config.max_temperature) << " C\n"
        << "  Current:         " << config.max_current << " A\n"
        << "  Current delay:   " << config.current_delay << " s\n"
        << "  Overload:        "
        << static_cast<unsigned>(config.overload_threshold_percent) << " %\n"
        << "  Overload delay:  " << config.overload_delay << " s\n"
        << "  Overload output: "
        << static_cast<unsigned>(config.overload_output_percent) << " %\n";

  return true;
}

bool verifyTargets(
  hiwonder::HiwonderBus & bus,
  const std::vector<uint8_t> & ids)
{
  for (const auto id : ids) {
    hiwonder::Servo servo(bus, id);

    uint8_t mask{};
    const auto mask_result = servo.readProtectionMask(mask);

    if (!mask_result) {
      reportError(id, mask_result);
      return false;
    }

    bool disabled{};
    const auto result = servo.readTorqueDisabled(disabled);

    if (!result) {
      reportError(id, result);
      return false;
    }

    if (!disabled) {
      std::cerr
                << "Servo " << static_cast<unsigned>(id)
                << ": torque must be disabled.\n";
      return false;
    }
  }

  return true;
}

bool confirmModification(
  const std::vector<uint8_t> & ids,
  uint8_t mask,
  bool enabled)
{
  std::cout
        << (enabled ? "Enable" : "Disable")
        << " the following protection mechanisms:\n";

  for (const auto & mechanism : kMechanisms) {
    if ((mask & static_cast<uint8_t>(mechanism.bit)) != 0) {
      std::cout << "  " << mechanism.name << '\n';
    }
  }

  std::cout << "\nTarget servo IDs:";

  for (const auto id : ids) {
    std::cout << ' ' << static_cast<unsigned>(id);
  }

  if (!enabled) {
    std::cout << "\n\nWARNING: Firmware protections will be disabled.";
  }

  std::cout
        << "\n\nThis modifies persistent servo configuration.\n"
        << "Stop other serial applications and mechanically secure the robot.\n"
        << "Apply changes? [y/N]: " << std::flush;

  std::string answer;
  return std::getline(std::cin, answer) &&
         (answer == "y" || answer == "Y");
}

bool modifyProtection(
  hiwonder::HiwonderBus & bus,
  const std::vector<uint8_t> & ids,
  uint8_t mask,
  bool enabled)
{
  if (!confirmModification(ids, mask, enabled)) {
    std::cout << "Operation cancelled.\n";
    return true;
  }

  if (!verifyTargets(bus, ids)) {
    return false;
  }

  std::size_t completed = 0;

  for (const auto id : ids) {
    hiwonder::Servo servo(bus, id);

    const auto result = servo.setProtection(mask, enabled);

    if (!result) {
      reportError(id, result);

      std::cerr
                << "Operation stopped after " << completed
                << " of " << ids.size() << " successful servo operations.\n"
                << "Previously applied changes have not been reverted.\n"
                << "Recheck the failed servo configuration before retrying.\n";

      return false;
    }

    ++completed;

    std::cout
            << "Servo " << static_cast<unsigned>(id)
            << ": protection configuration verified.\n";
  }

  return true;
}

}  // namespace

int main(int argc, char ** argv)
{
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    printUsage();
    return 0;
  }

  if (argc < 3) {
    printUsage();
    return 1;
  }

  const std::string port = argv[1];
  const std::string_view command = argv[2];

  try {
    bool all = false;
    uint8_t id{};
    uint8_t mask{};

    if (command == "list") {
      if (argc != 3) {
        throw std::invalid_argument("Invalid list arguments.");
      }
    } else if (command == "get") {
      if (argc != 5 || std::string_view(argv[3]) != "--id") {
        throw std::invalid_argument("Expected get --id <id>.");
      }

      id = parseId(argv[4]);
    } else if (command == "enable" || command == "disable") {
      if (argc < 5) {
        throw std::invalid_argument("Missing protection arguments.");
      }

      int protection_start = 4;
      const std::string_view target = argv[3];

      if (target == "--all") {
        all = true;
      } else if (target == "--id" && argc >= 6) {
        id = parseId(argv[4]);
        protection_start = 5;
      } else {
        throw std::invalid_argument("Expected --id <id> or --all.");
      }

      mask = parseProtectionMask(
                std::span(argv + protection_start, argc - protection_start));
    } else {
      throw std::invalid_argument("Unknown command: " + std::string(command));
    }

    hiwonder::SerialPort serial(port, kBaudRate);
    serial.open();

    hiwonder::HiwonderBus bus(serial);

    if (command == "list") {
      return listProtections(bus) ? 0 : 1;
    }

    if (command == "get") {
      hiwonder::Servo servo(bus, id);
      return printConfiguration(servo) ? 0 : 1;
    }

    const auto ids = all ?
      scanServos(bus) :
      std::vector<uint8_t>{id};

    return modifyProtection(
            bus, ids, mask, command == "enable") ? 0 : 1;
  } catch (const std::invalid_argument & error) {
    std::cerr << "Error: " << error.what() << "\n\n";
    printUsage();
  } catch (const hiwonder::SerialError & error) {
    std::cerr
            << '[' << hiwonder::errorCodeToString(error.code()) << "] "
            << error.what() << '\n';
  } catch (const std::exception & error) {
    std::cerr << "Error: " << error.what() << '\n';
  }

  return 1;
}
