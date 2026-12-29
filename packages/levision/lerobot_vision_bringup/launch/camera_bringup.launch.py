"""Launch a camera in its configured ROS namespace."""  # noqa: INP001

from ament_index_python.packages import (  # type: ignore[import-untyped]
    get_package_share_directory,
)
from launch import LaunchContext, LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction, SetLaunchConfiguration
from launch.substitutions import LaunchConfiguration, PathJoinSubstitution
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue
from rclpy.validate_namespace import validate_namespace


def _set_camera_namespace(context: LaunchContext) -> list[SetLaunchConfiguration]:
    namespace_arg = LaunchConfiguration("namespace").perform(context)
    namespace = "/" + namespace_arg.strip("/")
    validate_namespace(namespace)
    camera_name = LaunchConfiguration("camera_name").perform(context).strip("/")
    camera_namespace = (
        f"{namespace.rstrip('/')}/{camera_name}" if camera_name else namespace
    )
    validate_namespace(camera_namespace)
    if namespace_arg and not namespace_arg.startswith("/"):
        camera_namespace = camera_namespace[1:]
    return [SetLaunchConfiguration("camera_namespace", camera_namespace)]


def generate_launch_description() -> LaunchDescription:
    """Create the camera launch description."""
    # ---------------------- Paths ------------------------------#

    camera_config = PathJoinSubstitution(
        [
            get_package_share_directory("lerobot_vision_bringup"),
            "config",
            LaunchConfiguration("config_file"),
        ]
    )

    # ---------------------- Arguments ------------------------------#

    namespace_arg = DeclareLaunchArgument(
        "namespace",
        default_value="follower",
        description="Namespace for the camera",
    )

    camera_name_arg = DeclareLaunchArgument(
        "camera_name",
        default_value="wrist_camera",
        description="Name of the camera node",
    )

    config_file_arg = DeclareLaunchArgument(
        "config_file",
        default_value="follower_wrist_camera.yaml",
        description="Camera configuration file",
    )

    video_device_arg = DeclareLaunchArgument(
        "video_device",
        default_value="/dev/video0",
        description=(
            "Video device for the camera. List devices with 'v4l2-ctl --list-devices'."
        ),
    )

    # ---------------------- Nodes ------------------------------#

    cam_node = Node(
        package="usb_cam",
        executable="usb_cam_node_exe",
        name="camera",
        namespace=LaunchConfiguration("camera_namespace"),
        output="screen",
        parameters=[
            camera_config,
            {
                "video_device": ParameterValue(
                    LaunchConfiguration("video_device"), value_type=str
                )
            },
        ],
    )

    # ---------------------- Launch Description ------------------------------#

    ld = LaunchDescription()
    ld.add_action(namespace_arg)
    ld.add_action(camera_name_arg)
    ld.add_action(config_file_arg)
    ld.add_action(video_device_arg)
    ld.add_action(OpaqueFunction(function=_set_camera_namespace))
    ld.add_action(cam_node)
    return ld
