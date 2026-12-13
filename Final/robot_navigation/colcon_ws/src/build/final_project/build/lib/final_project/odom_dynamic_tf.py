"""MCU가 publish하는 /odom을 받아 odom -> base_footprint TF를 broadcast하는 노드.

Gazebo에서는 DiffDrive 플러그인이 /odom과 odom -> base_footprint TF를 함께 만들어 줬다.
실제 로봇에서는 ESP32가 Encoder + IMU로 /odom만 계산해서 보내므로,
SLAM, AMCL, Nav2가 사용하는 TF 트리를 완성하기 위해 이 노드가 TF를 대신 broadcast한다.

TF 트리:
    map --(AMCL 또는 slam_toolbox)--> odom --(이 노드)--> base_footprint
        --(robot_state_publisher, pcb_robot.urdf)--> base_link --> base_scan
"""

import rclpy
from geometry_msgs.msg import TransformStamped
from nav_msgs.msg import Odometry
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from tf2_ros import TransformBroadcaster


class OdomDynamicTf(Node):

    def __init__(self):
        super().__init__('odom_dynamic_tf')

        self.declare_parameter('odom_topic', '/odom')
        self.declare_parameter('odom_frame', 'odom')
        self.declare_parameter('base_frame', 'base_footprint')

        odom_topic = self.get_parameter('odom_topic').value
        self.odom_frame = self.get_parameter('odom_frame').value
        self.base_frame = self.get_parameter('base_frame').value

        self.broadcaster = TransformBroadcaster(self)

        # MCU publisher는 reliable이지만, sensor_data(best effort) 구독은 reliable과도 호환되고
        # WiFi 지연 시 오래된 메시지를 쌓아 두지 않는다
        self.subscription = self.create_subscription(
            Odometry, odom_topic, self.odom_callback, qos_profile_sensor_data)

        self.received = False
        self.get_logger().info(
            f'Waiting {odom_topic} -> broadcasting {self.odom_frame} -> {self.base_frame}')

    def odom_callback(self, msg: Odometry):
        if not self.received:
            self.received = True
            self.get_logger().info('First odometry received')

        tf = TransformStamped()

        # MCU가 시간 동기화(rmw_uros_sync_session)한 stamp를 그대로 사용해야
        # /scan과 TF의 시각이 맞아 SLAM/AMCL이 scan을 버리지 않는다
        tf.header.stamp = msg.header.stamp
        tf.header.frame_id = self.odom_frame
        tf.child_frame_id = self.base_frame

        tf.transform.translation.x = msg.pose.pose.position.x
        tf.transform.translation.y = msg.pose.pose.position.y
        tf.transform.translation.z = 0.0
        tf.transform.rotation = msg.pose.pose.orientation

        self.broadcaster.sendTransform(tf)


def main(args=None):
    rclpy.init(args=args)
    node = OdomDynamicTf()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        if rclpy.ok():
            rclpy.shutdown()


if __name__ == '__main__':
    main()
