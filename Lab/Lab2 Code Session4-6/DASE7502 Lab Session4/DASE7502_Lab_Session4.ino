#include <Servo.h>

// ========= 参数配置区，根据实际硬件微调 =========
#define TRIG_PIN     7
#define ECHO_PIN     6
#define SERVO_PIN    9

const float TRIGGER_DISTANCE  = 30.0;    // 触发开门距离(cm)
const int DOOR_CLOSED_ANGLE   = 15;      // 门关闭角度
const int DOOR_OPEN_ANGLE     = 75;      // 门打开角度
const unsigned long DWELL_TIME = 2000;   // 对象离开后保持开门停留时间 ms
const float MAX_FILTER_DIST = 350.0;     // 滤波距离上限350cm

// 滑动平均滤波配置
const int FILTER_SAMPLE_NUM = 8;
float filterBuffer[FILTER_SAMPLE_NUM];
int filterIndex = 0;

// 状态机枚举
enum DoorState
{
  DOOR_CLOSED,
  DOOR_OPENING,
  DOOR_OPEN,
  DOOR_CLOSING
};

DoorState currentState = DOOR_CLOSED;
Servo doorServo;

unsigned long dwellStartTime = 0;
float filteredDistance = 0.0;

void setup()
{
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  doorServo.attach(SERVO_PIN);

  // 初始化舵机到关门位置
  doorServo.write(DOOR_CLOSED_ANGLE);

  // 初始化滤波数组
  for(int i=0; i<FILTER_SAMPLE_NUM; i++){
    filterBuffer[i] = MAX_FILTER_DIST;
  }

  Serial.begin(9600);
  Serial.println("Lab4 Ultrasonic Auto Door Started");
}

// 读取HC‑SR04原始距离 cm
float readUltrasonic()
{
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long pulseTime = pulseIn(ECHO_PIN, HIGH, 30000); // 超时30ms
  if(pulseTime == 0){
    return MAX_FILTER_DIST;
  }
  float dist = pulseTime / 29.1; // 29.1 μs/cm
  return dist;
}

// 滑动平均滤波，同时限制最大距离MAX_FILTER_DIST
float movingAverageFilter(float rawDist)
{
  if(rawDist > MAX_FILTER_DIST) rawDist = MAX_FILTER_DIST;
  filterBuffer[filterIndex] = rawDist;
  filterIndex = (filterIndex + 1) % FILTER_SAMPLE_NUM;

  float sum = 0;
  for(int i=0; i<FILTER_SAMPLE_NUM; i++)
  {
    sum += filterBuffer[i];
  }
  return sum / FILTER_SAMPLE_NUM;
}

void loop()
{
  // 1.读取+滤波
  float raw = readUltrasonic();
  filteredDistance = movingAverageFilter(raw);

  // 要求每个loop输出距离，严格格式 Distance: xx.xx cm
  Serial.print("Distance: ");
  Serial.print(filteredDistance,2);
  Serial.println(" cm");

  // ============ 状态机逻辑（无delay阻塞）============
  switch(currentState)
  {
    case DOOR_CLOSED:
      // 检测物体进入触发距离 → 开门
      if(filteredDistance < TRIGGER_DISTANCE)
      {
        doorServo.write(DOOR_OPEN_ANGLE);
        currentState = DOOR_OPEN;
        Serial.println("State: Opening door");
      }
      break;

    case DOOR_OPEN:
      // 对象离开范围，开始计时停留时间
      if(filteredDistance >= TRIGGER_DISTANCE)
      {
        dwellStartTime = millis();
        currentState = DOOR_CLOSING;
        Serial.println("Object left, start dwell timer");
      }
      break;

    case DOOR_CLOSING:
      // 如果物体再次回来，回到OPEN状态，重置计时
      if(filteredDistance < TRIGGER_DISTANCE)
      {
        currentState = DOOR_OPEN;
        Serial.println("Object re‑approaches, keep door open");
      }
      else
      {
        // 停留时间到，关门
        if(millis() - dwellStartTime >= DWELL_TIME)
        {
          doorServo.write(DOOR_CLOSED_ANGLE);
          currentState = DOOR_CLOSED;
          Serial.println("Dwell time finished, door closed");
        }
      }
      break;

    default:
      currentState = DOOR_CLOSED;
      break;
  }
}
