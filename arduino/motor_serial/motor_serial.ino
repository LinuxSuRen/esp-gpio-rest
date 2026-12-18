// Arduino Uno + L298N 串口控制（180 直流电机）
//
// 接线：D9 -> ENA(PWM)   D8 -> IN1   D7 -> IN2   GND -> L298N GND
//        L298N +12V -> 独立 5V 电源+   L298N GND -> 电源-   OUT1/OUT2 -> 电机
//
// 串口命令（115200）：
//   f<速度>  正转，例 f200；只打 f 则默认 200
//   b<速度>  反转
//   s        滑行停止（惯性滑停）
//   x        刹车（电机短接，急停）
//   t        自检：正转 2s → 停 1s → 反转 2s → 停
//   ?        打印当前状态
//   h        打印帮助
// 安全：10 秒收不到命令自动滑行停止，防止串口断开后电机狂转。

const uint8_t ENA = 9;   // PWM，Timer1
const uint8_t IN1 = 8;
const uint8_t IN2 = 7;

const unsigned long IDLE_STOP_MS = 10000;
unsigned long lastCmdMs = 0;

int curSpeed = 0;
int curDir = 0;          // 1=正转  -1=反转  0=停

void apply(int dir, int speed) {
  speed = constrain(speed, 0, 255);
  if (dir == 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    analogWrite(ENA, 0);
    curDir = 0;
    curSpeed = 0;
  } else {
    digitalWrite(IN1, dir > 0 ? HIGH : LOW);
    digitalWrite(IN2, dir > 0 ? LOW : HIGH);
    analogWrite(ENA, speed);
    curDir = dir;
    curSpeed = speed;
  }
}

void brake() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, HIGH);
  analogWrite(ENA, 255);
  curDir = 0;
  curSpeed = 0;
  Serial.println(F("BRAKE 刹车"));
}

void printStatus() {
  Serial.print(F("dir="));
  Serial.print(curDir > 0 ? F("FWD") : (curDir < 0 ? F("REV") : F("STOP")));
  Serial.print(F("  speed="));
  Serial.print(curSpeed);
  Serial.print(F("  ENA=D9 IN1=D8 IN2=D7"));
  Serial.println();
}

void printHelp() {
  Serial.println(F("=== 电机串口控制 115200 ==="));
  Serial.println(F("f<0-255>  正转    例：f200"));
  Serial.println(F("b<0-255>  反转    例：b150"));
  Serial.println(F("s         滑行停止"));
  Serial.println(F("x         刹车急停"));
  Serial.println(F("t         自检（正转2s → 停1s → 反转2s）"));
  Serial.println(F("?         状态   h  帮助"));
  Serial.println(F("10 秒无命令自动停止"));
}

void selfTest() {
  Serial.println(F("自检：正转 2s"));
  apply(1, 200);
  delay(2000);
  apply(0, 0);
  Serial.println(F("停 1s"));
  delay(1000);
  Serial.println(F("反转 2s"));
  apply(-1, 200);
  delay(2000);
  apply(0, 0);
  Serial.println(F("自检结束。如果电机没动，检查 ENA 是否接到 D9、L298N 是否共地"));
}

void handle(String line) {
  line.trim();
  line.toLowerCase();
  if (line.length() == 0) return;
  lastCmdMs = millis();

  char c = line[0];
  int val = line.length() > 1 ? line.substring(1).toInt() : -1;

  switch (c) {
    case 'f':
    case 'b': {
      int sp = (val < 0) ? 200 : val;
      sp = constrain(sp, 0, 255);
      apply(c == 'f' ? 1 : -1, sp);
      Serial.print(c == 'f' ? F("FWD ") : F("REV "));
      Serial.print(sp);
      Serial.println();
      break;
    }
    case 's':
      apply(0, 0);
      Serial.println(F("STOP 滑行"));
      break;
    case 'x':
      brake();
      break;
    case 't':
      selfTest();
      break;
    case '?':
      printStatus();
      break;
    case 'h':
      printHelp();
      break;
    default:
      Serial.print(F("未知命令："));
      Serial.println(line);
      Serial.println(F("输入 h 查看帮助"));
  }
}

void setup() {
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(ENA, OUTPUT);
  apply(0, 0);

  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println(F("=== 电机串口控制已启动 ==="));
  printHelp();
  Serial.print(F("上电状态："));
  printStatus();
  lastCmdMs = millis();
}

void loop() {
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    handle(line);
  }
  if (curDir != 0 && millis() - lastCmdMs > IDLE_STOP_MS) {
    apply(0, 0);
    Serial.println(F("10 秒无命令，自动停止"));
  }
}
