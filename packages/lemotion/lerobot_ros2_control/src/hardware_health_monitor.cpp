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

#include "lerobot_ros2_control/hardware_health_monitor.hpp"

#include <algorithm>

namespace lerobot_ros2_control
{

HardwareHealthMonitor::HardwareHealthMonitor(Clock::duration feedback_timeout)
: feedback_timeout_(feedback_timeout)
{
}

void HardwareHealthMonitor::recordConnection()
{
    const std::lock_guard lock(mutex_);
    state_.connection_established = true;
    state_.guiding_mode_active = false;
    state_.fault_latched = false;
    last_read_.store(Clock::time_point::min(), std::memory_order_relaxed);
}

void HardwareHealthMonitor::recordDisconnection()
{
    const std::lock_guard lock(mutex_);
    state_.connection_established = false;
    last_read_.store(Clock::time_point::min(), std::memory_order_relaxed);
    feedback_expected_since_.reset();
}

void HardwareHealthMonitor::recordFeedback(Clock::time_point now) noexcept
{
    last_read_.store(now, std::memory_order_relaxed);
}

void HardwareHealthMonitor::recordFailure(const lerobot::Result & result, Clock::time_point now)
{
    if (result) {
        return;
    }
    const std::lock_guard lock(mutex_);
    state_.last_error = result;
    state_.last_error_time = now;
    state_.fault_latched = true;
}

void HardwareHealthMonitor::setLifecycle(
    uint8_t id, bool feedback_expected, Clock::time_point now)
{
    const std::lock_guard lock(mutex_);
    state_.lifecycle_id = id;
    if (feedback_expected) {
        feedback_expected_since_ = now;
    } else {
        feedback_expected_since_.reset();
    }
}

void HardwareHealthMonitor::setGuidingModeActive(bool active)
{
    const std::lock_guard lock(mutex_);
    state_.guiding_mode_active = active;
}

void HardwareHealthMonitor::reset()
{
    const std::lock_guard lock(mutex_);
    state_ = {};
    feedback_expected_since_.reset();
    last_read_.store(Clock::time_point::min(), std::memory_order_relaxed);
}

HardwareHealthSnapshot HardwareHealthMonitor::snapshot(Clock::time_point now) const
{
    const std::lock_guard lock(mutex_);
    auto copy = state_;
    const auto last_read = last_read_.load(std::memory_order_relaxed);
    if (last_read != Clock::time_point::min()) {
        copy.last_successful_read = last_read;
    }
    const bool stale = feedback_expected_since_ &&
        now - std::max(*feedback_expected_since_, last_read) >= feedback_timeout_;
    const bool fresh = copy.last_successful_read &&
        (!feedback_expected_since_ || last_read >= *feedback_expected_since_) &&
        now - last_read < feedback_timeout_;

    if (copy.fault_latched) {
        copy.communication_status = CommunicationStatus::ERROR;
    } else if (stale) {
        copy.communication_status = CommunicationStatus::STALE;
    } else if (fresh) {
        copy.communication_status = CommunicationStatus::HEALTHY;
    }
    return copy;
}

}  // namespace lerobot_ros2_control
