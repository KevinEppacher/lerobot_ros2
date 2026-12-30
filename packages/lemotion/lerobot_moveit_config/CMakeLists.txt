cmake_minimum_required(VERSION 3.22)
project(lerobot_moveit_config)

find_package(ament_cmake REQUIRED)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  find_package(ament_cmake_mypy REQUIRED)
  list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_mypy)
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
  ament_mypy(CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/mypy.toml")
  find_package(ament_cmake_pytest REQUIRED)
  ament_add_pytest_test(test_robot_description test/test_robot_description.py)
endif()

install(DIRECTORY
  launch
  config
  rviz
  DESTINATION share/${PROJECT_NAME}
)


ament_package()
