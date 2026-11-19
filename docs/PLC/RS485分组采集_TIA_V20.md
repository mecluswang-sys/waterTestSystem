# RS485 分组采集（TIA Portal V20）

## 1. 范围和分组

本包实现 S7-1200 + CB 1241 RS485 的单主站轮询。一个 `MB_MASTER` 事务完成后才发起下一个设备请求，避免同一串口并发访问。设备映射共 24 个 Modbus 从站：18 个压力表、3 个温度计和 3 个流量计，现均纳入轮询：

| 数据块 | 压力表从站 | 温度计从站 | 流量计从站 |
| --- | --- | ---: | ---: |
| 总路 `DB_WTS_RS485_Total` | 1、2、3 | - | - |
| DN25 `DB_WTS_RS485_DN25` | 4、5、6、7、8 | 21 | 25 |
| DN50 `DB_WTS_RS485_DN50` | 9、10、11、12、13 | 22 | 26 |
| DN100 `DB_WTS_RS485_DN100` | 14、15、16、17、18 | 23 | 27 |

总路压力表站号 1、2、3 均参与轮询，其中 2 号为小表，1、3 号为高精度大表。`DB_WTS_RS485_Total`.Pressure[1..3] 分别对应从站 1..3。调度器按仪表类型分组：Job 1..17 读全部高精度大表，Job 18 读小表 P2，Job 19..21 读温度计，Job 22..24 读流量计。完成 Job 24 后回到 Job 1。

`DB_WTS_RS485_GroupPolling` 按仪表类型轮询：先大表压力、再小表压力及温度、最后流量。数据仍按物理分组保存在对应组 DB 的 `Raw[0..23]`，Job 顺序不改变 DB 归属。`PollOk` 只在最近一次事务成功后为 TRUE；事务发起时先清 FALSE，通讯失败后不会把旧数据继续标记为有效。

`CurrentJob` 与从站固定顺序：`Job 1 -> 压力站1`；`Job 2..17 -> 压力站3..18`；`Job 18 -> 小表压力站2`；`Job 19..21 -> 温度站21..23`；`Job 22..24 -> 流量站25..27`。因此压力表按类型集中读取，但工程数据仍写回各自原始分组 DB。

## 2. 采用的寄存器协议

串口参数：9600 bit/s、8 数据位、无校验、1 停止位；响应超时 1000 ms。CB 1241 系统常量 `"Local~CB_1241_(RS485)"` 只接到 `MB_COMM_LOAD.PORT`，用于初始化端口。当前 `MB_MASTER_DB` 的接口没有 `PORT` 输入，调用时不要传该参数；须先由 `MB_COMM_LOAD` 完成端口初始化，再启动轮询 FB。

当前调度器统一使用 `MODE := 0`，即 `MB_MASTER` 的功能码 03（读保持寄存器）。这是基于设备提供的 `01 03 ...` 示例报文；设备手册同时列有 03/04，但尚无证据表明现场应使用功能码 04。

| 设备 | Modbus 起址 | 字数 | 说明 |
| --- | ---: | ---: | --- |
| 高精度大表压力表 | 设备寄存器 `0x0000`，MB_MASTER 地址 `40001` | 17 | 从站 ID 1、3–18；按既有大表缓冲结构读取，原样保存至 `Raw[0..16]` |
| 小表压力表 ID 2 | 设备寄存器 `0x0000`，MB_MASTER 地址 `40001` | 7 | 总路 `DB_WTS_RS485_Total`.Pressure[2]；读取寄存器 `0x0000..0x0006`，保存至 `Raw[0..6]` |
| 温度计 ID 21–23 | 设备寄存器 `0x0000`，MB_MASTER 地址 `40001` | 7 | 读取寄存器 `0x0000..0x0006`，单位码/小数位/有符号整数测量值分别在 `Raw[2]`、`Raw[3]`、`Raw[4]` |
| 流量计 ID 25–27 | 设备寄存器 90（`0x005A`），MB_MASTER 地址 `40091` | 18 | 对应流量计寄存器 90–107 |

小表设备的默认测量寄存器为 `0x0004`，前置字段 `0x0002` 为单位码、`0x0003` 为小数位。温度站和小表压力站 2 从 `0x0000` 起读 7 WORD，覆盖 `0x0000..0x0006`，读取长度避开更高的未实现寄存器；完整返回数据保存至 `Raw[0..6]`。高精度大表压力站 1、3–18 按既有 17 WORD 格式读取。若小表要使用浮点测量值，`0x0016..0x0017` 必须作为独立的 2 WORD 请求读取，不得与低地址段合并成 24 WORD 请求。

`16#8383` 表示从站返回 Modbus 异常码 `02`（Illegal Data Address），即请求范围内有从站不支持的地址；小表读取长度过大时可能触发。温度站和小表站 2 请求使用 `DATA_ADDR=40001`、`DATA_LEN=7`。大表压力站 1、3–18 使用 `40001`、17 WORD；流量计仍按文档示例使用 `40091`、18 WORD。

## 3. TIA 导入与连接

1. 在 TIA Portal V20 的外部源中导入 `WTS_RS485_GroupPolling_TIA20.scl`，生成 UDT、DB、FB，并检查编译错误。数据 DB 使用非优化访问；不要更改 `Raw` 数组长度和四组字段布局。
  本次把 `Job` 初值设为 1；下载 FB 时确认其单实例 DB 也应用新的起始值，在线监控 `CurrentJob` 应从 1 开始。压力完成后 Job18 应为小表 P2，Job19..21 为温度，Job22..24 为流量。不要复位整台 PLC 或其他实例 DB 来达到此目的。
2. 在周期 OB（建议 10 ms 或 20 ms）每个扫描周期都先调用 `FB_WTS_RS485_GroupPolling` 的单个实例，再调用现有 `MB_MASTER_DB` 实例。FB 不再依赖 `Clock_10Hz`：状态 0 发现 `MasterBusy=FALSE` 后立即发出一扫描 `Req`，事务完成后推进 Job 并在空闲时启动下一笔。必须保持 FB 在前、`MB_MASTER_DB` 在后的调用顺序，使 FB 本扫描产生的 `Req` 脉冲能被主站指令看到；不要再创建第二个 MB_MASTER 实例。
3. 将 `MasterBusy`、`MasterDone`、`MasterError`、`MasterStatus` 接至现有 `MB_MASTER_DB` 实例的对应输出。`WTS_RS485_GroupPolling_TIA20.scl` 文件末尾有可粘贴到现有 `Main/OB1` 的调用示例；FB 实例名、OB 临时变量名和时钟符号按项目实际情况调整，不要在已有工程中重复创建 `Main`。
4. 把 FB 输出接到该 `MB_MASTER` 实例：`Req -> REQ`、`MbAddr -> MB_ADDR`、`Mode -> MODE`、`DataAddr -> DATA_ADDR`、`DataLen -> DATA_LEN`。
5. `MB_MASTER.DATA_PTR` 始终指向 `DB_WTS_RS485_Scratch.RxWords`。建议在 TIA 中从引脚选择该静态 DB 数组，确认生成的 ANY 指针覆盖至少 48 字节；不要指向 TEMP/LTEMP 局部变量。
6. 确认 `MB_COMM_LOAD` 的初始化完成后才允许 FB 启动。`PORT` 使用 `"Local~CB_1241_(RS485)"`，`BAUD=9600`、`PARITY=0`、`RESP_TO=1000 ms`，其余流控参数按 CB 1241 接线配置。

调用与连接示意：

```text
FB_WTS_RS485_GroupPolling (每个 PLC 扫描周期调用一次，无需时钟输入)
  Req          -> MB_MASTER.REQ
  MbAddr       -> MB_MASTER.MB_ADDR
  Mode         -> MB_MASTER.MODE
  DataAddr     -> MB_MASTER.DATA_ADDR
  DataLen      -> MB_MASTER.DATA_LEN
  MB_MASTER.DONE   -> MasterDone
  MB_MASTER.BUSY   -> MasterBusy
  MB_MASTER.ERROR  -> MasterError
  MB_MASTER.STATUS -> MasterStatus
  MB_MASTER.DATA_PTR -> DB_WTS_RS485_Scratch.RxWords
```

## 4. 在线验收

1. 先保持执行器处于断开或安全模拟状态，监控 `CurrentJob`、`MbAddr`、`DataAddr`、`DataLen`、`MasterBusy` 和 `Req`。任务顺序应为压力站 1、3–18（17 WORD），压力站 2（7 WORD），温度站 21–23（各 7 WORD），流量站 25–27（各 18 WORD）；确认从站地址和 Job 对应关系正确，且无并发 REQ。
2. 用串口诊断仪或 MB_MASTER 状态确认 9600/8N1、功能码 03、各从站应答地址、字数和 CRC 正常。下一笔请求应在上一笔 `DONE/ERROR` 处理、主站空闲后的 PLC 扫描中启动，不再等待 `Clock_10Hz` 上升沿；温度站和小表站 2 请求 `40001`、7 WORD，大表压力站请求 `40001`、17 WORD，流量表请求 `40091`、18 WORD。
3. 在线监控小表及温度站 `Raw[2]`（单位码）、`Raw[3]`（小数位）、`Raw[4]`（有符号测量值）；按单位码和小数位换算工程值。大表压力数据仍按既有 17 WORD 布局解析。不要把小表原始整数当作 REAL，也不要在未核实单位前接入 PID。
4. 分别断开一个从站，确认对应设备 `PollOk=FALSE`、`LastStatus` 更新，其他从站仍按队列继续轮询；恢复后该设备应重新置 `PollOk=TRUE`。
5. 至少连续运行 30 分钟，检查从站轮询周期、错误计数及所有数据随输入变化。现场验收后再确定刷新周期和错误重试策略。

## 5. 已知边界

- 采集 SCL 保持只负责串行读取及原始数据分组；工程量转换由第 6 节独立处理源完成，不修改原采集 DB 布局，也不增加 PID 联锁。
- 小表当前选用默认整数测量格式（寄存器 `0x0004`）；功能码 03/04 和单位码仍需现场确认。浮点格式寄存器 `0x0016..17` 未纳入当前轮询。
- TIA Portal/CB 1241 和现场设备不在本仓库的离线验证环境内。导入后必须在 TIA 编译并对实际站号逐台在线验收。

## 6. 工程量与设备归属

2026-11-12 用户确认仍按总路、DN25、DN50、DN100 分组，本次只处理 PLC，不修改上位机。新增 [WTS_EngineeringData_TIA20.scl](WTS_EngineeringData_TIA20.scl)，原始寄存器继续保留在 `DB_WTS_RS485_*`；只读工程量输出在独立的 `DB_WTS_Engineering_*`。球阀只有离散到位状态，不伪造连续开度。

### 6.1 分区数据表

| 分区 DB | 压力 `Pressure` | 温度 / 流量 | 调压阀 `RegValve`（最新 T 编号） | 球阀 `BallValve` |
| --- | --- | --- | --- | --- |
| `DB_WTS_Engineering_Total` | `[1..3]` 对应站 1..3（P2 小表，P1/P3 大表；Job 顺序不影响 DB 索引） | 无 | 单个结构，对应 T0 | `[1..5]` 对应 S1..S5 |
| `DB_WTS_Engineering_DN25`.Data | `[1..5]` 对应站 4..8 | 站 21 / 25 | `[0..1]` 对应 T1/T2 | `[1..3]` 对应 S6..S8 |
| `DB_WTS_Engineering_DN50`.Data | `[1..5]` 对应站 9..13 | 站 22 / 26 | `[0..1]` 对应 T3/T4 | `[1..3]` 对应 S9..S11 |
| `DB_WTS_Engineering_DN100`.Data | `[1..5]` 对应站 14..18 | 站 23 / 27 | `[0..1]` 对应 T5/T6 | `[1..4]` 对应 S12..S15 |

三个支路共用结构，`BallValveCount` 标明有效槽位数；DN25/DN50 的第四槽固定无效。设备归属按已有点表固化，没有把总路设备重复归入各 DN 分区。没有足够依据给五个压力测点添加“阀前/阀后”等名称，因此保持站号顺序，不猜测具体安装位置。旧资料 T1..T7 与最新 T0..T6 是相同通道的不同编号。

### 6.2 工程量与有效性

| 数据字段 | 含义及单位 |
| --- | --- |
| `Pressure[n].Pressure_kgf_cm2` | 压力，kgf/cm²；仪表已使用此单位，不再进行单位换算 |
| `Temperature.Temperature_C` | 摄氏温度，允许负温度 |
| `Flow.Flow_m3h` | 体积流量，m3/h；质量单位不转换为体积单位 |
| `Flow.ForwardTotal/ReverseTotal/NetTotal` | 表内正向/反向/总累积浮点值；保留仪表累计单位，不假定单位码105决定累计单位 |
| `Flow.Velocity_ms / Flow_pct` | 流速 m/s / 仪表流量百分比，不是阀门开度 |
| `Flow.EmptyPipe_pct / EmptyPipeAlarm / ExcitationAlarm` | 空管百分比、空管与励磁报警 |
| 传感器 `NativeValue / UnitCode` | 当前仪表单位下的测量值及原始单位码，用于诊断 |
| 传感器 `Valid / ErrorCode` | 有效标志及错误码；任何工程量使用前必须检查 Valid |
| `RegValve.Command_pct / CommandValid` | 目标开度百分比及本组 AO 更新许可，不代表实际已输出或已到位 |
| `RegValve.Position_pct / PositionValid` | AI 实测阀位百分比及标定有效性 |
| `RegValve.ValveIndex` | 最新 T0..T6 编号，0 起始 |
| `BallValve.ValveNumber / State / Valid` | S1..S15 编号、反馈状态及有效性；状态码沿用反馈块 |

采集失败、尚无新数据或超时会清除输出并置无效；格式/单位/报警错误时可能保留部分诊断量，但 `Valid=FALSE`，禁止将无效值用于显示为正常测量或用于控制。工程量新鲜度限值为 30 秒：24 个串行任务、每笔响应超时 1 秒及 10 Hz 启动间隔的估算最坏整轮约 26.4 秒，30 秒留有少量余量。现场实际正常轮询周期应明显低于 30 秒；超过时要监控 `CurrentJob`、`DoneCount`、`ErrorCount` 和各设备 `PollOk`，不能单纯继续放大超时掩盖采集停滞。阀位有效性沿用当前 AI 块，仍需调用方确认模块诊断与实际反馈标定；不伪造新的模拟量模块健康信号。

传感器错误码：`0=有效`、`2=采集无效或尚未观察到新事务`、`3=数据更新超过固定30秒有效期`、`4=寄存器长度不足/异常`、`5=格式无效`、`6=单位不支持或有歧义`、`7=流量计报警`。原配置错误码 1 不再产生，其余错误码不变。

### 6.3 解码规则

1. 高精度压力表：`Raw[2]/[3]` 按低字/高字重解释为 IEEE754 REAL，`Raw[15]/[16]` 为 Gain，`Raw[13]/[14]` 为 Offset。用户已确认仪表上传单位为 kgf/cm²，本次仅保留既有 `MainValue * Gain + Offset` 校准，不再乘单位倍率或除以 98.0665。单位确认不等于校准确认；若 MainValue 已包含仪表内部 Gain/Offset，应先核实再取消 PLC 重复校准。不可用 `DWORD_TO_REAL` 的整数数值转换替代位重解释。NaN/Inf、零 Gain 及极端数值拒绝；显示小数位不用于缩放浮点值。
2. 单位码仅核对：大表 `Raw[9]=10`（HART kgf/cm²），小表 `Raw[2]=5`（小表 kgf/cm²）。其他码置 `Valid=FALSE`、`ErrorCode=6`，不自动换算，也不把不符单位标为 kgf/cm²。现场若使用不同协议码，需依据设备文档核实。
3. 小表压力/温度：`WORD_TO_INT(Raw[4]) / 10^Raw[3]`，小数位只接受 0..4；小表压力结果直接保存为 `Pressure_kgf_cm2`。温度单位码 20 为摄氏，22 为华氏，华氏按 `(值-32)/1.8` 转换，温度处理不变。
4. 流量计起始寄存器为 90：高字在前，正向/反向/总累积分别为 Raw[0..1]/[2..3]/[4..5]；跳过清零寄存器 Raw[6..7]。瞬时流量 Raw[8..9]，流速 Raw[10..11]，百分比 Raw[12..13]，单位 Raw[15]，报警 Raw[16..17]。
5. 流量单位码 0..5（L/h、L/min、L/s、m3/h、m3/min、m3/s）对应 m3/h 倍率 0.001、0.06、3.6、1、60、3600。质量流量码 6..11 保留 NativeValue、UnitCode 供诊断，但整体标记无效，不在没有密度依据时换算为 m3/h。累计值的单位需按仪表配置确认，使用前不能直接标成 m3。

### 6.4 导入与周期调用

1. 保留现有轮询和 MB_MASTER。先生成 RS485 采集源、最新版模拟量源（包含 `AO_UsePercent/AO_Command_pct`）和球阀反馈源，再生成工程量源中的 UDT、DB、FC、FB，为 `FB_WTS_EngineeringData` 创建单实例 DB `FB_WTS_EngineeringData_DB`。AT 浮点重解释 FC 明确关闭优化访问；需在 TIA V20 验证 FC 的 AT、UDT 返回值及 FB 数组多重实例。
2. 同一循环中按“轮询调度 → MB_MASTER → 模拟量采集与换算 → 球阀反馈/控制及输出 → 工程量汇总”执行，每扫描调用一次，不能只在 10Hz 上升沿调用。原先整段阀门调用后增加 `"FB_WTS_EngineeringData_DB"();`。
3. 工程量转换随周期调用自动执行。单传感器数据新鲜度固定为 `T#30s`，用于 `FB_WTS_SensorEngineering` 的 AgeTimer，以覆盖 24 个 Modbus Job 串行轮询的估算最坏周期；没有转换使能或外部超时参数，也不再生成配置 DB。某台设备超过 30 秒没有新的成功采样时置无效，超时错误码为 3；明确采集失败则可提前置无效。重启后，每台设备必须先观察到 PollOk=FALSE，再观察到 TRUE，才接受新样本；PollOk 长期不变不会刷新有效期。新成功样本复位定时器，计时分辨率受扫描周期影响。实例计时状态保持非保持性，所有块持续调用；不能由 PLC 检测整台 CPU 已停止执行的自身状态。现场应监控实际完整轮询周期，并确保明显小于 30 秒；若超过，优先检查 MB_MASTER 完成状态、10 Hz 时钟、总线设备响应及 `DoneCount/ErrorCount`，不要继续放大超时掩盖采集停滞。此时间不是单笔 Modbus 超时，也不是阀门动作超时。
4. 当前 24 个设备任务均参与轮询，包括总路压力站 1..3。采集开始时 PollOk 会短暂为 FALSE，工程量有效性随之撤销，下一次成功后恢复；若将来需要显示保持，应显式显示无效/陈旧标记，不能强置 Valid。
5. 百分比给定仍写 `DB_WTS_RegValveAnalogIO`.Data.AO_Command_pct[0..6]，并为目标通道设置 AO_UsePercent=TRUE；分区 RegValve 仅做读取。既有 AO 总使能和量程配置条件不变。

HMI 读取各分区 DB 的工程量，并同时绑定对应 `Valid/ErrorCode`；数据无效时显示无效/通信状态，不把占位零值显示为正常测量。本次删除超时参数会改变内部多重实例布局：重新生成相关工程量 FB 及其实例 DB，移除 TIA/HMI/监控表中旧 `DB_WTS_EngineeringConfig`、`MaxSampleAge` 和转换使能引用，再删除 TIA 中遗留的配置 DB（重新生成外部源不保证自动删除旧块）。若访问过实例内部绝对地址，必须重新核对。分区工程量结果 UDT 本次不变，原周期调用 `"FB_WTS_EngineeringData_DB"();` 不变。模拟量的 `AOEnable` 和球阀动作超时仍需按各自接入说明配置。

### 6.5 验收与边界

可在仓库根目录执行 `./scripts/test_plc_engineering.ps1`。本次离线检查覆盖源码约束、手册报文、单位倍率、负温度、非法百分比及分组索引；采样状态赋值从 SCL 做受限转换执行，但不是 Siemens 编译或 PLC 执行结果。

现场至少逐区验证：已知压力标准值与 kgf/cm²、负温度与小数位、流量报文 `420C0000=35` 及仪表单位、阀门 0/25/50/75/100% 目标与真实反馈；测试通信错误、保持工程量块运行但停止轮询后约 30 秒的数据超时及新采样恢复、NaN/Inf、不符单位、无效小数位和流量报警。校准参数只使用仪表真实值，不把未核实默认值视为测量证据。本次未下载 PLC、未更改上位机读取地址，也未自动把工程量连接至 PID 或其他执行联锁。
