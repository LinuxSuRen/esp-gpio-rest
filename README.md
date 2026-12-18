# esp-gpio-rest

ESP8266（ESP-12E 等）REST GPIO 固件：连上 WiFi 后，GPIO 高低电平变成 HTTP 资源，`curl` 即可控制。

## 功能

- **REST 接口**（GET 读 / PUT 写）：

  | 请求 | 作用 | 应答 |
  | --- | --- | --- |
  | `GET /` | 全部 GPIO 状态 | `[{"gpio":0,"value":0},...]` |
  | `GET /gpio/2` | 读单个 | `{"gpio":2,"value":0}` |
  | `PUT /gpio/2/1` | 拉高 | `{"gpio":2,"value":1}` |
  | `PUT /gpio/2/0` | 拉低 | `{"gpio":2,"value":0}` |
  | `PUT /gpio/2?value=1` | 同义写法 | 同上 |
  | `GET /reset` | 重启 | `{"ok":true}` |
  | `GET /forget` | 清除 WiFi 凭证，回到配置模式 | `{"ok":true,...}` |

- **配网**：首次启动（或 `GET /forget` 后）自动开热点 `gpio-esp`，连上后浏览器自动弹出（或访问 `192.168.4.1`）填 WiFi 与密码，存 EEPROM，改网不用重刷
- **mDNS**：局域网内 `http://gpio.local` 可直接访问
- **不加鉴权**：纯内网定位，与 modbus-hub 一致；如需暴露更大范围请自行加反向代理鉴权

## 可用 GPIO

`0, 4, 5, 12, 13, 14, 16`——**6–11 接内部 flash，绝不可动**；`2` 保留作状态 LED。

**状态指示**（板载 LED，GPIO2/D4，低电平点亮）：

| 状态 | 表现 |
| --- | --- |
| 正在连接 WiFi | 快闪（5Hz） |
| STA 已连接 | 常亮 |
| AP 配置模式（热点 gpio-esp） | 慢闪（1Hz） |

STA 模式下掉线会自动回到快闪。

注意 `0` 和 `2` 是 boot strapping 引脚：上电瞬间必须为高电平（GPIO0 为低会进烧录模式）。用它们做输出时高电平安全；需要上电默认低电平的场景，请优先选 `4/5/12/13/14/16`（`2` 已被状态 LED 占用）。

## 烧录

硬件：USB-TTL（CH340 等）+ ESP-12E，接线 `3V3、GND、TX→RX、RX→TX`；烧录时**额外把 GPIO0 接 GND** 后重新上电（进入 bootloader），烧完拔掉 GPIO0 的线并复位。

```bash
arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2 firmware
arduino-cli upload -p /dev/cu.usbserial-XXXX --fqbn esp8266:esp8266:nodemcuv2 firmware
```

> 串口波特率烧录时自动协商；CH340 上 460800 通常稳定，失败可降 115200。

## 使用示例

```bash
# 读全部
curl http://gpio.local/
# GPIO 4 拉高（驱动继电器等）
curl -X PUT http://gpio.local/gpio/4/1
# 拉低
curl -X PUT http://gpio.local/gpio/4/0
```

## 说明

- 刷本固件会覆盖 ESP-12E 上的原厂 AT 固件（变回 AT 需重刷 Espressif 官方固件）
- 服务器为单线程同步处理，适合低频控制指令，不适合高并发轮询

## 附：Arduino 电机控制

`arduino/motor_serial/` 是一个独立的 Arduino Uno 固件，用串口命令行控制
L298N 驱动的 180 直流电机（正反转、PWM 调速、刹车、自检）。与上面的 ESP8266
REST 固件互不依赖，适合先用它验证电机与驱动板本身是否正常。

接线、串口命令表、以及 L298N 那个容易踩的 5V 跳帽坑，见
[arduino/motor_serial/README.md](arduino/motor_serial/README.md)。
