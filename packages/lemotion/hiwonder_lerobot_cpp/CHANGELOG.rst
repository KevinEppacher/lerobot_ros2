^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package hiwonder_lerobot_cpp
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Forthcoming
-----------

Changes since the first unofficial project version, ``v0.1.0``.

* Validate and convert protection register values before caching them.
* Cache converted protection limits at connection. Preserve per-motor read
  errors for reporting while allowing the robot to connect.
* Forward temperature in degrees Celsius, voltage in volts, and normalized
  motor load from the HiWonder feedback block.
* Breaking C++ API and ABI: position writes and torque changes propagate
  transport and protocol failures. Torque changes stop at the first failed motor
  and may leave earlier motors updated.
* Map servo packet validation failures to communication errors and nonzero
  servo status bytes to device errors, preserving the native details.
* Propagate typed serial transport errors and operating-system details during
  connection and runtime reads.
* Breaking C++ API and ABI: state and position reads propagate native errors
  and motor IDs through the robot plugin.
* Breaking: return structured connection results. Map HiWonder response
  timeouts to generic communication timeouts and preserve the motor ID.
* Replace the separate leader and follower plugins with
  ``hiwonder_lerobot_cpp/Robot`` and accept an ordered list of servo IDs.
* Add 5-DOF and 6-DOF selection to calibration and motion testing, and discover
  servo IDs in the torque tool.
* Add per-servo and all-servo targets in absolute or relative ticks to
  ``lerobot-test-move``. By default, send the measured positions as hold targets.
* Support signed position, velocity, and current feedback and reject
  out-of-range raw position targets before group writes.
