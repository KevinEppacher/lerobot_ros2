"""Launch an SO-101 arm with Gazebo's Controller Manager."""

from pathlib import Path
from shlex import quote
from xml.etree import ElementTree

from ament_index_python.packages import get_package_share_directory
from launch import Action, LaunchContext, LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    EmitEvent,
    IncludeLaunchDescription,
    OpaqueFunction,
    RegisterEventHandler,
    SetLaunchConfiguration,
)
from launch.conditions import IfCondition
from launch.event_handlers import OnProcessExit
from launch.events import Shutdown
from launch.events.process import ProcessExited
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.logging import get_logger
from launch.substitutions import (
    AndSubstitution,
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


def _on_success(
    process: Node, next_action: Action | None = None
) -> RegisterEventHandler:
    def on_exit(event: ProcessExited, context: LaunchContext) -> list[Action]:
        if context.is_shutdown:
            return []
        if event.returncode == 0:
            return [next_action] if next_action is not None else []
        reason = f"{event.process_name} failed with exit code {event.returncode}"
        get_logger("so101_sim").error(reason)
        return [EmitEvent(event=Shutdown(reason=reason))]

    return RegisterEventHandler(OnProcessExit(target_action=process, on_exit=on_exit))


def _set_robot_namespace(context: LaunchContext) -> list[SetLaunchConfiguration]:
    namespace = "/" + LaunchConfiguration("namespace").perform(context).strip("/")
    validate_namespace(namespace)
    prefix = namespace.strip("/").replace("/", "_")
    return [
        SetLaunchConfiguration("sim_robot_namespace", namespace[1:]),
        SetLaunchConfiguration("sim_link_prefix", f"{prefix}_" if prefix else ""),
    ]


def _set_world_name(
    context: LaunchContext, world_path: LaunchConfiguration
) -> list[SetLaunchConfiguration]:
    path = Path(world_path.perform(context)).expanduser().resolve()
    world = ElementTree.parse(path).getroot().find("world")
    if world is None or not world.get("name"):
        raise ValueError(f"No named SDF world found in {path}")
    return [SetLaunchConfiguration("world_name", world.get("name"))]


def _quote_xacro_paths(
    context: LaunchContext,
    xacro_file: PathJoinSubstitution,
    controllers_file: PathJoinSubstitution,
) -> list[SetLaunchConfiguration]:
    # Command uses shlex.split, so preserve each resolved path as one argument.
    return [
        SetLaunchConfiguration("quoted_xacro_file", quote(xacro_file.perform(context))),
        SetLaunchConfiguration(
            "quoted_controllers_arg",
            quote(f"controllers_file:={controllers_file.perform(context)}"),
        ),
    ]


def generate_launch_description() -> LaunchDescription:

    # ---------------------- Paths ------------------------------#

    gazebo_bringup_share = Path(get_package_share_directory("lerobot_gz_bringup"))
    lerobot_bringup_share = Path(get_package_share_directory("lerobot_bringup"))
    so101_description_share = Path(get_package_share_directory("so101_description"))

    dof = LaunchConfiguration("dof")
    robot_type = LaunchConfiguration("robot_type")
    gripper_type = LaunchConfiguration("gripper_type")
    description_file = LaunchConfiguration("description_file")
    world_path = LaunchConfiguration("world_path")

    # An explicit description_file overrides the DOF-based default.
    xacro_file = PathJoinSubstitution(
        [
            FindPackageShare(LaunchConfiguration("description_package")),
            IfElseSubstitution(
                EqualsSubstitution(description_file, ""),
                ["urdf/robots/so101_", dof, "dof.urdf.xacro"],
                description_file,
            ),
        ]
    )
    controllers_file = PathJoinSubstitution(
        [str(lerobot_bringup_share / "config"), ["so101_", dof, "dof_controllers.yaml"]]
    )
    rviz_config_file = PathJoinSubstitution(
        [str(so101_description_share / "rviz"), [robot_type, ".rviz"]]
    )

    # ---------------------- Arguments --------------------------#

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
        description="Robot role used for metadata, the default gripper, and RViz",
    )
    use_wrist_camera_arg = DeclareLaunchArgument(
        "use_wrist_camera",
        default_value="true",
        choices=["true", "false"],
        description="Enable the wrist camera description for follower robots",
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
    gui_arg = DeclareLaunchArgument(
        "gui",
        default_value="true",
        choices=["true", "false"],
        description="Enable the Gazebo GUI",
    )
    rviz_arg = DeclareLaunchArgument(
        "rviz",
        default_value="false",
        choices=["true", "false"],
        description="Enable RViz",
    )
    world_path_arg = DeclareLaunchArgument(
        "world_path",
        default_value=str(gazebo_bringup_share / "worlds/empty_world.sdf"),
        description="Path to the SDF world in which to spawn the robot",
    )
    run_on_start_arg = DeclareLaunchArgument(
        "run_on_start",
        default_value="true",
        choices=["true", "false"],
        description="Start Gazebo unpaused",
    )
    description_package_arg = DeclareLaunchArgument(
        "description_package",
        default_value="so101_description",
        description="Package containing the robot description",
    )
    description_file_arg = DeclareLaunchArgument(
        "description_file",
        default_value="",
        description="Xacro path; defaults to the description matching dof",
    )
    namespace = LaunchConfiguration("sim_robot_namespace")
    link_prefix = LaunchConfiguration("sim_link_prefix")
    controller_manager_path = PathJoinSubstitution(
        ["/", namespace, "controller_manager"]
    )

    # ---------------------- Robot Description ------------------#

    robot_description = ParameterValue(
        Command(
            [
                "xacro ",
                LaunchConfiguration("quoted_xacro_file"),
                " backend:=gazebo",
                " extended_feedback:=false",
                " namespace:=/",
                namespace,
                " prefix:=",
                link_prefix,
                " robot_type:=",
                robot_type,
                " use_wrist_camera:=",
                LaunchConfiguration("use_wrist_camera"),
                " gripper_type:=",
                gripper_type,
                " ",
                LaunchConfiguration("quoted_controllers_arg"),
            ]
        ),
        value_type=str,
    )

    # ---------------------- Nodes ------------------------------#

    robot_state_publisher = Node(
        package="robot_state_publisher",
        executable="robot_state_publisher",
        namespace=namespace,
        parameters=[{"robot_description": robot_description, "use_sim_time": True}],
        output="screen",
    )

    spawn_robot = Node(
        package="ros_gz_sim",
        executable="create",
        namespace=namespace,
        arguments=[
            "-world",
            LaunchConfiguration("world_name"),
            "-topic",
            "robot_description",
            "-name",
            [link_prefix, "so101"],
            "-allow_renaming",
            "false",
        ],
        output="screen",
    )

    gazebo_bridge = Node(
        package="ros_gz_bridge",
        executable="parameter_bridge",
        arguments=["/clock@rosgraph_msgs/msg/Clock[gz.msgs.Clock"],
        output="screen",
    )

    camera_topic = PathJoinSubstitution(["/", namespace, "wrist_camera"])
    wrist_camera_bridge = Node(
        package="ros_gz_bridge",
        executable="parameter_bridge",
        name="wrist_camera_bridge",
        namespace=namespace,
        condition=IfCondition(
            AndSubstitution(
                EqualsSubstitution(robot_type, "follower"),
                LaunchConfiguration("use_wrist_camera"),
            )
        ),
        arguments=[
            [camera_topic, "/image_raw@sensor_msgs/msg/Image[gz.msgs.Image"],
            [
                camera_topic,
                "/camera_info@sensor_msgs/msg/CameraInfo[gz.msgs.CameraInfo",
            ],
        ],
        output="screen",
    )

    joint_state_broadcaster = Node(
        package="controller_manager",
        executable="spawner",
        namespace=namespace,
        arguments=[
            "joint_state_broadcaster",
            "--controller-manager",
            controller_manager_path,
            "--switch-timeout",
            "60",
            "--service-call-timeout",
            "65",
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
            "--switch-timeout",
            "60",
            "--service-call-timeout",
            "65",
        ],
        output="screen",
    )

    rviz = Node(
        package="rviz2",
        executable="rviz2",
        namespace=namespace,
        arguments=["-d", rviz_config_file, "-f", [link_prefix, "base_link"]],
        parameters=[{"use_sim_time": True}],
        remappings=[(["/", robot_type, "/robot_description"], "robot_description")],
        condition=IfCondition(LaunchConfiguration("rviz")),
        output="screen",
    )

    lerobot_control_node = Node(
        package="lerobot_control",
        executable="control_mode_manager",
        namespace=namespace,
        output="screen",
        emulate_tty=True,
        parameters=[
            {"controller_manager": "controller_manager", "service_timeout": 5.0}
        ],
    )

    # ---------------------- Launches ---------------------------#

    gazebo = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            str(gazebo_bringup_share / "launch/sim.launch.py")
        ),
        launch_arguments={
            "gui": LaunchConfiguration("gui"),
            "world_path": world_path,
            "run_on_start": LaunchConfiguration("run_on_start"),
        }.items(),
    )

    # ---------------------- Event Handlers ---------------------#

    spawn_handler = _on_success(spawn_robot, joint_state_broadcaster)
    broadcaster_handler = _on_success(joint_state_broadcaster, position_controller)
    position_handler = _on_success(position_controller)

    # ---------------------- Launch Description -----------------#

    ld = LaunchDescription()
    ld.add_action(dof_arg)
    ld.add_action(robot_type_arg)
    ld.add_action(gripper_type_arg)
    ld.add_action(use_wrist_camera_arg)
    ld.add_action(namespace_arg)
    ld.add_action(gui_arg)
    ld.add_action(rviz_arg)
    ld.add_action(world_path_arg)
    ld.add_action(run_on_start_arg)
    ld.add_action(description_package_arg)
    ld.add_action(description_file_arg)
    ld.add_action(OpaqueFunction(function=_set_robot_namespace))
    ld.add_action(OpaqueFunction(function=_set_world_name, args=[world_path]))
    ld.add_action(
        OpaqueFunction(function=_quote_xacro_paths, args=[xacro_file, controllers_file])
    )
    ld.add_action(spawn_handler)
    ld.add_action(broadcaster_handler)
    ld.add_action(position_handler)
    ld.add_action(gazebo)
    ld.add_action(gazebo_bridge)
    ld.add_action(wrist_camera_bridge)
    ld.add_action(robot_state_publisher)
    ld.add_action(spawn_robot)
    ld.add_action(rviz)
    ld.add_action(lerobot_control_node)
    return ld
