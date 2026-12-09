^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package so101_description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Forthcoming
-----------
Changes since the first unofficial project version, ``v0.1.0``.
* Add optional Gazebo hardware interfaces and mesh resource discovery.
* Describe the SO-101 model, arm DOF, robot type, and gripper in the hardware metadata.
* Declare optional temperature, voltage, and load state interfaces by default
  on both arm variants. Set ``extended_feedback:=false`` to omit them.
* Replace the follower-only description with modular 5-DOF and 6-DOF arm
  descriptions and a reusable follower gripper.
* Add Onshape URDF and mesh exports for both arms and the gripper.
* Add DOF and role selection to the display launch and update the role-specific
  RViz presets.
* Add 6-DOF hardware control, provide calibration examples for both roles and
  DOF variants, and use the unified HiWonder hardware plugin.
* Correct the fourth joint's limits in the 6-DOF robot description.
* Add leader and compliant Fin-Ray gripper descriptions, including Onshape
  exports and runtime meshes.
* Support independent gripper selection for both arm configurations.
* Centralize mechanical joint limits in shared YAML configurations used by
  URDF and ros2_control.
* Introduce a reusable ros2_control position joint interface macro.
* Support mixed-arm compositions with unique link macro names and optional
  joint name prefixes.
* Update documentation for modular robot descriptions, joint limits, and
  hardware calibration.
