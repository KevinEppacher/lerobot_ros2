^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package lerobot_moveit_config
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Forthcoming
-----------
Changes since the first unofficial project version, ``v0.1.0``.
* Add MoveIt planning configurations for the 5-DOF and 6-DOF SO-101, with a
  namespaced launch, RViz, and arm and gripper trajectory controller
  integration.
* Support follower, leader, and compliant grippers for both arm configurations.
* Introduce modular gripper-specific self-collision matrices.
* Separate robot role, gripper type, and namespace selection.
* Make the RViz configuration independent of the robot namespace and geometry.
* Increase the trajectory execution start tolerance to 0.03 rad.
* Add automated regression tests for URDF and SRDF consistency across all
  supported robot configurations.
