# DN25 HMI 按 PC 总览绘制

## 1. 画面范围

本稿以当前 PC 总览的 DN25 支路为唯一画面参照，不沿用旧 HMI 画面。目标设备为 DN25 夹装台 WinCC Unified 面板；本文件是 TIA 手工组态稿，不是已经生成的 HMI 画面或可导入项目。

在 PC 总览的 DN25 支路之前增加总管 P3 压力，逻辑顺序如下：

```text
入口 → P3（总管） → S6 → P4 → S7 → A1 → P5 → T2 → 温度21 → 流量25
     → P6 → P7 → DN25夹装台 → P8 → T3 → S8 → 出口
```

A1 是 DN25 气路电磁阀，不是夹装台输出电磁阀；前者对应 SR40 `Q16.2`，后者对应 `Q17.4`，现场传输和线圈动作方式均须核对。画面不绘制旧的方框管道编号。

## 2. 画面布局

面板实际画布分辨率和缩放方式以 TIA 设备属性为准；不要把 PC 总览尺寸直接当作面板分辨率。建议先在实际画布中按下表比例划分，再根据现场可读性调整，不改变设备顺序。

| 区域 | 建议画布范围 | 内容 |
| --- | --- | --- |
| 顶栏 | 高度约 10% | `DN25`、PLC 通信状态、控制来源、报警入口 |
| 管线区 | 高度约 55% | 总管 P3 和 14 个 DN25 设备图元；空间不足时可按预览图折返或使用画面平移，不压缩文字 |
| 下方左侧 | 管线区下方，约占下方区域宽度 50% | 当前选中设备的名称、状态及横向排列的操作按钮或开度输入 |
| 下方右侧 | 管线区下方，约占下方区域宽度 50% | 自动测试固定区：步骤、等待原因、结果、故障码、取件许可及三个按钮 |
| 底栏 | 高度约 10% | 请求结果、活动故障与数据更新时间 |

管线区按从左到右等间距排列，设备标识在图元上方，实时值及单位在图元下方。各元素使用独立 HMI 对象，不将整张 PC 截图作为交互画面。页面不适合单屏完整展示时，可用相邻画面或容器平移，保证顺序与可读性。

预览按 1024×600 横屏作为参考尺寸：管线下方左侧为设备详情，右侧为自动测试；窄屏改为上下排列。实际面板的可用画布须在 TIA 设备属性中核对。

## 3. 对象和显示绑定

手动测试区连接 `DB_WTS_DN25_ManualHMI`，按钮、报码和结果显示见 [三线手动测试 HMI 接入](三线手动测试HMI接入.md)；它与下文单设备命令及普通自动测试区使用不同接口。

以下 `E` 代表 `"DB_WTS_Engineering".Branch[1]`，不应新建同名 PLC 变量。通过 TIA 符号选择器绑定，实际 DB 及数据类型以当前工程为准。

P3 是总管压力，不能绑定 DN25 分区的 `Pressure[3]`（该字段对应 P6）。P3 只读绑定 `"DB_WTS_Engineering".Pressure[3].Pressure_kgf_cm2` 及同一结构的 `.Valid`、`.ErrorCode`，单位 `kgf/cm²`。

| 顺序 | PC 总览对象 | 建议 HMI 名称 | 只读显示来源 |
| --- | --- | --- | --- |
| 1 | S6 | `DN25_S6` | `DB_WTS_SR40_ValveFeedback.Data.ValveState[6] / ValveDataValid[6]`；`DB_WTS_HMI_DN25.ValveBusy[1]`、`ValveFaultCode[1]` |
| 2 | P4 | `DN25_P4` | `DB_WTS_Engineering.Branch[1].Pressure[1].Pressure_kgf_cm2/Valid/ErrorCode` |
| 3 | S7 | `DN25_S7` | `DB_WTS_SR40_ValveFeedback.Data.ValveState[7] / ValveDataValid[7]`；`DB_WTS_HMI_DN25.ValveBusy[2]`、`ValveFaultCode[2]` |
| 4 | A1 气路阀 | `DN25_A1` | `DB_WTS_HMI_DN25.AirCommand`，仅表示输出命令 |
| 5 | P5 | `DN25_P5` | `DB_WTS_Engineering.Branch[1].Pressure[2].Pressure_kgf_cm2/Valid/ErrorCode` |
| 6 | T2 | `DN25_T2` | `DB_WTS_Engineering.Branch[1].RegValve[0].Command_pct/CommandValid/Position_pct/PositionValid` |
| 7 | 温度21 | `DN25_TEMP21` | `DB_WTS_Engineering.Branch[1].Temperature.Temperature_C/Valid/ErrorCode` |
| 8 | 流量25 | `DN25_FLOW25` | `DB_WTS_Engineering.Branch[1].Flow.Flow_m3h/Valid/ErrorCode` |
| 9 | P6 | `DN25_P6` | `DB_WTS_Engineering.Branch[1].Pressure[3].Pressure_kgf_cm2/Valid/ErrorCode` |
| 10 | P7 | `DN25_P7` | `DB_WTS_Engineering.Branch[1].Pressure[4].Pressure_kgf_cm2/Valid/ErrorCode` |
| 11 | DN25夹装台 | `DN25_BENCH` | `DB_WTS_HMI_DN25.OutputCommand`，仅表示输出命令，不是阀位反馈 |
| 12 | P8 | `DN25_P8` | `DB_WTS_Engineering.Branch[1].Pressure[5].Pressure_kgf_cm2/Valid/ErrorCode` |
| 13 | T3 | `DN25_T3` | `DB_WTS_Engineering.Branch[1].RegValve[1].Command_pct/CommandValid/Position_pct/PositionValid` |
| 14 | S8 | `DN25_S8` | `DB_WTS_SR40_ValveFeedback.Data.ValveState[8] / ValveDataValid[8]`；`DB_WTS_HMI_DN25.ValveBusy[3]`、`ValveFaultCode[3]` |

T2/T3 使用 PC 总览的显示编号，分别对应 `AO_Command_pct[1]`、`[2]`；工程中的 T0/T1 等历史命名可能不同，下载前按实际 PLC 标签和接线核对。压力显示 `kgf/cm²`，温度显示 `°C`，流量显示 `m³/h`，调压阀显示 `%`。

压力、温度和流量的 `.Valid=FALSE` 或 HMI 通信质量无效时显示 `--`，不能把占位零值显示为正常测量。`Valid` 在 RS485 发起轮询时可能短暂变 FALSE；现有工程量最大新鲜度是 30 秒，实际采样周期另行测量。调压阀设定与反馈分开显示，各自使用有效位。

球阀状态：`0=无效`、`1=未到位`、`2=已关闭`、`3=已打开`、`4=限位冲突`。状态 1 不等于动作中；动作中使用对应 `Busy`。A1 与夹装台当前只提供命令状态，没有已确认的实测阀位，不得标成实际到位。

## 4. 操作区

| 选中对象 | 建议操作 | 现有接口状态 |
| --- | --- | --- |
| S6/S7/S8 | 打开、关闭、停止、故障复位 | 精简接口使用单个 `Command` 值；尚未完成实际 OB1 接入及 PC/HMI 仲裁 |
| T2/T3 | 0～100% 开度输入、应用 | 精简接口使用 `Setpoint_pct` 及命令 13/14 |
| A1 | 打开、关闭 | 精简接口命令 17/18；仅表示输出命令 |
| DN25夹装台 | 打开、关闭 | 精简接口命令 15/16；仅表示输出命令 |
| P3～P8、温度21、流量25 | 只读 | 显示数值、单位和有效性；P3 来源于总管 DB |

PC 总览使用独立请求区，不应让 HMI 直接复用 PC 的请求序号或直接写 `AirCommand[1]`、`OutputCommand`、物理 Q。PC 与 HMI 的命令所有权及切换行为尚未完成；实现并验收统一仲裁前，HMI 控制按钮应禁用，只做显示联调。

S6/S7/S8、T2/T3、A1 和夹装台的请求字段、操作码及联调步骤见 [DN25 HMI 精简命令](DN25_HMI精简命令.md)。其中 `ResultCode=0` 只表示 PLC 接受请求，不代表执行器已到位。A1 和夹装台须确认物理点、动作极性与反馈后才能带载操作。

### 自动测试面板

符号根为非保持实例 DB `DB_WTS_DN25_AutoTest`。下表字段均相对此根，不指定绝对地址。只有三个按钮是输入，其他字段只读，不复用手动 `Command` 邮箱。

| 画面项 | 相对字段 | 组态要求 |
| --- | --- | --- |
| 启动、中止、确认 | `Start`、`Abort`、`Confirm` | 三个独立瞬时按钮，各自产生一次上升沿并复位，不锁存，不因长按重复。确认不是启动、故障复位或取件许可；中止不是急停。 |
| 当前步骤 | `State`、`SubStep`、`WaitReason` | 生产画面仅显示 `WaitReason` 的中文文本；原始 State/SubStep 放维护页。 |
| 等待原因 | `WaitReason` (INT) | 通过 HMI 文本列表显示中文，如 515=等待第一只隔离阀关闭；完整映射见 [HMI 自动测试中文码表](HMI自动测试中文码表.md)。 |
| 故障码 | `FirstFault` (INT) | 通过 HMI 文本列表显示中文原因，不向操作员显示裸数字；完整映射见 [HMI 自动测试中文码表](HMI自动测试中文码表.md)。 |
| 失败步骤 | `FailedStep` (INT) | 与 `WaitReason` 复用同一步骤文本列表。 |
| 测试结果 | `Result` (0..4) | 固定文本列表：0 未完成、1 合格、2 不合格、3 已中止、4 系统故障。未知码不显示合格。 |
| 取件许可 | `SafeToRemove` | 只有当前通信质量有效且 PLC 明确为 TRUE 才能显示允许。断线、陈旧或无效一律不放行；结果、确认按钮及仿真均不能授予许可。 |

自动区用固定文字、输出域、文本列表及三个标准按钮。PC 提交高压、低压目标和泄漏限值；运行号、用时、失败步和测量证据保留在 PLC，供诊断与记录。离线预览显示 `--`，按钮禁用。普通自动按钮按下时只向对应 Bool 请求写一次 `TRUE`，释放事件留空，由 PLC 消费并清零。未取得控制权或通信质量无效时不发令；不周期写入或在重连后补写。普通自动流程见 [三线自动测试接入](三线低压重连切换.md)；寿命按钮的 `Command` 接法见 [DN25 寿命接入](DN25寿命测试接入.md)。

## 5. TIA 组态与验收

1. 在项目视图确认 DN25 面板订货号、Runtime 版本、画布分辨率和 PLC 连接；为新画面建立独立名称，暂不下载。
2. 依据第 3 节创建只读 PLC 符号变量，先绘制 P3 和 14 个 DN25 设备及管线，逐项配置名称、单位、颜色和无效状态。球阀及调压阀图元可参考 `PLC-HMI` 中现有 SVG，但是否可直接导入应以 Unified 版本支持情况为准。可先查看 [DN25 画面预览](DN25_HMI_预览.html)，该预览未连接 PLC。
3. 建立选中设备详情及按钮布局；没有完成接口和仲裁的按钮保持禁用。不要设置打开画面或重连时自动发送动作。
4. 先离线或断开执行器核对每个变量、无效值和目标设备，确认 A1 与夹装台命令互不混淆；再验证请求/应答、权限切换及断线状态。
5. 确认气动/液压安全措施、SR40 传输位、实际输出极性和控制所有权后，由现场工程师逐点进行带载联调。

本稿未创建 HMI 画面、TIA 工程或下载 PLC；实际点位和面板运行效果需在工程中验证。
