#define LIDAR_RX 16

#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14
#define ENA 32
#define ENB 33

const uint16_t FRONT_THRESHOLD = 250; 
const int TURN_PWM = 130;
const float ROTATION_ANGLE = 30.0;
const float BIG_ROTATION_ANGLE = 90.0;
const float TURN_DEG_PER_SEC = 90.0;  

enum State { MOVE, TURN };
State state = MOVE;

uint8_t packet[47];
uint16_t distances[360] = {0};
float previousAngle = -1.0;

unsigned long turnStart = 0;
unsigned long turnDuration = 0;
bool waitFreshScan = false;

int changed = 0;
int preAngle = 0;


uint16_t readUInt16(uint8_t low, uint8_t high) {
    return low | (high << 8);
}


void setMotor(int left, int right) {
    digitalWrite(IN1, left >= 0 ? HIGH : LOW);
    digitalWrite(IN2, left >= 0 ? LOW : HIGH);
    digitalWrite(IN3, right >= 0 ? HIGH : LOW);
    digitalWrite(IN4, right >= 0 ? LOW : HIGH);
    analogWrite(ENA, abs(left));
    analogWrite(ENB, abs(right));
}


void stopMotor() {
    setMotor(0, 0);
}


// dir = 1 : 왼쪽, dir = -1 : 오른쪽
void startTurn(int dir, float angleDeg) {
    state = TURN;
    turnStart = millis();
    turnDuration = (unsigned long)(angleDeg / TURN_DEG_PER_SEC * 1000.0);
    setMotor(-dir * TURN_PWM, dir * TURN_PWM);
}


void updateTurn() {
    if (state == TURN && millis() - turnStart >= turnDuration) {
        stopMotor();
        state = MOVE;
        waitFreshScan = true;   // 회전 중에 찍힌 스캔은 버리고 새 한 바퀴로 판단
    }
}


void decide() {
    long leftSum = 0, rightSum = 0;
    int leftCnt = 0, rightCnt = 0;
    uint16_t frontMin = 65535;

    for (int d = 150; d <= 180; d++) {
        if (distances[d] > 0) {
            leftSum += distances[d];
            leftCnt++;
            if (distances[d] < frontMin) frontMin = distances[d];
        }
    }

    for (int d = 181; d <= 210; d++) {
        if (distances[d] > 0) {
            rightSum += distances[d];
            rightCnt++;
            if (distances[d] < frontMin) frontMin = distances[d];
        }
    }

    float leftAvg = leftCnt ? (float)leftSum / leftCnt : 0.0;
    float rightAvg = rightCnt ? (float)rightSum / rightCnt : 0.0;

    if (frontMin > FRONT_THRESHOLD) {
        setMotor(MOVE_PWM, MOVE_PWM);
        changed = 0;
        preAngle = 0;
    } else {
        int turnDir = leftAvg > rightAvg ? 1 : -1;

        if (preAngle != 0 && turnDir != preAngle) {
            changed++;
        }

        float angle = ROTATION_ANGLE;

        if (changed >= 2) {
            turnDir = preAngle;
            angle = BIG_ROTATION_ANGLE;
            changed = 0;
        }

        preAngle = turnDir;
        startTurn(turnDir, angle);
    }
}



void onRevolution() {
    if (state == MOVE) {
        if (waitFreshScan) {
            waitFreshScan = false;
        } else {
            decide();
        }
    }

    memset(distances, 0, sizeof(distances));
}


void setup() {
    Serial.begin(115200);
    Serial2.setRxBufferSize(1024);
    Serial2.begin(230400, SERIAL_8N1, LIDAR_RX, -1);

    pinMode(IN1, OUTPUT);
    pinMode(IN2, OUTPUT);
    pinMode(IN3, OUTPUT);
    pinMode(IN4, OUTPUT);
    pinMode(ENA, OUTPUT);
    pinMode(ENB, OUTPUT);
    stopMotor();
}


void loop() {
    updateTurn();

    if (!Serial2.available()) {
        return;
    }

    if (Serial2.read() != 0x54) {
        return;
    }

    while (!Serial2.available()) {
    }

    if (Serial2.read() != 0x2C) {
        return;
    }

    packet[0] = 0x54;
    packet[1] = 0x2C;

    for (int i = 2; i < 47; i++) {
        while (!Serial2.available()) {
        }
        packet[i] = Serial2.read();
    }

    uint16_t startRaw = readUInt16(packet[4], packet[5]);
    uint16_t endRaw = readUInt16(packet[42], packet[43]);

    float startAngle = startRaw / 100.0;
    float endAngle = endRaw / 100.0;

    if (endAngle < startAngle) {
        endAngle += 360.0;
    }

    float angleStep = (endAngle - startAngle) / 11.0;

    for (int i = 0; i < 12; i++) {
        int index = 6 + i * 3;
        uint16_t distance = readUInt16(packet[index], packet[index + 1]);

        float angle = startAngle + angleStep * i;
        if (angle >= 360.0) {
            angle -= 360.0;
        }

        if (previousAngle > 300.0 && angle < 60.0) {
            onRevolution();
        }

        int degree = (int)(angle + 0.5);
        if (degree >= 360) {
            degree = 0;
        }

        if (distance > 0) {
            distances[degree] = distance;
        }

        previousAngle = angle;
    }
}