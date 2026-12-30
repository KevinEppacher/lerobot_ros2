cmake_minimum_required(VERSION 3.22)
project(lerobot_vision_bringup)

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
find_package(usb_cam REQUIRED)

############################################################
# Install
############################################################

# Install launch files and configuration
install(
    DIRECTORY
        launch
        config
    DESTINATION share/${PROJECT_NAME}
)

# Install command-line tools
install(
    PROGRAMS
        scripts/lerobot-list-cameras
    DESTINATION bin
)

# Install Bash completion
install(
  FILES config/bash_completion/lerobot-list-cameras.bash
  DESTINATION share/bash-completion/completions
  RENAME lerobot-list-cameras
)

############################################################
# Finalization
############################################################

if(BUILD_TESTING)
  find_package(ament_cmake_lint_cmake REQUIRED)
  find_package(ament_cmake_xmllint REQUIRED)
  find_package(ament_cmake_flake8 REQUIRED)
  find_package(ament_cmake_mypy REQUIRED)
  ament_lint_cmake()
  # RoboStack Jazzy's xmllint reports only the last file in each invocation.
  file(GLOB_RECURSE xml_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "*.xml" "*.urdf" "*.xacro" "*.srdf" "*.sdf")
  foreach(xml_file IN LISTS xml_files)
    string(REPLACE "/" "_" test_name "${xml_file}")
    ament_xmllint(TESTNAME "xmllint_${test_name}" "${xml_file}")
  endforeach()
  set(python_sources launch/camera_bringup.launch.py scripts/lerobot-list-cameras)
  ament_flake8(CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/flake8.ini" ${python_sources})
  ament_mypy(CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/mypy.toml" ${python_sources})
endif()

ament_package()
