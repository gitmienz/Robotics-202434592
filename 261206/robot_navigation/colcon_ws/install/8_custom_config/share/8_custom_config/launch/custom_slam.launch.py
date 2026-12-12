import os

from launch import LaunchDescription
from launch.actions import ExecuteProcess, IncludeLaunchDescription, SetEnvironmentVariable
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import PathJoinSubstitution
from launch_ros.substitutions import FindPackageShare


def generate_launch_description():

    # 1. TurtleBot3 모델 설정
    set_model = SetEnvironmentVariable(
        name='TURTLEBOT3_MODEL',
        value='burger'
    )

    # 2. Gazebo: 커스텀 월드 + 내 로봇 모델 (8_custom_config)
    gazebo = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            PathJoinSubstitution([
                FindPackageShare('8_custom_config'),
                'launch',
                'my_world_edit.launch.py'
            ])
        )
    )

    # 3. SLAM Toolbox: 내 설정 파일 사용 (8_custom_config)
    slam_toolbox = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            PathJoinSubstitution([
                FindPackageShare('8_custom_config'),
                'launch',
                'online_async_custom.launch.py'
            ])
        )
    )

    # 4. RViz2
    rviz = ExecuteProcess(
        cmd=['rviz2', '-d', os.path.expanduser('~/.rviz2/example.rviz')],
        output='screen'
    )

    # 5. 장애물 회피 주행 노드 (새 터미널)
    navigate = ExecuteProcess(
        cmd=[
            'gnome-terminal', '--', 'bash', '-c',
            'source ~/robot_navigation/colcon_ws/install/setup.bash; '
            'ros2 run 3_lidar simple_escape_oa; '
            'exec bash'
        ],
        output='screen'
    )

    return LaunchDescription([
        set_model,
        gazebo,
        slam_toolbox,
        rviz,
        navigate,
    ])
