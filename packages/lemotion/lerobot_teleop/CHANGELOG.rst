^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package lerobot_teleop
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Forthcoming
-----------
Changes since the first unofficial project version, ``v0.1.0``.
* Add lifecycle-managed leader–follower position teleoperation with controller
  joint discovery, startup alignment, optional filtering, and a leader
  tracking timeout.
* Require both arms to enter ``TELEOP`` through their control-mode services
  before alignment begins.
* **Breaking:** Update the default leader guiding mode service name to
  ``/leader/leader_so101/set_guiding_mode`` to match the renamed hardware
  service.