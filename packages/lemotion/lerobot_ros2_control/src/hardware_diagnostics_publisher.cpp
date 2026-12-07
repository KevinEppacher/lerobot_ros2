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

#include "lerobot_ros2_control/hardware_diagnostics_publisher.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

#include "diagnostic_msgs/msg/diagnostic_status.hpp"
#include "rclcpp/node_interfaces/node_timers_interface.hpp"
#include "lifecycle_msgs/msg/state.hpp"

namespace lerobot_ros2_control
{
namespace
{

using diagnostic_msgs::msg::DiagnosticStatus;
using diagnostic_updater::DiagnosticStatusWrapper;
using lifecycle_msgs::msg::State;
using Clock = HardwareHealthMonitor::Clock;
constexpr char kTaskName[] = "Hardware Health";

// Jazzy Updater binds its timer callback to a raw this pointer. Delay registration until the
// executor can receive a timer handle that also owns the updater.
class UpdaterTimerRegistration : public rclcpp::node_interfaces::NodeTimersInterface
{
public:
    void add_timer(
        rclcpp::TimerBase::SharedPtr timer, rclcpp::CallbackGroup::SharedPtr group) override
    {
        timer_ = std::move(timer);
        group_ = std::move(group);
    }

    rclcpp::TimerBase::SharedPtr registerTimer(
        rclcpp::Node & node, const std::shared_ptr<diagnostic_updater::Updater> & owner)
    {
        rclcpp::TimerBase::SharedPtr handle(owner, timer_.get());
        node.get_node_timers_interface()->add_timer(handle, group_);
        timer_.reset();
        group_.reset();
        return handle;
    }

private:
    rclcpp::TimerBase::SharedPtr timer_;
    rclcpp::CallbackGroup::SharedPtr group_;
};

const char * communicationName(CommunicationStatus status)
{
    switch (status) {
        case CommunicationStatus::UNKNOWN: return "UNKNOWN";
        case CommunicationStatus::HEALTHY: return "HEALTHY";
        case CommunicationStatus::ERROR: return "ERROR";
        case CommunicationStatus::STALE: return "STALE";
    }
    return "UNKNOWN";
}

const char * lifecycleName(uint8_t id)
{
    switch (id) {
        case State::PRIMARY_STATE_UNCONFIGURED: return "UNCONFIGURED";
        case State::PRIMARY_STATE_INACTIVE: return "INACTIVE";
        case State::PRIMARY_STATE_ACTIVE: return "ACTIVE";
        case State::PRIMARY_STATE_FINALIZED: return "FINALIZED";
        default: return "UNKNOWN";
    }
}

std::string ageMs(std::optional<Clock::time_point> timestamp, Clock::time_point now)
{
    if (!timestamp) {
        return "unavailable";
    }
    const auto elapsed = std::max(now - *timestamp, Clock::duration::zero());
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

void summarize(DiagnosticStatusWrapper & status, const HardwareHealthSnapshot & snapshot)
{
    if (snapshot.fault_latched) {
        status.summary(DiagnosticStatus::ERROR,
            std::string(lerobot::getErrorMetadata(snapshot.last_error->code).description));
    } else if (snapshot.lifecycle_id != State::PRIMARY_STATE_ACTIVE) {
        status.summary(DiagnosticStatus::WARN, "Hardware is not active");
    } else if (snapshot.communication_status == CommunicationStatus::STALE) {
        status.summary(DiagnosticStatus::STALE, "Hardware feedback is stale");
    } else if (snapshot.communication_status == CommunicationStatus::HEALTHY) {
        status.summary(DiagnosticStatus::OK, "Hardware operational");
    } else {
        status.summary(DiagnosticStatus::WARN, "Waiting for hardware feedback");
    }
}

void addLastError(
    DiagnosticStatusWrapper & status, const HardwareHealthSnapshot & snapshot,
    const std::vector<JointCalibration> & joints, Clock::time_point now)
{
    if (!snapshot.last_error) {
        return;
    }
    const auto & error = *snapshot.last_error;
    status.add("last_error_code", std::string(lerobot::errorCodeToString(error.code)));
    status.add("last_error_code_value", static_cast<unsigned int>(error.code));
    status.add("last_error_age_ms", ageMs(snapshot.last_error_time, now));
    if (error.motor_id) {
        status.add("last_error_motor_id", *error.motor_id);
        const auto joint = std::find_if(joints.begin(), joints.end(), [&](const auto & item) {
            return item.servo_id == *error.motor_id;
        });
        if (joint != joints.end() && !joint->name.empty()) {
            status.add("last_error_joint_name", joint->name);
        }
    }
    if (error.native_error) {
        status.add("last_error_native_source", error.native_error->source);
        status.add("last_error_native_code", error.native_error->code);
        status.add("last_error_native_name", error.native_error->name);
    }
    if (!error.detail.empty()) {
        status.add("last_error_detail", error.detail);
    }
}

void addHealth(
    DiagnosticStatusWrapper & status, const HardwareHealthSnapshot & snapshot,
    Clock::time_point now)
{
    const auto code = snapshot.fault_latched ? snapshot.last_error->code : lerobot::ErrorCode::NONE;
    status.add("communication_status", communicationName(snapshot.communication_status));
    status.add("lifecycle_state", lifecycleName(snapshot.lifecycle_id));
    status.add("connection_established", snapshot.connection_established ? "true" : "false");
    status.add("guiding_mode_active", snapshot.guiding_mode_active ? "true" : "false");
    status.add("feedback_received", snapshot.last_successful_read ? "true" : "false");
    status.add("last_successful_read_age_ms", ageMs(snapshot.last_successful_read, now));
    status.add("fault_latched", snapshot.fault_latched ? "true" : "false");
    status.add("error_code", std::string(lerobot::errorCodeToString(code)));
    status.add("error_code_value", static_cast<unsigned int>(code));
}

void addMotorObservation(
    DiagnosticStatusWrapper & status, const std::string & key,
    const MotorLimitObservation & observation, Clock::time_point now)
{
    status.add(key + ".value", observation.value);
    status.add(key + ".limit", observation.limit);
    status.add(key + ".age_ms", ageMs(observation.time, now));
}

void addMotorViolations(
    DiagnosticStatusWrapper & status, const MotorDiagnosticSnapshot & snapshot,
    const std::vector<JointCalibration> & joints, bool feedback_fresh, Clock::time_point now)
{
    bool report_violation = false;
    for (const auto & entry : snapshot.violations) {
        if (!entry.last) {
            continue;
        }
        const auto & observation = *entry.last;
        const auto & joint = joints[observation.joint_index];
        const auto motor_id = static_cast<unsigned int>(joint.servo_id);
        const auto key = "motor." + std::to_string(motor_id) + "." +
            std::string(measurementName(observation.measurement));
        const bool active = feedback_fresh && entry.active;
        status.add(key + ".joint", joint.name);
        status.add(key + ".unit", std::string(measurementUnit(observation.measurement)));
        status.add(key + ".active", active ? "true" : "false");
        addMotorObservation(status, key + ".last", observation, now);
        if (entry.pending) {
            addMotorObservation(status, key + ".pending", *entry.pending, now);
        }
        report_violation = report_violation || active || entry.pending.has_value();
    }
    if (report_violation) {
        constexpr auto message = "Motor protection limit exceeded";
        if (status.level == DiagnosticStatus::STALE) {
            status.summary(DiagnosticStatus::ERROR, status.message + ". " + message);
        } else {
            status.mergeSummary(DiagnosticStatus::ERROR, message);
        }
    }
}

}  // namespace

HardwareDiagnosticsPublisher::HardwareDiagnosticsPublisher(
    const rclcpp::Node::SharedPtr & node, std::shared_ptr<const HardwareHealthMonitor> monitor,
    std::string hardware_name, std::string port, std::vector<JointCalibration> joints,
    std::shared_ptr<MotorHealthMonitor> motor_monitor)
{
    if (!node->has_parameter("diagnostic_updater.use_fqn")) {
        node->declare_parameter("diagnostic_updater.use_fqn", true);
    }
    const auto registration = std::make_shared<UpdaterTimerRegistration>();
    updater_ = std::make_shared<diagnostic_updater::Updater>(
        node->get_node_base_interface(), node->get_node_clock_interface(),
        node->get_node_logging_interface(), node->get_node_parameters_interface(),
        registration, node->get_node_topics_interface(), 1.0, DiagnosticStatus::WARN);
    updater_->setHardwareID(node->get_fully_qualified_name());
    updater_->add(kTaskName,
        [monitor = std::move(monitor), robot_namespace = std::string(node->get_namespace()),
            name = std::move(hardware_name), port = std::move(port), joints = std::move(joints),
            motor_monitor = std::move(motor_monitor)](
            DiagnosticStatusWrapper & status)
        {
            const auto now = Clock::now();
            const auto snapshot = monitor->snapshot(now);
            summarize(status, snapshot);
            status.add("robot_namespace", robot_namespace);
            status.add("hardware_name", name);
            status.add("port", port);
            addHealth(status, snapshot, now);
            addLastError(status, snapshot, joints, now);
            const auto motors = motor_monitor ?
                motor_monitor->takeDiagnosticSnapshot() : MotorDiagnosticSnapshot{};
            const auto monitored = snapshot.connection_established ? motors.monitored_motors : 0U;
            status.add("motor_monitoring_available", monitored > 0 ? "true" : "false");
            status.add("monitored_motors", monitored);
            addMotorViolations(status, motors, joints, monitored > 0 &&
                snapshot.communication_status == CommunicationStatus::HEALTHY, now);
        });
    timer_ = registration->registerTimer(*node, updater_);
}

HardwareDiagnosticsPublisher::~HardwareDiagnosticsPublisher()
{
    timer_->cancel();
    updater_->removeByName(kTaskName);
}

}  // namespace lerobot_ros2_control
