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

#include "lerobot_ros2_control/lerobot_system_hardware.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "hardware_interface/types/hardware_interface_type_values.hpp"
#include "lifecycle_msgs/msg/state.hpp"
#include "pluginlib/class_list_macros.hpp"
#include "rclcpp/logging.hpp"

namespace lerobot_ros2_control
{

namespace
{

using lifecycle_msgs::msg::State;

void validateHardwareInterfaces(const hardware_interface::ComponentInfo & joint)
{
    const std::string context = "Joint '" + joint.name + "' ";
    if (joint.command_interfaces.size() != 1) {
        throw std::invalid_argument(context + "must have exactly one command interface");
    }
    if (joint.state_interfaces.size() != 3) {
        throw std::invalid_argument(
            context + "must have exactly three state interfaces (position, velocity, current)");
    }
    if (joint.command_interfaces.front().name != hardware_interface::HW_IF_POSITION) {
        throw std::invalid_argument(context + "command interface must be 'position'");
    }

    const char * const state_interfaces[] = {
        hardware_interface::HW_IF_POSITION,
        hardware_interface::HW_IF_VELOCITY,
        hardware_interface::HW_IF_CURRENT};
    for (std::size_t i = 0; i < joint.state_interfaces.size(); ++i) {
        if (joint.state_interfaces[i].name != state_interfaces[i]) {
            throw std::invalid_argument(
                context + "state interface must be '" + state_interfaces[i] + "'");
        }
    }
}

}  // namespace

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_init(
    const hardware_interface::HardwareComponentInterfaceParams & params)
{
    if (SystemInterface::on_init(params) != CallbackReturn::SUCCESS) {
        return CallbackReturn::ERROR;
    }

    try {
        const auto joint_prefix = loadHardwareParameters();
        loadJointCalibrations(joint_prefix);
        initializeInterfaceBindings();
        RCLCPP_INFO(
            get_logger(), "%s", formatJointCalibration(calibration_file_, joints_).c_str());
    } catch (const std::exception & exception) {
        RCLCPP_ERROR(get_logger(), "%s", exception.what());
        return CallbackReturn::ERROR;
    }

    if (!initializeGuidingModeService()) {
        return CallbackReturn::ERROR;
    }
    initializeDiagnostics();
    return CallbackReturn::SUCCESS;
}

std::string LeRobotSystemHardware::loadHardwareParameters()
{
    const auto & parameters = info_.hardware_parameters;
    try {
        robot_plugin_ = parameters.at("robot_plugin");
        robot_config_.port = parameters.at("port");
        robot_config_.baud_rate = static_cast<uint32_t>(std::stoul(parameters.at("baud_rate")));
        calibration_file_ = parameters.at("calibration_file");
    } catch (const std::exception & exception) {
        throw std::invalid_argument(
            std::string("Failed to read hardware parameters: ") + exception.what());
    }

    const auto prefix = parameters.find("joint_prefix");
    return prefix == parameters.end() ? "" : prefix->second;
}

void LeRobotSystemHardware::loadJointCalibrations(const std::string & joint_prefix)
{
    YAML::Node calibration;
    try {
        calibration = loadCalibrationFile(calibration_file_);
    } catch (const std::exception &) {
        hardware_.cleanup();
        throw;
    }

    joints_.clear();
    joints_.reserve(info_.joints.size());

    for (const auto & joint : info_.joints) {
        YAML::Node entry;
        try {
            entry = calibrationForJoint(calibration, joint.name, joint_prefix);
        } catch (const std::exception & exception) {
            throw std::invalid_argument(
                std::string("Failed to look up calibration: ") + exception.what());
        }

        validateHardwareInterfaces(joint);
        const auto & command = joint.command_interfaces.front();
        joints_.push_back(loadJointCalibration(entry, joint.name, command.min, command.max));
    }

    try {
        validateUniqueServoIds(joints_);
    } catch (const std::exception & exception) {
        throw std::invalid_argument(
            std::string("Invalid servo configuration: ") + exception.what());
    }
}

void LeRobotSystemHardware::initializeInterfaceBindings()
{
    joint_interfaces_.clear();
    joint_interfaces_.reserve(joints_.size());
    for (const auto & joint : joints_) {
        const auto prefix = joint.name + "/";
        joint_interfaces_.push_back({
            prefix + hardware_interface::HW_IF_POSITION,
            prefix + hardware_interface::HW_IF_VELOCITY,
            prefix + hardware_interface::HW_IF_CURRENT});
    }
    joint_states_.resize(joints_.size());
    joint_positions_.resize(joints_.size());
    position_commands_.resize(joints_.size());
}

bool LeRobotSystemHardware::initializeGuidingModeService()
{
    const auto node = get_node();
    if (!node) {
        RCLCPP_ERROR(get_logger(), "Framework-managed hardware node is not available");
        return false;
    }

    set_guiding_mode_service_ = node->create_service<std_srvs::srv::SetBool>(
        "~/set_guiding_mode",
        [this](const std::shared_ptr<std_srvs::srv::SetBool::Request> request,
            std::shared_ptr<std_srvs::srv::SetBool::Response> response)
        {setGuidingModeCallback(request, response);});
    return true;
}

void LeRobotSystemHardware::initializeDiagnostics()
{
    if (diagnostics_publisher_) {
        return;
    }
    health_monitor_->setLifecycle(State::PRIMARY_STATE_UNCONFIGURED, false);
    try {
        diagnostics_publisher_ = std::make_unique<HardwareDiagnosticsPublisher>(
            get_node(), health_monitor_, info_.name, robot_config_.port, joints_);
    } catch (const std::exception & exception) {
        RCLCPP_WARN(
            get_logger(), "Could not initialize hardware diagnostics: %s", exception.what());
    }
}

void LeRobotSystemHardware::reportHardwareFailure(
    std::string_view operation, const lerobot::Result & result)
{
    health_monitor_->recordFailure(result);
    error_reporter_.reportFailure(
        get_logger(), operation, result, info_.name, robot_config_.port, joints_);
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_configure(const rclcpp_lifecycle::State &)
{
    try {
        const auto result = hardware_.configureAndConnect(robot_plugin_, robot_config_, joints_);
        if (!result) {
            health_monitor_->recordDisconnection();
            reportHardwareFailure("connect", result);
            return CallbackReturn::ERROR;
        }
        health_monitor_->recordConnection();
        health_monitor_->setLifecycle(State::PRIMARY_STATE_INACTIVE, false);
        return CallbackReturn::SUCCESS;
    } catch (const std::exception & exception) {
        if (!hardware_.isConnected()) {
            health_monitor_->recordDisconnection();
        }
        health_monitor_->recordFailure(
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = exception.what()});
        RCLCPP_ERROR(
            get_logger(), "Failed to configure robot plugin '%s': %s",
            robot_plugin_.c_str(), exception.what());
        return CallbackReturn::ERROR;
    }
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_cleanup(const rclcpp_lifecycle::State &)
{
    hardware_.cleanup();
    health_monitor_->recordDisconnection();
    guiding_mode_requested_.store(false);
    health_monitor_->setGuidingModeActive(false);
    health_monitor_->setLifecycle(State::PRIMARY_STATE_UNCONFIGURED, false);
    return CallbackReturn::SUCCESS;
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_activate(const rclcpp_lifecycle::State &)
{
    if (!hardware_.isConnected()) {
        health_monitor_->recordFailure(
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not configured."});
        RCLCPP_ERROR(get_logger(), "Cannot activate hardware: robot is not configured");
        return CallbackReturn::ERROR;
    }

    if (!synchronizeCommandsWithCurrentPosition()) {
        return CallbackReturn::ERROR;
    }

    const auto result = hardware_.setTorqueEnabled(true);
    if (!result) {
        reportHardwareFailure("enable torque on", result);
        return CallbackReturn::ERROR;
    }

    guiding_mode_requested_.store(false);
    health_monitor_->setGuidingModeActive(false);
    health_monitor_->setLifecycle(State::PRIMARY_STATE_ACTIVE, true);
    return CallbackReturn::SUCCESS;
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_deactivate(const rclcpp_lifecycle::State &)
{
    if (!hardware_.isConnected()) {
        health_monitor_->recordFailure(
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not configured."});
        RCLCPP_ERROR(get_logger(), "Cannot deactivate hardware: robot is not configured");
        return CallbackReturn::ERROR;
    }

    const auto result = hardware_.setTorqueEnabled(false);
    if (!result) {
        reportHardwareFailure("disable torque on", result);
        return CallbackReturn::ERROR;
    }

    guiding_mode_requested_.store(false);
    health_monitor_->setGuidingModeActive(false);
    health_monitor_->setLifecycle(State::PRIMARY_STATE_INACTIVE, false);
    return CallbackReturn::SUCCESS;
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_error(const rclcpp_lifecycle::State & previous_state)
{
    const auto result = SystemInterface::on_error(previous_state);
    const auto id = result == CallbackReturn::SUCCESS ?
        State::PRIMARY_STATE_UNCONFIGURED : State::PRIMARY_STATE_FINALIZED;
    health_monitor_->setLifecycle(id, false);
    return result;
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_shutdown(const rclcpp_lifecycle::State & previous_state)
{
    const auto result = SystemInterface::on_shutdown(previous_state);
    if (result == CallbackReturn::SUCCESS) {
        health_monitor_->setLifecycle(State::PRIMARY_STATE_FINALIZED, false);
    }
    return result;
}

hardware_interface::return_type
LeRobotSystemHardware::read(const rclcpp::Time &, const rclcpp::Duration &)
{
    const auto result = hardware_.readStates(joint_states_);
    if (!result) {
        reportHardwareFailure("read states from", result);
        return hardware_interface::return_type::ERROR;
    }
    health_monitor_->recordFeedback();
    updateStateInterfaces();
    return hardware_interface::return_type::OK;
}

void LeRobotSystemHardware::updateStateInterfaces()
{
    for (std::size_t i = 0; i < joint_interfaces_.size(); ++i) {
        const auto & interfaces = joint_interfaces_[i];
        const auto & state = joint_states_[i];
        set_state(interfaces.position, state.position);
        set_state(interfaces.velocity, state.velocity);
        set_state(interfaces.current, state.current);
    }
}

hardware_interface::return_type
LeRobotSystemHardware::write(const rclcpp::Time &, const rclcpp::Duration &)
{
    using hardware_interface::return_type;
    if (!hardware_.isConnected()) {
        health_monitor_->recordFailure(
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not configured."});
        RCLCPP_ERROR(get_logger(), "Cannot write hardware: robot is not configured");
        return return_type::ERROR;
    }
    if (!updateGuidingMode()) {
        return return_type::ERROR;
    }
    if (hardware_.isGuidingModeActive()) {
        return return_type::OK;
    }
    if (!collectPositionCommands()) {
        return return_type::ERROR;
    }

    const auto write_result = hardware_.writePositions(position_commands_);
    if (write_result.outcome == PositionWriteOutcome::FAILED) {
        reportHardwareFailure("write positions to", write_result.result);
        return return_type::ERROR;
    }
    if (write_result.outcome == PositionWriteOutcome::REJECTED) {
        RCLCPP_WARN(
            get_logger(), "Joint command outside supported hardware range, holding position");
    }
    return return_type::OK;
}

bool LeRobotSystemHardware::collectPositionCommands()
{
    for (std::size_t i = 0; i < joint_interfaces_.size(); ++i) {
        const double command = get_command(joint_interfaces_[i].position);
        if (!std::isfinite(command)) {
            RCLCPP_ERROR(
                get_logger(), "Invalid position command for joint '%s'", joints_[i].name.c_str());
            return false;
        }
        position_commands_[i] = command;
    }
    return true;
}

bool LeRobotSystemHardware::synchronizeCommandsWithCurrentPosition()
{
    const auto result = hardware_.readPositions(joint_positions_);
    if (!result) {
        reportHardwareFailure("read positions from", result);
        return false;
    }

    for (std::size_t i = 0; i < joint_interfaces_.size(); ++i) {
        const auto & position_interface = joint_interfaces_[i].position;
        set_state(position_interface, joint_positions_[i]);
        set_command(position_interface, joint_positions_[i]);
    }
    return true;
}

bool LeRobotSystemHardware::updateGuidingMode()
{
    const bool requested = guiding_mode_requested_.load();
    if (requested == hardware_.isGuidingModeActive()) {
        return true;
    }

    if (!requested && !synchronizeCommandsWithCurrentPosition()) {
        return false;
    }
    const auto result = hardware_.setGuidingMode(requested);
    if (!result) {
        reportHardwareFailure(requested ? "disable torque on" : "enable torque on", result);
        return false;
    }

    health_monitor_->setGuidingModeActive(requested);
    RCLCPP_INFO(get_logger(), "Guiding mode %s", requested ? "enabled" : "disabled");
    return true;
}

void LeRobotSystemHardware::setGuidingModeCallback(
    const std::shared_ptr<std_srvs::srv::SetBool::Request> request,
    std::shared_ptr<std_srvs::srv::SetBool::Response> response)
{
    guiding_mode_requested_.store(request->data);
    response->success = true;
    response->message = request->data ? "Guiding mode requested" : "Guiding mode disable requested";
}

}  // namespace lerobot_ros2_control

PLUGINLIB_EXPORT_CLASS(
    lerobot_ros2_control::LeRobotSystemHardware,
    hardware_interface::SystemInterface)
