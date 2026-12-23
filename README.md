# 水介质测试系统

## 当前架构

本系统用于 DN25、DN50、DN100 水用电磁阀半自动测试，每条产线对应一个夹装台。当前普通自动流程包括高压开阀、耐压、高压内泄漏、低压开阀、低压泄漏和吹扫；寿命测试按产线和产品型号累计次数。

现行操作与接线入口：[三线手动 HMI 与报码](docs/PLC/三线手动测试HMI接入.md)、[三线自动测试](docs/PLC/三线低压重连切换.md)、[自动测试 HMI 码表](docs/PLC/HMI自动测试中文码表.md)、[三线寿命测试（LF03）](docs/PLC/寿命作业LF03切换.md)、[PC 配方和记录](docs/PLC/多产线测试准备接入说明.md)。

当前有效需求基线见 [水用电磁阀半自动测试系统需求基线](docs/CURRENT_PRODUCT_REQUIREMENTS.md)。PC 负责全系统总览和全局控制入口；3 个 Siemens WinCC Unified HMI 分别安装在三个夹装台，通过 PROFINET 连接 PLC，负责各自管路的本地状态与操作。PC/HMI 都向 PLC 提交控制请求；PLC 执行系统/管路自检、命令仲裁、联锁及设备具体动作。C++ 程序负责 PC 总览、PLC 桥接通信和设备历史记录。

- PC 总览：Qt Widgets + Snap7，程序启动后直接进入管路总览。
- PLC 数据：读取 `DB_WTS_PC_Overview` 非优化 DB 的 512 字节桥接快照；泵、球阀、调压阀命令都经 PLC 请求序号及分区许可处理，不由界面直接写物理输出。
- 历史保存：复用 `DatabaseManager` 的 SQLite 设备历史表，默认 `data/system.db`；配置项为 `overview.database_path`。
- PLC 工程源与接线/安全要求：见 [PLC 接入说明](docs/PLC/CPP实际管路总览接入.md)。
- DN25 Unified HMI 变量和操作接口：见 [DN25 HMI 对接说明](docs/PLC/DN25_Unified主画面与数据对接_TIA_V20.md)。该文件是型号专项接口资料，不代表系统只有 DN25。

旧 Terminal/Station 多终端 GUI、旧 DeviceManager 轮询及相关网络组件已从当前构建移除，保留在 [legacy-terminal-station 归档](archive/legacy-terminal-station/)。当前 `src/gui` 仅保留总览，不包含 HMI 运行时画面代码。

## 构建与运行

VS Code CMake Tools 使用 `.vscode/settings.json` 指定的 Visual Studio 2022 x64 生成器和 `build-overview` 目录。

```powershell
cmake --build build-overview --config Debug --target WaterTestSystem
& ./scripts/launch_overview.ps1
```

脚本会准备 Qt 运行库路径并检查窗口初始化。程序启动时自动连接 PLC，失败后定时重试；桥接 DB 编号必须先按现场 TIA 工程配置，未配置时不能连接。

## 验证

```powershell
ctest --test-dir build-overview -C Debug --output-on-failure
& ./scripts/test_plc_engineering.ps1
```

CTest 包含桥接拓扑/协议及离线界面测试；PLC PowerShell 检查验证源契约和参考换算。它们不替代 TIA SCL 编译、PLCSIM、下载或现场安全验收。泵状态位已确认：大泵 `I0.0=运行`、`I0.1=故障`，小泵 `I0.2=运行`、`I0.3=故障`；启停 `Q0.0/Q0.1`，频率 AO `QW96/QW98`，0..27648 对应 0..50 Hz。QW96/QW98 不得同时再用于旧 T0/T1 AO 映射。
