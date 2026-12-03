^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package hiwonder_servo_driver
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Forthcoming
-----------

Changes since the first unofficial project version, ``v0.1.0``.

* Breaking: bus and motor ping return a structured result with the servo ID.
  Detect response timeouts separately from malformed replies and transport errors.
* Report a persistent serial device path when available.
* Add 5-DOF and 6-DOF servo ID setup with joint names matching the robot
  descriptions.
* Decode signed servo positions and expose velocity and current through the
  motor state API.
