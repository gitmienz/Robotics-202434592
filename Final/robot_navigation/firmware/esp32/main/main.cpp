/**
 * PCB 로봇 자율주행용 ESP32 펌웨어 (micro-ROS over WiFi UDP)
 *
 * 수업 샘플(motor_teleop / encoder_check / lidar_check)을 하나로 합치고,
 * Gazebo가 대신 만들어 주던 데이터(/scan, /odom)를 실제 센서로 직접 계산해서 publish한다.
 *
 *  - Publish   : /scan (sensor_msgs/LaserScan)  LiDAR 한 바퀴마다 (~10 Hz)
 *                /odom (nav_msgs/Odometry)       20 Hz
 *  - Subscribe : /cmd_vel (geometry_msgs/Twist)  Nav2 속도 명령
 *
 * FreeRTOS Task 구성
 *  - lidar_task     (core 1, prio 6) : LiDAR UART packet 수신 -> 360개 거리 배열 -> 한 바퀴마다 공유 버퍼로 전달
 *  - control_task   (core 1, prio 7) : 50 Hz 주기. Encoder + IMU로 Odometry 적분, 바퀴 속도 PI 제어로 모터 구동
 *  - micro_ros_task (core 0, prio 5) : micro-ROS node. /cmd_vel 수신, /odom, /scan publish, 시간 동기화
 *  - (ISR)          encoder_isr       : 4개 바퀴 Encoder A/B edge마다 count 증감
 *
 * TF는 MCU에서 보내지 않는다.
 *  - odom -> base_footprint        : ROS2의 odom_dynamic_tf 노드가 /odom을 받아 broadcast
 *  - base_footprint -> base_link -> base_scan : robot_state_publisher가 pcb_robot.urdf로 broadcast
 */

#include <cmath>
#include <cstdint>
#include <cstring>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/ledc.h"
#include "driver/i2c_master.h"

#include <uros_network_interfaces.h>

#include <rcl/rcl.h>
#include <rclc/rclc.h>
#include <rclc/executor.h>

#include <geometry_msgs/msg/twist.h>
#include <nav_msgs/msg/odometry.h>
#include <sensor_msgs/msg/laser_scan.h>
#include <rosidl_runtime_c/string_functions.h>

#include <rmw_microros/rmw_microros.h>


namespace
{

// =====================================================================
// GPIO (수업 가이드 G. PCB–ESP32 GPIO 구성)
// =====================================================================

// Motor
#define FR_IN1 26
#define FR_IN2 25
#define FL_IN1 19
#define FL_IN2 27
#define RR_IN1 23
#define RR_IN2 12
#define RL_IN1 0
#define RL_IN2 15

// Encoder
#define FR_ENC_A 35
#define FR_ENC_B 34
#define FL_ENC_A 4
#define FL_ENC_B 14
#define RR_ENC_A 33
#define RR_ENC_B 32
#define RL_ENC_A 18
#define RL_ENC_B 13

// IMU (MPU6050)
#define IMU_SDA 21
#define IMU_SCL 22

// LiDAR
#define LIDAR_RX 16


constexpr char TAG[] = "robot_mcu";

 
constexpr size_t ROS_DOMAIN_ID = 6;


// =====================================================================
// 로봇 치수 (수업 가이드 H. PCB 로봇 Dimensions)
// =====================================================================

constexpr float WHEEL_RADIUS = 0.0325f;   // R = 3.25 cm
constexpr float TRACK_WIDTH = 0.145f;     // L = 14.5 cm (좌우 바퀴 중심 간 거리)

// 4륜 skid-steer는 회전할 때 바퀴가 옆으로 미끄러지므로
// 실제로 회전에 쓰이는 유효 바퀴 간격이 기구적 간격(L)보다 크다.
// 제자리 360도 회전 명령으로 실제 회전량을 보고 보정한다.
constexpr float EFFECTIVE_TRACK = TRACK_WIDTH * 1.4f;

// Encoder 1회전당 pulse 수, 4x Quadrature Decoding
constexpr int PULSE_PER_REV = 2083;
constexpr int COUNT_PER_REV = PULSE_PER_REV * 4;

// Encoder count 1개당 바퀴가 굴러간 거리 (m)
constexpr float METER_PER_COUNT =
    2.0f * static_cast<float>(M_PI) * WHEEL_RADIUS / static_cast<float>(COUNT_PER_REV);


// =====================================================================
// 방향 보정 (조립 상태에 따라 바뀜. 손으로 로봇을 앞으로 밀었을 때
// 1초마다 찍히는 enc 로그가 4개 모두 증가하도록 부호를 맞춘다)
// =====================================================================

enum Wheel { FL = 0, FR = 1, RL = 2, RR = 3, WHEEL_COUNT = 4 };

constexpr int ENCODER_SIGN[WHEEL_COUNT] = {
    +1,   // FL
    -1,   // FR (오른쪽 모터는 반대 방향으로 장착되어 있으므로 반전)
    +1,   // RL
    -1    // RR
};

// IMU를 위에서 봤을 때 반시계 회전이 +가 되도록 맞춘다 (ROS 규약)
constexpr float GYRO_Z_SIGN = +1.0f;


// =====================================================================
// 모터 / 속도 제어
// =====================================================================

constexpr ledc_mode_t MOTOR_LEDC_MODE = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t MOTOR_LEDC_TIMER = LEDC_TIMER_0;
constexpr ledc_timer_bit_t MOTOR_PWM_RESOLUTION = LEDC_TIMER_8_BIT;
constexpr uint32_t MOTOR_PWM_FREQUENCY = 5000;

constexpr ledc_channel_t FR_IN1_CH = LEDC_CHANNEL_0;
constexpr ledc_channel_t FR_IN2_CH = LEDC_CHANNEL_1;
constexpr ledc_channel_t FL_IN1_CH = LEDC_CHANNEL_2;
constexpr ledc_channel_t FL_IN2_CH = LEDC_CHANNEL_3;
constexpr ledc_channel_t RR_IN1_CH = LEDC_CHANNEL_4;
constexpr ledc_channel_t RR_IN2_CH = LEDC_CHANNEL_5;
constexpr ledc_channel_t RL_IN1_CH = LEDC_CHANNEL_6;
constexpr ledc_channel_t RL_IN2_CH = LEDC_CHANNEL_7;

constexpr int MOTOR_MAX_PWM = 230;   // 8bit PWM 0~255 중 사용할 최대값

// 정지 마찰을 이기기 위한 최소 PWM (이보다 작으면 모터가 안 돎)
constexpr int MOTOR_MIN_PWM = 45;

// Feedforward: 수업 teleop 샘플에서 0.30 m/s -> PWM 180 이었으므로 600 PWM/(m/s)
constexpr float SPEED_FF = 180.0f / 0.30f;

// 바퀴 속도 PI 게인
constexpr float SPEED_KP = 300.0f;
constexpr float SPEED_KI = 800.0f;
constexpr float SPEED_I_LIMIT = 100.0f;   // 적분항이 낼 수 있는 최대 PWM

// cmd_vel이 이 시간 동안 안 들어오면 정지 (통신 끊김 대비)
constexpr int64_t CMD_TIMEOUT_US = 500000;

// 제어 주기
constexpr int CONTROL_PERIOD_MS = 20;   // 50 Hz
constexpr float CONTROL_DT = CONTROL_PERIOD_MS / 1000.0f;


// =====================================================================
// LiDAR (LD06 계열: 0x54 0x2C header, 47 byte packet, 230400 baud)
// =====================================================================

constexpr uart_port_t LIDAR_UART = UART_NUM_2;
constexpr int LIDAR_BAUD = 230400;
constexpr int SCAN_SIZE = 360;              // 1도 간격 360개
constexpr float LIDAR_RANGE_MIN = 0.03f;    // m
constexpr float LIDAR_RANGE_MAX = 12.0f;    // m
constexpr uint8_t LIDAR_MIN_CONFIDENCE = 10;


// =====================================================================
// Task 간 공유 데이터
// =====================================================================

// ---- Encoder (ISR <-> control_task) ----
struct Encoder {
    gpio_num_t pin_a;
    gpio_num_t pin_b;
    volatile int32_t count;
    volatile uint8_t previous_state;
};

Encoder encoders[WHEEL_COUNT] = {
    {static_cast<gpio_num_t>(FL_ENC_A), static_cast<gpio_num_t>(FL_ENC_B), 0, 0},
    {static_cast<gpio_num_t>(FR_ENC_A), static_cast<gpio_num_t>(FR_ENC_B), 0, 0},
    {static_cast<gpio_num_t>(RL_ENC_A), static_cast<gpio_num_t>(RL_ENC_B), 0, 0},
    {static_cast<gpio_num_t>(RR_ENC_A), static_cast<gpio_num_t>(RR_ENC_B), 0, 0},
};

portMUX_TYPE encoder_mux = portMUX_INITIALIZER_UNLOCKED;

// 이전 A/B 상태(2bit) + 현재 A/B 상태(2bit) -> +1 / -1 / 0
const int8_t transition_table[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};


// ---- cmd_vel (micro_ros_task -> control_task) ----
struct VelocityCommand {
    float linear;      // m/s
    float angular;     // rad/s
    int64_t stamp_us;  // 마지막 수신 시각
};

VelocityCommand velocity_command = {0.0f, 0.0f, 0};
portMUX_TYPE command_mux = portMUX_INITIALIZER_UNLOCKED;


// ---- Odometry (control_task -> micro_ros_task) ----
struct OdometryState {
    float x;
    float y;
    float theta;
    float linear_velocity;
    float angular_velocity;
};

OdometryState odometry_state = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
SemaphoreHandle_t odometry_mutex = nullptr;


// ---- LaserScan (lidar_task -> micro_ros_task) ----
float shared_ranges[SCAN_SIZE];
int64_t shared_scan_start_us = 0;
float shared_scan_time = 0.1f;
volatile bool scan_ready = false;
SemaphoreHandle_t scan_mutex = nullptr;


// ---- IMU ----
i2c_master_dev_handle_t imu_device = nullptr;
bool imu_ok = false;
float gyro_z_bias = 0.0f;   // rad/s


// ---- micro-ROS ----
rcl_publisher_t scan_publisher;
rcl_publisher_t odom_publisher;
rcl_subscription_t cmd_vel_subscriber;

sensor_msgs__msg__LaserScan scan_message;
nav_msgs__msg__Odometry odom_message;
geometry_msgs__msg__Twist cmd_vel_message;

float scan_message_ranges[SCAN_SIZE];


#define RCCHECK(fn)                           \
    do {                                      \
        rcl_ret_t rc = (fn);                  \
        if (rc != RCL_RET_OK) {               \
            ESP_LOGE(TAG, "RCCHECK failed: %s (line %d)", #fn, __LINE__); \
            vTaskDelete(nullptr);             \
        }                                     \
    } while (0)

#define RCSOFTCHECK(fn)                       \
    do {                                      \
        rcl_ret_t rc = (fn);                  \
        (void)rc;                             \
    } while (0)


// =====================================================================
// 공통 유틸
// =====================================================================

float normalize_angle(float angle)
{
    while (angle > static_cast<float>(M_PI)) {
        angle -= 2.0f * static_cast<float>(M_PI);
    }
    while (angle < -static_cast<float>(M_PI)) {
        angle += 2.0f * static_cast<float>(M_PI);
    }
    return angle;
}

float clamp(float value, float low, float high)
{
    if (value < low) {
        return low;
    }
    if (value > high) {
        return high;
    }
    return value;
}

// micro-ROS Agent(PC)와 동기화된 시각을 ROS time stamp로 변환
void fill_stamp(builtin_interfaces__msg__Time &stamp, int64_t epoch_ns)
{
    stamp.sec = static_cast<int32_t>(epoch_ns / 1000000000LL);
    stamp.nanosec = static_cast<uint32_t>(epoch_ns % 1000000000LL);
}


// =====================================================================
// Motor
// =====================================================================

void set_pwm(ledc_channel_t channel, uint32_t duty)
{
    if (duty > 255) {
        duty = 255;
    }
    ledc_set_duty(MOTOR_LEDC_MODE, channel, duty);
    ledc_update_duty(MOTOR_LEDC_MODE, channel);
}

void set_motor(ledc_channel_t in1, ledc_channel_t in2, int speed)
{
    if (speed > 0) {
        set_pwm(in2, 0);
        set_pwm(in1, static_cast<uint32_t>(speed));
    }
    else if (speed < 0) {
        set_pwm(in1, 0);
        set_pwm(in2, static_cast<uint32_t>(-speed));
    }
    else {
        set_pwm(in1, 0);
        set_pwm(in2, 0);
    }
}

// 왼쪽 앞/뒤, 오른쪽 앞/뒤 모터는 같은 쪽끼리 같은 PWM (skid-steer)
void drive(int left_pwm, int right_pwm)
{
    set_motor(FL_IN1_CH, FL_IN2_CH, left_pwm);
    set_motor(RL_IN1_CH, RL_IN2_CH, left_pwm);
    set_motor(FR_IN1_CH, FR_IN2_CH, right_pwm);
    set_motor(RR_IN1_CH, RR_IN2_CH, right_pwm);
}

void motor_init()
{
    ledc_timer_config_t timer_config = {};
    timer_config.speed_mode = MOTOR_LEDC_MODE;
    timer_config.timer_num = MOTOR_LEDC_TIMER;
    timer_config.duty_resolution = MOTOR_PWM_RESOLUTION;
    timer_config.freq_hz = MOTOR_PWM_FREQUENCY;
    timer_config.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer_config));

    struct MotorChannel {
        int gpio;
        ledc_channel_t channel;
    };

    const MotorChannel motor_channels[] = {
        {FR_IN1, FR_IN1_CH}, {FR_IN2, FR_IN2_CH},
        {FL_IN1, FL_IN1_CH}, {FL_IN2, FL_IN2_CH},
        {RR_IN1, RR_IN1_CH}, {RR_IN2, RR_IN2_CH},
        {RL_IN1, RL_IN1_CH}, {RL_IN2, RL_IN2_CH},
    };

    for (const auto &motor : motor_channels) {
        ledc_channel_config_t config = {};
        config.gpio_num = motor.gpio;
        config.speed_mode = MOTOR_LEDC_MODE;
        config.channel = motor.channel;
        config.intr_type = LEDC_INTR_DISABLE;
        config.timer_sel = MOTOR_LEDC_TIMER;
        config.duty = 0;
        config.hpoint = 0;
        ESP_ERROR_CHECK(ledc_channel_config(&config));
    }

    drive(0, 0);
}


// =====================================================================
// Encoder (4개 바퀴, GPIO interrupt)
// =====================================================================

uint8_t read_ab(const Encoder &encoder)
{
    return static_cast<uint8_t>(
        (gpio_get_level(encoder.pin_a) << 1) | gpio_get_level(encoder.pin_b));
}

// A상 또는 B상에 edge가 생길 때마다 호출. argument로 어느 바퀴인지 전달된다.
void IRAM_ATTR encoder_isr(void *argument)
{
    Encoder *encoder = static_cast<Encoder *>(argument);

    uint8_t current_state = read_ab(*encoder);
    uint8_t transition = static_cast<uint8_t>((encoder->previous_state << 2) | current_state);

    portENTER_CRITICAL_ISR(&encoder_mux);
    encoder->count += transition_table[transition];
    encoder->previous_state = current_state;
    portEXIT_CRITICAL_ISR(&encoder_mux);
}

void encoder_init()
{
    gpio_config_t config = {};
    config.pin_bit_mask = 0;
    for (const auto &encoder : encoders) {
        config.pin_bit_mask |= (1ULL << encoder.pin_a) | (1ULL << encoder.pin_b);
    }
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;   // GPIO 34/35는 내부 pull-up이 없음 (보드에 외부 pull-up)
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_ANYEDGE;
    ESP_ERROR_CHECK(gpio_config(&config));

    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    for (auto &encoder : encoders) {
        encoder.previous_state = read_ab(encoder);
        ESP_ERROR_CHECK(gpio_isr_handler_add(encoder.pin_a, encoder_isr, &encoder));
        ESP_ERROR_CHECK(gpio_isr_handler_add(encoder.pin_b, encoder_isr, &encoder));
    }
}

void read_encoder_counts(int32_t counts[WHEEL_COUNT])
{
    portENTER_CRITICAL(&encoder_mux);
    for (int i = 0; i < WHEEL_COUNT; i++) {
        counts[i] = encoders[i].count;
    }
    portEXIT_CRITICAL(&encoder_mux);
}


// =====================================================================
// IMU (MPU6050 gyro z만 사용)
// =====================================================================

constexpr uint8_t MPU_ADDR = 0x68;
constexpr uint8_t MPU_PWR_MGMT_1 = 0x6B;
constexpr uint8_t MPU_CONFIG = 0x1A;
constexpr uint8_t MPU_GYRO_ZOUT_H = 0x47;
constexpr float GYRO_LSB_PER_DPS = 131.0f;   // ±250 deg/s 범위

bool imu_write(uint8_t reg, uint8_t value)
{
    uint8_t buffer[2] = {reg, value};
    return i2c_master_transmit(imu_device, buffer, 2, 20) == ESP_OK;
}

bool imu_read_gyro_z(float &gyro_z)
{
    uint8_t reg = MPU_GYRO_ZOUT_H;
    uint8_t data[2] = {0, 0};

    if (i2c_master_transmit_receive(imu_device, &reg, 1, data, 2, 20) != ESP_OK) {
        return false;
    }

    int16_t raw = static_cast<int16_t>((data[0] << 8) | data[1]);
    float dps = static_cast<float>(raw) / GYRO_LSB_PER_DPS;
    gyro_z = GYRO_Z_SIGN * dps * static_cast<float>(M_PI) / 180.0f;
    return true;
}

// 실패해도 로봇은 Encoder만으로 회전량을 계산하며 계속 동작한다
void imu_init()
{
    i2c_master_bus_config_t bus_config = {};
    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = static_cast<gpio_num_t>(IMU_SDA);
    bus_config.scl_io_num = static_cast<gpio_num_t>(IMU_SCL);
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_new_master_bus(&bus_config, &bus) != ESP_OK) {
        ESP_LOGW(TAG, "IMU I2C bus init failed -> encoder yaw only");
        return;
    }

    i2c_device_config_t device_config = {};
    device_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device_config.device_address = MPU_ADDR;
    device_config.scl_speed_hz = 400000;

    if (i2c_master_bus_add_device(bus, &device_config, &imu_device) != ESP_OK) {
        ESP_LOGW(TAG, "IMU add device failed -> encoder yaw only");
        return;
    }

    // sleep 해제, DLPF 44 Hz (모터 진동 노이즈 감소)
    if (!imu_write(MPU_PWR_MGMT_1, 0x00) || !imu_write(MPU_CONFIG, 0x03)) {
        ESP_LOGW(TAG, "MPU6050 not responding -> encoder yaw only");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(100));

    // 부팅 직후 정지 상태에서 gyro bias(영점) 측정. 이 동안 로봇을 움직이지 않는다.
    float sum = 0.0f;
    int valid = 0;
    for (int i = 0; i < 200; i++) {
        float gz = 0.0f;
        if (imu_read_gyro_z(gz)) {
            sum += gz;
            valid++;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    if (valid < 100) {
        ESP_LOGW(TAG, "MPU6050 read unstable -> encoder yaw only");
        return;
    }

    gyro_z_bias = sum / static_cast<float>(valid);
    imu_ok = true;
    ESP_LOGI(TAG, "IMU ready, gyro z bias = %.4f rad/s", gyro_z_bias);
}


// =====================================================================
// control_task: Odometry 계산 + 바퀴 속도 PI 제어 (50 Hz)
// =====================================================================

struct SpeedController {
    float integral;

    int update(float target, float measured)
    {
        // 정지 명령이면 적분값을 비우고 바로 정지 (정지 후 밀림 방지)
        if (std::fabs(target) < 0.005f) {
            integral = 0.0f;
            return 0;
        }

        float error = target - measured;
        integral = clamp(integral + SPEED_KI * error * CONTROL_DT, -SPEED_I_LIMIT, SPEED_I_LIMIT);

        float output = SPEED_FF * target + SPEED_KP * error + integral;

        // 정지 마찰 보상: 움직여야 하는데 PWM이 너무 작으면 최소값으로 올림
        if (output > 0.0f && output < MOTOR_MIN_PWM) {
            output = MOTOR_MIN_PWM;
        }
        else if (output < 0.0f && output > -MOTOR_MIN_PWM) {
            output = -MOTOR_MIN_PWM;
        }

        return static_cast<int>(clamp(output, -MOTOR_MAX_PWM, MOTOR_MAX_PWM));
    }
};

void control_task(void *argument)
{
    (void)argument;

    SpeedController left_controller = {0.0f};
    SpeedController right_controller = {0.0f};

    int32_t previous_counts[WHEEL_COUNT];
    read_encoder_counts(previous_counts);

    float x = 0.0f;
    float y = 0.0f;
    float theta = 0.0f;
    float filtered_left_speed = 0.0f;
    float filtered_right_speed = 0.0f;

    int log_counter = 0;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CONTROL_PERIOD_MS));

        // ---------- 1. Encoder -> 바퀴별 이동 거리 ----------
        int32_t counts[WHEEL_COUNT];
        read_encoder_counts(counts);

        float distance[WHEEL_COUNT];
        for (int i = 0; i < WHEEL_COUNT; i++) {
            int32_t delta = counts[i] - previous_counts[i];
            previous_counts[i] = counts[i];
            distance[i] = ENCODER_SIGN[i] * static_cast<float>(delta) * METER_PER_COUNT;
        }

        // 같은 쪽 앞/뒤 바퀴 평균
        float left_distance = 0.5f * (distance[FL] + distance[RL]);
        float right_distance = 0.5f * (distance[FR] + distance[RR]);

        // ---------- 2. 차동 구동 기구학 ----------
        float center_distance = 0.5f * (left_distance + right_distance);
        float delta_theta = (right_distance - left_distance) / EFFECTIVE_TRACK;

        // skid-steer는 회전 시 바퀴가 미끄러져 Encoder 회전량이 부정확하므로
        // IMU가 있으면 gyro z 적분값을 회전량으로 사용한다
        if (imu_ok) {
            float gyro_z = 0.0f;
            if (imu_read_gyro_z(gyro_z)) {
                delta_theta = (gyro_z - gyro_z_bias) * CONTROL_DT;
            }
        }

        // 중간 각도(theta + dθ/2)를 사용한 적분 (직선/곡선 모두 오차가 작음)
        x += center_distance * std::cos(theta + 0.5f * delta_theta);
        y += center_distance * std::sin(theta + 0.5f * delta_theta);
        theta = normalize_angle(theta + delta_theta);

        float linear_velocity = center_distance / CONTROL_DT;
        float angular_velocity = delta_theta / CONTROL_DT;

        if (xSemaphoreTake(odometry_mutex, pdMS_TO_TICKS(2)) == pdTRUE) {
            odometry_state = {x, y, theta, linear_velocity, angular_velocity};
            xSemaphoreGive(odometry_mutex);
        }

        // ---------- 3. cmd_vel -> 좌/우 목표 바퀴 속도 ----------
        VelocityCommand command;
        portENTER_CRITICAL(&command_mux);
        command = velocity_command;
        portEXIT_CRITICAL(&command_mux);

        if (esp_timer_get_time() - command.stamp_us > CMD_TIMEOUT_US) {
            command.linear = 0.0f;
            command.angular = 0.0f;
        }

        float target_left = command.linear - command.angular * EFFECTIVE_TRACK * 0.5f;
        float target_right = command.linear + command.angular * EFFECTIVE_TRACK * 0.5f;

        // ---------- 4. 바퀴 속도 PI 제어 ----------
        // 측정 속도는 1차 저역통과 필터로 Encoder 양자화 노이즈를 줄임
        filtered_left_speed = 0.6f * filtered_left_speed + 0.4f * (left_distance / CONTROL_DT);
        filtered_right_speed = 0.6f * filtered_right_speed + 0.4f * (right_distance / CONTROL_DT);

        int left_pwm = left_controller.update(target_left, filtered_left_speed);
        int right_pwm = right_controller.update(target_right, filtered_right_speed);
        drive(left_pwm, right_pwm);

        // ---------- 5. 디버그 로그 (1초마다) ----------
        if (++log_counter >= 1000 / CONTROL_PERIOD_MS) {
            log_counter = 0;
            ESP_LOGI(TAG, "enc FL=%ld FR=%ld RL=%ld RR=%ld | odom x=%.2f y=%.2f th=%.1fdeg | pwm L=%d R=%d",
                     static_cast<long>(counts[FL] * ENCODER_SIGN[FL]),
                     static_cast<long>(counts[FR] * ENCODER_SIGN[FR]),
                     static_cast<long>(counts[RL] * ENCODER_SIGN[RL]),
                     static_cast<long>(counts[RR] * ENCODER_SIGN[RR]),
                     x, y, theta * 180.0f / static_cast<float>(M_PI),
                     left_pwm, right_pwm);
        }
    }
}


// =====================================================================
// lidar_task: LiDAR packet 수신 -> 한 바퀴(360도) 단위 LaserScan 데이터
// =====================================================================

uint8_t packet[47];
float working_ranges[SCAN_SIZE];

uint16_t read_uint16(uint8_t low, uint8_t high)
{
    return static_cast<uint16_t>(low | (static_cast<uint16_t>(high) << 8));
}

void lidar_uart_init()
{
    uart_config_t config = {};
    config.baud_rate = LIDAR_BAUD;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(LIDAR_UART, 4096, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(LIDAR_UART, &config));
    ESP_ERROR_CHECK(uart_set_pin(LIDAR_UART, UART_PIN_NO_CHANGE, LIDAR_RX,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

bool read_exact(uint8_t *buffer, size_t length)
{
    size_t received = 0;
    while (received < length) {
        int count = uart_read_bytes(LIDAR_UART, buffer + received, length - received,
                                    pdMS_TO_TICKS(20));
        if (count <= 0) {
            return false;
        }
        received += static_cast<size_t>(count);
    }
    return true;
}

// header 0x54 0x2C를 찾아 47 byte packet 하나를 완성
bool read_lidar_packet()
{
    uint8_t value = 0;
    while (true) {
        if (uart_read_bytes(LIDAR_UART, &value, 1, pdMS_TO_TICKS(20)) != 1) {
            return false;
        }
        if (value != 0x54) {
            continue;
        }

        uint8_t second = 0;
        if (!read_exact(&second, 1)) {
            return false;
        }
        if (second != 0x2C) {
            continue;
        }

        packet[0] = 0x54;
        packet[1] = 0x2C;
        return read_exact(&packet[2], 45);
    }
}

void clear_working_ranges()
{
    for (int i = 0; i < SCAN_SIZE; i++) {
        working_ranges[i] = INFINITY;   // 측정 안 된 각도는 inf (장애물 없음으로 처리)
    }
}

// 완성된 한 바퀴를 micro_ros_task가 publish할 공유 버퍼로 복사
void hand_over_scan(int64_t start_us, int64_t end_us)
{
    if (xSemaphoreTake(scan_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        std::memcpy(shared_ranges, working_ranges, sizeof(shared_ranges));
        shared_scan_start_us = start_us;
        shared_scan_time = static_cast<float>(end_us - start_us) / 1e6f;
        scan_ready = true;
        xSemaphoreGive(scan_mutex);
    }
}

void lidar_task(void *argument)
{
    (void)argument;

    float previous_angle = -1.0f;
    int64_t scan_start_us = esp_timer_get_time();
    clear_working_ranges();

    while (true) {
        if (!read_lidar_packet()) {
            continue;
        }

        // 각도는 0.01도 단위. LiDAR는 시계 방향으로 각도가 증가한다.
        float start_angle = read_uint16(packet[4], packet[5]) / 100.0f;
        float end_angle = read_uint16(packet[42], packet[43]) / 100.0f;
        if (end_angle < start_angle) {
            end_angle += 360.0f;
        }
        float angle_step = (end_angle - start_angle) / 11.0f;

        for (int i = 0; i < 12; i++) {
            int index = 6 + i * 3;
            uint16_t distance_mm = read_uint16(packet[index], packet[index + 1]);
            uint8_t confidence = packet[index + 2];

            float angle = start_angle + angle_step * i;
            if (angle >= 360.0f) {
                angle -= 360.0f;
            }

            // 360 -> 0도로 넘어가면 한 바퀴 완료
            if (previous_angle > 300.0f && angle < 60.0f) {
                int64_t now = esp_timer_get_time();
                hand_over_scan(scan_start_us, now);
                scan_start_us = now;
                clear_working_ranges();
            }
            previous_angle = angle;

            int raw_degree = static_cast<int>(angle + 0.5f) % 360;

            // LiDAR 장착 방향: raw 180도 = 로봇 정면, raw 90도 = 왼쪽 (lidar_check 샘플 기준)
            // ROS LaserScan은 정면 0, 반시계 +, angle_min = -180도이므로
            //   ros_angle = 180 - raw,  배열 index = ros_angle + 180 = 360 - raw
            int ros_index = (SCAN_SIZE - raw_degree) % SCAN_SIZE;

            float range = distance_mm / 1000.0f;
            if (distance_mm > 0 && confidence >= LIDAR_MIN_CONFIDENCE &&
                range >= LIDAR_RANGE_MIN && range <= LIDAR_RANGE_MAX) {
                working_ranges[ros_index] = range;
            }
        }
    }
}


// =====================================================================
// micro_ros_task: /cmd_vel 수신, /odom, /scan publish
// =====================================================================

void cmd_vel_callback(const void *msg_in)
{
    if (msg_in == nullptr) {
        return;
    }
    const auto *msg = static_cast<const geometry_msgs__msg__Twist *>(msg_in);

    portENTER_CRITICAL(&command_mux);
    velocity_command.linear = static_cast<float>(msg->linear.x);
    velocity_command.angular = static_cast<float>(msg->angular.z);
    velocity_command.stamp_us = esp_timer_get_time();
    portEXIT_CRITICAL(&command_mux);
}

void odom_timer_callback(rcl_timer_t *timer, int64_t last_call_time)
{
    (void)last_call_time;
    if (timer == nullptr) {
        return;
    }

    OdometryState state;
    if (xSemaphoreTake(odometry_mutex, pdMS_TO_TICKS(5)) != pdTRUE) {
        return;
    }
    state = odometry_state;
    xSemaphoreGive(odometry_mutex);

    fill_stamp(odom_message.header.stamp, rmw_uros_epoch_nanos());

    odom_message.pose.pose.position.x = state.x;
    odom_message.pose.pose.position.y = state.y;
    odom_message.pose.pose.position.z = 0.0;

    // 2D yaw -> quaternion
    odom_message.pose.pose.orientation.x = 0.0;
    odom_message.pose.pose.orientation.y = 0.0;
    odom_message.pose.pose.orientation.z = std::sin(state.theta * 0.5f);
    odom_message.pose.pose.orientation.w = std::cos(state.theta * 0.5f);

    odom_message.twist.twist.linear.x = state.linear_velocity;
    odom_message.twist.twist.angular.z = state.angular_velocity;

    RCSOFTCHECK(rcl_publish(&odom_publisher, &odom_message, nullptr));
}

void publish_scan()
{
    int64_t start_us = 0;
    float scan_time = 0.1f;

    if (xSemaphoreTake(scan_mutex, pdMS_TO_TICKS(5)) != pdTRUE) {
        return;
    }
    std::memcpy(scan_message_ranges, shared_ranges, sizeof(scan_message_ranges));
    start_us = shared_scan_start_us;
    scan_time = shared_scan_time;
    scan_ready = false;
    xSemaphoreGive(scan_mutex);

    // LaserScan stamp는 첫 번째 측정점 시각: 지금 시각 - (지금 - 스캔 시작)
    int64_t now_epoch_ns = rmw_uros_epoch_nanos();
    int64_t elapsed_ns = (esp_timer_get_time() - start_us) * 1000LL;
    fill_stamp(scan_message.header.stamp, now_epoch_ns - elapsed_ns);

    scan_message.scan_time = scan_time;
    scan_message.time_increment = scan_time / SCAN_SIZE;

    RCSOFTCHECK(rcl_publish(&scan_publisher, &scan_message, nullptr));
}

void init_messages()
{
    // ---- LaserScan ----
    rosidl_runtime_c__String__assign(&scan_message.header.frame_id, "base_scan");
    scan_message.angle_min = -static_cast<float>(M_PI);
    scan_message.angle_increment = 2.0f * static_cast<float>(M_PI) / SCAN_SIZE;
    scan_message.angle_max = scan_message.angle_min + scan_message.angle_increment * (SCAN_SIZE - 1);
    scan_message.range_min = LIDAR_RANGE_MIN;
    scan_message.range_max = LIDAR_RANGE_MAX;
    scan_message.ranges.data = scan_message_ranges;
    scan_message.ranges.size = SCAN_SIZE;
    scan_message.ranges.capacity = SCAN_SIZE;
    scan_message.intensities.data = nullptr;
    scan_message.intensities.size = 0;
    scan_message.intensities.capacity = 0;

    // ---- Odometry ----
    rosidl_runtime_c__String__assign(&odom_message.header.frame_id, "odom");
    rosidl_runtime_c__String__assign(&odom_message.child_frame_id, "base_footprint");

    // 사용하지 않는 축(z, roll, pitch)은 큰 값, x/y/yaw는 작은 값
    for (int i = 0; i < 36; i++) {
        odom_message.pose.covariance[i] = 0.0;
        odom_message.twist.covariance[i] = 0.0;
    }
    const double pose_diagonal[6] = {0.01, 0.01, 1e6, 1e6, 1e6, 0.05};
    const double twist_diagonal[6] = {0.01, 1e6, 1e6, 1e6, 1e6, 0.05};
    for (int i = 0; i < 6; i++) {
        odom_message.pose.covariance[i * 7] = pose_diagonal[i];
        odom_message.twist.covariance[i * 7] = twist_diagonal[i];
    }
}

void micro_ros_task(void *argument)
{
    (void)argument;

    rcl_allocator_t allocator = rcl_get_default_allocator();

    rcl_init_options_t init_options = rcl_get_zero_initialized_init_options();
    RCCHECK(rcl_init_options_init(&init_options, allocator));
    RCCHECK(rcl_init_options_set_domain_id(&init_options, ROS_DOMAIN_ID));

#ifdef CONFIG_MICRO_ROS_ESP_XRCE_DDS_MIDDLEWARE
    rmw_init_options_t *rmw_options = rcl_init_options_get_rmw_init_options(&init_options);
    RCCHECK(rmw_uros_options_set_udp_address(CONFIG_MICRO_ROS_AGENT_IP,
                                             CONFIG_MICRO_ROS_AGENT_PORT,
                                             rmw_options));
#endif

    rclc_support_t support;
    RCCHECK(rclc_support_init_with_options(&support, 0, nullptr, &init_options, &allocator));

    // PC(Agent)와 시계를 맞춘다. 맞추지 않으면 /scan, /odom stamp가 1970년이 되어 TF/Nav2가 동작하지 않음
    rmw_uros_sync_session(1000);

    rcl_node_t node;
    RCCHECK(rclc_node_init_default(&node, "robot_mcu", "", &support));

    RCCHECK(rclc_publisher_init_default(
        &scan_publisher, &node,
        ROSIDL_GET_MSG_TYPE_SUPPORT(sensor_msgs, msg, LaserScan), "scan"));

    RCCHECK(rclc_publisher_init_default(
        &odom_publisher, &node,
        ROSIDL_GET_MSG_TYPE_SUPPORT(nav_msgs, msg, Odometry), "odom"));

    RCCHECK(rclc_subscription_init_default(
        &cmd_vel_subscriber, &node,
        ROSIDL_GET_MSG_TYPE_SUPPORT(geometry_msgs, msg, Twist), "cmd_vel"));

    // /odom 20 Hz
    rcl_timer_t odom_timer;
    RCCHECK(rclc_timer_init_default(&odom_timer, &support, RCL_MS_TO_NS(50), odom_timer_callback));

    rclc_executor_t executor;
    RCCHECK(rclc_executor_init(&executor, &support.context, 2, &allocator));   // subscription 1 + timer 1
    RCCHECK(rclc_executor_add_subscription(&executor, &cmd_vel_subscriber, &cmd_vel_message,
                                           cmd_vel_callback, ON_NEW_DATA));
    RCCHECK(rclc_executor_add_timer(&executor, &odom_timer));

    init_messages();

    ESP_LOGI(TAG, "micro-ROS ready: pub /scan /odom, sub /cmd_vel");

    int64_t last_sync_us = esp_timer_get_time();

    while (true) {
        rclc_executor_spin_some(&executor, RCL_MS_TO_NS(5));

        // LiDAR 한 바퀴가 완성되었으면 publish
        if (scan_ready) {
            publish_scan();
        }

        // 시계는 조금씩 어긋나므로 10초마다 다시 동기화
        if (esp_timer_get_time() - last_sync_us > 10000000LL) {
            rmw_uros_sync_session(100);
            last_sync_us = esp_timer_get_time();
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

} // namespace


extern "C" void app_main(void)
{
    // 1. 하드웨어 초기화 (모터는 가장 먼저 정지 상태로)
    motor_init();
    encoder_init();
    imu_init();          // 약 1초간 gyro 영점 측정: 이 동안 로봇을 움직이지 않는다
    lidar_uart_init();

    odometry_mutex = xSemaphoreCreateMutex();
    scan_mutex = xSemaphoreCreateMutex();

    // 2. 센서/제어 task는 core 1에서 실행 (WiFi와 micro-ROS는 core 0)
    xTaskCreatePinnedToCore(control_task, "control_task", 4096, nullptr, 7, nullptr, 1);
    xTaskCreatePinnedToCore(lidar_task, "lidar_task", 4096, nullptr, 6, nullptr, 1);

    // 3. WiFi 연결 후 micro-ROS task 시작
    ESP_ERROR_CHECK(uros_network_interface_initialize());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    xTaskCreatePinnedToCore(
        micro_ros_task,
        "micro_ros_task",
        CONFIG_MICRO_ROS_APP_STACK,
        nullptr,
        CONFIG_MICRO_ROS_APP_TASK_PRIO,
        nullptr,
        0);
}
