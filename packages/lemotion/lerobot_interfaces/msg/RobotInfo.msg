# Robot identity. The hardware ID matches DiagnosticStatus.hardware_id.
string hardware_id
string robot_namespace
string model
string robot_type

# Robot configuration. DOF excludes the gripper. Zero means unspecified.
uint8 dof
string gripper_type
string hardware_plugin

# Communication configuration
string port
uint32 baud_rate

# Parallel arrays in hardware joint configuration order.
string[] joint_names
uint32[] motor_ids
