中文 | [English](README_EN.md)

# ESP32-P4 米家中控屏

**一块 ESP32-P4 开发板加一块 5 寸触摸屏，做成米家中控屏。** 用米家 App 扫一次码，屏幕自己连小米云：不用电脑、不用 Home Assistant、不用另装网关软件。

<p align="center"><img src="docs/dashboard.png" width="640" alt="设备页：左侧房间列表，右侧六张设备卡片"></p>
<p align="center"><sub>界面程序在电脑上的渲染结果，设备为演示数据，不是真机照片。</sub></p>

| 功能 | 做法 |
| --- | --- |
| **扫码登录** | 屏幕显示二维码，本人用米家 App 扫码确认。屏幕上不输入小米账号和密码 |
| **家庭、房间、设备** | 登录后读取你的家庭，按房间筛选设备 |
| **自动生成控制页** | 按每台设备公开的 MIoT 规格生成开关、温度、模式等控件：灯、插座、风扇、空调、部分电视、传感器 |
| **写后回读** | 点了开关后再读一次设备状态，以读回的值为准，不把"已发送"当成"已执行" |
| **手动场景** | 列出米家里的手动场景，二次确认后执行 |
| **离线演示** | 不联网也能用六台模拟设备试界面，不会控制真实设备 |

<p align="center"><img src="docs/start.png" width="400" alt="登录页"> <img src="docs/detail.png" width="400" alt="空调详情页"></p>

> **状态：** ESP-IDF v5.5.3 下编译通过；协议编码、设备目录、规格解析、属性读写和界面点击流程有电脑上的自动测试。**还没有在开发板上运行过，也没有用真实米家账号登录过。** 请把它当作第一版测试固件，先用离线演示，问题请提 [issue](../../issues)。

**开发板资料站：** [网页烧录这个固件（测试版）](https://p4a.doit.am/flash/?app=mijia) · [项目介绍](https://p4a.doit.am/apps/mijia/) · [接线和上手教程](https://p4a.doit.am/docs/)

## 注意

- **非官方项目。** 与小米没有关联，未获小米认可或支持。"米家"是小米公司的商标。
- **使用的是米家 App 的客户端接口**，不是小米 IoT 开发者平台的正式接入。接口可能随时变化或失效，账号是否因此受限由小米决定，风险自担。不适合商用。
- **只支持中国大陆区账号**，会话过期后需要重新扫码。
- **凭据保存在未加密的 NVS 里。** Wi-Fi 密码会保存；米家会话默认只在内存里，选择"记住授权"后才保存。能拿到这块板子的人可能读出它们。

## 硬件

- **ESPP4-A 开发板**（ESP32-P4 DevKit v1.1）和配套 5 寸 MIPI-DSI 触摸屏，不用接线。
- USB-C 线或 5 V 电源。

购买：[淘宝](https://item.taobao.com/item.htm?id=1095988190697)（国内）· [Doiting store](https://www.doiting.com/product/esp32-p4-development-board-with-espp4-a-module-dual-core-risc-v-dual-band-wi-fi-6-bluetooth-5-4-mipi/)（海外）。

模组内置 2.4 GHz 和 5 GHz Wi-Fi，中控屏可以直接接在 5 GHz 网络上。其他 ESP32-P4 板卡（包括 P4 + C6 方案）需要自己改板级配置。

## 安装

**直接烧录：** 从 [Releases](../../releases) 下载固件包，按包内的 [烧录说明](docs/FLASH.md) 操作。

**自己编译：** 需要 ESP-IDF v5.5 或更高版本（这里用 v5.5.3 构建）。

```sh
git clone --recursive https://github.com/SmartArduino/esp32-p4-mijia-panel
cd esp32-p4-mijia-panel
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

ESP32-P4 v3.x 芯片烧录需要 esptool 4.12.0 或更高版本（在 ESP-IDF 环境里 `pip install -U esptool`）。烧录会覆盖板上原有固件。

## 使用

1. **试界面**：点"离线演示"，看六台模拟设备。"设置 → 退出演示"回到登录页。
2. **配网**：点"配网"，选网络、输密码。支持开放网络和 8 到 63 位的 ASCII 密码。
3. **扫码**：点"获取二维码"，用米家 App 扫码确认，二维码约 120 秒内有效。
4. **控制设备**：点房间筛选，点卡片进详情页。"刷新状态"重新读取属性。
5. **执行场景**：点"场景"，选一个手动场景并再次确认。提交成功只表示请求已受理，结果请在米家里核对。
6. **退出**："退出并清除授权"删除本机的米家会话，Wi-Fi 设置保留。

## 支持范围

| 项目 | 说明 |
| --- | --- |
| 屏幕 | 480×854 原生，横屏 854×480 使用。内置 3899 个字形，生僻字和 emoji 可能显示不出来 |
| 数量上限 | 16 个家庭，每个家庭 32 个房间、64 台设备、32 个手动场景 |
| 属性 | 每台设备最多 24 个可读属性。没有公开规格的设备、厂商私有属性、只写功能和通用动作不开放 |
| 状态 | 列表里的"在线"是同步时的快照，不是实时推送 |
| 没有做 | 摄像机实时画面、红外遥控、OTA、语音、亮度调节、英文界面 |

依赖米家网关接入的 Zigbee、蓝牙设备仍然需要原来的网关。断网时只能用离线演示。

## 测试

电脑上的测试需要 Linux 或 WSL，以及 GCC、CMake、Ninja、zlib、libpng 和 Python 3。先 `idf.py build` 一次以下载 LVGL，再运行：

```sh
IDF_PATH=/path/to/esp-idf bash test/run.sh
```

它检查设备目录、规格解析、属性读写、协议编码（使用人工构造的固定数据，不登录真实账号），并用真实的 LVGL 界面代码走一遍演示流程、重新生成 `docs/` 下的三张图。`test/public-specs.txt` 列出了用同一解析器核对过的 11 份公开设备规格。

## 代码结构

| 位置 | 职责 |
| --- | --- |
| `main/board.c` `net.c` `wifi_ui.c` | 屏幕、触摸、Wi-Fi 扫描与配网 |
| `main/ui.c` `demo.c` `font_cn.c` | LVGL 界面、离线演示、中文字体 |
| `main/main.c` `cloud.c` `wire.c` | 登录、会话、HTTPS 请求、协议编码和解码 |
| `main/catalog.c` `spec.c` `props.c` `control.c` | 家庭与房间、规格解析、属性读写与回读判断 |
| `tools/` | 字体生成、固件打包 |

## 致谢

- 想法来自 [KSDIY-F101](https://github.com/Kevincoooool/KSDIY-F101) 的米家中控屏应用（全志 F101S3 开发板）。本项目是在 ESP-IDF 上独立编写的，不包含该项目的代码或固件。
- 协议字段参照了公开的 [mijia-api](https://github.com/Do1e/mijia-api) 和 [hass-xiaomi-miot](https://github.com/al-one/hass-xiaomi-miot)，没有使用它们的代码。
- 设备规格来自公开的 [miot-spec.org](https://miot-spec.org)。

## 相关项目

- [ESPP4-A](https://github.com/SmartArduino/ESPP4-A)：这块开发板的资料、原理图和例程。
- [esp32-p4-home-hub](https://github.com/SmartArduino/esp32-p4-home-hub)：不依赖云的本地 MQTT 智能家居中枢。
- [esp32-p4-music-player](https://github.com/SmartArduino/esp32-p4-music-player)：同一块板子上的触摸屏音乐播放器，带封面和滚动歌词。
- [esp32-p4-ha-panel](https://github.com/SmartArduino/esp32-p4-ha-panel)：Home Assistant 触摸面板。
- [esp32-p4-airscope](https://github.com/SmartArduino/esp32-p4-airscope)：双频 Wi-Fi 和 BLE 扫描仪。
- [xiaozhi-esp32-p4-a](https://github.com/SmartArduino/xiaozhi-esp32-p4-a)：小智 AI 语音助手移植。
- [PXA](https://github.com/SmartArduino/pxa-workspace)：给这块板子装上桌面和应用商城的应用系统。
- [esp32-p4-live-voice](https://github.com/SmartArduino/esp32-p4-live-voice)：用 OpenAI Live API 实时语音和画面对话，Wi-Fi 和 API Key 在网页上用蓝牙配置（非官方，还没有上板测试）。
- [esp32-p4-cast](https://github.com/SmartArduino/esp32-p4-cast)：无线投屏接收器，支持安卓手机镜像、浏览器共享电脑屏幕、照片，以及隔空播放和 DLNA 音乐（已编译通过，还没有上板测试）。
- [esp32-p4-matter-panel](https://github.com/SmartArduino/esp32-p4-matter-panel)：Matter 中控屏，用板上的摄像头扫码添加设备，在局域网内控制灯、窗帘、空调、门锁和传感器（已编译通过，还没有上板测试）。
- [tessera-deck](https://github.com/SmartArduino/tessera-deck/tree/espp4-a)：电脑的触摸快捷键面板，用 USB 连接（移植自 MIT 开源项目，已编译通过，还没有上板测试）。
- [tiny386](https://github.com/SmartArduino/tiny386/tree/espp4-a/esp/espp4a)：带屏幕键盘的 DOS 电脑，开机就是 FreeDOS，不用插卡（已编译通过，还没有上板测试）。
- [esp32flight](https://github.com/SmartArduino/esp32flight/tree/espp4-a)：桌面航班雷达，显示附近飞机的航线、高度和机型（已编译通过，还没有上板测试）。
- [draftling](https://github.com/SmartArduino/draftling/tree/espp4-a)：专心写作机，接键盘写 Markdown，支持拼音输入（已编译通过，还没有上板测试）。
- [esp32-usb-to-airprint](https://github.com/SmartArduino/esp32-usb-to-airprint/tree/espp4-a)：让 USB 打印机支持 AirPrint 无线打印（已编译通过，还没有上板测试）。
- [esp32-p4-airscope-pro](https://github.com/SmartArduino/esp32-p4-airscope-pro)：Wi-Fi 信道占用分析和抓包，存成 Wireshark 文件（已编译通过，还没有上板测试）。
- [awesome-esp32-p4](https://github.com/SmartArduino/awesome-esp32-p4)：ESP32-P4 开源项目列表。

## 许可

Apache-2.0，第三方部分见 [NOTICE](NOTICE)。`p4_wireless` 无线库是只供 ESPP4-A 模组使用的专有预编译库。
