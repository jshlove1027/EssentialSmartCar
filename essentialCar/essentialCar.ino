#include <Servo.h>          // Include servo library

//초음파센서 핀
#define trig 4
#define echo 5

//색감지센서
#define S2 7
#define S3 6
#define COLOR_OUT 8

//검은 선 인식: 검은 선 위일 때 irDetect가 돌려주는 값
#define LINE_VALUE 0

//앞차 거리 (STOP_CM 이하 정지, SLOW_CM 이상 최고속도, 그 사이는 거리에 비례해 서서히)
#define STOP_CM 30
#define SLOW_CM 80

//스쿨존(노랑)
#define SCHOOL_SPEED 60      // 스쿨존 속도
#define SCHOOL_HOLD_MS 1500  // 노랑을 본 뒤 감속을 유지하는 시간(ms)
#define COLOR_DECEL_PER_SEC 260  // 색감지(노랑/빨강) 전용 빠른 감속량

//가속/감속 (초당 변화량, 작을수록 천천히)
#define ACCEL_PER_SEC 80
#define DECEL_PER_SEC 100

//차선 보정: 꺾는 쪽 바퀴 속도 = 현재 속도의 몇 % (음수 = 뒤로 돌아 급회전)
#define TURN_INNER_PCT -50

Servo servoLeft;
Servo servoRight;

int speed = 200; // 현재 속도 (서보에 실제로 나가는 값)
float speedF = 200;  // 내부 계산용 속도
int headlight = A4;
int lightPin=0;
int light;
unsigned long lastDistMs = 0;
int leftLight=A1;
int rightLight=A0;

//색상 인식
enum Color { NONE, RED, GREEN, YELLOW };
Color stableColor = NONE, lastColor = NONE;
int sameCount = 0;

//시간 간격 처리용
unsigned long lastColorMs = 0;
unsigned long lastPrintMs = 0;
unsigned long lastSpeedMs = 0;
unsigned long schoolUntilMs = 0;   // 이 시각까지 스쿨존 속도 유지

long lastCm = 100;   // 마지막으로 정상 측정된 거리
int miss = 0;        // 연속 무응답 횟수

void setup() {
  // put your setup code here, to run once:
  servoLeft.attach(13);      // Attach left signal to pin 13
  servoRight.attach(12);

  //초음파센서 핀모드 설정
  pinMode(trig,OUTPUT);
  pinMode(echo,INPUT);

  //헤드라이트
  pinMode(headlight,OUTPUT);

  //적외선센서
  pinMode(10, INPUT); pinMode(9, OUTPUT);// Left IR LED & Receiver
  pinMode(3, INPUT); pinMode(2, OUTPUT);// Right IR LED & Receiver

  //색감지센서 핀모드 설정
  pinMode(S2, OUTPUT);
  pinMode(S3, OUTPUT);
  pinMode(COLOR_OUT, INPUT);
  Serial.begin(115200); //test용 (시리얼 모니터도 115200으로 맞추기)
}

void loop() {
  // put your main code here, to run repeatedly:
  long cm;
  static long duration = 0;   // 마지막 측정값 (출력용)

  light=analogRead(lightPin); //조도

  // 초음파: 60ms마다만 측정
  if (millis() - lastDistMs >= 60) {
    lastDistMs = millis();
    digitalWrite(trig, LOW);
    delayMicroseconds(2);
    digitalWrite(trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig, LOW);
    duration = pulseIn(echo, HIGH, 12000);  // 약 2m까지만 기다림

    if (duration > 0) {
      lastCm = microsecondsToCentimeters(duration);
      miss = 0;
    } else if (++miss >= 5) {
      lastCm = 100;   // 5번 연속 무응답이면 앞이 빈 것으로
    }
  }
  cm = lastCm;

  //색상 감지는 0.05초마다 (한 번 읽는 데 약 15ms 걸림)
  //색상 감지 (초록/없음: 제한 없음, 노랑: 스쿨존, 빨강: 정지)
  if (millis() - lastColorMs >= 50) {
    lastColorMs = millis();
    updateColor();
  }
  int colorLimit = 200; //속도 제한 없음
  if (stableColor == RED)         colorLimit = 0;
  else if (lastColor == YELLOW)   schoolUntilMs = millis() + SCHOOL_HOLD_MS;  // 노랑을 한 번이라도 읽으면 일정 시간 유지
  if (millis() < schoolUntilMs && colorLimit > SCHOOL_SPEED) colorLimit = SCHOOL_SPEED;

 // 앞차와 거리에 따른 속도 (기존처럼 서서히)
  int distTargetSpeed;
  if (cm >= SLOW_CM)      distTargetSpeed = 200;
  else if (cm <= STOP_CM) distTargetSpeed = 0;
  else                    distTargetSpeed = map(cm, STOP_CM, SLOW_CM, 0, 200);

  // 거리 속도와 색상 속도 중 더 낮은 값 적용
  int targetSpeed = min(distTargetSpeed, colorLimit);

  // 색감지 제한(colorLimit)이 더 낮아서 줄여야 할 때는 빠르게, 아니면 기존 DECEL_PER_SEC로 서서히
  float decelRate = (colorLimit < distTargetSpeed && targetSpeed <= colorLimit)
                    ? COLOR_DECEL_PER_SEC
                    : DECEL_PER_SEC;

  // 속도를 목표 속도로 변경 (시간 기준)
  unsigned long now = millis();
  float dt = (now - lastSpeedMs) / 1000.0;
  lastSpeedMs = now;
  if (dt > 0.2) dt = 0.2;   // 지연이 길었을 때 한 번에 튀는 것 방지

  if (speedF > targetSpeed) {
    speedF -= decelRate * dt;
    if (speedF < targetSpeed) speedF = targetSpeed;
  } else if (speedF < targetSpeed) {
    speedF += ACCEL_PER_SEC * dt;
    if (speedF > targetSpeed) speedF = targetSpeed;
  }
  speed = (int)speedF;

  //조도가 낮을시 헤드라이트 on
  if(light < 750){
    digitalWrite(headlight, HIGH);
  } else {
    digitalWrite(headlight, LOW);
  }

  //적외선센서
  int irLeft = irDetect(9, 10, 40000);
  noTone(9);                              // 왼쪽 신호 끄기
  int irRight = irDetect(2, 3, 40000);
  noTone(2);                              // 오른쪽 신호 끄기

  bool lineL = (irLeft == LINE_VALUE);   // 왼쪽 센서가 검은 선 위
  bool lineR = (irRight == LINE_VALUE);  // 오른쪽 센서가 검은 선 위

  //흰 바닥 위를 직진하다가 검은 선을 만나면, 선에서 멀어지는 쪽으로 꺾기
  //꺾는 쪽 바퀴는 현재 속도에 비례해서 줄이므로, 감속 중에는 회전도 같이 느려짐
  int leftSpeed = speed, rightSpeed = speed;
  int inner = speed * TURN_INNER_PCT / 100;
  if (lineL && !lineR)      rightSpeed = inner;  // 왼쪽에서 선 발견 → 오른쪽으로 회전
  else if (lineR && !lineL) leftSpeed  = inner;  // 오른쪽에서 선 발견 → 왼쪽으로 회전
  maneuver(leftSpeed, rightSpeed, 0);

  // 시리얼 출력 (0.2초마다 한 줄)
  if (millis() - lastPrintMs >= 200) {
    lastPrintMs = millis();
    Serial.print("L:"); Serial.print(irLeft);
    Serial.print(" R:"); Serial.print(irRight);
    Serial.print(" dur:"); Serial.print(duration);
    Serial.print(" cm:"); Serial.print(cm);
    Serial.print(" color:"); Serial.print(stableColor);
    Serial.print(" lim:"); Serial.print(colorLimit);
    Serial.print(" tgt:"); Serial.print(targetSpeed);
    Serial.print(" spd:"); Serial.println(speed);
  }
  delay(10);
}

//drive car
void maneuver(int speedLeft, int speedRight, int msTime)
{ // speedLeft, speedRight ranges: Backward Linear Stop Linear Forward
  // -200 -100......0......100 200
  servoLeft.writeMicroseconds(1500+speedLeft); // Set Left servo speed
  servoRight.writeMicroseconds(1500-speedRight);//Set right servo speed
  if(msTime==-1){
    servoLeft.detach(); // Stop servo signals
    servoRight.detach();
  }
  delay(msTime); // Delay for msTime
}


//초음파센서로 앞 차와 거리 계산
long microsecondsToCentimeters(long microseconds)
{
    // The speed of sound is 340 m/s or 29 microseconds per centimeter.
    // The ping travels out and back, so to find the distance of the
    // object we take half of the distance travelled.

    return microseconds / 29 / 2;
}

// 적외선 감지
int irDetect(int irLedPin, int irReceiverPin, long frequency)
{
  tone(irLedPin, frequency, 8); // IRLED 38 kHz for at least 1 ms
  delay(1); // Wait 1 ms
  int ir = digitalRead(irReceiverPin); // IR receiver -> ir variable
  delay(1); // Down time before recheck
  return ir; // Return 1 no detect, 0 detect
}

// 색상센서 한 채널 읽기 (값이 작을수록 해당 색이 강함)
unsigned long readChannel(bool s2, bool s3)
{
  digitalWrite(S2, s2);
  digitalWrite(S3, s3);
  delay(5);
  unsigned long v = pulseIn(COLOR_OUT, LOW, 30000);
  return v == 0 ? 30000 : v;
}

// 색 판별 (값은 시리얼 출력 보고 비율 조정)
Color classify(unsigned long r, unsigned long g, unsigned long b)
{
  if (r > 20000 && g > 20000 && b > 20000) return NONE;
  if (r < b * 0.8 && g < b * 0.95) return YELLOW;   // 노랑: G < B
  if (g > b * 1.05 && r < g * 0.8) return RED;      // 빨강: G > B
  return NONE;
}
// 색 읽고 2번 연속 같을 때만 확정 (노이즈 방지)
void updateColor()
{
  unsigned long r = readChannel(LOW, LOW);    // 빨강 필터
  unsigned long g = readChannel(HIGH, HIGH);  // 초록 필터
  unsigned long b = readChannel(LOW, HIGH);   // 파랑 필터

  Serial.print("R:"); Serial.print(r);
  Serial.print(" G:"); Serial.print(g);
  Serial.print(" B:"); Serial.println(b);

  Color c = classify(r, g, b);
  if (c == lastColor) sameCount++; else sameCount = 1;
  lastColor = c;
  if (sameCount >= 2) stableColor = c;
}

