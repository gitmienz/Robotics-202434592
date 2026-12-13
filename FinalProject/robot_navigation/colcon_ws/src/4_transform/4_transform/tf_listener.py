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
        point = PointStamped()
        point.header.frame_id = 'hello_base_link'
        # point.header.frame_id = 'hello_laser'
        # point.header.frame_id = 'hello_base_link'
        point.header.stamp = rclpy.time.Time()
        point.point.x = 0.0
        point.point.y = 0.0
        point.point.z = 0.0

    
        for i, r in enumerate(msg.ranges):
            angle = msg.angel_min + i*msg.angle_increment
            point.point.x, point.point.y = r*math.cos(angle), r*math.sin(angle)
            transformed = self.tf_buffer.transform(point, 'map')
            self.get_logger().info(f"TF point: x={transformed.point.x:.2f}, y={transformed.point.y:.2f}, z={transformed.point.z:.2f}")
            
            
            



def main():
    rclpy.init()
    node = TFListener()
    rclpy.spin(node)
    node.destroy_node()
    rclpy.shutdown()

if __name__ == '__main__':
    main()
