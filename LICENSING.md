# 许可与来源

Thymos OS 自有软件、固件、示例和文档按 [GNU AGPL-3.0-only](LICENSE) 发布。通过网络提供修改版服务时，向使用者提供对应版本的完整源码。硬件设计与制造资料由[二代硬件仓库](https://github.com/SunRichardSKT/ai-doll-gen2/blob/main/LICENSING.md)单独维护。

源代码沿用 [AI Doll Gen2 v0.3.0](https://github.com/SunRichardSKT/ai-doll-gen2/tree/v0.3.0/firmware) 的设备协议和维护接口。原始模块契约、例程和设计文档保留在此仓库的提交历史中。

## 随源码分发的第三方组件

- Bosch [BMI270](lib/BoschBMI270/LICENSE) 和 [BME68x](lib/BME68x/LICENSE) SensorAPI
- Pololu [VL53L1X](lib/VL53L1X/LICENSE.txt)
- Nayuki [QR Code](clients/operit/vendor/qrcodegen.LICENSE) 与 [rJSmin](tools/vendor/rjsmin.LICENSE)

保留各文件的版权声明及适用许可。[构建说明](BUILD.md) 列出了 ESP-IDF、Arduino-ESP32、ArduinoJson 和 LittleFS 组件的版本与来源。完整开发包的 licenses 目录提供相应许可。网关所需的 Python 依赖见 [requirements.txt](gateway/requirements.txt)。
