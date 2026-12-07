^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package lerobot_cpp
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Forthcoming
-----------

Changes since the first unofficial project version, ``v0.1.0``.

* Add an optional cached motor protection configuration accessor. Rebuild
  plugins and consumers together for the changed virtual interface ABI.
* Add optional temperature, voltage, and load to ``JointState``. Rebuild plugins
  and consumers together for the expanded C++ ABI.
* Breaking C++ API and ABI: robot plugins must return structured results from
  ``writePositions()`` and ``setTorqueEnabled()``. Rebuild plugins and consumers together.
* Add the generic ``DEVICE_ERROR`` classification and troubleshooting guidance
  for failures reported by the hardware itself.
* Add generic connection establishment, connection loss, and communication
  error classifications and troubleshooting guidance.
* Breaking C++ ABI: ``Result`` now carries optional operation-specific error
  detail. Rebuild plugins and consumers together.
* Breaking C++ API and ABI: robot plugins must return structured results from
  ``readStates()`` and ``readPositions()``. Rebuild plugins and consumers together.
* Breaking: robot plugins must return a structured result from ``connect()``.
  Rebuild plugins and consumers together.
* Breaking: use signed 16-bit values in raw position read and write vectors.
* Breaking: require ``validatePositions()`` for raw target validation.
* Breaking: require ``readStates()`` and add ``JointState`` for raw position,
  velocity, and current feedback.
* Breaking: add ordered motor IDs to ``RobotConfig``, changing its layout and
  making motor count configuration-driven.

Update backend implementations and rebuild providers and consumers together.
