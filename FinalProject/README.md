# 최종 프로젝트 · Gazebo와 실제 로봇

> 로봇 자율주행: 고수준 판단 및 저수준 제어 · 최종 프로젝트
> 202434592 김명준 · 202434642 유주원

이 저장소에는 과제 1~5번이 들어 있습니다. MCU 단독 장애물 회피에서 시작해 ROS2 FSM, Nav2 튜닝, Behavior Tree를 거쳐, 마지막에는 ESP32 실제 로봇을 micro-ROS로 Nav2에 연결합니다.

| # | 과제 | 핵심 내용 | 시연 영상 |
|---|------|-----------|-----------|
| 1 | Project #1 | ESP32 + LiDAR만으로 하는 저수준 장애물 회피 | [1.project01.mp4](docs/videos/1.project01.mp4) |
| 2 | 탈출 FSM | ROS2 `3_lidar` 노드, 진동 감지 탈출, custom_world 매핑 | [2.lidar_escape.mp4](docs/videos/2.lidar_escape.mp4) |
| 3 | narrow_world | Nav2로 네 방 자율주행, Costmap·MPPI 튜닝 | [3.narrow_world.mp4](docs/videos/3.narrow_world.mp4) |
| 4 | Behavior Tree (Project #2) | 실패 원인에 따라 복구 동작을 고르는 트리 | [4.Project02_bt.mp4](docs/videos/4.Project02_bt.mp4) |
| 5 | 실제 로봇 | micro-ROS로 MCU와 ROS2 연결, SLAM 맵핑 | [5.mapping.mp4](docs/videos/5.mapping.mp4) |

발표 자료: [최종 프로젝트 발표.pdf](docs/최종%20프로젝트%20발표.pdf)

---

## 목차

1. [폴더 구조](#1-폴더-구조)
2. [필수 의존성](#2-필수-의존성)
3. [실행 방법](#3-실행-방법)
4. [이론적 배경](#4-이론적-배경)
5. [과제 1 · Project #1: ESP32 LiDAR 장애물 회피](#5-과제-1--project-1-esp32-lidar-장애물-회피)
6. [과제 2 · 탈출 FSM과 custom_world 매핑](#6-과제-2--탈출-fsm과-custom_world-매핑)
7. [과제 3 · narrow_world Costmap·MPPI 튜닝](#7-과제-3--narrow_world-costmapmppi-튜닝)
8. [과제 4 · Behavior Tree (Project #2)](#8-과제-4--behavior-tree-project-2)
9. [과제 5 · 최종 프로젝트: 실제 로봇 자율주행](#9-과제-5--최종-프로젝트-실제-로봇-자율주행)
10. [기타 참고 사항](#10-기타-참고-사항)

---

## 1. 폴더 구조

```
FinalProject/
├── docs/
│   ├── images/                 2.fsm.png, 4.bt_screenshot.png, 5.final_map.png
│   ├── videos/                 과제 1~5 시연 영상
│   ├── hardware_navigation_guide.txt   과제 5 상세 가이드
│   ├── narrow_world_tuning.txt          과제 3 튜닝 기록
│   └── 최종 프로젝트 발표.pdf
├── robot_navigation/
│   ├── colcon_ws/
│   │   ├── src/
│   │   │   ├── 1_pubsub ~ 11_bt     수업 실습 패키지 (3_lidar, 6_gazebo, 9_navigation, 11_bt 등)
│   │   │   ├── custom_interfaces
│   │   │   └── final_project        최종 ROS2 패키지
│   │   ├── behavior_trees/nav_to.xml
│   │   ├── map/                     custom_world / narrow_map / final_map (.yaml, .pgm)
│   │   └── rviz/final_config.rviz
│   ├── firmware/esp32/              ESP-IDF + FreeRTOS + micro-ROS 펌웨어
│   └── scripts/                     arduino-ide, groot2, idfsh
└── README.md
```

---

## 2. 필수 의존성

| 구분 | 내용 |
|------|------|
| OS / ROS | Ubuntu 24.04, **ROS2 Jazzy** |
| 시뮬레이션 | Gazebo (gz sim, `ros_gz_sim`), `turtlebot3_gazebo` (과제 2, 3, 4) |
| 내비게이션 | `nav2_bringup`, `nav2_mppi_controller`, `nav2_map_server`, `nav2_amcl`, `slam_toolbox` |
| TF / 기타 | `robot_state_publisher`, `tf2_ros`, `tf_transformations`, `rviz2`, `teleop_twist_keyboard` |
| MCU | **ESP-IDF v5.5.x** (`eim`으로 설치), micro-ROS 컴포넌트 (`idf_component.yml`) |
| micro-ROS Agent | `micro_ros_setup` (jazzy 브랜치)로 빌드 |
| 도구 | Arduino IDE (과제 1), Groot2 (BT 편집) |
| 하드웨어 | ESP32, LD06 LiDAR (UART 230400), 엔코더 모터 4개, IMU (I2C), 모터 드라이버 |

```bash
sudo apt install ros-jazzy-navigation2 ros-jazzy-nav2-bringup ros-jazzy-slam-toolbox ros-jazzy-turtlebot3* ros-jazzy-tf-transformations ros-jazzy-teleop-twist-keyboard
```

---

## 3. 실행 방법

### 3-1. 클론 및 파일 배치

launch 파일은 `.rviz`, `nav_to.xml`, `map.yaml`을 **`~/robot_navigation/colcon_ws/` 아래**에서 찾습니다 (`full_navigation.launch.py`의 `workspace_dir`). 그래서 클론한 뒤 `robot_navigation` 폴더를 홈 디렉터리로 복사합니다.

```bash
git clone https://github.com/gitmienz/Robotics-202434592.git
```

```bash
cp -r Robotics-202434592/FinalProject/robot_navigation ~/robot_navigation
```

이미 `~/robot_navigation`이 있다면 세 파일만 지정 위치로 복사해도 됩니다.

```bash
mkdir -p ~/robot_navigation/colcon_ws/{rviz,behavior_trees,map}
```

```bash
cp Robotics-202434592/FinalProject/robot_navigation/colcon_ws/rviz/final_config.rviz ~/robot_navigation/colcon_ws/rviz/
```

```bash
cp Robotics-202434592/FinalProject/robot_navigation/colcon_ws/behavior_trees/nav_to.xml ~/robot_navigation/colcon_ws/behavior_trees/
```

```bash
cp Robotics-202434592/FinalProject/robot_navigation/colcon_ws/map/*.{yaml,pgm} ~/robot_navigation/colcon_ws/map/
```

| 파일 | launch가 찾는 위치 | 다른 위치를 쓸 때 |
|------|--------------------|-------------------|
| RViz 설정 | `~/robot_navigation/colcon_ws/rviz/final_config.rviz` | `rviz_config:=<경로>` |
| BT | `~/robot_navigation/colcon_ws/behavior_trees/nav_to.xml` | `bt_xml:=<경로>` |
| 지도 | `~/robot_navigation/colcon_ws/map/final_map.yaml` | `map:=<경로>` |

나머지 경로(`nav2_params.yaml`, `pcb_robot.urdf`, 하위 launch)는 모두 `get_package_share_directory('final_project')`로 찾으므로 다른 장비에서도 그대로 재현됩니다.

### 3-2. 빌드

```bash
cd ~/robot_navigation/colcon_ws && colcon build --symlink-install && source install/setup.bash
```

micro-ROS Agent는 처음 한 번만 빌드합니다 (수업 가이드 59번).

```bash
cd ~/robot_navigation/colcon_ws
git clone -b jazzy --depth 1 https://github.com/micro-ROS/micro_ros_setup.git src/micro_ros_setup
rosdep install --from-paths src --ignore-src -y
colcon build --symlink-install --packages-select micro_ros_setup
source install/setup.bash
ros2 run micro_ros_setup create_agent_ws.sh
ros2 run micro_ros_setup build_agent.sh
source install/setup.bash
```

### 3-3. 과제별 실행

**과제 1 · Project #1 (Arduino IDE)**
`project1/project1.py`(Arduino 스케치)를 Arduino IDE로 ESP32에 업로드합니다.

**과제 2 · 탈출 FSM + custom_world 매핑**

```bash
ros2 launch 6_gazebo my_world.launch.py
```

```bash
ros2 launch 5_slam my_slam.launch.py
```

```bash
ros2 run 3_lidar simple_escape
```

**과제 3 · narrow_world 자율주행**

```bash
ros2 launch 9_navigation my_nav_world.launch.py world:=narrow_world.world
```

```bash
ros2 launch 11_bt nav_bringup_bt.launch.py use_sim_time:=True map:=$HOME/robot_navigation/colcon_ws/map/narrow_map.yaml
```

RViz에서 2D Pose Estimate로 초기 위치를 잡고, 2D Goal Pose로 네 방(N/S/E/W)을 하나씩 목표로 줍니다.

**과제 4 · Behavior Tree**
과제 3과 같이 실행합니다. `11_bt/config/nav2_params.yaml`의 `default_nav_to_pose_bt_xml`이 수정한 `behavior_trees/edit/nav_to.xml`을 가리킵니다. 트리는 Groot2(`scripts/groot2`)로 열어 볼 수 있습니다.

**과제 5 · 실제 로봇 (단일 명령)**

1. 펌웨어 빌드와 Flash

   ```bash
   idfsh
   cd ~/robot_navigation/firmware/esp32
   idf.py set-target esp32
   idf.py reconfigure
   idf.py menuconfig    # micro-ROS Settings → WLAN, WiFi SSID/PW, Agent IP(PC의 hostname -I), Port 8888
   idf.py build
   idf.py -p /dev/ttyUSB0 flash monitor
   ```

   `main.cpp`의 `ROS_DOMAIN_ID`를 PC의 `$ROS_DOMAIN_ID`와 맞춥니다. 부팅 후 약 1초 동안 IMU 영점을 잡으므로 로봇을 움직이지 않습니다.

2. 맵핑 (slam_toolbox)

   ```bash
   ros2 launch final_project full_navigation.launch.py slam:=True
   ```

   ```bash
   ros2 run teleop_twist_keyboard teleop_twist_keyboard
   ```

   ```bash
   ros2 run nav2_map_server map_saver_cli -f ~/robot_navigation/colcon_ws/map/final_map
   ```

3. 자율주행 (map_server + AMCL)

   ```bash
   ros2 launch final_project full_navigation.launch.py
   ```

   RViz에서 2D Pose Estimate를 준 뒤 2D Goal Pose를 줍니다.

`full_navigation.launch.py` 인자는 다음과 같습니다.

| 인자 | 기본값 | 설명 |
|------|--------|------|
| `slam` | `False` | `True`면 slam_toolbox 맵핑, `False`면 저장된 지도 + AMCL |
| `map` | `~/robot_navigation/colcon_ws/map/final_map.yaml` | 자율주행 지도 |
| `params_file` | `<final_project share>/config/nav2_params.yaml` | Nav2 파라미터 |
| `bt_xml` | `~/robot_navigation/colcon_ws/behavior_trees/nav_to.xml` | NavigateToPose BT |
| `rviz_config` | `~/robot_navigation/colcon_ws/rviz/final_config.rviz` | RViz 설정 |
| `agent` / `agent_port` | `true` / `8888` | micro_ros_agent 실행 여부, UDP 포트 |

---

## 4. 이론적 배경

- **저수준 제어와 고수준 판단의 분리**: MCU는 센서 읽기와 모터 제어를 정해진 주기로 반복하는 실시간 루프를 맡습니다. PC(ROS2)는 지도, 경로 계획, 복구 판단을 맡습니다. 둘 사이는 `/scan`, `/odom`, `/cmd_vel` 토픽과 TF 트리로 연결합니다.
- **FSM (유한 상태 기계)**: 상태(MOVE/TURN)와 전이 조건만으로 반응형 행동을 만듭니다. 구현이 단순한 대신 국소 진동(좌우 반복)에 빠지기 쉬워서 별도의 탈출 규칙이 필요합니다.
- **SLAM / AMCL**: slam_toolbox는 스캔 매칭으로 지도와 위치를 동시에 추정합니다. AMCL은 저장된 지도 위에서 파티클 필터로 `map → odom` 변환을 추정합니다.
- **Costmap**: 장애물을 격자에 표시하고 inflation으로 비용 경사를 만듭니다. Global costmap은 경로 계획(어디로 갈지)에, Local costmap은 실제 주행(지금 통과 가능한지)에 씁니다.
- **MPPI 컨트롤러**: 수천 개의 속도 궤적을 샘플링하고 critic 비용의 합으로 평가해 비용이 낮은 쪽으로 제어합니다. 개별 가중치보다 critic 사이의 비율이 주행 성향을 결정합니다.
- **Behavior Tree**: Sequence, Fallback, RecoveryNode 등을 조합해 "실패하면 무엇을 할지"를 계층적으로 표현합니다. FSM보다 복구 로직을 확장하고 재사용하기 쉽습니다.
- **micro-ROS**: MCU에서 ROS2 노드를 실행하고, PC의 micro_ros_agent(UDP)를 거쳐 DDS 네트워크에 참여합니다.

---

## 5. 과제 1 · Project #1: ESP32 LiDAR 장애물 회피

코드: [`project1/project1.py`](../project1/project1.py) (Arduino 스케치) · 영상: [1.project01.mp4](docs/videos/1.project01.mp4)

ROS 없이 ESP32가 LiDAR(LD06) 패킷을 직접 파싱해서 장애물을 피합니다.

| 상태 | 동작 |
|------|------|
| **MOVE** | 정면(LiDAR raw 180°) 최소 거리가 250 mm보다 크면 직진 (PWM 150) |
| **막힘 → TURN** | 좌·우 중 더 넓은 쪽으로 30° 제자리 회전 (PWM 180) |
| **탈출 규칙** | 좌→우→좌처럼 방향이 계속 바뀌면 한쪽으로 90° 크게 돌아 빠져나감 |
| **TURN 종료** | 시간 기반 회전(90°/s 가정) → 정지 → 새 스캔 한 바퀴 → MOVE |

**한계**: 회전량을 시간으로만 추정해서 바닥과 배터리 상태에 따라 각도 오차가 생깁니다. 과제 2에서 `/odom` yaw 폐루프로 개선했습니다.

---

## 6. 과제 2 · 탈출 FSM과 custom_world 매핑

코드: [`3_lidar/simple_escape.py`](robot_navigation/colcon_ws/src/3_lidar/3_lidar/simple_escape.py) · 월드: `6_gazebo/worlds/custom_world.world` · 영상: [2.lidar_escape.mp4](docs/videos/2.lidar_escape.mp4)

![FSM](docs/images/2.fsm.png)

- **인지**: 정면 ±30° 최솟값이 0.25 m 이하면 막힘으로 판단합니다. 좌(0~30°)·우(330~360°) 평균 거리로 회전 방향을 정합니다.
- **회전**: `/odom`의 yaw를 이용한 폐루프 회전입니다. 목표각은 매번 30°~90° 사이 무작위로 정해서 같은 경로를 반복하지 않게 했습니다. `|target − yaw| ≤ 0.05 rad`이면 MOVE로 돌아갑니다.
- **탈출**: 회전 방향이 2번 바뀌면(`changed ≥ 2`) 진동으로 판단하고, 직전 방향으로 90° 회전해 빠져나갑니다.
- 이 노드를 `slam_toolbox`와 함께 돌려 custom_world를 자동 탐색하며 지도(`map/custom_world.yaml/.pgm`)를 만들었습니다.

---

## 7. 과제 3 · narrow_world Costmap·MPPI 튜닝

파라미터: [`11_bt/config/nav2_params.yaml`](robot_navigation/colcon_ws/src/11_bt/config/nav2_params.yaml) · 상세 기록: [narrow_world_tuning.txt](docs/narrow_world_tuning.txt) · 영상: [3.narrow_world.mp4](docs/videos/3.narrow_world.mp4)

narrow_world의 네 복도 폭은 N 0.75 m, S 1.00 m, E 1.25 m, W 1.50 m입니다. 가장 좁은 N 복도에는 장애물 두 개 사이에 **0.31 m 틈**이 있습니다. TurtleBot3 Burger로 네 방을 모두 도착하는 것이 목표였습니다.

### Costmap: Global은 넓고 완만하게, Local은 좁고 가파르게

| 파라미터 | Global | Local | 이유 |
|----------|--------|-------|------|
| footprint | radius 0.22 → 사각형 | 같음 | 지름 0.44 m 원으로는 0.31 m 틈을 통과할 수 없음 (URDF 충돌 형상에 맞춘 사각형) |
| resolution | 0.05 → 0.025 | 0.05 → 0.025 | 격자 오차가 좌우 여유 6.5 cm를 잡아먹음 |
| inflation_radius | 0.70 → 0.50 | 0.70 → 0.20 | Global은 통로 중앙 경로를 유도하고, Local은 틈을 막지 않게 함 |
| cost_scaling_factor | 3.0 → 3.5 | 3.0 → 5.0 | Local은 벽 바로 근처에서만 비용이 급하게 오름 |

### MPPI

| 항목 | 변경 | 이유 |
|------|------|------|
| PathAlign : Cost | 14 : 3.81 → **10 : 5** | 경로에 붙는 힘보다 장애물 회피 비중을 높임 |
| PathFollowCritic | 5 → 6 | 회피만 키우면 틈 앞에서 망설이므로 보완 |
| CostCritic `consider_footprint` | false → true | 중심점이 아니라 사각형 전체로 충돌 검사 |
| vx_max / vx_min / wz_max | 0.5 / −0.35 / 1.9 → 0.3 / −0.2 / 1.5 | 좁은 복도와 코너에서 감속 |
| batch_size | 2000 유지 | 1000으로 줄이면 좁은 틈에서 통과 궤적이 샘플되지 않음 |
| Progress Checker | 0.5 m / 10 s → 0.25 m / 20 s | 저속 주행과 VM 실시간 비율 저하에 대응 |

---

## 8. 과제 4 · Behavior Tree (Project #2)

BT: [`behavior_trees/nav_to.xml`](robot_navigation/colcon_ws/behavior_trees/nav_to.xml) (= `11_bt/behavior_trees/edit/nav_to.xml`, 원본은 `original/`) · 영상: [4.Project02_bt.mp4](docs/videos/4.Project02_bt.mp4)

![Behavior Tree](docs/images/4.bt_screenshot.png)

기본 Nav2 BT는 실패 원인과 관계없이 같은 복구 순서(clear → spin → wait → backup)를 돕니다. 수정한 트리는 **어디서 실패했는지에 따라 다른 복구를 고릅니다.**

```
RecoveryNode (retries 6)
├── PipelineSequence: NavigateWithReplanning
│   ├── RateController 1 Hz → ComputePathToPose (실패 시 global costmap clear)
│   └── FollowPath (실패 시 local costmap clear)
└── Sequence
    ├── Fallback: Controller 또는 Planner 복구가 도움이 되는 오류인가?
    └── ReactiveFallback (GoalUpdated면 즉시 중단)
        └── Fallback: SelectRecovery
            ├── Relocalize_Recovery  (계획 실패 = 위치 오류)
            │     global/local costmap 초기화 → Spin 360° → AMCL 재수렴 → 재계획
            ├── Obstacle_Recovery    (추종 실패 = 장애물)
            │     local costmap 초기화 → BackUp 0.3 m (0.15 m/s) → Wait 3 s → 재계획
            └── Wait 5 s             (그 외 기본)
```

- `WouldAPlannerRecoveryHelp` / `WouldAControllerRecoveryHelp`로 오류 코드를 검사해서 분기합니다.
- 계획 실패는 대개 로봇 위치를 잘못 알고 있을 때 생기므로, 제자리에서 360° 돌며 AMCL 파티클이 다시 수렴하게 합니다.
- 추종 실패는 앞이 막혔을 때 생기므로, 뒤로 빠져 공간을 확보하고 잠시 기다린 뒤 재계획합니다.

---

## 9. 과제 5 · 최종 프로젝트: 실제 로봇 자율주행

상세 가이드: [hardware_navigation_guide.txt](docs/hardware_navigation_guide.txt) · 영상: [5.mapping.mp4](docs/videos/5.mapping.mp4)

### 9-1. 개요: Gazebo가 하던 일을 ESP32 + PC로

```
ESP32 (micro-ROS, WiFi UDP)                        PC (ROS2 Jazzy)
LiDAR UART ─> lidar_task ──── /scan  (~10 Hz) ──> slam_toolbox / AMCL / costmap
Encoder+IMU ─> control_task ─ /odom  (20 Hz)  ──> odom_dynamic_tf ─> TF odom→base_footprint
모터 PWM  <── control_task <─ /cmd_vel ────────── Nav2 MPPI → velocity_smoother → collision_monitor
                         micro_ros_agent (udp4 :8888)
```

| Gazebo에서 | 실제 로봇에서 |
|------------|---------------|
| LiDAR 센서 플러그인 | `lidar_task`: LD06 패킷 → 360개 거리 배열(LaserScan) |
| DiffDrive `/odom` | `control_task`: 엔코더 거리 + IMU 회전량 적분 |
| DiffDrive TF | `odom_dynamic_tf` 노드 |
| `/clock` (sim time) | `rmw_uros_sync_session`으로 ESP32 시계를 PC에 동기화 |

**TF 트리**

```
map ─(AMCL / slam_toolbox)→ odom ─(odom_dynamic_tf)→ base_footprint
    ─(robot_state_publisher)→ base_link (z 0.0325) → base_scan (x 0.064, z 0.0642)
```

### 9-2. 구현 체크리스트

| 구분 | 항목 | 구현 위치 |
|------|------|-----------|
| MCU | `/scan` publish (LaserScan) | `main.cpp` `lidar_task` → `micro_ros_task` |
| MCU | `/odom` publish (엔코더 누적 위치) | `main.cpp` `control_task` → `micro_ros_task` (20 Hz 타이머) |
| MCU | `/cmd_vel` subscribe → 좌우 모터 PWM | `/cmd_vel` 콜백 → `control_task` (FF + PI) |
| PC | `nav2_params.yaml` (Costmap/MPPI/BT) | `final_project/config/nav2_params.yaml` |
| PC | Static TF (base_footprint→base_link→base_scan) | `pcb_robot_state_publisher.launch.py` + `urdf/pcb_robot.urdf` |
| PC | Dynamic TF (odom→base_footprint) | `final_project/odom_dynamic_tf.py` |
| PC | Localization (map→odom) | `nav_bringup_final.launch.py` (AMCL 또는 slam_toolbox) |

### 9-3. 소스 코드 세부 설명

#### MCU: `firmware/esp32/main/main.cpp`

| Task | 코어 · 우선순위 | 주기 | 역할 |
|------|-----------------|------|------|
| `encoder_isr` | ISR | A/B 모든 edge | 이전·현재 A/B 상태로 transition table을 찾아 count ±1. `portMUX` spinlock으로 보호 |
| `control_task` | core 1 · 7 (최고) | 50 Hz | 바퀴별 이동거리 → 좌/우 평균 → x, y, θ 적분 (회전은 IMU gyro z 사용). `/cmd_vel` (v, ω) → 좌/우 목표 속도 → Feedforward + PI → PWM. `/cmd_vel`이 0.5 s 끊기면 정지 |
| `lidar_task` | core 1 · 6 | 패킷 수신 시 | UART2 230400 baud, 헤더 `0x54 0x2C`로 47 byte 패킷 동기화 → 360° 버퍼. raw 180°=정면·시계방향을 ROS 각도(정면 0°, 반시계 +)로 변환 |
| `micro_ros_task` | core 0 · 5 | odom 20 Hz | node / publisher(`/scan`, `/odom`) / subscriber(`/cmd_vel`) / executor. 10 s마다 시간 재동기화 |

- **control_task가 최고 우선순위인 이유**: 제어 주기가 밀리면 오돔 적분과 모터 제어가 함께 틀어집니다.
- **코어 분리**: 통신(WiFi 스택 포함)은 core 0, 센서와 제어는 core 1에 두어 통신 지연이 제어에 영향을 주지 않게 했습니다.
- 주요 상수: `WHEEL_RADIUS 0.0325`, `TRACK_WIDTH 0.145`, `EFFECTIVE_TRACK = TRACK_WIDTH × 1.4` (skid-steer 보정), `COUNT_PER_REV 2083×4`, `MOTOR_MIN_PWM 45`, `MOTOR_MAX_PWM 230`.
- 그 밖의 파일: `CMakeLists.txt`(gpio/uart/ledc/i2c/esp_timer), `idf_component.yml`(micro-ROS), `Kconfig.projbuild`(micro-ROS task 설정), `esp32_serial_transport.*`(UART transport, WiFi 방식에서는 미사용).

#### PC: `colcon_ws/src/final_project`

| 파일 | 설명 |
|------|------|
| `launch/full_navigation.launch.py` | **단일 명령 진입점.** micro_ros_agent, pcb_robot_state_publisher, odom_dynamic_tf를 실행하고, 3초 뒤 nav_bringup_final과 rviz2를 실행 |
| `launch/nav_bringup_final.launch.py` | Nav2 bringup. `slam:=True`면 slam_toolbox, 아니면 map_server + AMCL. `bt_xml` 인자로 BT 지정 |
| `launch/pcb_robot_state_publisher.launch.py` | `pcb_robot.urdf`로 고정 TF 방송 |
| `final_project/odom_dynamic_tf.py` | `/odom`을 구독해 `odom → base_footprint` TF를 방송. MCU가 동기화한 stamp를 그대로 써서 `/scan`과 시각을 맞춤 (sensor_data QoS) |
| `config/nav2_params.yaml` | PCB 로봇용 파라미터: 사각 footprint `0.24 × 0.18 m`, MPPI `vx_max 0.2`, `wz_max 1.0`, `consider_footprint: true` |
| `urdf/pcb_robot.urdf` | base_footprint / base_link / 바퀴 / base_scan 링크 |
| `worlds/` | custom_world, narrow_world (보관용, `setup.py`에 미포함) |

### 9-4. 결과

![실제 로봇 맵](docs/images/5.final_map.png)

| 단계 | 결과 |
|------|------|
| 펌웨어 · micro-ROS WiFi 연결 | 완료 |
| `/scan`, `/odom` 수신 · TF 체인 구성 | 완료 |
| teleop 키보드 주행 | 완료 |
| slam_toolbox 맵 생성 · 저장 (`final_map`) | 완료 |
| 저장한 맵 위 Nav2 자율주행 | 실패 |

하드웨어 없이 같은 토픽(`/scan`, `/odom`, `/cmd_vel`)을 쓰는 가짜 로봇 노드로 시험했을 때는 SLAM 맵핑과 AMCL 자율주행 모두 목표에 도착(SUCCEEDED)했습니다.

**실제 로봇 자율주행 실패 원인 추정 (확인 필요)**

1. 맵에 벽이 적게 잡혀서 AMCL이 위치를 맞출 기준이 부족함
2. 4륜 skid-steer 미끄러짐으로 생기는 오돔 오차
3. Nav2의 느린 속도 명령이 모터 최소 PWM보다 작아서 바퀴가 돌지 않음 (`MOTOR_MIN_PWM` 조정 필요)

### 9-5. 시연 영상

- [5.mapping.mp4](docs/videos/5.mapping.mp4): 실제 로봇 SLAM 맵핑

---

## 10. 기타 참고 사항

- **하드웨어 보정 (처음 한 번)**: 엔코더 방향(`ENCODER_SIGN`), 모터 방향, gyro 방향(`GYRO_Z_SIGN`), 회전 보정(`EFFECTIVE_TRACK`), 저속 PWM(`MOTOR_MIN_PWM`)을 맞춥니다. 절차는 [hardware_navigation_guide.txt](docs/hardware_navigation_guide.txt) 4장에 있습니다.
- **확인 명령**: `ros2 topic hz /scan` (약 10 Hz), `ros2 topic hz /odom` (20 Hz)
- **ESP32 재연결**: launch를 다시 띄운 뒤 ESP32 리셋 버튼을 눌러 Agent에 다시 붙입니다.
- **`scripts/idfsh`**: ESP-IDF 환경만 깨끗하게 불러오는 셸입니다. 안의 `activate_idf_v5.5.5.sh` 경로는 본인 장비 경로로 수정해야 합니다.
- **정리**: 저수준은 실시간으로, 고수준은 판단으로, 그 사이는 토픽과 TF로 연결합니다.
