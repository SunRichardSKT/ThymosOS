# 二代核心固件

默认构建 **Thymos OS v0.7.0 · RevE · ESP32-S3 N16R8**。主板维护短期情绪、动作规则、近期互动和心跳模式。手机从设备设置进入 [Thymos OS](ThymosOS.md)，主页可发起虚拟触摸和自选快捷入口，应用页提供角色、身体、心跳、自动化、互动日记、AI 接入、记录保留、设备设置、部位绑定和扩展模块。RevE 使用 ESP-IDF、FreeRTOS SMP 与 C++17。标准包锁定实物马达和加热。八路压力、自动心跳和两种 AI 接入首次均关闭。沿用已有通道、校准和历史。已完成交叉编译和离线测试，实机联调待做。

[首次上手](RevE_首次上手.md) · [核心接线](https://github.com/SunRichardSKT/ai-doll-gen2/blob/main/hardware/gen2/core-reve/README.md) · [压力板跳帽与验收](https://github.com/SunRichardSKT/ai-doll-gen2/blob/main/hardware/gen2/modules/body-revb/README.md)

## 构建

RevE 的构建入口为 [CMakeLists.txt](CMakeLists.txt)，固件从 `app_main` 启动。[架构、网关和验收](docs/架构与验证.md) 说明各任务的职责、接口和未完成项。以下命令在本目录运行，构建输出与源码分开。

1. 准备 ESP-IDF v4.4.7 的完整发布版、配套 ESP32-S3 工具链和已激活的 IDF Python 环境。安装 `requirements-firmware.txt`。链接脚本使用 IDF 声明的 pyparsing 版本范围，本次通过版本为 2.3.1。
2. 设置环境变量 `THYMOS_DEPS` 指向本地组件父目录。其中 `arduino/` 是 [Arduino-ESP32 2.0.17](https://github.com/espressif/arduino-esp32/tree/2.0.17) 的组件根目录，`json/` 是 [ArduinoJson 7.4.2](https://github.com/bblanchon/ArduinoJson/tree/v7.4.2/src) 的 src 内容。Arduino 作为驱动和兼容库参与编译，已关闭其自动入口。
3. 设置 `THYMOS_LFS` 指向名为 `esp_littlefs` 的 [组件 v1.14.8](https://github.com/joltwallet/esp_littlefs/tree/v1.14.8)，`src/littlefs/` 使用 [littlefs v2.9.3](https://github.com/littlefs-project/littlefs/tree/v2.9.3)。已在本地准备好依赖时设 `IDF_COMPONENT_MANAGER=0`。Windows 如遇中文工具路径问题，使用空闲盘符映射工程。
4. 使用空的构建目录和交付目录。已有同名 USB 包时请另选交付目录。

```sh
python -m pip install -r requirements-firmware.txt
idf.py -B build/idf -DSDKCONFIG=build/idf/sdkconfig build
python tools/stage_idf.py build/idf build/release
python tools/test_flash_gen2.py build/release/Thymos_OS_Gen2_RevE_v0.7.0_USB.zip
```

仅旧板保留 [PlatformIO 配置](platformio.legacy.ini)。需要时请另用 PlatformIO 6.1.18，运行 `python -m platformio run --project-conf platformio.legacy.ini -e gen2-reva` 或指定 `gen2-heartbeat-bench`。两者均不用于 RevE。

RevE 沿用原有 16 MB Flash、8 MB 八线 PSRAM 和双 OTA 布局。为兼容既有升级器，协议标识仍为 `ai-doll-gen2-reva`，实际载板配置见 `hardware.carrier = RevE` 和清单的 `environment = gen2-reve`。GPIO38 供板型状态灯使用，固件不驱动 GPIO48。

## 首件 USB 烧录

断开 J1、模块供电和线束。RevE 核心没有 JP1。使用开发板的 **USB 原生口**，识别码为 303A:1001。下列命令在源码目录执行，把原始 ZIP 放在当前目录，将 `COMx` 换成本次枚举的端口。只拿到烧录包时，按[首次上手](RevE_首次上手.md)操作。

```powershell
python -m pip install -r tools/requirements-flash.txt
python tools/flash_gen2.py check Thymos_OS_Gen2_RevE_v0.7.0_USB.zip
python tools/flash_gen2.py write Thymos_OS_Gen2_RevE_v0.7.0_USB.zip --port COMx
python tools/flash_gen2.py status --port COMx
```

`check` 不访问设备。`write` 确认芯片和 Flash 容量后写入四个镜像，保留 NVS 和事件存储。成功后工具打印新 `device_id`、`flash_id` 和热点名，重新配对时使用本次输出。若工具已报告写入校验通过，随后提示未读到启动状态，先检查板子是否仍在原生 USB 口并点按 RST，再读状态。

打包使用同一 IDF 输出的 bootloader、分区表、ota_data_initial 和应用。`test_flash_gen2.py <bundle.zip>` 使用模拟 USB 校验拒绝错板和新身份回读流程。固件下载见 [Thymos OS Releases](https://github.com/SunRichardSKT/ThymosOS/releases)，接线和部署见[二代硬件与 MCP](https://github.com/SunRichardSKT/ai-doll-gen2)。

全新开发板和 v0.1.0 走 USB。已运行兼容 S3 固件、具有相同分区和 RevE 接线的核心可在局域网使用「系统 → 无线固件升级」。选取烧录包中的 `firmware.bin` 和 `FLASH_MANIFEST.json`。升级前先核实载板，旧版升级器只识别共用的 S3 协议标识。OTA 不重新生成设备身份。

## RevE 试板与接口

「试板」页面每约 450 ms 刷新一次，端口最小值和最大值由设备按采样更新。Flash 与 PSRAM 分别显示实际 Flash 容量和可用 PSRAM 内存池大小。GPIO1 为共享故障输入，GPIO7 在 J5 未启用时只提供原始电平。外部 SDA、SCL 电平只反映读取瞬间。连续低电平时先断电检查直连的 J2、J10。J11 的 0～5 只作输入，未连接时电平不确定。U17 与 BMI270 共用板内总线，启动先确认复位锁存位为低，再将 P6、P7 配成输出释放 J9、J10。[TCA9534 寄存器](https://www.ti.com/lit/ds/symlink/tca9534.pdf)

| 设备 MCP 工具 | 参数 | 行为 |
| --- | --- | --- |
| `get_gen2_live` | `{}` | 只读物理端口、采样时间差、毫伏、raw、姿态与板级状态。停用、过期、出错的端口无当前值 |
| `set_gen2_inspection` | `{"scope":"both"}`，或 `a`、`b`、`off` | 试读 60 秒或停止。既有通道照常工作，临时端口不写触摸历史。保存接线、进入校准、OTA 或供电故障时结束试读 |
| `set_gen2_pose_reference` | `{"action":"capture"}` 或 `{"action":"clear"}` | 静稳至少 600 ms 且样本足够后保存参考重力方向，或删除参考。静稳时读 `imu.relative_deg`。不能测绕重力方向的转角 |

两个 [ADS1115](https://www.ti.com/lit/ds/symlink/ads1115.pdf) 可同时转换，每次只选通一条路径。读数前复核 OS 就绪位和配置，失败后按板退避 250～2000 ms。转换超时、配置改变与丢失应答分别报告。若整条总线被拉低，两块板仍可能同时失联。端口号按物理接线排序，自定义逻辑通道按 `mux_port` 对应。10 kΩ 测试头约半量程，断线和松手都可能接近零。

## 心跳与本机试跳

**标准包锁住马达，BOOT 不试跳。** 以下操作仅供独立限时关断和功耗均已实测、完成配置并重新构建后使用。J3 接压力 B 板时不能同时接心跳板。需要同时工作时，将两块压力板改接 J2 的一扩八，按下文保存同地址分支。旧载板构建入口 `gen2-reva` 和 `gen2-heartbeat-bench` 保留供兼容检查。

按 [RevE 接线](https://github.com/SunRichardSKT/ai-doll-gen2/blob/main/hardware/gen2/core-reve/README.md)使用核心 J3 直连的 DRV2605L 和 3 V 两线 ERM。上电或复位后先松开 BOOT。测试时关闭压力校准，按键释放时触发。

自动心跳开启时，按 BOOT 暂停并锁定，检查后从 Thymos OS 的心跳设置解除。以下试跳操作适用于自动心跳关闭、未锁定且未进入试读、校准或升级的状态。

| BOOT 操作 | 台架行为 |
| --- | --- |
| 短按约 0.2 秒 | 一组等强双拍，验证两次都能起振 |
| 按约 1.5 秒 | 最多 10 组前强后弱双拍，目标每分钟 70 组，组间起点约 857 ms |
| 播放或组间等待时再按 | 终止本轮，松手后才允许新请求 |
| 按住至少 3 秒 | 沿用原有配网窗口操作，松手不启动心跳 |

开启互动或持续心跳后，核心保存模式并在启动时检查 `0x5A`。芯片型号不符、报告故障或 GO 已忙时拒绝启动。芯片自主完成双拍，device 任务在体感事务关闭扩展通道后检查 GO。试读、校准、OTA 期间暂停。总线复位、供电异常或停止未确认时检查硬件后再解除暂停。AI 只能在允许的互动中申请双拍。

在 `doll_get_status` 读取 `hardware.heartbeat_bench`。记录 `state`、`active`、`pairs`。正常从 `idle` 进入 `playing`，多组间为 `interval`，完成为 `done`。`pairs` 只统计已观察到 GO 启动后清零且模式保持正常的序列，不能证明马达实际振动。遇到 `stop_unconfirmed` 先断开电源，检查供电和 I²C。其他异常也应先排查再触发。参数和动作见[台架驱动](src/heartbeat_bench.h)和[马达试验](https://github.com/SunRichardSKT/ai-doll-gen2/blob/main/hardware/gen2/modules/heartbeat-reva/ERM_PROTOTYPE.md)。

## 本机模拟

使用 Python 3.12 与支持 C++17 的 g++ 运行以下命令。

```sh
python tools/test_core_sampling.py
python tools/test_setup_handoff.py
python tools/check_protocol.py ../ai-doll-mcp/firmware/src
```

首项覆盖 U17、姿态稳定和参考夹角、两种压力拓扑、采集与恢复、校准、事件和本机心跳。第二项覆盖配网交接与事件时钟。第三项需在同级目录准备 [ai-doll-mcp](https://github.com/SunRichardSKT/ai-doll-mcp) 的一代源码，或调整参数指向其 firmware/src。安装 Playwright 和 Chromium 后，在构建完成的目录执行 `node tools/test_gen2_ui.cjs` 和 `node tools/test_reve_portal.cjs`，后者会读取已经嵌入的 gzip 页面，以模拟设备验证首次加载和 CSV 下载。实际手感、ADC、电源、线束及误触须另做实物验收。

## 与一代客户端连接

对照一代 v0.1.9，23 个原有 MCP 工具参数、22 条 HTTP 路由与发现签名检查通过。已接入 `POST /api/pairing/confirm`、配网交接、热点常开选项和事件时钟修正。实机仍须测试切换局域网、重新发现、配对及事件补传。

配对网页、设备身份、局域网发现、设备事件、归档租约和 HTTP MCP 沿用一代线协议。一代客户端使用配对获得的地址与授权，向 `/mcp` 发送 JSON-RPC；`initialize` 握手版本为 `2025-11-25`。二代沿用 `get_channel_config`、`set_channel_state`、`read_channel_values` 和原有触摸事件字段。设备状态新增 `hardware`，包含 BMI270 采样、外部 I²C 错误和模块故障输入。广播版本沿用 `doll-lab-<版本>` 格式供一代客户端识别，硬件代际读取 `hardware.generation`。

板载 BMI270 走独立 I²C，总线地址 0x68。固件上电配置加速度计和陀螺仪，然后以 50 Hz 为目标读取。固件分别检查加速度与角速度的新数据标志。两组样本都在最近 200 ms 内更新时，状态页显示板坐标系的三轴分量。合加速度在 0.85–1.15 g 时，还显示由重力估算的倾角（板上 +Z 朝上约 0°，侧立约 90°，翻面约 180°）。在静止或缓慢转动时核对该值。实际装机轴向和姿态需结合娃娃的安装方向校准。

体感沿用客户端可识别的 `mux_adc` 与 `mux_port` 字段。端口 0–3 对应第一块 ADS1115，4–7 对应第二块，默认直连地址为 0x48、0x49。试读后按实际接线逐路启用。硬件读取失败时端口读数报告故障，模拟通道继续标记为模拟。压力阈值、部位名及历史采用原有存储格式。按压途中 ADS1115 读写失败时，固件沿用原触摸 ID 记录一次结束事件，quality 携带读写错误，value 为空。校准中的端口失联时，本阶段需要重采，包含完成采集后尚未保存的阶段。正常松开时，读数页保留实测 ADC 值。

设备设置页的「总览」显示 BMI270 倾角、三轴读数、扩展 I²C 状态和通道波形。「体感」管理端口与压力校准，「连接」用于配网和手机配对，「系统」显示设备容量并提供无线升级。每个 OTA 应用槽为 6.25 MiB。PSRAM 是运行内存，断电后数据不会保留。

在「体感」打开「两块体感板的接线配置」，选择每块板的地址及直连或扩展板端口并保存。用 MCP 配置时调用 `set_gen2_pressure_banks`。例如下面把两个 0x48 的体感板分别接到地址 0x70 的 CH0、CH1。

```json
{
  "banks": [
    {"address": 72, "mux_address": 112, "channel": 0},
    {"address": 72, "mux_address": 112, "channel": 1}
  ]
}
```

单通道工具 `set_channel_state` 支持修改名称、模式、兼容类型和参数。单独改名会保留校准。显式传入 `options` 会替换该通道的参数，修改压力阈值时一并传入按下和松开两项。

直连时仅填写设备的 7 位 `address`。两组设定按列表顺序映射到 0–3、4–7。改绑后清空网页中的旧压力波形，已有名称和校准值保留。绑定到不同传感片时用实际读数复核旧阈值。模块地址由装配配置指定。

新扩展默认关闭。J4 可按需录音回放，J8 可按需拍照，J9 连接眼睛和舵机，J5 读取加温板状态。标准包禁止实物加热。J11 数字输入不自动触发动作。[扩展模块与联调](扩展模块.md)

固件及网站源代码为 [AGPL-3.0-only](LICENSE)。BMI270 SensorAPI 按 [Bosch BSD-3-Clause](lib/BoschBMI270/LICENSE)，QR 生成器和压缩工具保留各自许可。
