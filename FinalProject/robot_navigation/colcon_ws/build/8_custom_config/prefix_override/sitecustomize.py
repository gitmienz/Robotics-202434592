import sys
if sys.prefix == '/usr':
    sys.real_prefix = sys.prefix
    sys.prefix = sys.exec_prefix = '/home/mienz/robot_navigation/colcon_ws/install/8_custom_config'
