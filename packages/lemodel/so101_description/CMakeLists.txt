cmake_minimum_required(VERSION 3.8)
project(so101_description)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(xacro REQUIRED)

if(BUILD_TESTING)
  find_package(ament_cmake_mypy REQUIRED)
  list(APPEND AMENT_LINT_AUTO_EXCLUDE ament_cmake_mypy)
  ament_mypy(CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/mypy.toml")
  find_package(ament_lint_auto REQUIRED)
  # the following line skips the linter which checks for copyrights
  # comment the line when a copyright and license is added to all source files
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

install(
    PROGRAMS
    scripts/urdf_to_usd.py
    DESTINATION lib/${PROJECT_NAME}
    RENAME urdf-to-usd
)

install(
    DIRECTORY
    urdf
    launch
    rviz
    meshes
    config
    DESTINATION share/${PROJECT_NAME}
)

ament_environment_hooks("${CMAKE_CURRENT_SOURCE_DIR}/so101_description.dsv")

ament_package()
