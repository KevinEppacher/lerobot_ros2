"""Check the installed SO-101 robot descriptions and MoveIt semantics."""

import math
import xml.etree.ElementTree as ET
from pathlib import Path

import pytest
import xacro
import yaml
from ament_index_python.packages import get_package_share_directory


def package_share(package: str) -> Path:
    return Path(get_package_share_directory(package))


def expand(path: Path, **mappings: str) -> ET.Element:
    return ET.fromstring(xacro.process_file(str(path), mappings=mappings).toxml())


def required_element(parent: ET.Element, path: str) -> ET.Element:
    element = parent.find(path)
    assert element is not None, f"Missing {path}"
    return element


def named_elements(robot: ET.Element, tag: str) -> dict[str, ET.Element]:
    elements = robot.findall(tag)
    by_name = {element.attrib["name"]: element for element in elements}
    assert len(by_name) == len(elements), f"Duplicate {tag} names"
    return by_name


def check_joint_limits(
    robot: ET.Element,
    dof: int,
    gripper_type: str,
    prefix: str = "",
    joint_name_prefix: str = "",
    *,
    extended_feedback: bool = True,
    backend: str = "hardware",
) -> None:
    config = package_share("so101_description") / "config"
    expected = yaml.safe_load((config / f"{dof}dof/joint_limits.yaml").read_text())
    grippers = yaml.safe_load((config / "gripper/joint_limits.yaml").read_text())
    expected["gripper"] = grippers[gripper_type]

    joints = named_elements(robot, "joint")
    control = named_elements(robot, "ros2_control")[f"{prefix}so101"]
    controlled = named_elements(control, "joint")
    expected_names = [f"joint_{index}" for index in range(1, dof + 1)] + ["gripper"]
    assert expected.keys() == set(expected_names)
    assert list(controlled) == [joint_name_prefix + name for name in expected_names]

    state_interfaces = ["position", "velocity"]
    if backend == "hardware":
        state_interfaces.append("current")
        if extended_feedback:
            state_interfaces.extend(["temperature", "voltage", "load"])

    for name in expected_names:
        joint_name = joint_name_prefix + name
        assert joints[joint_name].attrib["type"] == "revolute"
        limits = {
            key: float(value)
            for key, value in required_element(
                joints[joint_name], "limit"
            ).attrib.items()
        }
        assert limits == expected[name]

        interfaces = named_elements(controlled[joint_name], "command_interface")
        assert list(interfaces) == ["position"]
        params = named_elements(interfaces["position"], "param")
        assert {key: float(value.text or "") for key, value in params.items()} == {
            "min": limits["lower"],
            "max": limits["upper"],
        }
        assert (
            list(named_elements(controlled[joint_name], "state_interface"))
            == state_interfaces
        )


def check_meshes(robot: ET.Element) -> None:
    meshes = robot.findall(".//mesh")
    assert meshes
    for mesh in meshes:
        filename = mesh.attrib["filename"]
        assert filename.startswith("package://")
        package, relative_path = filename.removeprefix("package://").split("/", 1)
        assert (package_share(package) / relative_path).is_file(), filename


def _check_wrist_camera(
    robot: ET.Element, prefix: str, joint_prefix: str, present: bool
) -> None:
    connections = {
        "wrist_camera_mount_joint": ("tcp", "wrist_camera_mount_link"),
        "wrist_camera_joint": ("wrist_camera_mount_link", "wrist_camera_body_link"),
        "wrist_camera_frame_joint": ("wrist_camera_body_link", "wrist_camera_link"),
        "wrist_camera_optical_joint": (
            "wrist_camera_link",
            "wrist_camera_optical_frame",
        ),
    }
    links = named_elements(robot, "link")
    joints = named_elements(robot, "joint")
    assert {name for name in links if "wrist_camera" in name} == (
        {prefix + child for _, child in connections.values()} if present else set()
    )
    assert {name for name in joints if "wrist_camera" in name} == (
        {joint_prefix + name for name in connections} if present else set()
    )
    if not present:
        return

    for name, (parent, child) in connections.items():
        joint = joints[joint_prefix + name]
        assert joint.get("type") == "fixed"
        assert required_element(joint, "parent").get("link") == prefix + parent
        assert required_element(joint, "child").get("link") == prefix + child

    optical = required_element(
        joints[joint_prefix + "wrist_camera_optical_joint"], "origin"
    )
    assert list(map(float, optical.attrib["xyz"].split())) == [0, 0, 0]
    # Optical x points right, y down, and z forward relative to the camera link.
    assert list(map(float, optical.attrib["rpy"].split())) == pytest.approx(
        [-math.pi / 2, 0, -math.pi / 2]
    )


@pytest.mark.parametrize("dof", [5, 6])
@pytest.mark.parametrize("robot_type", ["follower", "leader"])
@pytest.mark.parametrize("use_wrist_camera", ["true", "false"])
@pytest.mark.parametrize("backend", ["gazebo", "hardware"])
def test_wrist_camera(
    dof: int, robot_type: str, use_wrist_camera: str, backend: str
) -> None:
    """Check optional camera frames without adding control interfaces."""
    description = package_share("so101_description")
    robot = expand(
        description / f"urdf/robots/so101_{dof}dof.urdf.xacro",
        prefix="test_",
        namespace="/lab/sim",
        robot_type=robot_type,
        use_wrist_camera=use_wrist_camera,
        backend=backend,
        controllers_file="/config/controllers.yaml",
    )
    camera_present = robot_type == "follower" and use_wrist_camera == "true"
    _check_wrist_camera(robot, "test_", "", camera_present)
    sensors = robot.findall("gazebo/sensor")
    if camera_present and backend == "gazebo":
        (sensor,) = sensors
        assert sensor.attrib == {"name": "wrist_camera", "type": "camera"}
        assert (
            required_element(robot, "gazebo[sensor]").get("reference")
            == "test_wrist_camera_link"
        )
        assert sensor.findtext("gz_frame_id") == "test_wrist_camera_optical_frame"
        assert sensor.findtext("topic") == "/lab/sim/wrist_camera/image_raw"
        assert (
            sensor.findtext("camera/camera_info_topic")
            == "/lab/sim/wrist_camera/camera_info"
        )
    else:
        assert not sensors
    check_joint_limits(robot, dof, "follower", "test_", backend=backend)
    check_meshes(robot)


@pytest.mark.parametrize("dof", [5, 6])
@pytest.mark.parametrize("gripper_type", ["follower", "leader", "compliant"])
@pytest.mark.parametrize("prefix", ["", "test_"])
@pytest.mark.parametrize("extended_feedback", [True, False])
def test_arm_and_gripper(
    dof: int, gripper_type: str, prefix: str, extended_feedback: bool
) -> None:
    robot_type = "follower" if gripper_type == "leader" else "leader"
    mappings = {
        "gripper_type": gripper_type,
        "prefix": prefix,
        "robot_type": robot_type,
    }
    if not extended_feedback:
        mappings["extended_feedback"] = "false"
    description = package_share("so101_description")
    moveit = package_share("lerobot_moveit_config")
    robot = expand(description / f"urdf/robots/so101_{dof}dof.urdf.xacro", **mappings)
    semantics = expand(moveit / f"config/{dof}dof/so101.srdf", **mappings)
    params = named_elements(required_element(robot, "ros2_control/hardware"), "param")
    assert params["robot_model"].text == "so101"
    assert params["robot_type"].text == robot_type
    assert params["dof"].text == str(dof)
    assert params["gripper_type"].text == gripper_type
    assert semantics.attrib["name"] == robot.attrib["name"]
    links = named_elements(robot, "link")
    assert f"{prefix}base_link" in links
    assert f"{prefix}tcp" in links
    check_joint_limits(
        robot, dof, gripper_type, prefix, extended_feedback=extended_feedback
    )
    check_meshes(robot)

    collision_exclusions(semantics, links)


def collision_exclusions(
    semantics: ET.Element, links: dict[str, ET.Element]
) -> dict[frozenset[str], str | None]:
    exclusions = {}
    for exclusion in semantics.findall("disable_collisions"):
        pair = frozenset((exclusion.attrib["link1"], exclusion.attrib["link2"]))
        assert pair <= links.keys(), f"Unknown links: {pair - links.keys()}"
        assert pair not in exclusions, f"Duplicate collision exclusion: {pair}"
        exclusions[pair] = exclusion.get("reason")
    assert exclusions
    return exclusions


@pytest.mark.parametrize("dof", [5, 6])
@pytest.mark.parametrize("robot_type", ["follower", "leader"])
@pytest.mark.parametrize("gripper_type", ["follower", "leader", "compliant"])
@pytest.mark.parametrize("use_wrist_camera", ["true", "false"])
@pytest.mark.parametrize("prefix", ["", "test_"])
def test_wrist_camera_collisions(
    dof: int, robot_type: str, gripper_type: str, use_wrist_camera: str, prefix: str
) -> None:
    mappings = {
        "robot_type": robot_type,
        "gripper_type": gripper_type,
        "use_wrist_camera": use_wrist_camera,
        "prefix": prefix,
    }
    description = package_share("so101_description")
    moveit = package_share("lerobot_moveit_config")
    robot = expand(description / f"urdf/robots/so101_{dof}dof.urdf.xacro", **mappings)
    semantics = expand(moveit / f"config/{dof}dof/so101.srdf", **mappings)
    exclusions = collision_exclusions(semantics, named_elements(robot, "link"))
    camera_exclusions = {
        pair: reason
        for pair, reason in exclusions.items()
        if any("wrist_camera" in link for link in pair)
    }

    expected = {}
    if robot_type == "follower" and use_wrist_camera == "true":
        gripper_base = {
            "follower": "wrist_roll_follower_so101",
            "leader": "wrist_roll_so101",
            "compliant": "flex_gripper_base_link",
        }[gripper_type]
        mount = prefix + "wrist_camera_mount_link"
        expected = {
            frozenset((mount, prefix + "wrist_camera_body_link")): "Adjacent",
            frozenset((mount, prefix + gripper_base)): "Adjacent",
        }
    assert camera_exclusions == expected


@pytest.mark.parametrize("dof", [5, 6])
@pytest.mark.parametrize("gripper_type", ["follower", "leader", "compliant"])
def test_simulated_arm_and_gripper(dof: int, gripper_type: str) -> None:
    description = package_share("so101_description")
    robot = expand(
        description / f"urdf/robots/so101_{dof}dof.urdf.xacro",
        backend="gazebo",
        namespace="/lab/sim",
        prefix="lab_sim_",
        controllers_file="/config/controllers.yaml",
        gripper_type=gripper_type,
    )
    hardware = required_element(robot, "ros2_control/hardware")
    assert [element.tag for element in hardware] == ["plugin"]
    assert hardware.findtext("plugin") == "gz_ros2_control/GazeboSimSystem"
    (plugin,) = robot.findall("gazebo/plugin")
    assert plugin.get("filename") == "libgz_ros2_control-system.so"
    assert plugin.findtext("parameters") == "/config/controllers.yaml"
    assert plugin.findtext("ros/namespace") == "/lab/sim"
    mount = required_element(robot, "joint[@name='lab_sim_world_to_base']")
    assert mount.attrib["type"] == "fixed"
    assert required_element(mount, "parent").get("link") == "world"
    assert required_element(mount, "child").get("link") == "lab_sim_base_link"
    check_joint_limits(robot, dof, gripper_type, "lab_sim_", backend="gazebo")
    check_meshes(robot)


def test_workcell() -> None:
    workcell = package_share("lerobot_workcell_description")
    robot = expand(workcell / "urdf/workcell.urdf.xacro")
    named_elements(robot, "link")
    check_joint_limits(robot, 5, "follower", "follower_")
    check_meshes(robot)


def test_combined_arms(tmp_path: Path) -> None:
    """Compose both arm variants with independently selected grippers and limits."""
    description = package_share("so101_description")
    urdf = description / "urdf"
    config = description / "config"
    composition = tmp_path / "combined.urdf.xacro"
    composition.write_text(
        f"""<robot xmlns:xacro="http://www.ros.org/wiki/xacro" name="combined">
  <xacro:include filename="{urdf}/robots/so101_5dof_macro.xacro"/>
  <xacro:include filename="{urdf}/robots/so101_6dof_macro.xacro"/>
  <xacro:include filename="{urdf}/control/so101_5dof_ros2_control.xacro"/>
  <xacro:include filename="{urdf}/control/so101_6dof_ros2_control.xacro"/>
  <xacro:include filename="{urdf}/utils/materials.xacro"/>
  <xacro:include filename="{urdf}/links/gripper/wrist_camera/wrist_camera.xacro"/>
  <xacro:include filename="{urdf}/links/gripper/leader/gripper_link.xacro" ns="leader"/>
  <xacro:include filename="{urdf}/links/gripper/compliant/gripper_link.xacro"
      ns="compliant"/>
  <xacro:property name="limits_5"
      value="${{xacro.load_yaml('{config}/5dof/joint_limits.yaml')}}"/>
  <xacro:property name="limits_6"
      value="${{xacro.load_yaml('{config}/6dof/joint_limits.yaml')}}"/>
  <xacro:property name="grippers"
      value="${{xacro.load_yaml('{config}/gripper/joint_limits.yaml')}}"/>
  <link name="world"/>
  <xacro:macro name="mount" params="prefix">
    <joint name="${{prefix}}mount" type="fixed">
      <parent link="world"/>
      <child link="${{prefix}}base_link"/>
    </joint>
  </xacro:macro>
  <xacro:mount prefix="five_"/>
  <xacro:wrist_camera prefix="five_" joint_name_prefix="camera_"/>
  <xacro:mount prefix="six_"/>
  <xacro:so101_5dof prefix="five_" joint_name_prefix="five_" limits="${{limits_5}}"/>
  <xacro:so101_6dof prefix="six_" joint_name_prefix="six_" limits="${{limits_6}}"/>
  <xacro:leader.gripper prefix="five_" joint_name_prefix="five_" parent="tcp"
      limits="${{grippers.leader}}"/>
  <xacro:compliant.gripper prefix="six_" joint_name_prefix="six_" parent="tcp"
      limits="${{grippers.compliant}}"/>
  <xacro:so101_ros2_control prefix="five_" joint_name_prefix="five_" port="/dev/ttyACM0"
      arm_limits="${{limits_5}}" gripper_limits="${{grippers.leader}}"
      robot_plugin="hiwonder_lerobot_cpp/Robot"
      calibration_file="{config}/5dof/leader_example_calibration.yaml"/>
  <xacro:so101_6dof_ros2_control prefix="six_" joint_name_prefix="six_"
      port="/dev/ttyACM1"
      arm_limits="${{limits_6}}" gripper_limits="${{grippers.compliant}}"
      robot_plugin="hiwonder_lerobot_cpp/Robot"
      calibration_file="{config}/6dof/follower_example_calibration.yaml"/>
</robot>"""
    )
    robot = expand(composition)
    links = named_elements(robot, "link")
    joints = named_elements(robot, "joint")
    _check_wrist_camera(robot, "five_", "camera_", True)
    assert "five_link_6" not in links
    for dof, prefix, gripper in [(5, "five_", "leader"), (6, "six_", "compliant")]:
        assert (
            required_element(joints[f"{prefix}tcp_joint"], "parent").attrib["link"]
            == f"{prefix}link_{dof}"
        )
        check_joint_limits(robot, dof, gripper, prefix, prefix)
        control = named_elements(robot, "ros2_control")[f"{prefix}so101"]
        assert (
            required_element(control, "hardware/param[@name='joint_prefix']").text
            == prefix
        )
    check_meshes(robot)
