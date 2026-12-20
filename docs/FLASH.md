# ESPP4-A 米家中控 0.1.0 测试固件

用于 SmartArduino ESPP4-A DevKit v1.1、5 英寸 ST7102 / ST7123 兼容触控、16 MB Flash。目标 ESP32-P4 芯片版本 v3.1 至 v3.99。未经实板、真实米家账号或家电验证。只适用于这块开发板，其他 ESP32-P4 板卡需要重新适配。

烧录会更换引导、分区表和应用。已有 PXA、小智等系统时，务必先备份原固件和数据，核对模组、芯片版本和目标串口。以下命令供确认后手动执行，使用 ESP-IDF 5.5.3 环境中的 esptool 4.13.0。在解压目录打开 PowerShell，将 COMxx 替换为实际串口。

```powershell
python -m esptool --chip esp32p4 --port COMxx chip_id
python -m esptool --chip esp32p4 --port COMxx --baud 460800 write_flash "@flash_args"
```

必须保持压缩包原目录结构。参数为 DIO、80 MHz、16 MB。所用偏移量列在下表。无需执行全片擦除。写入前确认原有板卡存储布局不会冲突。

| 偏移量 | 文件 |
| --- | --- |
| 0x2000 | bootloader/bootloader.bin |
| 0x9000 | partition_table/partition-table.bin |
| 0x10000 | mijia.bin |

首启可点“离线演示”，用模拟家庭检查显示、四角触摸、场景二次确认与空调加减键。通过“设置 → 退出演示”返回。配网取得 IP 并校时后，点“获取二维码”，用中国大陆区米家 App 扫码确认。若授权失败请勿分享完整二维码、账号响应或任何令牌。

默认仅在内存中保存米家会话，可在扫码前选择记住。Wi-Fi 在 DHCP 成功后保存，当前 NVS 未加密，有物理访问权的人可能读到 Wi-Fi 凭据及选择保存的授权。“退出并清除授权”清除本项目本地米家会话，不清除 Wi-Fi，也不代替云端撤权。不要将带有个人数据的 Flash 备份发送给他人。
