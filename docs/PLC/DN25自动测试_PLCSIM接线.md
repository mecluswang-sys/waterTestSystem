# DN25 自动测试：隔离 PLCSIM 接线与验收

> 历史仿真记录，下面的专用夹具与块不能作为现行接线依据。当前实例、流程和离线验收见 [三线自动测试接入](三线低压重连切换.md)。

本文保留旧 DN25 仿真接线记录，以下步骤及脚本不适用于当前生产测量源。当前导入与验收见 [DN25 自动和手动测试迁移](DN25自动和手动测试迁移.md)。

## 1. 生成与扫描顺序

1. 在 TIA V20 建立隔离测试项目或离线副本；断开真实 PLC、驱动、远程 I/O 和生产 PC/HMI。使用空的仿真循环 OB，禁用副本中原有的硬件、通信、周期中断和执行器调用。仅复制块定义不能隔离仍在运行的生产逻辑。
2. 先具备工程量、SR40 阀控/反馈、调节阀模拟量的类型、DB 和 FC 定义（含 `FC_WTS_RegValveEngineering`），再在“外部源文件”依次添加并从源生成 [PC overview](WTS_PC_Overview_TIA20.scl)、[测量块](WTS_DN25_Measure_TIA20.scl)、[主状态机及实例](WTS_DN25_AutoTest_TIA20.scl)、[仿真 DB 和 FC](WTS_DN25_AutoSim_TIA20.scl)。已有同名块先离线核对版本，不覆盖生产工程。编译全部软件；实例非保持，从初始值装载到 PLCSIM。
3. 每扫先准备同一时基的注入快照和 overview 的同一有效目标组，再在**隔离仿真 OB1** 中执行 `"FC_WTS_DN25_AutoSim"();`。每扫一次，空闲、异常和归档等待期也调用。不再单独调用主 FB 或内部 Meter。
4. 只测主流程时不执行 overview FB；可在暂停的 PLCSIM 中由测试夹具一次预装 `DB_WTS_DN25_AutoSim_PC` 的 `HighPressureTarget/LowPressureTarget/HoldPressureTarget`（kgf/cm²）及非零 `DN25TargetVersion`，再恢复扫描。四项对适配器和 HMI 始终只读。需要测试真实 PC 提交时，另在**纯软件副本**中先调用这个专用 overview 实例，按[提交协议](PC总览_DN25三项目标接口.md)发布；不要再手工写它。overview 本身会写共享缓冲和命令 DB，另建实例并不能消除这些副作用；其任何命令都不能有执行器消费者。
5. Unified 仿真连接指向虚拟 CPU。三个按钮的“按下”事件各只执行一次：向各自完整 Bool 标签 `DB_WTS_DN25_AutoTest.Start`、`DB_WTS_DN25_AutoTest.Abort`、`DB_WTS_DN25_AutoTest.Confirm` 写 TRUE。释放事件留空，不切换、不周期写、不写整字节/结构、不在重连时补发。通信质量无效或无控制权时禁止发令。

**工程接口迁移**：替换主 FB 后更新同名实例 DB 和所有调用点。三个按钮已由输入迁为同名静态 Bool；删除旧调用的三个命名实参，只传 NowMs、Candidate、Field、Sensor、Boundary。确认实例非保持，尤其 Initialized 启动值为 FALSE；每个 CPU 启动后的首次调用必须经过初始化分支。刷新 HMI 符号连接，核对三个成员均可从 HMI 访问和写入。每扫无条件调用该实例一次；不要在 OB1 另行复制或清零按钮位。接口变更可能导致实例重初始化，应在设备停稳后按工程变更流程处理，不能沿用旧偏移或把仿真 FC 接入生产 OB1。

PLC 先分别读取三位，仅对读到 TRUE 的位写 FALSE；首扫只消费不执行。清零表示“已读”，不表示启动获准或记录已归档，以 RunID、State/SubStep、FirstFault 等判定结果。同一位在消费前重复写 TRUE 会合并，不是队列；两次独立请求应以该位已清零为界，不需要 HMI 写 FALSE。

## 2. 注入与监视

下表写入点均位于 `DB_WTS_DN25_AutoSim`。暂停后成组修改并单步，或让隔离回放器在 FC 之前按扫描提交；不要在自由运行中逐字段拼一组样本。

| 写入点 | 数据归属与判据 |
| --- | --- |
| `NowMs` | 回放器逐扫推进的 UDInt 毫秒，不是 FC 自带时钟。人工单步也要推进；不动会停住超时判据，一轮内禁止回退/回绕。样本 `Ms` 必须同源。 |
| `Candidate` | 注入经审核的三组压力上下限、频率范围、吹扫/步骤/建压时限和完整 Measure 配方。三个目标和版本由 FC 临时覆盖，不回写注入 DB；仅就绪接受 Start 时主 FB 锁存 `Recipe`。运行中提交新版不得改本轮。 |
| `Sensor[1..9]` | 1=FLOW25，2=温度21，3=选定控制压力，4～8=P4～P8，9=补偿流量。仅成功新采集才同步更新 Id/Seq/Ms/Value/Unit/Good；失败标坏，不给旧值换时间戳。 |
| `Boundary` | CapabilityOK、PathOK、EnvelopeOK、StableOK、StartConditionsOK、TrendHealthy 必须有对应证据；NoMakeup/MakeupRouteOK 按实际保压模式。CoilOn 是模拟输出命令状态，不是请求或阀芯位置；模拟的真实翻转要在相应命令步被观测到。S6Closed/S7Closed 由主 FB 用阀位重算。Setpoint/Feedback/FeedbackMeasured 按泵 Hz、T1/T2/T3 % 填写，无实测不可复制给定。见[窗口、采样与单位](DN25独立测量接线.md)。 |

监视 `DB_WTS_DN25_AutoTest` 的 `State/SubStep/WaitReason/Elapsed/Deadline`、`Request`、`RunID/Recipe`、`FirstFault/FailedStep/Result/SafeToRemove` 及内部 `Meter.Evidence`。Request 每扫先清零，观察入口脉冲用逐扫记录；输出步号可能已是下一步。不得从 Request 回接反馈、接物理 Q、Bench、阀控、泵、PID 或任何执行器。

## 3. Profile 与 PID 握手

| Profile（入口扫） | 请求语义；下一扫应注入什么 |
| --- | --- |
| 220 / 720 | 高 / 低压**频率工况**。此前 210 / 710 用锁存压力查获批大泵表并校验频限；记录 Pressure 和 FrequencyHz，不是启泵或切自动命令。未标定保持 CalibrationConfirmed=FALSE，不能为跑通而改真。仅按同一工况的实际受理回读 SetpointAccepted，换档清旧应答。 |
| 610 / 620 | 先在 S6/S7 均已关且切换许可成立时按低压目标卸载/调整；LowReconnectOK 证明压差等已满足重接条件。620 请求批准的重接通路与 T1 预置，等 S6/S7 实际开到位及 PathVerified，不是直接写开阀。 |
| 1110 | 按 HoldPressureTarget 和已批准 A/B 方法建立保压边界；HoldBoundaryReady 是完成回读，另须测量起点 Ready。 |
| 1310 / 1320 | 1310 撤气、请求断电并进入退出隔离准备；1315 独立处理隔离阀。1320 是泄放/吹扫通路准备，不是开气。1325 才请求线圈通电，1330 才请求气并从 AirCommand 实际成立计时。 |
| 1510 / 1610 / 1710 | 产品不合格 / 中止 / 故障退出，撤气，按该分支已批准矩阵分别核实，不擅自补吹。各自 /20 等 ExitMatrixComplete 且已撤气，/90 仍须独立核验取件与归档。 |

`PIDCorrect` 是纠偏请求而非锁定回读：220/720 受理后置位，在 310/810 维持；注入对应运行、源和工况的 `PIDActiveValidLocked`（有效控制并已锁定）及连续稳定窗 `StabilityWindowOK` 后才能离开。到 320/820 请求撤销，保持已经锁定的频率与调压给定，不把撤销解释成清零或再次寻优。基线和后续测量期以 `Boundary.SourceAndSetpointsUnchanged` 监视源、给定与反馈；漂移、解锁或换源不得沿用旧确认。下一工况重新握手。

## 4. Field 回读与取件证明

| Field 字段 | 置位依据（均由独立注入方提供） |
| --- | --- |
| RunToken | 每轮使用唯一非零令牌。配方 Measure.Approved、采样能力及未获批配置均保持 FALSE，不提供全绿初始值。 |
| SafetyOK、DevicesOK、Exclusive | 安全链、设备健康、唯一控制权的当扫回读。 |
| PumpRunning、StartPressureOK、HeaderOpenPermit | 大泵已运行、P4 读数有效、总管允许打开；本流程不启动泵。StartPressureOK 不判断 P4 压力大小。 |
| ValveValid/State/Busy/Fault[5..8] | S5～S8 各自回读；有效、无故障、非忙且 State=2/3 才是关/开到位，1 不作到位。吹扫出口条件是 S8 有效无故障且非关位，另核实实际通路。 |
| RegulatorPermit、RegulatorsInPosition、AdmitPressureOK、PathVerified | 允许调压、调压实际到位、允许进水压力、当前步完整通路已证实，分别注入。 |
| SwitchPermit、LowReconnectOK、HoldBoundaryReady | 分别是允许隔离切换、低压可重接、保压边界已完成；不能复制 Profile 值作确认。SetpointAccepted、PIDActiveValidLocked、StabilityWindowOK 见上节。 |
| ExitIsolationPermit、PurgePressureOK、DrainReady、AirPermit | 允许退出隔离、吹扫段压力合格、排放去向就绪、气源允许；吹扫期间连续监视适用条件。 |
| AirCommand | A1 气源命令回读；命令为零不是物理隔离证明。 |
| ExitMatrixComplete | 本分支退出动作及回读逐项完成，不代表已确认残压安全。 |
| FinalResidualVerified | 单独的逐段证据汇总，适用于正常和所有异常终态；不是 Meter.Ready、退出完成或计时到的别名。 |

**最终残压的注入规则**：每轮开始、转入退出分支或再次供能即清除证明。先证实关气并隔离，再确认本轮最后一次断电命令已实际成立（异常时已断电也要在该退出序列重新确认）。记录 RunID、退出分支、最终断电确认时刻及各通道此时的 Seq；不得用发出 `Request.Coil=2` 的时刻代替回读。

按批准的 `ReleaseSegments[]` 将每个可能困压段绑定到该段可观测的压力点、单位、残压限值、持续时间及最大采样间隔；例如 S6/S7 间取 P4，不能用 P3 或 S7 关限位代替。每段都须有**确认时刻之后**、本轮、序号新进、质量/量程有效且不过期的新读数。自该段首个合格新样本至末个新样本连续满足限值和时长；超限、间断或坏样本使该段窗口失效。一条低值缓存反复读、仅 PLC 时间经过、上轮或吹扫前数据均不算。所有段同时有有效证据且隔离持续才注入 TRUE；失证立即撤销。没有点位、时长、批准限值或无法逐段证明，就维持 FALSE。主 FB 信任这个布尔量，不会代做上述计算；不能把仿真注入当成现场安全功能。

## 5. 验收与线上边界

从仓库根分别运行 `node scripts/test_dn25_auto.cjs`（主块扫描行为）和 `node scripts/test_dn25_autosim.cjs`（接口与调用）。它们不编译 SCL，也不验证真实时序。PLCSIM 另存按钮事件和逐扫记录：首扫预置三位 TRUE 应全部清零且不动作；待机同扫 Start+Abort 应均清零且不启动；在许可不变且有效时再单按 Start 应启动。拒绝后只恢复许可不得重放，须重新按下；长按、释放或重连均不得产生新写入。

1. 默认值下按 Start 后仍在 0/10；三项仅提交不启动。批准的合成夹具下，单次 Start 锁存 RunID、三值与版本；再提交新版，本轮 Recipe 不变。
2. 在 220/720 分别记录频率请求、延迟受理、纠偏、稳定、冻结的扫描。断开有效阀位或注入拒绝应走故障而非继续测量；无更高优先级故障时单按 Abort，应清零并进入 16/10；另测有效产品失败分支。
3. 在 13/40 及各异常终态，用缺一段、旧 Seq 或时长不足的数据保持残压证明为假；SafeToRemove 必为假。终态归档前单按 Confirm 应清零但不返回就绪；归档后不应自行返回，仅在取件条件也成立时再次按下 Confirm 才回到 0/10。

## 6. 测试次数累计

`DB_WTS_DN25_TestCounter.StartedCount` 是 DN25 自动测试的累计**有效启动次数**，类型为 UDInt。主状态机在待机收到 Start 且全部启动条件通过时加 1；拒绝启动不计，开始后无论合格、不合格、中止或故障均只计 1 次。它不是完成数或合格数，也不是 `RunID` 或配方版本。达到 4294967295 后保持最大值，不回绕；未提供自动清零或 HMI 清零命令。

从更新后的主状态机外部源生成 `DB_WTS_DN25_TestCounter` 和主 FB，重新编译并更新主 FB 实例及调用点。此全局计数 DB 被所有调用该 FB 的实例共用；生产工程只能由实际 DN25 自动流程的单一实例写入，仿真必须使用独立的隔离项目或虚拟 CPU，不得连接生产 DB。HMI 可将该字段作为只读 UDInt 标签显示，PC 总览桥接和记录页尚未发布该计数。

如需断电保持，必须在目标 CPU 的 TIA 数据块保持属性中为 `StartedCount` 配置保持，并确认 CPU 保持存储资源及实际下载设置；源码没有保证保持。先在隔离 PLCSIM 验证正常重启、断电恢复及下载行为：一次被接受的 Start 加 1，拒绝的 Start 不加，运行中和终态连续扫描不加，中止或故障不再次加。重新生成数据块、初始化下载、CPU 复位或更换设备可能清除保持值，现场变更前记录并核对计数；如需清零或迁移，须由授权人员在设备停稳后按批准流程处理，并记录操作。

当前适配器使用配方版本作为 RunToken；同一版本再次启动会被拒绝，需先产生新令牌。计数功能不改变该约束，也不自动下发配方或启动设备。

生产 OB1 不添加本 FC，不下载这些测试 DB、不复用仿真 HMI 连接、不 Force 工艺许可。线上仍需独立完成工程审批、唯一控制权/输出仲裁、真实反馈与证据生成、故障退出和安全验收；本接线不是上线步骤。
