# Thymos OS

让娃娃在断网时也能感知触摸和姿态，按你设定的规则回应。手机打开网页就能看心情、改角色，或给娃娃一个虚拟拥抱。

[![开发预览版](https://img.shields.io/github/v/release/SunRichardSKT/ThymosOS?include_prereleases&label=preview)](https://github.com/SunRichardSKT/ThymosOS/releases) [![模块测试](https://img.shields.io/github/actions/workflow/status/SunRichardSKT/ThymosOS/modules.yml?branch=main&label=modules)](https://github.com/SunRichardSKT/ThymosOS/actions/workflows/modules.yml) [![ESP-IDF](https://img.shields.io/badge/ESP--IDF-4.4.7-blue)](BUILD.md) [![C++17](https://img.shields.io/badge/C%2B%2B-17-blue)](sdk) [![软件许可](https://img.shields.io/badge/Software-AGPL--3.0--only-blue)](LICENSE)

**v0.7.0 开发预览 · 二代 RevE · ESP32-S3 N16R8**　[下载完整包](https://github.com/SunRichardSKT/ThymosOS/releases/download/v0.7.0/Thymos_OS_Gen2_RevE_v0.7.0_Full.zip) · [首次烧录](RevE_首次上手.md) · [使用手册](ThymosOS.md) · [AI 网关](docs/架构与验证.md#网关部署)

[核心与压力板](https://github.com/SunRichardSKT/ai-doll-gen2) · [设备 MCP 部署](https://github.com/SunRichardSKT/ai-doll-gen2/tree/main/mcp) · [固件构建](BUILD.md) · [架构设计](ARCHITECTURE.md)

**第一次来，可以先试一次拥抱。** 解压完整包，用浏览器打开 `ThymosOS_离线预览.html`，在主页点「拥抱」。默认角色「小芽」会变成「安心」，最近互动显示「手机 · 拥抱」。这个预览使用模拟数据，不需要主板、账号或模型密钥。

固件已通过交叉编译、主机模拟与本机网络回环测试。实板烧录、装机压力、供电和真实模型联调待验。**标准包锁定实物马达和加热**，保存心跳偏好或按 BOOT 都不会启动马达。

## 目录

- [适用范围](#适用范围)
- [下载与安装](#下载与安装)
- [第一次互动](#第一次互动)
- [日常使用](#日常使用)
- [AI 与 MCP 接入](#ai-与-mcp-接入)
- [开发与测试](#开发与测试)
- [维护者](#维护者) · [如何贡献](#如何贡献) · [许可证](#许可证)

## 适用范围

| 你手边有什么 | 可以做什么 | 需要保持运行的设备 |
| --- | --- | --- |
| 只有浏览器 | 用模拟数据体验主页、应用和角色设置。刷新会重置模拟状态 | 当前浏览器 |
| RevE 核心和手机 | 查看板载 BMI270 姿态，修改角色，发起虚拟触摸 | 主板，查看和操作时再打开手机页面 |
| 再加一到两块四路压力板 | 把压力片对应到手、头顶等部位，配置轻触、长按、连按和姿态组合 | 主板和实际接入的传感器 |
| 再接入 AI | 让模型参考当前动作和获准的近期摘要，判断短期情绪 | 所选外部客户端、网关或独立 API |

角色、部位绑定、行为规则和近期互动由主板管理。关掉手机页面后，本地规则继续运行。语言模型运行在外部设备或服务上。

## 下载与安装

| [v0.7.0 发布文件](https://github.com/SunRichardSKT/ThymosOS/releases/tag/v0.7.0) | 用途 |
| --- | --- |
| [完整包 Full.zip](https://github.com/SunRichardSKT/ThymosOS/releases/download/v0.7.0/Thymos_OS_Gen2_RevE_v0.7.0_Full.zip) | 首次使用推荐。含离线预览、上手说明、源码、许可、USB 包和 OTA 文件 |
| [烧录包 USB.zip](https://github.com/SunRichardSKT/ThymosOS/releases/download/v0.7.0/Thymos_OS_Gen2_RevE_v0.7.0_USB.zip) | 只做 USB 安装时下载。已有完整包可直接进入其中的 `USB` 目录 |
| [SHA256SUMS.txt](https://github.com/SunRichardSKT/ThymosOS/releases/download/v0.7.0/SHA256SUMS.txt) | 核对两个压缩包的 SHA-256 |

### 首次安装

先确认是二代 RevE 载板，使用双 Type-C 的 ESP32-S3 N16R8。使用一代 ESP32-C3 的读者请到[一代项目](https://github.com/SunRichardSKT/ai-doll-mcp)。

解压完整包，在 `USB` 目录运行以下命令。检查过程不访问 USB。

```sh
python -m pip install -r requirements-flash.txt
python flash_gen2.py check Thymos_OS_Gen2_RevE_v0.7.0_USB.zip
```

看到 `RevE / doll-lab-0.7.0` 和 `4 images, no USB access` 表示四个镜像通过离线检查。随后按[首次上手](RevE_首次上手.md)断开外供和模块线束，使用开发板的原生 USB 口烧录。用本次回读的设备 ID 配对。

### 已有兼容固件

确认载板和分区一致后，进入「系统 → 无线固件升级」，选择同一完整包 `OTA` 目录里的 `firmware.bin` 与 `FLASH_MANIFEST.json`。OTA 保留设备身份。升级后复核原有通道和校准，详见[升级说明](RevE_首次上手.md#已装固件的升级)。

## 第一次互动

### 从手机发起

1. 配对后在设备设置中点「进入 Thymos OS」，或在同一设备地址打开 `/os`。
2. 保持两种 AI 接入关闭，在主页点「拥抱」。打开「应用 → 互动日记」，查看这次互动的来源。
3. 打开「身体」查看压力和姿态。手机动作单独记录，不会生成压力片读数。

### 捏三次左手

接好压力板并[校准对应通道](https://github.com/SunRichardSKT/ai-doll-gen2#第一次读数)后，可以试一个只靠本地规则完成的动作。

1. 在「部位绑定」把左手对应到已校准的通道。
2. 在「自动化」修改左手的默认「触摸」，设为按 3 次、窗口 5000 ms、按住 0 ms、姿态不限，选好反应并保存。
3. 先松开压力片，再在 5 秒内按三次，每次都充分松开。持续握住只算一次。到「互动日记」核对实体来源。

还可以把轻触和长按分开，或设置握着手扶起时的反应。见[动作规则示例](ThymosOS.md#动作怎么配)。

## 日常使用

| 入口 | 可以调整的内容 |
| --- | --- |
| 主页 → 自定义 | 放置 1–3 个常用应用。排列保存在当前浏览器 |
| 角色 | 设置名字、性格和情绪持续时间。互动只影响短期心情，心情会随时间平复 |
| 身体、部位绑定、自动化 | 看采样和姿态，调整部位与动作。换接线可重绑，换传感片后需要复核校准 |
| 心跳 | 保存关闭、互动或持续模式的偏好。实物输出仍需独立关断和供电验收 |
| 互动日记、记录保留 | 按来源筛选，分别设置手机回看与 AI 可参考的范围 |
| 设备设置、扩展模块 | 查看版本、内存和任务状态，按需联调[音频、相机和串口模块](扩展模块.md) |

换娃娃时可以[导出角色包](ThymosOS.md#迁移与导出)，带走角色资料、逻辑部位和动作。导入时先预览部位对应关系，目标设备保留自己的接线和校准。导入后心跳与 AI 默认关闭，需要重新授权。

## AI 与 MCP 接入

| 想让 AI 做什么 | 使用哪个入口 |
| --- | --- |
| 查询主板版本、压力和姿态 | [设备 MCP](https://github.com/SunRichardSKT/ai-doll-gen2/tree/main/mcp) 使用局域网 `/mcp` 端点和设备配对令牌 |
| 让聊天应用主动查询当前接触 | 让支持 stdio 的宿主用 `--mcp` 启动[网关](docs/架构与验证.md#网关部署)，调用 `body.get_state` 等工具 |
| 触发动作后交给模型判断 | 电脑或 NAS 运行 [WSS 网关](gateway/server.py)，或使用[外部客户端桥](ThymosOS.md#外部客户端)。二者共用外部会话 |
| 主板直接请求模型服务 | 在「应用 → AI 接入」配置独立 HTTPS API。无需额外运行网关，密钥保存在设备上 |

外部会话在线时优先处理，等待期间保留当前心情。会话关闭或过期后，未完成的动作可交给已配置的独立 API。两者都不可用时按本地规则处理。设备 MCP 配对本身不会启动模型推理。

手机默认回看 24 小时内最近 50 条，AI 默认参考 10 分钟内最近 5 次实体互动。两组范围可分别缩短或关闭。设备本地管理使用 HTTP，模型密钥没有静态加密，请只在可信网络配置。详见[AI 与数据](ThymosOS.md#ai-与数据)。

## 开发与测试

固件采用 ESP-IDF、FreeRTOS SMP 与 C++17。原项目名为 EmpathyOS。设备保留 `doll-lab-0.7.0` 和原 OTA 目标以兼容旧升级器。

| 开发方向 | 入口 |
| --- | --- |
| 了解系统 | [架构设计](ARCHITECTURE.md) · [当前实现和验证范围](docs/架构与验证.md) · [构建说明](BUILD.md) |
| 开发驱动 | [板型](boards) · [任务](components) · [RevE 驱动](drivers/os_reve.h) · [兼容驱动](src) |
| 调整角色行为 | [运行时](runtime) · [系统服务](services) · [协议](protocol) · [手机界面](webui) · [网关](gateway) |
| 添加模块 | [模块契约](sdk/module.hpp) · [示例](examples) · [测试](tests) · [模拟器](simulator) · [自动识别原型](docs/模块自动识别.md) |

在仓库根目录用支持 C++17 的编译器运行下面两组测试，无需主板。第一组检查模块契约，第二组模拟按压、松开、迟到响应和传感器失效。

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Werror -pedantic tests/modules.cpp -o build/modules
./build/modules
g++ -std=c++17 -Wall -Wextra -Werror -Iruntime simulator/main.cpp -o build/simulator
./build/simulator
```

分别看到 `Thymos OS module tests passed` 和 `SIMULATED PASS` 即通过。更多检查见[离线测试](docs/架构与验证.md#离线测试)。当前按预设端口配置模块，自动识别仍在模拟阶段。

## 维护者

[SunRichardSKT](https://github.com/SunRichardSKT)

## 如何贡献

欢迎通过 [Issues](https://github.com/SunRichardSKT/ThymosOS/issues) 反馈或提交 Pull Request。请注明固件版本、载板、连接方式、复现步骤和结果，并说明数据来自模拟还是实测。请勿上传配对令牌、模型密钥或私人互动记录。

## 许可证

© 2026 SunRichardSKT。软件和固件使用 [AGPL-3.0-only](LICENSE)。第三方组件保留各自许可，详见[许可与来源](LICENSING.md)。
