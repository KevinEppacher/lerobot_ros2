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

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>

#include "hardware_interface/types/hardware_interface_type_values.hpp"
#include "lifecycle_msgs/msg/state.hpp"
#include "pluginlib/class_list_macros.hpp"
#include "rclcpp/logging.hpp"
#include "rclcpp/node.hpp"

namespace lerobot_ros2_control
{

namespace
{

using lifecycle_msgs::msg::State;
constexpr std::string_view kTemperatureInterface = "temperature";
constexpr std::string_view kVoltageInterface = "voltage";
constexpr std::string_view kLoadInterface = "load";
constexpr std::array<std::string_view, 6> kSupportedStateInterfaces{
    hardware_interface::HW_IF_POSITION,
    hardware_interface::HW_IF_VELOCITY,
    hardware_interface::HW_IF_CURRENT,
    kTemperatureInterface,
    kVoltageInterface,
    kLoadInterface};

void validateHardwareInterfaces(const hardware_interface::ComponentInfo & joint)
{
    const std::string context = "Joint '" + joint.name + "' ";
    if (joint.command_interfaces.size() != 1) {
        throw std::invalid_argument(context + "must have exactly one command interface");
    }
    if (joint.command_interfaces.front().name != hardware_interface::HW_IF_POSITION) {
        throw std::invalid_argument(context + "command interface must be 'position'");
    }

    std::unordered_set<std::string_view> declared_states;
    for (const auto & state : joint.state_interfaces) {
        const auto supported = std::ranges::find(kSupportedStateInterfaces, state.name);
        if (supported == kSupportedStateInterfaces.end()) {
            throw std::invalid_argument(context + "unsupported state: " + state.name);
        }
        if (!declared_states.insert(state.name).second) {
            throw std::invalid_argument(context + "duplicate state: " + state.name);
        }
    }
    if (!declared_states.contains(hardware_interface::HW_IF_POSITION)) {
        throw std::invalid_argument(context + "requires a position state interface");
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
    initializeRobotInfoPublisher();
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

    motor_monitoring_config_ = loadMotorMonitoringConfig();
    const auto prefix = parameters.find("joint_prefix");
    return prefix == parameters.end() ? "" : prefix->second;
}

MotorMonitoringConfig LeRobotSystemHardware::loadMotorMonitoringConfig() const
{
    const auto & parameters = info_.hardware_parameters;
    const auto read = [&parameters](const std::string & name, double fallback) {
        const auto found = parameters.find(name);
        if (found == parameters.end()) {
            return fallback;
        }
        try {
            std::size_t parsed{};
            const double value = std::stod(found->second, &parsed);
            if (parsed == found->second.size() && std::isfinite(value)) {
                return value;
            }
        } catch (const std::logic_error &) {
            // Report the parameter name and the invalid input below.
        }
        throw std::invalid_argument(name + " must be a finite number, got '" + found->second + "'");
    };

    MotorMonitoringConfig config;
    config.warning_ratio = read("motor_warning_ratio", config.warning_ratio);
    config.recovery_ratio = read("motor_recovery_ratio", config.recovery_ratio);
    config.voltage_warning_margin = read(
        "motor_voltage_warning_margin", config.voltage_warning_margin);
    config.voltage_recovery_margin = read(
        "motor_voltage_recovery_margin", config.voltage_recovery_margin);

    if (config.recovery_ratio < 0.0 || config.recovery_ratio >= config.warning_ratio ||
        config.warning_ratio > 1.0)
    {
        throw std::invalid_argument(
            "Expected 0 <= motor_recovery_ratio < motor_warning_ratio <= 1");
    }
    if (config.voltage_warning_margin <= 0.0 ||
        config.voltage_warning_margin >= config.voltage_recovery_margin ||
        config.voltage_recovery_margin >= 0.5)
    {
        throw std::invalid_argument(
            "Expected 0 < motor_voltage_warning_margin < motor_voltage_recovery_margin < 0.5");
    }
    return config;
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
    for (const auto & joint : info_.joints) {
        const auto prefix = joint.name + "/";
        const auto optional_name = [&](std::string_view name) {
            const auto & states = joint.state_interfaces;
            const bool declared = std::ranges::find(
                states, name, &hardware_interface::InterfaceInfo::name) != states.end();
            return declared ? prefix + std::string(name) : std::string{};
        };
        joint_interfaces_.push_back({
            prefix + hardware_interface::HW_IF_POSITION,
            optional_name(hardware_interface::HW_IF_VELOCITY),
            optional_name(hardware_interface::HW_IF_CURRENT),
            optional_name(kTemperatureInterface),
            optional_name(kVoltageInterface),
            optional_name(kLoadInterface)});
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
            get_node(), health_monitor_, info_.name, robot_config_.port, joints_, motor_monitor_);
    } catch (const std::exception & exception) {
        RCLCPP_WARN(
            get_logger(), "Could not initialize hardware diagnostics: %s", exception.what());
    }
}

void LeRobotSystemHardware::initializeRobotInfoPublisher()
{
    const auto node = get_node();
    const auto parameter = [this](const std::string & name) {
        const auto entry = info_.hardware_parameters.find(name);
        return entry == info_.hardware_parameters.end() ? std::string{} : entry->second;
    };

    lerobot_interfaces::msg::RobotInfo message;
    message.hardware_id = node->get_fully_qualified_name();
    message.robot_namespace = node->get_namespace();
    message.model = parameter("robot_model");
    message.robot_type = parameter("robot_type");
    message.gripper_type = parameter("gripper_type");
    message.hardware_plugin = robot_plugin_;
    message.port = robot_config_.port;
    message.baud_rate = robot_config_.baud_rate;

    const auto dof = parameter("dof");
    if (!dof.empty()) {
        const auto end = dof.data() + dof.size();
        unsigned value{};
        const auto parsed = std::from_chars(dof.data(), end, value);
        if (parsed.ec == std::errc{} && parsed.ptr == end &&
            value <= std::numeric_limits<uint8_t>::max())
        {
            message.dof = static_cast<uint8_t>(value);
        } else {
            RCLCPP_WARN(get_logger(), "Ignoring invalid robot metadata dof '%s'", dof.c_str());
        }
    }

    for (const auto & joint : joints_) {
        message.joint_names.push_back(joint.name);
        message.motor_ids.push_back(joint.servo_id);
    }

    try {
        const auto qos = rclcpp::QoS(1).reliable().transient_local();
        auto publisher = node->create_publisher<lerobot_interfaces::msg::RobotInfo>(
            "robot_info", qos);
        publisher->publish(message);
        robot_info_publisher_ = std::move(publisher);
    } catch (const std::exception & exception) {
        RCLCPP_WARN(get_logger(), "Could not publish robot information: %s", exception.what());
    }
}

void LeRobotSystemHardware::initializeMotorMonitoring()
{
    const auto configuration = hardware_.protectionConfiguration();
    motor_monitor_->configure(joints_.size(), configuration, motor_monitoring_config_);
    for (const auto & motor : configuration) {
        if (!motor.read_result) {
            error_reporter_.reportFailure(
                get_logger(), "read optional motor protection limits from", motor.read_result,
                info_.name, robot_config_.port, joints_);
        }
    }
}

void LeRobotSystemHardware::logMotorLimitTransitions(
    std::span<const MotorLimitTransition> transitions)
{
    for (const auto & transition : transitions) {
        const auto & observation = transition.observation;
        const auto & joint = joints_[observation.joint_index];
        const auto name = measurementName(observation.measurement);
        const auto unit = measurementUnit(observation.measurement);
        const auto motor_id = static_cast<unsigned int>(joint.servo_id);
        constexpr auto format = "Motor %u (%s): %s %s (%.3f / %.3f %s)";
        if (transition.state == MotorLimitState::VIOLATION) {
            RCLCPP_ERROR(get_logger(), format, motor_id, joint.name.c_str(), name.data(),
                "limit exceeded", observation.value, observation.limit, unit.data());
        } else if (transition.state == MotorLimitState::WARNING) {
            RCLCPP_WARN(get_logger(), format, motor_id, joint.name.c_str(), name.data(),
                "approaching limit", observation.value, observation.limit, unit.data());
        } else {
            RCLCPP_INFO(get_logger(), format, motor_id, joint.name.c_str(), name.data(),
                "returned to normal", observation.value, observation.limit, unit.data());
        }
    }
}

void LeRobotSystemHardware::reportHardwareFailure(
    std::string_view operation, const lerobot::Result & result)
{
    if (result.code == lerobot::ErrorCode::CONNECTION_LOST || !hardware_.isConnected()) {
        motor_monitor_->recordDisconnection();
    }
    health_monitor_->recordFailure(result);
    error_reporter_.reportFailure(
        get_logger(), operation, result, info_.name, robot_config_.port, joints_);
}

LeRobotSystemHardware::CallbackReturn
LeRobotSystemHardware::on_configure(const rclcpp_lifecycle::State &)
{
    motor_monitor_->recordDisconnection();
    try {
        const auto result = hardware_.configureAndConnect(robot_plugin_, robot_config_, joints_);
        if (!result) {
            health_monitor_->recordDisconnection();
            reportHardwareFailure("connect", result);
            return CallbackReturn::ERROR;
        }
        initializeMotorMonitoring();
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
    motor_monitor_->recordDisconnection();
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
    motor_monitor_->setTorqueEnabled(result.success());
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
        motor_monitor_->setTorqueEnabled(false);
        health_monitor_->recordFailure(
            {.code = lerobot::ErrorCode::UNKNOWN_ERROR, .detail = "Robot is not configured."});
        RCLCPP_ERROR(get_logger(), "Cannot deactivate hardware: robot is not configured");
        return CallbackReturn::ERROR;
    }

    const auto result = hardware_.setTorqueEnabled(false);
    motor_monitor_->setTorqueEnabled(false);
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
    motor_monitor_->invalidateFeedback();
    motor_monitor_->setTorqueEnabled(false);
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
        motor_monitor_->recordDisconnection();
        health_monitor_->setLifecycle(State::PRIMARY_STATE_FINALIZED, false);
    }
    return result;
}

hardware_interface::return_type
LeRobotSystemHardware::read(const rclcpp::Time &, const rclcpp::Duration &)
{
    const auto result = hardware_.readStates(joint_states_);
    if (!result) {
        motor_monitor_->invalidateFeedback();
        reportHardwareFailure("read states from", result);
        return hardware_interface::return_type::ERROR;
    }
    health_monitor_->recordFeedback();
    const auto transitions = motor_monitor_->evaluate(joint_states_);
    logMotorLimitTransitions(transitions);
    updateStateInterfaces();
    return hardware_interface::return_type::OK;
}

void LeRobotSystemHardware::updateStateInterfaces()
{
    const auto set_optional = [this](const std::string & interface, double value) {
        if (!interface.empty()) {
            set_state(interface, value);
        }
    };
    for (std::size_t i = 0; i < joint_interfaces_.size(); ++i) {
        const auto & interfaces = joint_interfaces_[i];
        const auto & state = joint_states_[i];
        set_state(interfaces.position, state.position);
        set_optional(interfaces.velocity, state.velocity);
        set_optional(interfaces.current, state.current);
        set_optional(interfaces.temperature, state.temperature);
        set_optional(interfaces.voltage, state.voltage);
        set_optional(interfaces.load, state.load);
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
    motor_monitor_->setTorqueEnabled(result.success() && !requested);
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
