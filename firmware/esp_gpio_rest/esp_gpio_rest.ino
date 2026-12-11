// esp-gpio-rest：ESP8266（ESP-12E 等）REST GPIO 固件。
//
// 功能：连 WiFi 后提供 HTTP 接口控制 GPIO 高低电平；未配置 WiFi 时
// 自动启动热点 gpio-esp，浏览器连上后填入 WiFi（存 EEPROM，改网不用重刷）。
//
// 接口：
//   GET  /                全部 GPIO 状态（JSON）
//   GET  /gpio/2          单个状态 {"gpio":2,"value":0}
//   PUT  /gpio/2/1        拉高；PUT /gpio/2/0 拉低
//   PUT  /gpio/2?value=1  同义写法
//   GET  /reset           重启（配合配置页）
//
// 可控 GPIO：0,4,5,12,13,14,16（6-11 接 flash，动了会崩；2 为状态 LED 保留）。
// 状态指示（板载 LED，GPIO2，低电平点亮）：
//   快闪（5Hz）＝正在连接 WiFi；常亮＝STA 已连接；慢闪（1Hz）＝AP 配置模式。
// 注意 0 是 boot strapping 引脚：上电瞬间须为高（GPIO0 低会进烧录模式），
// 做输出时高电平安全，若需上电默认低电平，优先选 4/5/12/13/14/16。

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>

static const char AP_SSID[] = "gpio-esp";
static const char HOSTNAME[] = "gpio"; // mDNS: http://gpio.local

static const int GPIOS[] = {0, 4, 5, 12, 13, 14, 16};
#define NGPIO (sizeof(GPIOS) / sizeof(GPIOS[0]))

// 状态 LED：NodeMCU 板载蓝灯接 GPIO2（低电平点亮）。不同板子若接在
// GPIO16（D0）改这里即可。
#define LED_PIN 2
#define LED_ON LOW
#define LED_OFF HIGH
// 闪烁节奏（毫秒）
#define LED_FAST_PERIOD 200 // 连接中：快闪 5Hz
#define LED_SLOW_PERIOD 1000 // AP 配置模式：慢闪 1Hz

// EEPROM 布局：magic(1) + ssid(33) + pass(65)，共 99 字节
#define EE_MAGIC 0xA5
#define EE_MAGIC_ADDR 0
#define EE_SSID_ADDR 1
#define EE_PASS_ADDR 34
#define EE_SIZE 512

ESP8266WebServer server(80);
bool apMode = false;

// ---- EEPROM 凭证 ----

void loadCreds(String &ssid, String &pass) {
  EEPROM.begin(EE_SIZE);
  if (EEPROM.read(EE_MAGIC_ADDR) != EE_MAGIC) {
    ssid = "";
    pass = "";
    return;
  }
  char s[33], p[65];
  for (int i = 0; i < 33; i++) s[i] = EEPROM.read(EE_SSID_ADDR + i);
  for (int i = 0; i < 65; i++) p[i] = EEPROM.read(EE_PASS_ADDR + i);
  ssid = String(s);
  pass = String(p);
}

void saveCreds(const String &ssid, const String &pass) {
  EEPROM.begin(EE_SIZE);
  EEPROM.write(EE_MAGIC_ADDR, EE_MAGIC);
  for (int i = 0; i < 33; i++) EEPROM.write(EE_SSID_ADDR + i, i < (int)ssid.length() ? ssid[i] : 0);
  for (int i = 0; i < 65; i++) EEPROM.write(EE_PASS_ADDR + i, i < (int)pass.length() ? pass[i] : 0);
  EEPROM.commit();
}

void clearCreds() {
  EEPROM.begin(EE_SIZE);
  EEPROM.write(EE_MAGIC_ADDR, 0);
  EEPROM.commit();
}

// ---- GPIO 工具 ----

bool validGpio(int n) {
  for (size_t i = 0; i < NGPIO; i++) {
    if (GPIOS[i] == n) return true;
  }
  return false;
}

void allOutput() {
  for (size_t i = 0; i < NGPIO; i++) {
    pinMode(GPIOS[i], OUTPUT);
  }
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LED_OFF);
}

// updateLed 状态灯：快闪＝连接中，常亮＝STA 已连接，慢闪＝AP 配置模式。
// 非阻塞，在 loop 中驱动；STA 模式下掉线会自动回到快闪。
void updateLed() {
  static unsigned long lastToggle = 0;
  static bool on = false;
  unsigned long now = millis();

  bool solidOn = (!apMode && WiFi.status() == WL_CONNECTED);
  unsigned long period = apMode ? LED_SLOW_PERIOD : LED_FAST_PERIOD;

  if (solidOn) {
    digitalWrite(LED_PIN, LED_ON);
    return;
  }
  if (now - lastToggle >= period / 2) {
    lastToggle = now;
    on = !on;
    digitalWrite(LED_PIN, on ? LED_ON : LED_OFF);
  }
}

void sendJson(int code, const String &body) {
  server.send(code, "application/json", body);
}

void sendErr(int code, const String &msg) {
  sendJson(code, String("{\"error\":\"") + msg + "\"}");
}

// ---- REST 路由 ----

// GET /：AP 模式返回配置页；STA 模式返回全部状态
void handleRoot() {
  if (apMode) {
    String html = "<!DOCTYPE html><html lang=zh><head><meta charset=utf-8>"
                   "<meta name=viewport content='width=device-width,initial-scale=1'>"
                   "<title>GPIO 固件配置</title></head><body style='font-family:sans-serif;max-width:360px;margin:40px auto'>"
                   "<h3>GPIO 固件配置</h3><form method=post action=/save>"
                   "WiFi 名称<br><input name=ssid style=width:100%><br><br>"
                   "密码<br><input name=pass type=password style=width:100%><br><br>"
                   "<button style=padding:8px 20px>保存并重启</button></form></body></html>";
    server.send(200, "text/html", html);
    return;
  }
  String out = "[";
  for (size_t i = 0; i < NGPIO; i++) {
    if (i) out += ",";
    out += String("{\"gpio\":") + GPIOS[i] + ",\"value\":" + digitalRead(GPIOS[i]) + "}";
  }
  out += "]";
  sendJson(200, out);
}

// POST /save：保存 WiFi 凭证并重启（仅 AP 模式）
void handleSave() {
  if (!apMode) {
    sendErr(403, "仅在配置模式可用");
    return;
  }
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  if (ssid.length() == 0 || ssid.length() > 32) {
    sendErr(400, "WiFi 名称不能为空且不超过 32 字符");
    return;
  }
  if (pass.length() > 64) {
    sendErr(400, "密码过长");
    return;
  }
  saveCreds(ssid, pass);
  server.send(200, "text/html", "<!DOCTYPE html><html><body><p>已保存，3 秒后重启并连接 WiFi。</p></body></html>");
  delay(3000);
  ESP.restart();
}

// GET /forget：清除凭证回到 AP 模式
void handleForget() {
  clearCreds();
  sendJson(200, "{\"ok\":true,\"msg\":\"凭证已清除，重启后进入配置模式\"}");
  delay(1000);
  ESP.restart();
}

// GET /reset：重启
void handleReset() {
  sendJson(200, "{\"ok\":true}");
  delay(500);
  ESP.restart();
}

// GET/PUT /gpio/{n}[/{v}]：读或写单个 GPIO
void handleGpio() {
  String path = server.uri(); // /gpio/2 或 /gpio/2/1
  int v1 = path.indexOf('/', 1);
  int v2 = path.indexOf('/', v1 + 1);
  int v3 = v2 >= 0 ? path.indexOf('/', v2 + 1) : -1;

  if (v2 < 0) { // /gpio/n
    if (path.length() <= v1 + 1) {
      sendErr(400, "路径缺少 GPIO 编号");
      return;
    }
    int n = path.substring(v1 + 1).toInt();
    if (!validGpio(n)) {
      sendErr(404, "GPIO 不可用（可用：0,4,5,12,13,14,16；2 为状态 LED 保留）");
      return;
    }
    if (server.method() == HTTP_GET) {
      sendJson(200, String("{\"gpio\":") + n + ",\"value\":" + digitalRead(n));
      return;
    }
    // PUT /gpio/n?value=1
    if (!server.hasArg("value")) {
      sendErr(400, "PUT 需要 value 参数或路径 /gpio/n/v");
      return;
    }
    int val = server.arg("value").toInt();
    if (val != 0 && val != 1) {
      sendErr(400, "value 只能是 0 或 1");
      return;
    }
    digitalWrite(n, val);
    sendJson(200, String("{\"gpio\":") + n + ",\"value\":" + digitalRead(n));
    return;
  }

  // /gpio/n/v
  if (v3 >= 0) {
    sendErr(400, "路径格式：/gpio/{n} 或 /gpio/{n}/{v}");
    return;
  }
  int n = path.substring(v1 + 1, v2).toInt();
  int val = path.substring(v2 + 1).toInt();
  if (!validGpio(n)) {
    sendErr(404, "GPIO 不可用（可用：0,4,5,12,13,14,16；2 为状态 LED 保留）");
    return;
  }
  if (val != 0 && val != 1) {
    sendErr(400, "电平只能是 0 或 1");
    return;
  }
  if (server.method() == HTTP_PUT) {
    digitalWrite(n, val);
    sendJson(200, String("{\"gpio\":") + n + ",\"value\":" + digitalRead(n));
  } else {
    sendErr(405, "写 GPIO 请用 PUT");
  }
}

void setup() {
  Serial.begin(115200);
  allOutput();

  String ssid, pass;
  loadCreds(ssid, pass);

  if (ssid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.hostname(HOSTNAME);
    WiFi.begin(ssid.c_str(), pass.c_str());
    // 最多等 10 秒，失败转 AP 配置模式
    for (int i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) {
      delay(100);
    }
  }

  if (WiFi.status() != WL_CONNECTED) {
    apMode = true;
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID);
    Serial.printf("配置模式：热点 %s，IP ", AP_SSID);
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.print("已连接 ");
    Serial.print(ssid);
    Serial.print("，IP ");
    Serial.println(WiFi.localIP());
    if (MDNS.begin(HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
    }
  }

  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/forget", HTTP_GET, handleForget);
  server.on("/reset", HTTP_GET, handleReset);
  server.onNotFound(handleGpio); // /gpio/... 统一走这里（GET 与 PUT）
  server.begin();
  Serial.println("HTTP 服务已启动（端口 80）");
}

void loop() {
  server.handleClient();
  updateLed();
  if (!apMode) {
    MDNS.update();
  }
}
