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

#include <array>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <map>
#include <mutex>
#include <thread>

#include "diagnostic_msgs/msg/diagnostic_array.hpp"
#include "gtest/gtest.h"
#include "lerobot_ros2_control/hardware_diagnostics_publisher.hpp"
#include "lerobot_ros2_control/robot_hardware.hpp"
#include "lifecycle_msgs/msg/state.hpp"
#include "rclcpp/rclcpp.hpp"

namespace lerobot_ros2_control
{
namespace
{

using namespace std::chrono_literals;
using diagnostic_msgs::msg::DiagnosticArray;
using diagnostic_msgs::msg::DiagnosticStatus;
using lifecycle_msgs::msg::State;

std::string value(const DiagnosticStatus & status, const std::string & key)
{
    for (const auto & item : status.values) {
        if (item.key == key) {
            return item.value;
        }
    }
    return {};
}

class HardwareDiagnosticsPublisherTest : public testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        rclcpp::init(0, nullptr);
    }

    static void TearDownTestSuite()
    {
        rclcpp::shutdown();
    }

    bool waitForStatus(const std::string & id, uint8_t level)
    {
        const auto deadline = HardwareHealthMonitor::Clock::now() + 2s;
        while (HardwareHealthMonitor::Clock::now() < deadline) {
            executor_.spin_some();
            const auto found = statuses_.find(id);
            if (found != statuses_.end() && found->second.level == level) {
                return true;
            }
            std::this_thread::sleep_for(5ms);
        }
        return false;
    }

    rclcpp::NodeOptions options_{rclcpp::NodeOptions().parameter_overrides(
        {rclcpp::Parameter("diagnostic_updater.period", 0.02)})};
    rclcpp::Node::SharedPtr listener_{std::make_shared<rclcpp::Node>("health_listener")};
    std::map<std::string, DiagnosticStatus> statuses_;
    rclcpp::Subscription<DiagnosticArray>::SharedPtr subscriber_{
        listener_->create_subscription<DiagnosticArray>(
            "/diagnostics", 10, [this](const DiagnosticArray & message) {
                for (const auto & status : message.status) {
                    if (!status.values.empty()) {
                        statuses_[status.hardware_id] = status;
                    }
                }
            })};
    rclcpp::executors::SingleThreadedExecutor executor_;
};

TEST_F(HardwareDiagnosticsPublisherTest, PublishesHealthAndRetainedError)
{
    auto node = std::make_shared<rclcpp::Node>("arm", "/leader", options_);
    auto monitor = std::make_shared<HardwareHealthMonitor>();
    monitor->setLifecycle(State::PRIMARY_STATE_UNCONFIGURED, false);
    HardwareDiagnosticsPublisher publisher(
        node, monitor, "arm", "/dev/virtual", {{"joint_4", 0, 0, 0.0, 0.0, 4}});
    executor_.add_node(node);
    executor_.add_node(listener_);
    const std::string id = "/leader/arm";

    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::WARN));
    EXPECT_EQ(statuses_.at(id).name, "/leader/arm: Hardware Health");
    EXPECT_EQ(value(statuses_.at(id), "robot_namespace"), "/leader");
    EXPECT_EQ(value(statuses_.at(id), "motor_monitoring_available"), "false");
    EXPECT_EQ(value(statuses_.at(id), "monitored_motors"), "0");
    EXPECT_EQ(value(statuses_.at(id), "last_successful_read_age_ms"), "unavailable");
    monitor->recordConnection();
    monitor->setLifecycle(
        State::PRIMARY_STATE_ACTIVE, true, HardwareHealthMonitor::Clock::now() - 1s);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::STALE));
    EXPECT_EQ(value(statuses_.at(id), "communication_status"), "STALE");
    monitor->recordFeedback();
    monitor->setGuidingModeActive(true);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::OK));
    EXPECT_EQ(value(statuses_.at(id), "guiding_mode_active"), "true");

    monitor->recordFailure({
        lerobot::ErrorCode::COMMUNICATION_ERROR, 4,
        lerobot::NativeError{"driver", 7, "INVALID_HEADER"}, "Invalid header."});
    monitor->setLifecycle(State::PRIMARY_STATE_UNCONFIGURED, false);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::ERROR));
    const auto & status = statuses_.at(id);
    EXPECT_EQ(status.message, "An error occurred during hardware communication.");
    EXPECT_EQ(value(status, "lifecycle_state"), "UNCONFIGURED");
    EXPECT_EQ(value(status, "error_code"), "COMMUNICATION_ERROR");
    EXPECT_EQ(value(status, "last_error_motor_id"), "4");
    EXPECT_EQ(value(status, "last_error_joint_name"), "joint_4");
    EXPECT_EQ(value(status, "last_error_native_source"), "driver");
    EXPECT_EQ(value(status, "last_error_native_code"), "7");
    EXPECT_EQ(value(status, "last_error_native_name"), "INVALID_HEADER");
    EXPECT_EQ(value(status, "last_error_detail"), "Invalid header.");
    std::cout << status.name << " [" << value(status, "error_code") << "] " << status.message
              << " Motor " << value(status, "last_error_motor_id")
              << ", " << value(status, "last_error_joint_name")
              << ", " << value(status, "last_error_native_name") << "\n";
}

TEST_F(HardwareDiagnosticsPublisherTest, NamespacedRobotsShareTheStandardTopic)
{
    auto leader = std::make_shared<rclcpp::Node>("arm", "/leader", options_);
    auto follower = std::make_shared<rclcpp::Node>("arm", "/follower", options_);
    auto monitor = std::make_shared<HardwareHealthMonitor>();
    monitor->recordFailure({.code = lerobot::ErrorCode::CONNECTION_FAILED});
    HardwareDiagnosticsPublisher first(leader, monitor, "arm", "/dev/virtual0", {});
    HardwareDiagnosticsPublisher second(follower, monitor, "arm", "/dev/virtual1", {});
    executor_.add_node(listener_);
    executor_.add_node(leader);
    executor_.add_node(follower);
    ASSERT_TRUE(waitForStatus("/leader/arm", DiagnosticStatus::ERROR));
    ASSERT_TRUE(waitForStatus("/follower/arm", DiagnosticStatus::ERROR));
    EXPECT_EQ(statuses_.at("/follower/arm").name, "/follower/arm: Hardware Health");
    EXPECT_EQ(value(statuses_.at("/follower/arm"), "last_error_motor_id"), "");
    EXPECT_EQ(value(statuses_.at("/follower/arm"), "last_error_joint_name"), "");
}

TEST_F(HardwareDiagnosticsPublisherTest, PublishesRecoveredViolationOnceThenRetainsHistory)
{
    auto node = std::make_shared<rclcpp::Node>("arm", "/protection", options_);
    auto health = std::make_shared<HardwareHealthMonitor>();
    auto protection = std::make_shared<MotorHealthMonitor>();
    const std::array config{lerobot::JointProtectionConfiguration{.limits = {
        .max_temperature = 70.0, .max_current = 3.0}}};
    protection->configure(1, config);
    health->recordConnection();
    health->setLifecycle(State::PRIMARY_STATE_ACTIVE, true);
    health->recordFeedback();

    HardwareDiagnosticsPublisher publisher(
        node, health, "arm", "/dev/virtual", {{"joint_4", 0, 0, 0, 0, 4}}, protection);
    executor_.add_node(node);
    executor_.add_node(listener_);
    const std::string id = "/protection/arm";

    const std::array near_limit{JointFeedback{.temperature = 58.0}};
    ASSERT_EQ(protection->evaluate(near_limit).size(), 1U);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::OK));
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.active"), "");
    EXPECT_EQ(value(statuses_.at(id), "motor_monitoring_available"), "true");
    EXPECT_EQ(value(statuses_.at(id), "monitored_motors"), "1");
    statuses_.erase(id);

    const std::array high{JointFeedback{.current = 3.1, .temperature = 71.0}};
    const std::array normal{JointFeedback{.current = 1.0, .temperature = 40.0}};
    ASSERT_EQ(protection->evaluate(high).size(), 2U);
    ASSERT_EQ(protection->evaluate(normal).size(), 2U);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::ERROR));
    EXPECT_EQ(value(statuses_.at(id), "communication_status"), "HEALTHY");
    EXPECT_EQ(value(statuses_.at(id), "error_code"), "NONE");
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.active"), "false");
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.pending.value"), "71");
    EXPECT_EQ(value(statuses_.at(id), "motor.4.current.pending.limit"), "3");

    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::OK));
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.last.value"), "71");
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.pending.value"), "");
    protection->recordDisconnection();
    health->recordDisconnection();
    health->setLifecycle(State::PRIMARY_STATE_UNCONFIGURED, false);
    ASSERT_TRUE(waitForStatus(id, DiagnosticStatus::WARN));
    EXPECT_EQ(value(statuses_.at(id), "motor_monitoring_available"), "false");
    EXPECT_EQ(value(statuses_.at(id), "monitored_motors"), "0");
    EXPECT_EQ(value(statuses_.at(id), "motor.4.temperature.last.value"), "71");
}

TEST_F(HardwareDiagnosticsPublisherTest, DestroyPublisherWhileExecutorRuns)
{
    auto node = std::make_shared<rclcpp::Node>("target", "/lifetime", options_);
    auto reference_node = std::make_shared<rclcpp::Node>("reference", "/lifetime", options_);
    auto monitor = std::make_shared<HardwareHealthMonitor>();
    std::weak_ptr<HardwareHealthMonitor> monitor_lifetime = monitor;
    auto publisher = std::make_unique<HardwareDiagnosticsPublisher>(
        node, std::move(monitor), "target", "/dev/virtual", std::vector<JointCalibration>{});
    HardwareDiagnosticsPublisher reference(
        reference_node, std::make_shared<HardwareHealthMonitor>(), "reference", "/dev/virtual", {});

    const auto group = node->get_node_base_interface()->get_default_callback_group();
    auto dispatched_timer = group->find_timer_ptrs_if(
        [](const rclcpp::TimerBase::SharedPtr &) {return true;});
    ASSERT_TRUE(dispatched_timer);
    const auto callback_data = dispatched_timer->call();
    ASSERT_TRUE(callback_data);

    std::mutex mutex;
    std::condition_variable received;
    int target_count = 0;
    int reference_count = 0;
    const auto subscription = listener_->create_subscription<DiagnosticArray>(
        "/diagnostics", 10, [&](const DiagnosticArray & message) {
            const std::lock_guard lock(mutex);
            for (const auto & status : message.status) {
                if (status.values.empty()) {
                    continue;
                }
                target_count += status.hardware_id == "/lifetime/target";
                reference_count += status.hardware_id == "/lifetime/reference";
            }
            received.notify_one();
        });
    executor_.add_node(node);
    executor_.add_node(reference_node);
    executor_.add_node(listener_);
    std::jthread worker([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            executor_.spin_once(10ms);
        }
    });

    std::unique_lock lock(mutex);
    ASSERT_TRUE(received.wait_for(lock, 2s, [&]() {return target_count > 0;}));
    lock.unlock();
    publisher.reset();
    EXPECT_TRUE(monitor_lifetime.expired());
    EXPECT_TRUE(dispatched_timer->is_canceled());
    // An executor may already have selected a callback when cancellation occurs.
    dispatched_timer->execute_callback(callback_data);
    dispatched_timer.reset();

    lock.lock();
    const int pending = reference_count + 5;
    ASSERT_TRUE(received.wait_for(lock, 2s, [&]() {return reference_count >= pending;}));
    const int remaining = target_count;
    const int observed = reference_count + 5;
    ASSERT_TRUE(received.wait_for(lock, 2s, [&]() {return reference_count >= observed;}));
    EXPECT_EQ(target_count, remaining);
}

}  // namespace
}  // namespace lerobot_ros2_control
