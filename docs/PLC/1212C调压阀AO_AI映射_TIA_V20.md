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
| `Data.AOEnable` | - | 兼容保留；当前不参与输出判断，不可用于隔离执行器 |
| `Data.ValveGroup` | 0..6 | T1..T7 管路归属：`0=总路、1=DN25、2=DN50、3=DN100` |
| `Data.AO_Command_mA` | 0..6 | 七路调压阀的统一命令电流，合法范围 4..20 mA |
| `Data.AO_RawAt4mA/20mA` | 0..6 | 七路 AO 的原始值端点；0..3 为本地端点，4..6 为 SR40 传输端点 |
| `Data.AO_RawOut` | 0..6 | 七路换算结果；0..3 写 1212C 本地 AO，4..6 写 SR40 PROFINET AO 字 |
| `Data.AO_Valid` | 0..6 | 本路给定在范围内、20 mA 端点大于 4 mA 端点；不代表通信成功 |
| `Data.Local_AO_UpdatePermit` | - | 本地 T0..T3 四路全部有效 |
| `Data.AO_AllUpdatePermit` | - | 七路全部有效；通常用于总体诊断，不强制同时更新两类物理通道 |
| `Data.SR40_AO_UpdatePermit` | - | 三路均有效时为 TRUE，仅用于诊断，不控制输出 |
| `Data.AO_UsePercent` | 0..6 | 最新 T0..T6 各通道百分比给定模式；默认 FALSE，兼容原 mA 给定 |
| `Data.AO_Command_pct` | 0..6 | 百分比模式下的目标开度，REAL，合法范围 0..100%；内部转换为 4..20 mA 后使用原量程校验 |
| `Data.AI_RawIn` | 0..6 | 从 AI 模块符号标签采集的原始整数，分别对应阀 1..7 |
| `Data.AI_RawAt4mA/20mA` | 0..6 | 每路 AI 的原始量程端点；需与模块组态和在线实测一致 |
| `Data.AI_Current_mA` | 0..6 | 反馈电流换算值 |
| `Data.AI_Position_pct` | 0..6 | 以 4 mA=0%、20 mA=100% 计算的反馈开度 |
| `Data.AI_Valid` | 0..6 | 原始量程有效且标定端点合法时为 TRUE；越界/断线按 FALSE 处理 |
| `Data.SR40_AO_Available` | - | 兼容保留；当前不参与换算，也不是设备在线证明 |

AO 的线性换算为：

```text
Raw = RawAt4mA + (Command_mA - 4.0) * (RawAt20mA - RawAt4mA) / 16.0
```

AI 电流换算为：

```text
Current_mA = 4.0 + (RawIn - RawAt4mA) * 16.0 / (RawAt20mA - RawAt4mA)
Position_pct = (RawIn - RawAt4mA) * 100.0 / (RawAt20mA - RawAt4mA)
```

各平台 AO 端点必须区分：T0..T3 为 S7-1200 本地 AO，4 mA=`0`、20 mA=`27648`；T4..T6 为 SR40 SMART-200 PROFINET AO，4 mA=`5530`、20 mA=`27648`。每路 AI 端点仍需按模块实际输入配置单独填写，不能直接借用输出端点。

当前源码七路 AI 和 AO 初值均为 `0..27648`，与上段列出的 SR40 AO 端点不同。`Valid` 只检查数值，不验证现场标定；实际端点需按通道核对，本次不更改。

## 3. 周期调用与物理 I/O 接入

1. 在周期 OB 每扫描调用一次 `FB_WTS_RegValveAnalogIO`，传入 `IOData := "DB_WTS_RegValveAnalogIO".Data`。
2. 只在本路 `Data.AO_Valid[i]=TRUE` 时写对应输出字；无效时不写该字，其他通道独立更新。
3. 将实际 `AI0..AI6` 原始输入标签分别复制到 `Data.AI_RawIn[0..6]`，然后监控换算的 mA、开度和 `AI_Valid`。
4. `AO_RawAt4mA/20mA`、`AI_RawAt4mA/20mA` 按通道填入已确认的模块原始值端点。项目历史反馈备份曾对阀 1–3 使用 `1050..26648` 的行程校准值；该值不能与电流原始端点混用，需确认它代表现场行程端点还是模块电流端点。
5. 不要将 AI 反馈值直接反馈成 AO 命令，也不要把 `AO_Command_mA` 当作实际开度反馈。控制策略、联锁和 PID 应在单独的已评审块中处理。
6. 调压阀 5–7 的给定同样逐路写入 1212C 的 PROFINET 输出映像；远端是否收到、实际电流及通信故障替代值需另行验证。

2026-11-12 最新变量表已确认以下七路地址及 INT 类型；最新编号 T0..T3 为本地输出，T4..T6 为 SR40 PROFINET 下发输出。QW70 不在本次七路控制范围内，不写入。

| 换算结果 | PLC 标签 | 类型 | 1212C 地址 | 最新编号（旧设计编号） |
| --- | --- | --- | --- | --- |
| `Data.AO_RawOut[0]` | `AO_Raw_0` | INT | `%QW96` | T0（旧 T1） |
| `Data.AO_RawOut[1]` | `AO_Raw_1` | INT | `%QW98` | T1（旧 T2） |
| `Data.AO_RawOut[2]` | `AO_Raw_2` | INT | `%QW100` | T2（旧 T3） |
| `Data.AO_RawOut[3]` | `AO_Raw_3` | INT | `%QW102` | T3（旧 T4） |
| `Data.AO_RawOut[4]` | `AO_0` | INT | `%QW64` | T4（旧 T5） |
| `Data.AO_RawOut[5]` | `AO_1` | INT | `%QW66` | T5（旧 T6） |
| `Data.AO_RawOut[6]` | `AO_2` | INT | `%QW68` | T6（旧 T7） |

FB 结果与七路标签均为 INT。无效时不覆盖本路输出映像，不代表停机、安全开度或执行器已停止。

## 4. 联调验收

### 百分比给定与分区监控

重新生成最新版模拟量 UDT、DB、FB 和实例 DB。两个百分比字段追加在原字段之后，但仍应核对 TIA 实际 DB 布局、上位机偏移及下载后的参数；不要覆盖已有现场标定。OB1 原调用不变。T1（最新编号，输出 QW98）调试可在监控表修改：

```scl
"DB_WTS_RegValveAnalogIO".Data.AO_UsePercent[1] := TRUE;
"DB_WTS_RegValveAnalogIO".Data.AO_Command_pct[1] := 25.0;
```

这是调试参数示例，不应追加为 OB1 每扫描强制赋值。0/25/50/75/100% 分别换算为 4/8/12/16/20 mA，仍由原量程端点生成 INT 原始输出。模式为 FALSE 时统一使用 `AO_Command_mA[0..6]`；模式为 TRUE 时只使用百分比，不回写 mA 字段。超出 0..100% 的给定拒绝更新，不悄悄钳位。默认仍是 mA 模式，启用百分比模式前应先设好目标，避免默认 0% 意外改变输出。

反馈原本已由 `AI_RawIn` 转换为 `AI_Position_pct`，必须先配置每路 `AI_RawAt4mA/20mA` 并确认 `AI_Valid=TRUE`。目标百分比不等于实测阀位，更不等于流量百分比；当前假设阀门 4 mA=0%、20 mA=100%，反向或非线性执行器需另行确认。

分区只读汇总见 [RS485 工程量与设备归属](RS485分组采集_TIA_V20.md#6-工程量与设备归属)：例如 T1 目标/反馈位于 `DB_WTS_Engineering`.Branch[1].RegValve[0].Command_pct / Position_pct。调试命令仍写原控制 DB，而不是汇总 DB。

1. 首次测试采用隔离的模拟负载；`AOEnable=FALSE` 不阻止输出。先确认每个反馈只映射到对应阀号。
2. 逐通道施加 4、12、20 mA 标准信号，验证 AI 电流读数分别为 `4.00`、`12.00`、`20.00 mA`，反馈开度约为 `0%`、`50%`、`100%`；同时测试断线和超量程时 `AI_Valid=FALSE`。
3. 离线给一路超范围给定，同时改变相邻通道的合法给定：前者应无效且输出字不变，后者应独立更新。恢复合法值后该路应恢复更新。
4. 将一路 AI 两端点设为相等或输入设为越界，确认该路 `AI_Valid=FALSE`，相邻通道不受影响。通信掉线策略另按实际模块组态验收。

TIA 离线编译、在线 I/O 组态和带标准电流源/表计的验收通过后，才能冻结模块地址和通道标定值。

## OB1 调用示例

完整七路映射见 [OB1调用代码.txt](OB1调用代码.txt)。以索引 4 为例：

```scl
"FB_WTS_RegValveAnalogIO_DB"(
   IOData := "DB_WTS_RegValveAnalogIO".Data);

 IF "DB_WTS_RegValveAnalogIO".Data.AO_Valid[4] THEN
    "AO_0" := "DB_WTS_RegValveAnalogIO".Data.AO_RawOut[4];
 END_IF;

"DB_WTS_SR40_ValveFeedback".DigitalStatus[0] := "SMART_DI_0";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[1] := "SMART_DI_1";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[2] := "SMART_DI_2";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[3] := "SMART_DI_5";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[4] := "SMART_DI_6";
```
