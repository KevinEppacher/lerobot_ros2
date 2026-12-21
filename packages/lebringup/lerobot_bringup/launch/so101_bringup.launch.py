from shlex import join

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction, SetLaunchConfiguration
from launch.conditions import IfCondition
from launch.substitutions import (
    Command,
    EqualsSubstitution,
    IfElseSubstitution,
    LaunchConfiguration,
    PathJoinSubstitution,
)
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue
from launch_ros.substitutions import FindPackageShare
from rclpy.validate_namespace import validate_namespace


def _prepare_robot_description(context, xacro_file):
    namespace_arg = LaunchConfiguration("namespace").perform(context)
    namespace = "/" + namespace_arg.strip("/")
    validate_namespace(namespace)
    # Keep the physical bringup's underscore prefix for a root namespace.
    link_prefix = namespace.strip("/").replace("/", "_") + "_"
    port = LaunchConfiguration("port").perform(context)
    calibration_path = LaunchConfiguration("calibration_path").perform(context)
    robot_type = LaunchConfiguration("robot_type").perform(context)
    gripper_type = LaunchConfiguration("gripper_type").perform(context)
    use_wrist_camera = LaunchConfiguration("use_wrist_camera").perform(context)
    backend = LaunchConfiguration("backend").perform(context)

    arguments = [
        "xacro",
        xacro_file.perform(context),
        f"backend:={backend}",
        f"namespace:={namespace}",
        f"port:={port}",
        f"calibration_file:={calibration_path}",
        f"prefix:={link_prefix}",
        f"robot_type:={robot_type}",
        f"gripper_type:={gripper_type}",
        f"use_wrist_camera:={use_wrist_camera}",
        "robot_plugin:=hiwonder_lerobot_cpp/Robot",
    ]
    return [
        SetLaunchConfiguration(
            "so101_namespace", namespace if namespace_arg.startswith("/") else namespace[1:]
        ),
        SetLaunchConfiguration("so101_xacro_command", join(arguments)),
    ]


def generate_launch_description():

    # ---------------------- Paths ------------------------------#

    so101_description_share = get_package_share_directory("so101_description")

    lerobot_bringup_share = get_package_share_directory("lerobot_bringup")

    robot_type = LaunchConfiguration("robot_type")
    description_package = LaunchConfiguration("description_package")
    description_file = LaunchConfiguration("description_file")

    dof = LaunchConfiguration("dof")

    # An explicit description_file overrides the DOF-based default.
    xacro_file = PathJoinSubstitution(
        [
            FindPackageShare(description_package),
            IfElseSubstitution(
                EqualsSubstitution(description_file, ""),
                ["urdf/robots/so101_", dof, "dof.urdf.xacro"],
                description_file,
            ),
        ]
    )

    controllers_file = PathJoinSubstitution(
        [lerobot_bringup_share, "config", ["so101_", dof, "dof_controllers.yaml"]]
    )
    rviz_config_file = PathJoinSubstitution(
        [so101_description_share, "rviz", [robot_type, ".rviz"]]
    )

    # ---------------------- Arguments ------------------------------#

    backend_arg = DeclareLaunchArgument(
        "backend",
        default_value="hardware",
        choices=["hardware", "isaac"],
        description="External Controller Manager backend. Use lerobot_gz_bringup for Gazebo.",
    )
    use_sim_time = EqualsSubstitution(LaunchConfiguration("backend"), "isaac")

    dof_arg = DeclareLaunchArgument(
        "dof",
        default_value="5",
        choices=["5", "6"],
        description="Robot degrees of freedom",
    )

    robot_type_arg = DeclareLaunchArgument(
        "robot_type",
        default_value="follower",
        choices=["leader", "follower"],
        description="Robot role; selects plugin, RViz config and defaults",
    )

    gripper_type_arg = DeclareLaunchArgument(
        "gripper_type",
        default_value=robot_type,
        choices=["leader", "follower", "compliant"],
        description="Gripper type; defaults to the robot type",
    )

    namespace_arg = DeclareLaunchArgument(
        "namespace",
        default_value=robot_type,
        description="Namespace for the robot",
    )

    port_arg = DeclareLaunchArgument(
        "port",
        default_value=IfElseSubstitution(
            EqualsSubstitution(robot_type, "leader"), "/dev/ttyACM0", "/dev/ttyACM1"
        ),
        description=(
            "Serial port of the HiWonder servo bus. "
            "Persistent /dev/serial/by-id/ paths are recommended."
        ),
    )

    calibration_path_argument = DeclareLaunchArgument(
        "calibration_path",
        default_value=PathJoinSubstitution(
            [
                so101_description_share,
                "config",
                [dof, "dof"],
                [robot_type, "_example_calibration.yaml"],
            ]
        ),
        description="Path to the SO-101 calibration file",
    )

    gui_arg = DeclareLaunchArgument(
        "gui",
        default_value="false",
        description="Enable RViz",
    )

    description_package_arg = DeclareLaunchArgument(
        "description_package",
        default_value="so101_description",
        description="Package containing the robot description",
    )

    description_file_arg = DeclareLaunchArgument(
        "description_file",
        default_value="",
        description=(
            "Relative path to the Xacro description. Defaults to the description matching dof."
        ),
    )

    use_wrist_camera_arg = DeclareLaunchArgument(
        "use_wrist_camera",
        default_value="true",
        choices=["true", "false"],
        description="Enable the wrist camera description for follower robots",
    )

    gui = LaunchConfiguration("gui")
    namespace = LaunchConfiguration("so101_namespace")

    # ---------------------- Robot Description ------------------------------#

    robot_description = ParameterValue(
        Command(LaunchConfiguration("so101_xacro_command")), value_type=str
    )

    # ---------------------- Nodes ------------------------------#

    robot_state_publisher = Node(
        package="robot_state_publisher",
        executable="robot_state_publisher",
        output="screen",
        namespace=namespace,
        parameters=[
            {
                "use_sim_time": use_sim_time,
                "robot_description": robot_description,
            }
        ],
    )

    controller_manager_path = PathJoinSubstitution(["/", namespace, "controller_manager"])

    controller_manager = Node(
        package="controller_manager",
        executable="ros2_control_node",
        output="screen",
        namespace=namespace,
        emulate_tty=True,
        parameters=[
            {
                "use_sim_time": use_sim_time,
                "robot_description": robot_description,
            },
            controllers_file,
        ],
    )

    joint_state_broadcaster = Node(
        package="controller_manager",
        executable="spawner",
        namespace=namespace,
        arguments=[
            "joint_state_broadcaster",
            "--controller-manager",
            controller_manager_path,
        ],
        output="screen",
    )

    position_controller = Node(
        package="controller_manager",
        executable="spawner",
        namespace=namespace,
        arguments=[
            "position_controller",
            "--controller-manager",
            controller_manager_path,
        ],
        output="screen",
    )

    trajectory_controllers_spawner = Node(
        package="controller_manager",
        executable="spawner",
        namespace=namespace,
        arguments=[
            "manipulator_controller",
            "gripper_controller",
            "--controller-manager",
            controller_manager_path,
            "--inactive",
        ],
        output="screen",
    )

    rviz = Node(
        package="rviz2",
        executable="rviz2",
        output="screen",
        arguments=[
            "-d",
            rviz_config_file,
        ],
        parameters=[{"use_sim_time": use_sim_time}],
        condition=IfCondition(gui),
    )

    lerobot_control_node = Node(
        package="lerobot_control",
        executable="control_mode_manager",
        namespace=namespace,
        output="screen",
        emulate_tty=True,
        parameters=[
            {
                "controller_manager": "controller_manager",
                "use_sim_time": use_sim_time,
                "service_timeout": 5.0,
            }
        ],
    )

    # ---------------------- Launch Description ------------------------------#

    ld = LaunchDescription()
    ld.add_action(robot_type_arg)
    ld.add_action(gripper_type_arg)
    ld.add_action(backend_arg)
    ld.add_action(dof_arg)
    ld.add_action(use_wrist_camera_arg)
    ld.add_action(port_arg)
    ld.add_action(calibration_path_argument)
    ld.add_action(gui_arg)
    ld.add_action(namespace_arg)
    ld.add_action(description_package_arg)
    ld.add_action(description_file_arg)
    ld.add_action(OpaqueFunction(function=_prepare_robot_description, args=[xacro_file]))
    ld.add_action(robot_state_publisher)
    ld.add_action(controller_manager)
    ld.add_action(joint_state_broadcaster)
    ld.add_action(position_controller)
    ld.add_action(trajectory_controllers_spawner)
    ld.add_action(rviz)
    ld.add_action(lerobot_control_node)
    return ld
