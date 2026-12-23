# PLC 目录规整与改动记录

> 本文是历史改动记录，其中的文件清单不是现行导入清单。当前导入与验收见 [三线自动测试接入](三线低压重连切换.md) 和 [三线寿命测试（LF03）](寿命作业LF03切换.md)。

> 审查范围：`docs/PLC`  
> 审查方式：只读检查当前文件、交叉引用、自动测试源码、Git 状态和离线测试结果。  
> 本次仅新增本记录，未移动、删除或覆盖现有 PLC 文件。

## 1. 总体结论

`docs/PLC` 已覆盖当前通讯、I/O、工程量、球阀、调压阀、PID/VFD、HMI、PC 桥接及 DN25 自动测试，但仍混放了现行资料、调试资料、原始手册、派生文件和旧接口说明。

建议后续按以下状态管理：

| 状态 | 含义 |
| --- | --- |
| active | 当前实现或主要实施入口 |
| reference | 原始资料、调试说明或辅助依据 |
| archive | 必须保留的历史证据，但不得作为当前下载入口 |
| candidate-delete | 疑似重复、派生或已失效；确认后才能删除 |

目前不能把 DN25 自动测试描述为“可直接带压运行”。状态机、测量块和 OB1 入口已经存在并通过离线测试，但自动测试产生的执行器请求还没有完整闭环接入唯一仲裁层及所有过程反馈。

## 2. 当前文件分类

### 2.1 现行 SCL

| 文件 | 状态 | 用途与注意事项 |
| --- | --- | --- |
| `WTS_EmergencyStop_TIA20.scl` | active | 急停链反馈、泵许可；不是独立硬件安全回路。 |
| `WTS_EngineeringData_TIA20.scl` | active | RS485 原始量转换为工程值、有效位和球阀聚合。 |
| `WTS_RS485_GroupPolling_TIA20.scl` | active | 24 路仪表串行轮询；不要再向其中加入自动测试工程量逻辑。 |
| `WTS_SR40_ValveFeedback_TIA20.scl` | active | S1～S15 反馈解码。 |
| `WTS_SR40_ValveControl_TIA20.scl` | active | 球阀、A1～A3 命令及动作控制。 |
| `WTS_RegValveAnalogIO_TIA20.scl` | active | T0～T6 模拟量 AO/AI。 |
| `WTS_T1_PressurePID_TIA20.scl` | active | 当前 T1 压力控制；包含 P3/P2 新鲜度选择器与 PID；参数仍需现场确认。 |
| `WTS_VFD_ManualAO_TIA20.scl` | active | 大小泵 AO 写入和运行请求控制。 |
| `WTS_PC_Overview_TIA20.scl` | active | PC 512 B 桥接及 DN25 三项目标压力提交。 |
| `WTS_HMI_DN25_TIA20.scl` | active | DN25 手动命令适配。 |
| `WTS_HMI_DN50_TIA20.scl` | active | DN50 手动命令适配。 |
| `WTS_HMI_DN100_TIA20.scl` | active | DN100 手动命令适配。 |
| `WTS_DN25_AutoTest_TIA20.scl` | active | DN25 自动测试状态机。 |
| `WTS_DN25_Measure_TIA20.scl` | active | 测量窗口、响应、泄漏、保压、CV 计算。 |
| `WTS_DN25_AutoOB1_TIA20.scl` | active | 自动测试 OB1 适配，当前仍缺完整执行器消费者和部分过程反馈。 |
| `WTS_DN25_AutoSim_TIA20.scl` | active | PLCSIM 专用，禁止作为生产 OB1 入口。 |

### 2.2 当前接线与接口文档

| 文件 | 状态 | 备注 |
| --- | --- | --- |
| `OB1调用代码.txt` | reference | 重要调用参考；部分诊断信号当前仍为示例值，不应原样作为生产下载脚本。 |
| `CPP实际管路总览接入.md` | active | PC 总览、PLC 桥接及独占控制边界。 |
| `PC总览_DN25三项目标接口.md` | active | DN25 高低保三个目标压力协议。 |
| `1212C调压阀AO_AI映射_TIA_V20.md` | active | 当前 T0～T6 AO/AI 映射。 |
| `1212C急停反馈与泵禁止.md` | active | 急停与泵禁止边界。 |
| `DAM99压力变频器手动AO接入_TIA_V20.md` | active | DAM99 变频器手动接入。 |
| `RS485分组采集_TIA_V20.md` | active | Modbus 调度、刷新和数据新鲜度说明。 |
| `SR40_PROFINET_SmartDevice_1212C映射.md` | active | 当前 SR40 接线；历史 PUT/GET 内容应单独归档。 |
| `PLC程序说明.md` | archive | 含旧 DB1/`Ind_P` 方案，与现行分组采集接口冲突。 |

### 2.3 HMI 资料

| 文件 | 状态 | 备注 |
| --- | --- | --- |
| `DN25_HMI精简命令.md` | active | 当前 DN25 手动命令表。 |
| `DN25_HMI_按总览绘制.md` | active | 当前 Unified 画面布局与变量绑定。 |
| `DN25_HMI_预览.html` | reference | 仅浏览器视觉参考，不是可下载 HMI 工程。 |
| `DN25_Unified主画面与数据对接_TIA_V20.md` | reference | 第 1～3 节可用；旧序号协议段应拆至归档。 |
| `DN25_HMI_素材/` | active | 当前 SVG、位置 CSV 和 PLC 变量参考。 |

### 2.4 DN25 自动测试资料

| 文件 | 状态 | 备注 |
| --- | --- | --- |
| `DN25单阀自动化测试动作设计.md` | active | 总体动作、安全退出和判定设计。 |
| `DN25自动测试逐步执行规格.md` | active | State/SubStep 行为规格。 |
| `DN25独立测量接线.md` | active | 测量 FB、样本质量和 Evidence 契约。 |
| `DN25自动测试_PLCSIM接线.md` | active | PLCSIM 注入和离线验收。 |

### 2.5 标定及原始资料

| 文件 | 状态 | 备注 |
| --- | --- | --- |
| `T1开度_pct 大泵频率 P3压力.csv` | active | 当前 10%/30%/50%/90% 标定参考。 |
| `大泵压力频率映射表.md` | active/reference | 首部有效；历史空白表段应拆归档。 |
| `大泵压力频率映射表.csv` | candidate-delete | 需确认是否由主标定表派生。 |
| `大泵压力频率映射表.xlsx` | reference | 原始/可读表格。 |
| `大泵T1压力标定数据.csv` | reference | 需确认与当前 30% 映射的版本关系。 |
| `温度计及压力传感器小表文档.md/docx` | reference | 原始小表协议资料。 |
| `流量计通信文档.md` | reference | 原始流量计协议资料。 |
| `压力传感器结构_大表（高精度）.md` | candidate-delete | 含旧架构说明，与当前工程量 DB/PC 桥接冲突。 |
| 三个 JPG 仪表手册图片 | reference | 原始现场证据，建议保留。 |

## 3. 自动测试当前实现边界

### 3.1 已实现

- 状态 `0～17` 和 `SubStep` 状态迁移。
- HMI 三个请求位：按下写入一次，PLC 读取后清零。
- 高、低、保压三个目标锁存。
- S5、S6、S7、S8 状态判断。
- 高压顺序关闭 S6、S7。
- 开阀响应、双点 P4/P7 压降、低压泄漏、保压和 CV 计算。
- 正常、FAIL、ABORT、FAULT、`SafeToRemove` 判断。
- 运行开始/结束时间索引 `StartedAtMs`、`EndedAtMs`。
- 测量块内部 `Evidence[1..12]`。
- `AutoEnable` 统一人工启动认可、独占控制权、用水许可和自检确认。

### 3.2 尚未完成

自动测试输出结构已经有执行器请求，但当前没有将这些请求完整接入唯一输出仲裁和真实执行器：

```text
Request.Ball[5..8]
Request.Coil
Request.Air
Request.Profile
Request.Pressure
Request.FrequencyHz
Request.T1Preset
Request.BranchFullOpen
Request.PIDCorrect
Request.WithdrawAir
```

以下反馈仍需由真实过程接入：

```text
StartPressureOK
HeaderOpenPermit
RegulatorPermit
RegulatorsInPosition
AdmitPressureOK
PathVerified
SetpointAccepted
PIDActiveValidLocked
StabilityWindowOK
SwitchPermit
LowReconnectOK
HoldBoundaryReady
ExitIsolationPermit
PurgePressureOK
DrainReady
AirPermit
AirIsolated
FinalResidualVerified
ExitMatrixComplete
```

因此，当前自动测试可以消费 HMI Start、运行状态机和进行离线推进，但不能据此宣称已经完成现场带压闭环。

### 3.3 本轮修正的关键问题

- `WTS_RS485_GroupPolling_TIA20.scl` 的自动测试专用字段已撤回，文件已恢复到原职责：只做 Modbus 轮询、原始采集和既有序号。
- `OB1调用代码.txt` 中 DN25/DN50/DN100 的原手动 `SMART_DO_5` 映射已恢复。
- 独立 `DB_WTS_DN25_Archive`、`FC_WTS_DN25_Archive` 及对应测试已删除，不再复制 12 条 Evidence 到 PLC 归档缓冲区。
- 自动测试主 FB 不再对外复制 `Evidence[1..12]`，只保留测试起止时间索引。
- 删除了用 `AutoEnable` 冒充通路、调压、排水、气源、隔离等过程反馈的逻辑。
- `AutoEnable` 现在只代表四项人工启动层语义：配方/路径批准、独占权、用水许可、自检确认；安全链、泵运行、阀反馈和数据有效性仍使用真实信号。
- DN25 自动测试配方已按逐项确认结果初始化，但仍需在 TIA 重新生成实例 DB 后才生效。

## 4. PC 数据保存方案

### 4.1 采用方案

PC 连续保存原始趋势，自动测试只保存测试索引：

```text
PC 原始趋势 = 仪表值 + 有效位 + 采样序号 + 接收毫秒时间 + 设备状态
测试索引   = RunID + State/SubStep + 开始/结束时间 + 最终结果 + 故障码
```

趋势表应包含：

- P1～P18 工程值、Valid、ErrorCode；
- 温度 21～23；
- 流量 25～27；
- S1～S15 的 State、FaultCode、Busy；
- T1～T7 给定与反馈；
- A1～A3、DN25/DN50/DN100 输出命令；
- 采样序号和 PC 接收时间戳；
- 当前 RunID、State、SubStep。

### 4.2 暂不采用的方案

不采用 PLC 单独打包 12 条 Evidence 的 512 B 归档 DB。原因：

- 测量数据源是 PLC 内部摘要，不是完整过程趋势；
- 无法保存全部阀门、传感器和命令变化；
- 与 PC 持续采集、按时间关联的设计重复；
- 增加 PLC/PC 协议和维护复杂度；
- 已从当前实现中删除。

### 4.3 当前 PC 仍需完成

- 每个有效 PLC 快照 `Revision` 已按完整 512 B 保存，不再受固定 1 秒门槛限制。
- `overview_snapshots.received_at_ms` 使用 Unix 毫秒；数据库提供 `RunID + 时间范围` 查询。
- 阀门 State 0/1/2/3/4 均落入现有阀门历史，未到位状态不再跳过。
- PLC PC 桥接在只读区 `406..415` 发布 DN25 自动测试 `RunID/State/SubStep/Result`。
- 当前 24 路仪表样本序号还未随桥接发布；PC 通过 revision 保存每个一致快照，暂不宣称逐仪表原始轮询时刻。
- 将自动测试阶段起止时间写入 `test_runs/test_stage_results` 的 PC 使用层仍待对接界面。
- PC worker 已将状态变化写入 `test_runs/test_stage_results`：4/5/9/10/11/12 分别映射高低压、测漏、保压和 CV；14～17 终态写最终状态。
- `overview_snapshots` 与 `test_runs/test_stage_results` 已可按 RunID 和毫秒时间范围组合回放；PC UI 报表入口仍可按现场查询需求接入。

## 5. 建议目录整理

```text
docs/PLC/
├── README.md
├── 00-current/
│   ├── architecture/
│   ├── io/
│   └── ob1/
├── 01-scl/
│   ├── core/
│   ├── hmi/
│   ├── pid-vfd/
│   └── dn25-auto/
├── 02-hmi/
│   ├── dn25/
│   ├── dn50/
│   ├── dn100/
│   └── assets/
├── 03-auto-test/dn25/
│   ├── design/
│   ├── specification/
│   ├── integration/
│   └── plcsim/
├── 04-calibration/
├── 05-reference/
└── 99-archive/
```

整理顺序应为：

1. 先修复引用和入口，不删除文件。
2. 建立 `README.md` 说明现行 SCL 导入顺序和禁止生产使用的调试源。
3. 将旧 HMI 协议、旧 PUT/GET、旧 DB1 和旧 PID 方案移入归档。
4. 只有确认无现场依赖后，才删除重复导出文件。

## 6. 验证记录

| 项目 | 结果 |
| --- | --- |
| `test_dn25_auto.cjs` | 通过，32 项主状态机/边沿/隔离场景 |
| `test_dn25_measure.cjs` | 通过，测量窗口和判定场景 |
| `test_dn25_autosim.cjs` | 通过，仿真适配接口 |
| DN25 HMI 简单接口脚本 | 通过 |
| PC DN25 三项目标契约 | 通过 |
| 废弃归档桥接引用检查 | 通过；无 `FC_WTS_DN25_Archive` 调用 |
| 手动 `SMART_DO_5` 输出映射检查 | 通过；DN25/DN50/DN100 均保留 |
| `AutoEnable` 过程许可覆盖检查 | 通过；不再冒充过程反馈 |
| 编辑器诊断 | 当前自动测试 SCL/测试无错误 |
| CMake 构建 | 通过，`WaterTestSystem`、数据库测试、总览协议测试均生成成功 |
| `database_test_runs` | 通过；验证快照幂等、RunID 查询、毫秒时间和原始 512 B BLOB |
| `overview_contract` | 通过；验证总览协议及 `406..415` 自动测试索引 |
| 自动测试阶段索引 | 通过构建与数据库契约；RunID、阶段起止和最终状态自动 upsert |
| PC 自动测试记录界面 | 已完成运行列表、刷新、阶段结果表、时间及原始趋势帧数；构建通过 |
| `overview_ui` | 仅原有 P1 采集无效缓存时长断言失败；不影响数据持久化与协议功能 |
| PLC 工程脚本 | 通过；已移除旧归档 PUT/GET 路径，并验证 SR40 AO 5530 端点 |
| TIA 编译 | 未在本次记录中执行 |
| 真实 PLC/PLCSIM/HMI 联调 | 未完成，不能替代现场验收 |

执行过的 PLC 离线回归：

```powershell
node --test scripts/test_dn25_auto.cjs scripts/test_dn25_measure.cjs scripts/test_dn25_autosim.cjs
```

结果：`3/3` 测试文件通过。

## 7. 待办与风险

### P0

1. 建立 PC/HMI/自动唯一控制源和输出仲裁。
2. 将自动 `Request` 接入实际球阀、Bench、A1、T1/PID 和频率给定，且保持手动接口可用。
3. 补齐自动测试全部过程反馈和终态残压证明。
4. 示例 OB1 中的固定 TRUE 诊断/许可替换为真实信号：`DeviceHealthy`、`PcPermit`、`PumpMappingValid`、`RemoteIOReady` 等。
5. `ScanTime := T#10ms` 仅临时调试值，正式版本使用真实周期时间。

### P1

1. 修复 `scripts/test_plc_engineering.ps1` 对旧归档路径的失效引用。
2. 增加 `docs/PLC/README.md` 作为唯一资料入口。
3. 将旧 HMI 协议、旧 PLC 架构说明和 PID 调试资料归档。
4. 实现 PC 连续趋势保存后补测试：毫秒时间、样本变化保存、阀门所有状态保存、按 RunID 回放查询。

## 8. 修改记录

| 时间 | 内容 |
| --- | --- |
| 2026-12-08 | 审查 `docs/PLC` 当前分类、交叉引用和实现边界。 |
| 2026-12-08 | 撤回 `WTS_RS485_GroupPolling_TIA20.scl` 中自动测试专用改动。 |
| 2026-12-08 | 恢复 OB1 原有 DN25/DN50/DN100 手动通电输出映射。 |
| 2026-12-08 | 删除未采用的 PLC Evidence 归档 DB 和相关测试。 |
| 2026-12-08 | 修正 HMI 请求为按下一次、PLC 消费清零的实现说明和测试。 |
| 2026-12-08 | 增加自动测试起止时间索引，取消 Evidence 外部复制。 |
| 2026-12-08 | 将人工启动许可收敛为 `AutoEnable`，同时保留真实过程反馈。 |
| 2026-12-08 | 明确 PC 历史方案：持续原始趋势 + 测试时间索引关联。 |
| 2026-12-08 | 新增本规整与改动记录。 |
| 2026-12-08 | PC 自动测试记录界面新增运行列表、阶段结果表和趋势帧数。 |
| 2026-12-08 | WTS_DN25_AutoOB1 接入 Request 到 S5～S8、Bench、A1、T1/T2/T3，并补核心真实反馈；未证明的切换/吹扫/残压仍拒测。 |
| 2026-12-08 | 自动测试实际接入离线回归 4/4 通过；带压前仍需真实过程许可和唯一 PID/VFD/输出仲裁。 |

