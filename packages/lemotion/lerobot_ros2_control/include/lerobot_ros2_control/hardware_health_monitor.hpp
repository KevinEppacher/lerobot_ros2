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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>

#include "lerobot_cpp/error.hpp"

namespace lerobot_ros2_control
{

enum class CommunicationStatus {UNKNOWN, HEALTHY, ERROR, STALE};

struct HardwareHealthSnapshot
{
    using Clock = std::chrono::steady_clock;

    CommunicationStatus communication_status{CommunicationStatus::UNKNOWN};
    uint8_t lifecycle_id{};
    bool connection_established{};
    bool guiding_mode_active{};
    bool fault_latched{};
    std::optional<Clock::time_point> last_successful_read;
    std::optional<lerobot::Result> last_error;
    std::optional<Clock::time_point> last_error_time;
};

/// Tracks cached hardware observations without accessing the backend or ROS.
class HardwareHealthMonitor
{
public:
    using Clock = HardwareHealthSnapshot::Clock;

    /// Sets the maximum expected interval between complete feedback reads.
    explicit HardwareHealthMonitor(
        Clock::duration feedback_timeout = std::chrono::milliseconds(500));

    /// Starts a connected session. Clears feedback and the current latch, retaining the last error.
    void recordConnection();

    /// Clears connection and feedback after backend disconnection, retaining all fault data.
    void recordDisconnection();

    /// Records a complete state read without taking the snapshot mutex.
    void recordFeedback(Clock::time_point now = Clock::now()) noexcept;

    /// Retains and latches a structured failure, together with its observation time.
    void recordFailure(const lerobot::Result & result, Clock::time_point now = Clock::now());

    /// Updates the framework lifecycle ID and whether regular feedback is expected.
    void setLifecycle(
        uint8_t id, bool feedback_expected, Clock::time_point now = Clock::now());

    /// Updates the software flag only after the hardware transition has succeeded.
    void setGuidingModeActive(bool active);

    /// Clears connection and feedback history and the current and historical error.
    void reset();

    /// Returns a consistent copy of the cached context and derived communication health.
    [[nodiscard]] HardwareHealthSnapshot snapshot(Clock::time_point now = Clock::now()) const;

private:
    const Clock::duration feedback_timeout_;
    std::atomic<Clock::time_point> last_read_{Clock::time_point::min()};
    mutable std::mutex mutex_;
    HardwareHealthSnapshot state_;
    std::optional<Clock::time_point> feedback_expected_since_;
};

}  // namespace lerobot_ros2_control
