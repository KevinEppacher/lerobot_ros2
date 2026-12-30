cmake_minimum_required(VERSION 3.22)
project(lerobot_ros2_control)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

############################################################
# Find Required Packages
############################################################

find_package(ament_cmake REQUIRED)
find_package(diagnostic_msgs REQUIRED)
find_package(diagnostic_updater REQUIRED)
find_package(hardware_interface REQUIRED)
find_package(lifecycle_msgs REQUIRED)
find_package(lerobot_cpp REQUIRED)
find_package(lerobot_interfaces REQUIRED)
find_package(pluginlib REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_lifecycle REQUIRED)
find_package(yaml-cpp REQUIRED)
find_package(std_srvs REQUIRED)

############################################################
# Build
############################################################

add_library(${PROJECT_NAME} SHARED
    src/calibration.cpp
    src/hardware_diagnostics_publisher.cpp
    src/hardware_error_reporter.cpp
    src/hardware_health_monitor.cpp
    src/joint_conversion.cpp
    src/lerobot_system_hardware.cpp
    src/motor_health_monitor.cpp
    src/robot_hardware.cpp
)

target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

ament_target_dependencies(${PROJECT_NAME}
    diagnostic_msgs
    diagnostic_updater
    hardware_interface
    lifecycle_msgs
    lerobot_cpp
    lerobot_interfaces
    pluginlib
    rclcpp
    rclcpp_lifecycle
    std_srvs
)

target_link_libraries(${PROJECT_NAME}
    yaml-cpp
)

pluginlib_export_plugin_description_file(
    hardware_interface
    lerobot_ros2_control.xml
)

############################################################
# Installation
############################################################

install(
    TARGETS ${PROJECT_NAME}
    EXPORT export_${PROJECT_NAME}
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)

install(
    DIRECTORY include/
    DESTINATION include
)

############################################################
# Linting and Testing
############################################################

if(BUILD_TESTING)
    find_package(ament_cmake_gtest REQUIRED)
    find_package(ament_lint_auto REQUIRED)

    find_package(ament_cmake_cppcheck REQUIRED)
    list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_cppcheck)
    ament_cppcheck(LIBRARIES googletest INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include")
    find_package(ament_cmake_xmllint REQUIRED)
    list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_xmllint)
    # RoboStack Jazzy's xmllint reports only the last file in each invocation.
    file(GLOB_RECURSE xml_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
      "*.xml" "*.urdf" "*.xacro" "*.srdf" "*.sdf")
    foreach(xml_file IN LISTS xml_files)
      string(REPLACE "/" "_" test_name "${xml_file}")
      ament_xmllint(TESTNAME "xmllint_${test_name}" "${xml_file}")
    endforeach()
    ament_lint_auto_find_test_dependencies()

    ament_add_gtest(test_calibration
        test/test_calibration.cpp
    )

    target_link_libraries(test_calibration
        ${PROJECT_NAME}
    )

    ament_add_gtest(test_hardware_error_reporter
        test/test_hardware_error_reporter.cpp
        ENV RCUTILS_LOGGING_USE_STDOUT=0 RCUTILS_CONSOLE_OUTPUT_FORMAT=[{name}]\ {message}
    )

    target_link_libraries(test_hardware_error_reporter
        ${PROJECT_NAME}
    )
    ament_add_gtest(test_hardware_health_monitor test/test_hardware_health_monitor.cpp)
    target_link_libraries(test_hardware_health_monitor ${PROJECT_NAME})
    ament_add_gtest(test_motor_health_monitor test/test_motor_health_monitor.cpp)
    target_link_libraries(test_motor_health_monitor ${PROJECT_NAME})

    ament_add_gtest(test_hardware_diagnostics_publisher test/test_hardware_diagnostics_publisher.cpp)
    target_link_libraries(test_hardware_diagnostics_publisher ${PROJECT_NAME})
endif()

############################################################
# Export
############################################################

ament_export_targets(
    export_${PROJECT_NAME}
    HAS_LIBRARY_TARGET
)

ament_export_include_directories(include)

ament_export_dependencies(
    diagnostic_msgs
    diagnostic_updater
    hardware_interface
    lifecycle_msgs
    lerobot_cpp
    lerobot_interfaces
    pluginlib
    rclcpp
    rclcpp_lifecycle
    std_srvs
    yaml-cpp
)

############################################################
# Finalization
############################################################

ament_package()
