import rclpy
from rclpy.node import Node
from tf2_geometry_msgs import PointStamped
from sensor_msgs.msg import LaserScan
import tf2_ros
import math
from tf_transformations import euler_from_quaternion

class TFListener(Node):
    def __init__(self):
        super().__init__('tf_listener')

        self.tf_buffer = tf2_ros.Buffer()
        self.tf_listener = tf2_ros.TransformListener(self.tf_buffer, self)
        self.scan_sub = self.create_subscription(LaserScan, '/scan', self.scan_callback, 10)
        self.timer = self.create_timer(0.5, self.scan_callback)
        self.current_yaw=0

   def scan_callback(self, msg: LaserScan):
    source_frame = msg.header.frame_id if msg.header.frame_id else 'hello_laser'

    for i, r in enumerate(msg.ranges):
        if not math.isfinite(r) or r < msg.range_min or r > msg.range_max:
            continue

        angle = msg.angle_min + i * msg.angle_increment

        point = PointStamped()
        point.header.frame_id = source_frame
        point.header.stamp = Time().to_msg()  # 또는 msg.header.stamp
        point.point.x = float(r * math.cos(angle))
        point.point.y = float(r * math.sin(angle))
        point.point.z = 0.0

        try:
            transformed = self.tf_buffer.transform(
                point,
                'map',
                timeout=rclpy.duration.Duration(seconds=0.1),
            )
            self.get_logger().info(
                f"TF point[{i}]: x={transformed.point.x:.2f}, "
                f"y={transformed.point.y:.2f}, z={transformed.point.z:.2f}"
            )
        except TransformException as ex:
            self.get_logger().warn(f"TF 변환 실패 ({source_frame} -> map): {ex}")
            break
            
            
            



def main():
    rclpy.init()
    node = TFListener()
    rclpy.spin(node)
    node.destroy_node()
    rclpy.shutdown()

if __name__ == '__main__':
    main()
