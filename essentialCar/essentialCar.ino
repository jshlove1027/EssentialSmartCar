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

#define STOP_CM 25   // 이 거리 이하면 정지
#define SLOW_CM 45   // 이 거리 이하면 감속

Servo servoLeft;         
Servo servoRight;

int speed = 200; // 자동차 기본 속도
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

  Serial.begin(9600); //test용
}

void loop() {
  // put your main code here, to run repeatedly:
  long cm;
  long duration=0;

  light=analogRead(lightPin); //조도

  digitalWrite(trig, LOW);
  delayMicroseconds(2); 
  digitalWrite(trig, HIGH);
  delayMicroseconds(10); 
  digitalWrite(trig, LOW);

  // 초음파: 60ms마다만 측정
  if (millis() - lastDistMs >= 60) {
    lastDistMs = millis();
    digitalWrite(trig, LOW);
    delayMicroseconds(2);
    digitalWrite(trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig, LOW);
    duration = pulseIn(echo, HIGH, 12000);  // 약 2m까지만 기다림
    cm = microsecondsToCentimeters(duration);

    if (duration > 0) {
      lastCm = microsecondsToCentimeters(duration);
      miss = 0;
    } else if (++miss >= 5) {
      lastCm = 100;   // 5번 연속 무응답이면 앞이 빈 것으로
    }
  }
  cm = lastCm;
  
  //색상 감지는 0.3초마다만 (읽는 데 시간이 걸려서 차선 반응이 느려지는 것 방지)
  //색상 감지 (초록/없음: 제한 없음, 노랑: 스쿨존, 빨강: 정지)
  if (millis() - lastColorMs >= 300) {
    lastColorMs = millis();
    updateColor();
  }
  int colorLimit = 200; //속도 제한 없음
  if (stableColor == RED)         colorLimit = 0;
  else if (stableColor == YELLOW) colorLimit = 100;

  int targetSpeed = 200; //거리에 따른 속도
  //앞차와 거리에 따른 속도
  if (cm >= SLOW_CM)      targetSpeed = 200;
  else if (cm > STOP_CM)  targetSpeed = 100;
  else                    targetSpeed = 0;

  //거리 속도와 색상 속도 중 더 낮은 값 적용
  targetSpeed = min(targetSpeed, colorLimit); 
  //ex)어린이 보호구역일때 속도 100,앞차와 간격이 멀어서 속도 200이라면
  // 어린이 보호구역 속도로 달림

  // 현재 speed를 targetSpeed에 맞춰 10씩 조절
  if (speed < targetSpeed) {
    speed = min(speed + 10, targetSpeed);
  } else if (speed > targetSpeed) {
    speed = max(speed - 10, targetSpeed);
  }
  maneuver(speed, speed, 100);

  //조도가 낮을시 헤드라이트 on
  if(light < 750){
    digitalWrite(headlight, HIGH);
  } else {
    digitalWrite(headlight, LOW);
  }

  //적외선센서
  int irLeft = irDetect(9, 10, 40000); // Check for object
  int irRight = irDetect(2, 3, 40000); // Check for object

  bool lineL = (irLeft == LINE_VALUE);   // 왼쪽 센서가 검은 선 위
  bool lineR = (irRight == LINE_VALUE);  // 오른쪽 센서가 검은 선 위

  //검은 선 따라가기: 선이 감지된 쪽으로 꺾기 (한쪽 바퀴만 느리게)
  //두 센서 사이에 검은 선이 오도록 달고, 둘 다 흰 바닥이면 직진
  int leftSpeed = speed, rightSpeed = speed;
  if (lineL && !lineR)      leftSpeed  = speed / 4;  // 선이 왼쪽 → 왼쪽으로 회전
  else if (lineR && !lineL) rightSpeed = speed / 4;  // 선이 오른쪽 → 오른쪽으로 회전
  maneuver(leftSpeed, rightSpeed, 0);

  // println 쉼표 문법 수정
  Serial.print("left:");
  Serial.println(irLeft);
  Serial.print("Right:");
  Serial.println(irRight);

  Serial.print("dur:"); Serial.print(duration);
  Serial.print(" cm:"); Serial.println(cm);
  delay(100); // 0.1 second delay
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
  if (r < b * 0.7 && g < b * 0.7 && g < r * 1.6 && r < g * 1.6) return YELLOW;
  if (r < g * 0.7 && r < b * 0.8) return RED;
  if (g < r * 0.85 && g < b * 0.95) return GREEN;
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
