^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package lerobot_ros2_control
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Forthcoming
-----------
Changes since the first unofficial project version, ``v0.1.0``.
* Publish retained static robot information on the hardware node.
* Add configurable motor warning hysteresis and report monitoring availability
  and the number of monitored motors in the hardware heartbeat.
* Monitor configured motor protection thresholds with transition-only logs and
  retain sampled violations in the existing diagnostics heartbeat.
* Require only position feedback. Accept supported state interfaces in any order
  and publish NaN for declared optional measurements absent from the backend.
* Publish a per-hardware ROS 2 diagnostics heartbeat with feedback freshness,
  lifecycle context, and retained structured hardware failures.
* Accept optional temperature, voltage, and load state interfaces and publish
  NaN for declared measurements unavailable from the backend.
* Report structured position write and torque failures. Out-of-range position
  commands remain nonfatal rejections.
* Report structured state and position read failures with motor, joint, and
  native communication details when available.
* Report connection errors with the serial port, motor and joint when known,
  backend error details, and troubleshooting guidance based on the generic error.
* **Breaking:** Use signed raw positions and require backend validation of
  converted targets before writing them.
* **Breaking:** Require position, velocity, and current state interfaces in
  that order, and consume feedback through the backend's ``readStates()`` method.
* **Breaking for older calibrations:** Require a unique ``servo_id`` per
  controlled joint and pass IDs to the backend in joint order. Support
  calibration lookup for prefixed joint names.
* **Breaking:** Rename the private ``~/guiding_mode`` service to
  ``~/set_guiding_mode``.
* Refactor the hardware interface into dedicated robot hardware, joint
  conversion, and calibration components.
* Move plugin ownership, calibrated hardware access, and active guiding mode
  management into ``RobotHardware``.
* Simplify lifecycle callbacks and control loop operations by separating
  hardware access from ROS 2 integration.
* Reduce runtime allocations by reusing hardware buffers and precomputing
  conversion parameters and interface names.
* Extend unit tests for calibration, position conversion, and hardware
  plugin loading.