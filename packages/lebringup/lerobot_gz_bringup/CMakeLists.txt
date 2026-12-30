cmake_minimum_required(VERSION 3.22)
project(lerobot_gz_bringup)

find_package(ament_cmake REQUIRED)

if(BUILD_TESTING)
  find_package(ament_cmake_ros REQUIRED)
  find_package(launch_testing_ament_cmake REQUIRED)
  add_launch_test(test/test_gazebo_modes.py TIMEOUT 120
    RUNNER "${ament_cmake_ros_DIR}/run_test_isolated.py")
  find_package(ament_cmake_mypy REQUIRED)
  list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_mypy)
  ament_mypy(CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/mypy.toml")
  find_package(ament_lint_auto REQUIRED)
  set(ament_cmake_copyright_FOUND TRUE)
  set(ament_cmake_flake8_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/flake8.ini")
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
endif()

install(DIRECTORY launch worlds DESTINATION share/${PROJECT_NAME})

ament_package()
