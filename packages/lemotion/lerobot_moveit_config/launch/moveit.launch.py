import os
import tempfile

import yaml
from ament_index_python.packages import get_package_share_directory
from launch import Action, LaunchContext, LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction, RegisterEventHandler
from launch.conditions import IfCondition
from launch.event_handlers import OnShutdown
from launch.events import Shutdown
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from moveit_configs_utils import MoveItConfigsBuilder
from rclpy.validate_namespace import validate_namespace


def launch_setup(context: LaunchContext) -> list[Action]:
    dof = LaunchConfiguration("dof").perform(context)
    namespace = LaunchConfiguration("namespace").perform(context)
    gripper_type = LaunchConfiguration("gripper_type").perform(context)
    robot_type = LaunchConfiguration("robot_type").perform(context)
    use_wrist_camera = LaunchConfiguration("use_wrist_camera").perform(context)
    use_sim_time = LaunchConfiguration("use_sim_time").perform(context) == "true"

    if not namespace or "/" in namespace:
        raise ValueError("namespace must be a non-empty ROS namespace segment")

    validate_namespace(f"/{namespace}")
    prefix = f"{namespace}_"
    package_share = get_package_share_directory("lerobot_moveit_config")
    description_share = get_package_share_directory("so101_description")

    mappings = {
        "prefix": prefix,
        "gripper_type": gripper_type,
        "robot_type": robot_type,
        "use_wrist_camera": use_wrist_camera,
    }

    config = (
        MoveItConfigsBuilder(
            f"so101_{dof}dof",
            package_name="lerobot_moveit_config",
        )
        .robot_description(
            file_path=os.path.join(
                description_share,
                "urdf",
                "robots",
                f"so101_{dof}dof.urdf.xacro",
            ),
            mappings=mappings,
        )
        .robot_description_semantic(
            file_path=f"config/{dof}dof/so101.srdf",
            mappings=mappings,
        )
        .robot_description_kinematics(
            file_path=f"config/{dof}dof/kinematics.yaml",
        )
        .joint_limits(
            file_path="config/common/joint_limits.yaml",
        )
        .planning_pipelines(
            pipelines=["ompl"],
            default_planning_pipeline="ompl",
        )
        .trajectory_execution(
            file_path="config/common/moveit_controllers.yaml",
            moveit_manage_controllers=True,
        )
        .to_moveit_configs()
    )

    ompl_config_path = os.path.join(
        package_share,
        "config",
        "common",
        "ompl_planning.yaml",
    )

    with open(ompl_config_path, encoding="utf-8") as file:
        config.planning_pipelines["ompl"] = yaml.safe_load(file)

    parameters = config.to_dict()
    parameters["ros_control_namespace"] = f"/{namespace}"
    parameters["use_sim_time"] = use_sim_time

    move_group = Node(
        package="moveit_ros_move_group",
        executable="move_group",
        namespace=namespace,
        parameters=[parameters],
        emulate_tty=True,
        output="screen",
    )

    if not IfCondition(LaunchConfiguration("gui")).evaluate(context):
        return [move_group]

    # Load the RViz configuration template.
    rviz_config_path = os.path.join(
        package_share,
        "rviz",
        "moveit.rviz",
    )

    with open(rviz_config_path, encoding="utf-8") as file:
        rviz_config = file.read()

    # Resolve robot-specific RViz configuration placeholders.
    rviz_config = rviz_config.replace(
        "__MOVE_GROUP_NAMESPACE__",
        f"/{namespace}",
    ).replace(
        "__ROBOT_PREFIX__",
        prefix,
    )

    # Create a temporary RViz configuration.
    with tempfile.NamedTemporaryFile(
        mode="w",
        suffix=".rviz",
        prefix=f"moveit_{namespace}_",
        delete=False,
        encoding="utf-8",
    ) as temporary_file:
        temporary_file.write(rviz_config)
        generated_rviz_config = temporary_file.name

    rviz = Node(
        package="rviz2",
        executable="rviz2",
        namespace=namespace,
        output="screen",
        arguments=[
            "-d",
            generated_rviz_config,
        ],
        parameters=[parameters],
        condition=IfCondition(LaunchConfiguration("gui")),
    )

    # Remove the temporary RViz configuration on shutdown.
    def cleanup_rviz_config(event: Shutdown, context: LaunchContext) -> None:
        if os.path.exists(generated_rviz_config):
            os.unlink(generated_rviz_config)

    cleanup = RegisterEventHandler(
        OnShutdown(
            on_shutdown=cleanup_rviz_config,
        )
    )

    return [
        move_group,
        rviz,
        cleanup,
    ]


def generate_launch_description() -> LaunchDescription:
    ld = LaunchDescription()
    ld.add_action(
        DeclareLaunchArgument(
            "robot_type",
            default_value="follower",
            choices=["leader", "follower"],
            description="Robot role",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "gripper_type",
            default_value=LaunchConfiguration("robot_type"),
            choices=["leader", "follower", "compliant"],
            description="Gripper type; defaults to the robot type",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "use_wrist_camera",
            default_value="true",
            choices=["true", "false"],
            description="Enable the wrist camera description for follower robots",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "dof",
            default_value="5",
            choices=["5", "6"],
            description="Robot degrees of freedom",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "namespace",
            default_value=LaunchConfiguration("robot_type"),
            description="Namespace for the robot",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "gui",
            default_value="true",
        )
    )
    ld.add_action(
        DeclareLaunchArgument(
            "use_sim_time",
            default_value="false",
            choices=["true", "false"],
            description="Use simulation time",
        )
    )
    ld.add_action(OpaqueFunction(function=launch_setup))
    return ld
