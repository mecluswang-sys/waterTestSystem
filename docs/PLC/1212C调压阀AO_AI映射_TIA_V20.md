# 1212C 调压阀 AO/AI 映射（TIA Portal V20）

## 1. 控制架构与本阶段范围

最新变量表采用 `T0..T6` 编号，本文旧设计编号 `T1..T7` 分别对应最新 `T0..T6`，不是另一组阀门。第 3 节以最新标签、INT 类型和地址为准。这里记录的是七路调压阀模拟量；S1..S15 球阀仍由 `SMART_DO` 位控制，不改用这些 AO 字。

7 路调压阀由 1212C 统一进行控制计算、联锁和反馈处理。T1–T4 的物理 AO 在 1212C；T5–T7 的物理 AO 在 SR40。当前通信方案按 PROFINET：SR40 作为 Smart Device，1212C 作为 IO Controller；T5–T7 给定和 SR40 状态通过 PROFINET 双向传输区交换，不采用 S7 PUT/GET 的 V 区 DB1 邮箱。1212C 的 AI0–AI6 仍统一采集 T1–T7 反馈。详细传输区见 [SR40 PROFINET Smart Device 映射](SR40_PROFINET_SmartDevice_1212C映射.md)。

本阶段实现 1212C 本地 AO/AI 换算及 T5–T7 独立的给定换算。用户已确认 SR40 PROFINET 下发区可直接通过 QW64 起始的输出字设置，无需 GET/PUT 或额外邮箱发送指令。通信成功不决定电流与传输原始值的换算端点。

| 1212C 通道 | 调压阀 | 信号 | 电流范围 | 本阶段状态 |
| ---: | ---: | --- | --- | --- |
| AO0 | 1（T1） | 总路控制输出 | 4–20 mA | 可用 |
| AO1 | 2（T2） | DN25 控制输出 | 4–20 mA | 可用 |
| AO2 | 3（T3） | DN25 控制输出 | 4–20 mA | 可用 |
| AO3 | 4（T4） | DN50 控制输出 | 4–20 mA | 可用 |
| SR40 AO（通道待确认） | 5（T5） | DN50 控制输出 | 4–20 mA | 1212C 给定经 PROFINET 输出传输区交给 SR40；实际 AO 通道待核实 |
| SR40 AO（通道待确认） | 6（T6） | DN100 控制输出 | 4–20 mA | 1212C 给定经 PROFINET 输出传输区交给 SR40；实际 AO 通道待核实 |
| SR40 AO（通道待确认） | 7（T7） | DN100 控制输出 | 4–20 mA | 1212C 给定经 PROFINET 输出传输区交给 SR40；实际 AO 通道待核实 |
| AI0 | 1（T1） | 总路反馈输入 | 4–20 mA | 可用 |
| AI1 | 2（T2） | DN25 反馈输入 | 4–20 mA | 可用 |
| AI2 | 3（T3） | DN25 反馈输入 | 4–20 mA | 可用 |
| AI3 | 4（T4） | DN50 反馈输入 | 4–20 mA | 可用 |
| AI4 | 5（T5） | DN50 反馈输入 | 4–20 mA | 可用 |
| AI5 | 6（T6） | DN100 反馈输入 | 4–20 mA | 可用 |
| AI6 | 7（T7） | DN100 反馈输入 | 4–20 mA | 可用 |

AO/AI 下标采用 0 起始；UDT 中阀门业务数组也采用 0 起始，数组下标 `0..6` 分别代表调压阀 `1..7`。

阀门管路归属固定为：T1 总路，T2/T3 DN25，T4/T5 DN50，T6/T7 DN100。`Data.ValveGroup[0..6]` 对应 T1..T7，组别值 `0=总路、1=DN25、2=DN50、3=DN100`。

## 2. 导入块与数据字段

在 TIA Portal V20 外部源中导入 `WTS_RegValveAnalogIO_TIA20.scl`，生成 UDT、`DB_WTS_RegValveAnalogIO` 和 `FB_WTS_RegValveAnalogIO`。DB 关闭优化访问，供上位机绝对地址读取。

| 字段 | 下标 | 含义 |
| --- | ---: | --- |
| `Data.AOEnable` | - | AO 总使能；初始 FALSE。为 TRUE 且 4 路参数都有效时，`AO_UpdatePermit` 才为 TRUE |
| `Data.ValveGroup` | 0..6 | T1..T7 管路归属：`0=总路、1=DN25、2=DN50、3=DN100` |
| `Data.AO_Command_mA` | 0..3 | 调压阀 1..4 的命令电流，合法范围 4..20 mA |
| `Data.AO_RawAt4mA/20mA` | 0..3 | 每路 AO 的模块原始值端点，可按 TIA 模块量程配置 |
| `Data.AO_RawOut` | 0..3 | 换算后的 AO 原始整数，只有 `AO_UpdatePermit=TRUE` 时才允许复制到物理输出标签 |
| `Data.SR40_AO_Command_mA` | 0..2 | 1212C 统一控制的 T5、T6、T7 给定，单位 mA；打包到 PROFINET 输出传输区 |
| `Data.SR40_AO_CommandValid` | 0..2 | 总使能、通信可用、给定和传输原始值端点均有效时为 TRUE |
| `Data.SR40_AO_UpdatePermit` | - | 三路均有效时为 TRUE，供 1212C 判断是否更新三个 PROFINET 输出字；此 BOOL 不会自动传送到 SR40 |
| `Data.SR40_AO_RawAt4mA/20mA` | 0..2 | SR40 传输值端点；要求 0 <= 4mA端点 < 20mA端点 <= 32767；默认均为 0，未配置时禁止更新 |
| `Data.SR40_AO_RawOut` | 0..2 | T5..T7 换算后的传输原始值，INT；只在 SR40 更新许可有效时写 QW |
| `Data.AO_UsePercent` | 0..6 | 最新 T0..T6 各通道百分比给定模式；默认 FALSE，兼容原 mA 给定 |
| `Data.AO_Command_pct` | 0..6 | 百分比模式下的目标开度，REAL，合法范围 0..100%；内部转换为 4..20 mA 后使用原量程校验 |
| `Data.AI_RawIn` | 0..6 | 从 AI 模块符号标签采集的原始整数，分别对应阀 1..7 |
| `Data.AI_RawAt4mA/20mA` | 0..6 | 每路 AI 的原始量程端点；需与模块组态和在线实测一致 |
| `Data.AI_Current_mA` | 0..6 | 反馈电流换算值 |
| `Data.AI_Position_pct` | 0..6 | 以 4 mA=0%、20 mA=100% 计算的反馈开度 |
| `Data.AI_Valid` | 0..6 | 原始量程有效且标定端点合法时为 TRUE；越界/断线按 FALSE 处理 |
| `Data.SR40_AO_Available` | - | PROFINET/应用层写入的 SR40 链路和数据映射就绪状态；初始 FALSE，通信未建立或数据无效时置 FALSE |

AO 的线性换算为：

```text
Raw = RawAt4mA + (Command_mA - 4.0) * (RawAt20mA - RawAt4mA) / 16.0
```

AI 电流换算为：

```text
Current_mA = 4.0 + (RawIn - RawAt4mA) * 16.0 / (RawAt20mA - RawAt4mA)
Position_pct = (RawIn - RawAt4mA) * 100.0 / (RawAt20mA - RawAt4mA)
```

默认 AO 端点采用现有项目资料里的 `5530..27648` 基线；每路 AI 端点也在 DB 中提供配置字段。**必须先核对 1212C 模块每个通道配置的电流量程和在线诊断原始值，再确认端点。**如果模块通道按 4–20 mA 工程量配置，4 mA 对应原始值可能不是 5530，不能盲目沿用默认值。

为避免未标定数据被误认为有效，`AI_RawAt4mA/AI_RawAt20mA` 初始为 0；未按通道写入有效端点前，`AI_Valid` 必须保持 FALSE。项目旧备份中的 `1050..26648` 是历史开度行程标定，不能直接当作 4/20 mA 电流端点。

## 3. 周期调用与物理 I/O 接入

1. 在周期 OB 每扫描调用一次 `FB_WTS_RegValveAnalogIO`，传入 `IOData := "DB_WTS_RegValveAnalogIO".Data`。
2. 将 `Data.AO_RawOut[0..3]` 分别写入本地 INT 标签 `AO_Raw_0..3`（QW96/98/100/102）。只在 `AO_UpdatePermit=TRUE` 时更新物理输出；许可为 FALSE 时，不要把占位零值复制到输出映像。
3. 将实际 `AI0..AI6` 原始输入标签分别复制到 `Data.AI_RawIn[0..6]`，然后监控换算的 mA、开度和 `AI_Valid`。
4. `AO_RawAt4mA/20mA`、`AI_RawAt4mA/20mA` 按通道填入已确认的模块原始值端点。项目历史反馈备份曾对阀 1–3 使用 `1050..26648` 的行程校准值；该值不能与电流原始端点混用，需确认它代表现场行程端点还是模块电流端点。
5. 不要将 AI 反馈值直接反馈成 AO 命令，也不要把 `AO_Command_mA` 当作实际开度反馈。控制策略、联锁和 PID 应在单独的已评审块中处理。
6. 调压阀 5–7 的物理 AO 由 SR40 输出，控制给定由 1212C 统一计算。FB 将 `SR40_AO_Command_mA[0..2]` 换算为 `SR40_AO_RawOut[0..2]`，在 `SR40_AO_UpdatePermit` 有效时直接写入 PROFINET 输出字。`SR40_AO_Available` 应由当前 AO 子模块的通信/输出数据有效状态和映射就绪条件驱动，不要固定 TRUE；数字输入正常不一定意味着 AO 子模块可用。现有通信配置沿用，不添加旧协议的序号或许可字节。

2026-11-12 最新变量表已确认以下七路地址及 INT 类型；最新编号 T0..T3 为本地输出，T4..T6 为 SR40 PROFINET 下发输出。QW70 不在本次七路控制范围内，不写入。

| 换算结果 | PLC 标签 | 类型 | 1212C 地址 | 最新编号（旧设计编号） |
| --- | --- | --- | --- | --- |
| `Data.AO_RawOut[0]` | `AO_Raw_0` | INT | `%QW96` | T0（旧 T1） |
| `Data.AO_RawOut[1]` | `AO_Raw_1` | INT | `%QW98` | T1（旧 T2） |
| `Data.AO_RawOut[2]` | `AO_Raw_2` | INT | `%QW100` | T2（旧 T3） |
| `Data.AO_RawOut[3]` | `AO_Raw_3` | INT | `%QW102` | T3（旧 T4） |
| `Data.SR40_AO_RawOut[0]` | `AO_0` | INT | `%QW64` | T4（旧 T5） |
| `Data.SR40_AO_RawOut[1]` | `AO_1` | INT | `%QW66` | T5（旧 T6） |
| `Data.SR40_AO_RawOut[2]` | `AO_2` | INT | `%QW68` | T6（旧 T7） |

FB 结果与七路标签均为 INT，使用符号标签直接赋值，不需要 `INT_TO_WORD`。后三路受 `SR40_AO_UpdatePermit` 控制。SR40 端点独立于本地 `5530..27648`，必须填入现有 SR40 接收/输出配置对应的实际传输值。许可撤销后不更新 Q 可能保留上次输出，不等于安全停机；失能、故障和失联输出值须另行确认后实现。

本次截图中的 `SMART_DI_0..6` 是 `%IB68..%IB74` 的 Byte 标签，不是七路调压阀模拟反馈。AI 通道地址仍待补充。旧的 SR40 48/56/16 BYTE 邮箱布局不能直接套用本次标签表，当前差异及待确认项见 [SR40 映射的当前联调记录](SR40_PROFINET_SmartDevice_1212C映射.md)。

### 3.1 OB1 完整调用（含球阀反馈与控制）

以下代码替换旧的模拟量调用及 `PEEK(I128..I183)` 反馈段，在循环 OB 中每扫描执行一次。OB 的 Temp 区只需声明 `AO_UpdatePermit : BOOL`；旧 `i` 和 `SR40_DO_Status` 若无其他用途可删除。`AI_Raw_0..6` 沿用用户原调用，本示例要求类型为 INT；若 AI 是 WORD，使用 `WORD_TO_INT`。七路输出使用上表已确认的 INT 符号标签，本地与 SR40 地址互不重叠。

```scl
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[0] := "AI_Raw_0";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[1] := "AI_Raw_1";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[2] := "AI_Raw_2";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[3] := "AI_Raw_3";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[4] := "AI_Raw_4";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[5] := "AI_Raw_5";
"DB_WTS_RegValveAnalogIO".Data.AI_RawIn[6] := "AI_Raw_6";

"FB_WTS_RegValveAnalogIO_DB"(
    IOData := "DB_WTS_RegValveAnalogIO".Data,
    AO_UpdatePermit => #AO_UpdatePermit);

IF #AO_UpdatePermit THEN
    "AO_Raw_0" := "DB_WTS_RegValveAnalogIO".Data.AO_RawOut[0];
    "AO_Raw_1" := "DB_WTS_RegValveAnalogIO".Data.AO_RawOut[1];
    "AO_Raw_2" := "DB_WTS_RegValveAnalogIO".Data.AO_RawOut[2];
    "AO_Raw_3" := "DB_WTS_RegValveAnalogIO".Data.AO_RawOut[3];
END_IF;

IF "DB_WTS_RegValveAnalogIO".Data.SR40_AO_UpdatePermit THEN
    "AO_0" := "DB_WTS_RegValveAnalogIO".Data.SR40_AO_RawOut[0];
    "AO_1" := "DB_WTS_RegValveAnalogIO".Data.SR40_AO_RawOut[1];
    "AO_2" := "DB_WTS_RegValveAnalogIO".Data.SR40_AO_RawOut[2];
END_IF;

"DB_WTS_SR40_ValveFeedback".DigitalStatus[0] := "SMART_DI_0";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[1] := "SMART_DI_1";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[2] := "SMART_DI_2";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[3] := "SMART_DI_3";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[4] := "SMART_DI_4";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[5] := "SMART_DI_5";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[6] := "SMART_DI_6";

"FB_WTS_SR40_ValveFeedback_DB"(
    DeviceHealthy := "SR40_IO_DeviceHealthy",
    DigitalStatus := "DB_WTS_SR40_ValveFeedback".DigitalStatus,
    SR40Ready => "DB_WTS_SR40_ValveFeedback".Data.SR40Ready,
    ValveOpenLimit => "DB_WTS_SR40_ValveFeedback".Data.ValveOpenLimit,
    ValveCloseLimit => "DB_WTS_SR40_ValveFeedback".Data.ValveCloseLimit,
    ValveState => "DB_WTS_SR40_ValveFeedback".Data.ValveState,
    ValveDataValid => "DB_WTS_SR40_ValveFeedback".Data.ValveDataValid);

"FB_WTS_SR40_ValveControl_DB"(
    Feedback := "DB_WTS_SR40_ValveFeedback".Data,
    IOData := "DB_WTS_SR40_ValveControl".Data);

"SMART_DO_0" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[0];
"SMART_DO_1" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[1];
"SMART_DO_2" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[2];
"SMART_DO_3" := ("SMART_DO_3" AND BYTE#16#C0) OR
    ("DB_WTS_SR40_ValveControl".Data.DigitalCommand[3] AND BYTE#16#3F);
```

使用前先重新生成最新版球阀反馈源中的 DB/FB（输入已为 `ARRAY[0..6] OF BYTE`，结果 DB 追加了 `DigitalStatus` 缓冲），再生成球阀控制源中的块，并创建/更新上述单实例 DB。不要把 FB 类型名直接当作实例 DB 调用，也不要在其他网络重复调用同一控制实例或覆盖其球阀输出位。`SR40_IO_DeviceHealthy` 必须来自实际通信/输入数据有效诊断，不能固定 TRUE。

此段保留原有“AO 无许可不更新”的行为，不代表模拟量安全停机；球阀控制与输出则始终执行，使禁用、到位及故障的零输出能写回。第四字节只改 bit0..5，不写 `SMART_DO_4/5`。现场失联时仍需要 SR40 本地撤销输出。

球阀动作前，在 `DB_WTS_SR40_ValveControl`.Data 中配置对应 `MoveTimeout[n]>T#0ms`。阀控数据中没有全局使能或单阀许可；撤权时由请求来源及现场仲裁逻辑清零命令。先令 `Command[n]=0` 至少一个扫描，再发 `1=开` 或 `2=关`；存在故障时需在原因消除、命令为 0 时给 `ResetFault[n]` 上升沿。不要在此循环调用段每扫描重写超时配置或命令。

T5..T7 已包含在上述 QW 写入段。使用前重新生成模拟量 UDT、数据 DB 和 FB/实例 DB，确认追加的 `SR40_AO_RawAt4mA/20mA`、`SR40_AO_RawOut` 字段存在，并检查上位机 DB 偏移。配置三路传输端点、给定 4..20 mA，且 `AOEnable`、`SR40_AO_Available` 有效后，三路许可才会成立。不要把 mA 浮点值直接转换成 WORD 当作模块原始值。

## 4. 联调验收

### 百分比给定与分区监控

重新生成最新版模拟量 UDT、DB、FB 和实例 DB。两个百分比字段追加在原字段之后，但仍应核对 TIA 实际 DB 布局、上位机偏移及下载后的参数；不要覆盖已有现场标定。OB1 原调用不变。T1（最新编号，输出 QW98）调试可在监控表修改：

```scl
"DB_WTS_RegValveAnalogIO".Data.AO_UsePercent[1] := TRUE;
"DB_WTS_RegValveAnalogIO".Data.AO_Command_pct[1] := 25.0;
```

这是调试参数示例，不应追加为 OB1 每扫描强制赋值。0/25/50/75/100% 分别换算为 4/8/12/16/20 mA，仍由原量程端点生成 INT 原始输出。模式为 FALSE 时使用旧 `AO_Command_mA` 或 `SR40_AO_Command_mA`；模式为 TRUE 时只使用百分比，不回写旧 mA 字段。超出 0..100% 的给定拒绝更新，不悄悄钳位。默认仍是 mA 模式，启用百分比模式前应先设好目标，避免默认 0% 意外改变输出。

反馈原本已由 `AI_RawIn` 转换为 `AI_Position_pct`，必须先配置每路 `AI_RawAt4mA/20mA` 并确认 `AI_Valid=TRUE`。目标百分比不等于实测阀位，更不等于流量百分比；当前假设阀门 4 mA=0%、20 mA=100%，反向或非线性执行器需另行确认。

分区只读汇总见 [RS485 工程量与设备归属](RS485分组采集_TIA_V20.md#6-工程量与设备归属)：例如 T1 目标/反馈位于 `DB_WTS_Engineering_DN25`.Data.RegValve[0].Command_pct / Position_pct。调试命令仍写原控制 DB，而不是汇总 DB。

当前 `AOEnable` 是七路共用总使能，本地四路和 SR40 三路各自整体校验许可。仅修改一路百分比不代表只使能一路；现场测试前确认其他输出均处于允许状态。撤销许可仍保留上次物理 AO，本次不新增未经确认的故障安全电流。

1. 首次测试时断开执行器或采用安全模拟负载，保持 `AOEnable=FALSE`。先确认 AI0..AI6 原始值随输入变化、每个输入只映射到对应阀号。
2. 逐通道施加 4、12、20 mA 标准信号，验证 AI 电流读数分别为 `4.00`、`12.00`、`20.00 mA`，反馈开度约为 `0%`、`50%`、`100%`；同时测试断线和超量程时 `AI_Valid=FALSE`。
3. 对 AO0..AO3 保持输出未接执行器，在线检查 4、12、20 mA 命令对应端点原始值。确认原始端点与模块量程匹配后，再逐个接入执行器；测试过程中不得同时使能四路。
4. `AO_UpdatePermit` 应只在总使能为 TRUE、四路命令都在 4–20 mA 且各自量程端点有效时为 TRUE。
5. 确认 SR40 通信变量区和数据映射前，`SR40_AO_Available` 必须保持 FALSE、`SR40_AO_UpdatePermit` 必须为 FALSE，SR40 不得更新 T5–T7 AO。通信接入后，分别验证给定传输、有效位、掉线撤销许可、SR40 确认状态及超时行为。

TIA 离线编译、在线 I/O 组态和带标准电流源/表计的验收通过后，才能冻结模块地址和通道标定值。
