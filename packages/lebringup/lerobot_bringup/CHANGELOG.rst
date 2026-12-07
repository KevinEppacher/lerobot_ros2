^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package lerobot_bringup
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Forthcoming
-----------
Changes since the first unofficial project version, ``v0.1.0``.
* Pass the configured robot type to the robot description for discovery.
* Keep Controller Manager available for inspection when initial SO-101 hardware
  configuration or activation fails on supported Jazzy versions.
* Replace the follower-only launch with a shared SO-101 launch for 5-DOF and
  6-DOF leader and follower arms.
* Add namespaced leader–follower bringup and a separate launch entry point for
  teleoperation.
* Allow a custom robot description for workcell integration.
* Add control mode switching and manipulator and gripper trajectory
  controllers for planning integration.
* Add independent gripper selection to the SO-101 bringup launch files.
* Isolate leader and follower launch configurations using scoped groups.
* Reuse the combined leader-follower bringup in the teleoperation launch
  to avoid duplicated configuration.
