"""실제 PCB 로봇 자율주행을 단일 명령어로 실행한다.

실행되는 것:
  1. micro_ros_agent (udp4, 8888)   : ESP32 <-> ROS2 연결 (/scan, /odom, /cmd_vel)
  2. pcb_robot_state_publisher      : base_footprint -> base_link -> base_scan 고정 TF
  3. odom_dynamic_tf                : /odom -> odom -> base_footprint TF
  4. nav_bringup_final              : Nav2 (+ slam:=True 이면 slam_toolbox, 아니면 map_server + AMCL)
  5. rviz2                          : final_config.rviz

사용 예:
  맵핑   : ros2 launch final_project full_navigation.launch.py slam:=True
  자율주행: ros2 launch final_project full_navigation.launch.py map:=$HOME/robot_navigation/colcon_ws/map/final_map.yaml
"""

import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, IncludeLaunchDescription, TimerAction
from launch.conditions import IfCondition
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    package_dir = get_package_share_directory('final_project')
    launch_dir = os.path.join(package_dir, 'launch')
    workspace_dir = os.path.expanduser('~/robot_navigation/colcon_ws')

    slam = LaunchConfiguration('slam')
    map_yaml = LaunchConfiguration('map')
    params_file = LaunchConfiguration('params_file')
    bt_xml = LaunchConfiguration('bt_xml')
    rviz_config = LaunchConfiguration('rviz_config')
    use_agent = LaunchConfiguration('agent')
    agent_port = LaunchConfiguration('agent_port')

    declare_args = [
        DeclareLaunchArgument(
            'slam', default_value='False',
            description='True: slam_toolbox로 맵핑, False: 저장된 지도 + AMCL'),
        DeclareLaunchArgument(
            'map', default_value=os.path.join(workspace_dir, 'map', 'final_map.yaml'),
            description='자율주행에 사용할 지도 yaml'),
        DeclareLaunchArgument(
            'params_file', default_value=os.path.join(package_dir, 'config', 'nav2_params.yaml'),
            description='Nav2 파라미터 파일'),
        DeclareLaunchArgument(
            'bt_xml', default_value=os.path.join(workspace_dir, 'behavior_trees', 'nav_to.xml'),
            description='NavigateToPose Behavior Tree'),
        DeclareLaunchArgument(
            'rviz_config', default_value=os.path.join(workspace_dir, 'rviz', 'final_config.rviz'),
            description='RViz 설정 파일'),
        DeclareLaunchArgument(
            'agent', default_value='true',
            description='micro_ros_agent를 함께 실행할지 여부'),
        DeclareLaunchArgument(
            'agent_port', default_value='8888',
            description='ESP32 menuconfig의 micro-ROS Agent Port와 같아야 함'),
    ]

    micro_ros_agent = Node(
        condition=IfCondition(use_agent),
        package='micro_ros_agent',
        executable='micro_ros_agent',
        name='micro_ros_agent',
        arguments=['udp4', '--port', agent_port],
        output='screen',
    )

    robot_state_publisher = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(launch_dir, 'pcb_robot_state_publisher.launch.py')),
        launch_arguments={'use_sim_time': 'false'}.items(),
    )

    odom_dynamic_tf = Node(
        package='final_project',
        executable='odom_dynamic_tf',
        name='odom_dynamic_tf',
        output='screen',
    )

    nav_bringup = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(launch_dir, 'nav_bringup_final.launch.py')),
        launch_arguments={
            'slam': slam,
            'map': map_yaml,
            'params_file': params_file,
            'bt_xml': bt_xml,
            'use_sim_time': 'false',
            'autostart': 'true',
        }.items(),
    )

    rviz = Node(
        package='rviz2',
        executable='rviz2',
        name='rviz2',
        arguments=['-d', rviz_config],
        output='screen',
    )

    # ESP32가 Agent에 붙고 /odom, /scan이 들어오기 시작할 시간을 준 뒤 Nav2를 띄운다
    delayed_navigation = TimerAction(period=3.0, actions=[nav_bringup, rviz])

    return LaunchDescription(declare_args + [
        micro_ros_agent,
        robot_state_publisher,
        odom_dynamic_tf,
        delayed_navigation,
    ])
