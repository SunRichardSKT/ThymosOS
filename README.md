# Thymos OS

运行在 ESP32-S3 上的模块化陪伴玩偶系统。娃娃在本地感知触摸和姿态、执行规则、保存角色与短期情绪。手机浏览器提供主页和应用，电脑或 NAS 可运行 AI 网关。断开手机和网络后，主板仍能按本地规则响应。

**v0.7.0 开发预览 · RevE · ESP32-S3 N16R8**　固件已交叉编译，完成主机模拟和本机网络回环测试。实板装配、首次烧录、整机供电和真实模型联调待验。标准构建锁定实物马达和加热，BOOT 不会触发试跳。

[下载开发预览](https://github.com/SunRichardSKT/ThymosOS/releases/tag/v0.7.0) · [首次上手](RevE_首次上手.md) · [手机与角色](ThymosOS.md) · [编译固件](BUILD.md) · [硬件与 MCP 部署](https://github.com/SunRichardSKT/ai-doll-gen2)

## 从这里开始

| 你想做什么 | 入口 |
| --- | --- |
| 没有硬件，先看手机界面 | 解压完整包，打开 `ThymosOS_离线预览.html`。预览使用模拟数据，不连接主板 |
| 只装核心，验证姿态和配网 | 按[首次上手](RevE_首次上手.md)确认 RevE 和原生 USB 口，使用本次烧录返回的设备 ID 配对 |
| 八路体感与姿态联动 | 逐个校准实体通道，再做[部位绑定和自动化](ThymosOS.md#动作怎么配)。单点受压只代表接触 |
| 接入聊天应用或独立推理 | 查看[网关部署](docs/架构与验证.md#网关部署)与[设备 MCP](https://github.com/SunRichardSKT/ai-doll-gen2/tree/main/mcp)。两类接口的权限不同 |
| 开发新模块 | 先读[SDK 和示例](ARCHITECTURE.md#编写模块)，再看 [RevE 驱动](drivers/os_reve.h)与[扩展模块](扩展模块.md) |

## 系统分工

ESP-IDF 和 FreeRTOS SMP 负责调度。传感器读数经部位映射生成事件，本地行为与外部 AI 都通过主板申请动作。松手、采样失效、维护或超时会撤销相应输出权限。角色规则可以导出，校准和接线留在原机。

| 目录 | 负责的工作 |
| --- | --- |
| [boards](boards)、[components](components)、[drivers](drivers)、[src](src) | 板型、保护、设备任务和兼容驱动 |
| [runtime](runtime)、[services](services)、[protocol](protocol) | 身体识别、行为、存储、动作仲裁和消息协议 |
| [webui](webui)、[gateway](gateway) | 手机端、WSS 模型接入和可选 MCP 工具 |
| [sdk](sdk)、[examples](examples)、[tests](tests)、[simulator](simulator) | 接口示例、主机测试与故障模拟 |

[原始架构设计](ARCHITECTURE.md) 记录设计目标和模块契约。[当前实现与测试范围](docs/架构与验证.md) 对应本版固件。示例中的 ADC 和 PWM 引脚不能照搬到 RevE。当前按端口配置模块，另有[自动识别原型](docs/模块自动识别.md)，尚未接入实板。

## 本地验证

用 C++17 编译器在仓库根目录运行下面两组测试，无需主板。更多步骤见[离线测试](docs/架构与验证.md#离线测试)。

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Werror -pedantic tests/modules.cpp -o build/modules
./build/modules
g++ -std=c++17 -Wall -Wextra -Werror -Iruntime simulator/main.cpp -o build/simulator
./build/simulator
```

项目原名 EmpathyOS。设备版本保留 `doll-lab-0.7.0` 和原 OTA 目标以兼容旧升级器。源代码及第三方许可见[许可说明](LICENSING.md)。
