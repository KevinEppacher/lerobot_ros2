^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package hiwonder_servo_driver
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Forthcoming
-----------

Changes since the first unofficial project version, ``v0.1.0``.

* Add the hiwonder-protection CLI for verified persistent servo protection
  changes with torque checks.
* Read the five motor protection thresholds in a single NVS register request.
* Read complete motor feedback in one 15-byte transaction and decode load,
  voltage, and temperature. Rebuild consumers for the expanded ``MotorState`` ABI.
* Breaking C++ API and ABI: register and motor writes and torque operations
  return structured results, including ``Servo::setTorqueEnabled()``.
  Broadcast transmission errors carry no servo ID.
* Classify malformed and incomplete servo replies separately from response
  timeouts. Report validation details and the raw servo status byte on failure.
* Breaking C++ ABI: the native result carries optional transport error detail.
  Classify serial open, configuration, hangup, and I/O failures.
* Breaking C++ API and ABI: bus and motor reads return structured results.
  Preserve response timeouts and servo IDs and classify read transport exceptions.
* Breaking: bus and motor ping return a structured result with the servo ID.
  Detect response timeouts separately from malformed replies and transport errors.
* Report a persistent serial device path when available.
* Add 5-DOF and 6-DOF servo ID setup with joint names matching the robot
  descriptions.
* Decode signed servo positions and expose velocity and current through the
  motor state API.
