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
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "hardware_interface/hardware_info.hpp"
#include "hardware_interface/system_interface.hpp"
#include "hardware_interface/types/hardware_interface_return_values.hpp"
#include "lerobot_ros2_control/calibration.hpp"
#include "lerobot_ros2_control/hardware_diagnostics_publisher.hpp"
#include "lerobot_ros2_control/hardware_error_reporter.hpp"
#include "lerobot_ros2_control/joint_conversion.hpp"
#include "lerobot_ros2_control/robot_hardware.hpp"
#include "lerobot_interfaces/msg/robot_info.hpp"
#include "rclcpp/duration.hpp"
#include "rclcpp/publisher.hpp"
#include "rclcpp/service.hpp"
#include "rclcpp/time.hpp"
#include "rclcpp_lifecycle/node_interfaces/lifecycle_node_interface.hpp"
#include "std_srvs/srv/set_bool.hpp"
#include "yaml-cpp/yaml.h"

namespace lerobot_ros2_control
{

/**
 * @brief Provides a ros2_control system interface for LeRobot hardware.
 */
class LeRobotSystemHardware : public hardware_interface::SystemInterface
{
public:
    using CallbackReturn =
        rclcpp_lifecycle::node_interfaces::LifecycleNodeInterface::CallbackReturn;

    LeRobotSystemHardware() = default;

    /**
     * @brief Initializes the hardware interface from ros2_control parameters.
     *
     * @param params Hardware component parameters.
     * @return Lifecycle callback result.
     */
    CallbackReturn on_init(
        const hardware_interface::HardwareComponentInterfaceParams & params) override;

    /**
     * @brief Configures the robot backend and establishes the hardware connection.
     *
     * @param previous_state Previous lifecycle state.
     * @return Lifecycle callback result.
     */
    CallbackReturn on_configure(
        const rclcpp_lifecycle::State & previous_state) override;

    /**
     * @brief Cleans up resources used by the hardware interface.
     *
     * @param previous_state Previous lifecycle state.
     * @return Lifecycle callback result.
     */
    CallbackReturn on_cleanup(
        const rclcpp_lifecycle::State & previous_state) override;

    /**
     * @brief Activates the hardware interface.
     *
     * @param previous_state Previous lifecycle state.
     * @return Lifecycle callback result.
     */
    CallbackReturn on_activate(
        const rclcpp_lifecycle::State & previous_state) override;

    /**
     * @brief Deactivates the hardware interface.
     *
     * @param previous_state Previous lifecycle state.
     * @return Lifecycle callback result.
     */
    CallbackReturn on_deactivate(
        const rclcpp_lifecycle::State & previous_state) override;

    /// Delegates error handling to ros2_control and caches the resulting lifecycle state.
    CallbackReturn on_error(const rclcpp_lifecycle::State & previous_state) override;

    /// Delegates shutdown to ros2_control and caches the resulting lifecycle state.
    CallbackReturn on_shutdown(const rclcpp_lifecycle::State & previous_state) override;

    /**
     * @brief Reads motor positions and updates the joint states.
     *
     * @param time Current control loop time.
     * @param period Time elapsed since the previous update.
     * @return OK on success, otherwise ERROR.
     */
    hardware_interface::return_type read(
        const rclcpp::Time & time,
        const rclcpp::Duration & period) override;

    /**
     * @brief Writes joint commands to the robot hardware.
     *
     * @param time Current control loop time.
     * @param period Time elapsed since the previous update.
     * @return OK on success, otherwise ERROR.
     */
    hardware_interface::return_type write(
        const rclcpp::Time & time,
        const rclcpp::Duration & period) override;

private:
    std::string loadHardwareParameters();
    void loadJointCalibrations(const std::string & joint_prefix);
    void initializeInterfaceBindings();
    bool initializeGuidingModeService();

    /// Initializes diagnostics when the framework node and configuration are available.
    void initializeDiagnostics();

    /// Publishes the configured robot description once on the hardware node.
    void initializeRobotInfoPublisher();

    /// Installs the backend's cached limits and reports any optional retrieval failures.
    void initializeMotorMonitoring();

    /// Logs transitions already evaluated for the current feedback sample.
    void logMotorLimitTransitions(std::span<const MotorLimitTransition> transitions);

    /**
     * @brief Parses optional monitoring parameters from the hardware description.
     * @return Validated settings with defaults for omitted parameters.
     * @throws std::invalid_argument If a parameter is malformed or the boundaries are invalid.
     */
    [[nodiscard]] MotorMonitoringConfig loadMotorMonitoringConfig() const;

    /// Retains and logs a structured failure without changing the callback policy.
    void reportHardwareFailure(std::string_view operation, const lerobot::Result & result);

    bool synchronizeCommandsWithCurrentPosition();
    void updateStateInterfaces();
    bool collectPositionCommands();
    bool updateGuidingMode();
    void setGuidingModeCallback(
        const std::shared_ptr<std_srvs::srv::SetBool::Request> request,
        std::shared_ptr<std_srvs::srv::SetBool::Response> response);

    struct JointInterfaces
    {
        std::string position;
        std::string velocity;
        std::string current;
        std::string temperature;
        std::string voltage;
        std::string load;
    };

    std::string robot_plugin_;
    lerobot::RobotConfig robot_config_;
    std::string calibration_file_;
    std::vector<JointCalibration> joints_;

    RobotHardware hardware_;
    HardwareErrorReporter error_reporter_;
    std::shared_ptr<HardwareHealthMonitor> health_monitor_{
        std::make_shared<HardwareHealthMonitor>()};
    MotorMonitoringConfig motor_monitoring_config_;
    std::shared_ptr<MotorHealthMonitor> motor_monitor_{std::make_shared<MotorHealthMonitor>()};
    std::unique_ptr<HardwareDiagnosticsPublisher> diagnostics_publisher_;
    std::vector<JointInterfaces> joint_interfaces_;
    std::vector<JointFeedback> joint_states_;
    std::vector<double> joint_positions_;
    std::vector<double> position_commands_;

    std::atomic_bool guiding_mode_requested_{false};

    rclcpp::Publisher<lerobot_interfaces::msg::RobotInfo>::SharedPtr robot_info_publisher_;
    rclcpp::Service<std_srvs::srv::SetBool>::SharedPtr set_guiding_mode_service_;
};

}  // namespace lerobot_ros2_control
