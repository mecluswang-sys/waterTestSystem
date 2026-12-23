# C++ 实际管路总览

## 使用入口

新增 Qt 原生总览，启动命令为 `& ./scripts/launch_overview.ps1`。程序启动后直接进入总览，不使用 `--mode` 参数。旧 Terminal/Station 多端运行模式已从当前构建移除。

PC 是全系统总览及全局控制入口，通过 Snap7 连接 PLC 桥接 DB 并提交受控命令请求。现场有三个 WinCC Unified HMI，分别安装在 DN25、DN50、DN100 夹装台，通过 PROFINET 连接同一 PLC，负责各自管路的本地状态与操作。PLC 执行系统自检、管路自检及设备具体动作，并统一仲裁 PC 和 HMI 请求、实施联锁和反馈状态。PC/HMI 不直接强制物理输出；控制权切换、并发请求和优先级必须由 PLC 侧明确处理。

总览采用独立连接，不创建旧 DeviceManager、TerminalServer，也不读取旧传感器地址配置。PLC IP 从 `plc.ip`、PC 桥接 DB 号从 `overview.db_number` 读取，均由 `config/system.conf` 管理，不在界面展示或编辑；程序启动时自动连接，连接失败或通信读取失败时每 5 秒重试。配置无效时显示错误，不重试。命令结果未知时保持写入锁定，现场核对后人工确认，不自动重发。

配置 [system.conf](../../config/system.conf) 中的 `overview.db_number=0` 表示未配置，禁止连接。应将它设为 TIA 分配给 `DB_WTS_PC_Overview` 的实际编号，不是任意已有工程数据 DB 的编号；同时确保 `plc.ip` 是目标 PLC 地址。配置缺失时界面只提示配置未设置，不显示具体 IP 或 DB 号。

## 旧逻辑复用边界

- 旧 Tab 页和旧 `DeviceManager::readPumps/readValves/readPressureSensors` 地址轮询不在 overview 模式实例化；尤其旧 DB4/每泵30字节布局、旧 QW/DB4 写入不能用于本次新泵映射。
- 新总览保留自己的单一 Snap7 桥接快照读取，避免再启动第二个PLC轮询器或第二个控制写入方。
- 历史保存复用旧 [DatabaseManager](../../src/DatabaseManager.cpp) 的SQLite表和 `saveAllDeviceData` 批量事务。有效桥接快照每秒最多写入一次，默认数据库路径为 `data/system.db`，可通过 `overview.database_path` 配置。连接桥接时初始化保存；断开PLC不停止数据库，进程退出时关闭。
- 旧 `DataLogger` 的汇总表只包含3路压力和1路流量，不适用于当前18路压力、3路流量；旧 `logPump/logValve` 只写文本流且需另行打开文件。因此不把它当作新总览的主历史存储。
- 压力从 kgf/cm² 转换为旧 `pressure_history` 使用的 kPa 后保存；流量按 m³/h 保存；阀门只保存有明确关闭/打开/故障反馈的样本，state=1 的“未到位”不伪造开关状态；泵保存运行、故障及AO频率给定，电流/功率/转速保持旧结构默认值，因为新接口未提供这些反馈。
- PLC写输出仍经新PC请求桥接与仲裁；旧GUI/旧DeviceManager不作为overview控制层。维护模式下不要同时运行旧Terminal直接控制同一执行器。

## 当前功能

- 供水总管、DN25、DN50、DN100 按设备顺序绘制，保留 S1..S15、图纸 T1..T7 编号。图纸 T2/T3 对应模拟量数组索引 1/2。
- 显示 P1..P18、温度21..23、流量25..27、球阀状态/故障/动作中、调压阀设定及实际开度。压力单位 kgf/cm²，温度 °C，流量 m³/h。
- 压力、温度和流量在 PLC 返回采集无效（错误码 2）时，界面最多保留上次有效读数 1.5 秒，并以灰色标注“上次数值，采集无效”；之后显示 `--`。其他错误、PLC 快照无效或断线立即显示 `--`，不会将缓存值用于管线状态或历史记录。
- 管线状态按反馈动态更新：P3、S5、T1 及管段 4/5/6 属于 DN25/DN50/DN100 共用总管，不属于 DN25 支路；公共总管和立管按三条型号支路的汇总状态显示，任一支路有有效实测流量时同步显示流动。DN 支路各自依据对应流量计实测值及阀门到位状态显示有流、无流、未知或故障。泵运行和频率给定本身不等于实测水流。
- 点击阀门提供打开、关闭、停止、故障复位；点击 T0..T6 调压阀提供 0..100% 开度设定。泵状态和请求接口保留，但在现场映射确认前显示未确认并禁用泵操作。
- PC 控制请求必须同时满足有效通信、接口版本、无待确认请求以及 PLC 对该分区的许可；该许可属于 PLC 统一仲裁结果，须与三个 HMI 的本地控制请求协调。执行器自身保护及实际输出仍由 PLC 控制 FB 完成。
- 分区筛选、适应画布、1:1 和滚动查看；小窗口保留最小可读比例，不强制压缩全部标签。
- 所有通信在专用线程执行。连接后必须看到 PLC 快照序号实际变化，2 秒停止变化则数据失效；无效显示 `--` 并禁用操作。
- 历史数据库复用旧设备历史表，在有效快照下每秒保存一次；右侧连接区单独显示历史保存状态。
- 参数先写，序号最后写，等待 PLC 确认；写入异常或 3 秒无确认进入“结果未知”，锁定写入，不自动重试。重新连接前必须核对现场状态。

泵运行反馈与泵控制映射分开：OB1 将 `%I0.0/%I0.1` 写入 `DB_WTS_Engineering.PumpRunning[0..1]`，`PumpStatusValid` 标记反馈有效。PC 快照 Buffer[352]/[353] 发布运行状态，Buffer[383].bit0/bit1 发布有效位；即使 `PumpMappingValid=FALSE`，界面仍显示真实 I0 运行/停止状态，但泵启停/频率控制保持禁用。旧泵频率输出映射仍待现场核验，不得直接把泵请求接到 `%Q`。总路压力 P1～P3 现已纳入轮询，其中 P2 为小表，其余压力站为高精度大表。

重要：PC 桥接只写自己的请求缓冲区，不直接写物理输出。调压阀 T0..T6 均按当前模拟量通道映射走 PLC 请求适配，泵输出映射则单独保持禁用，不能把泵映射状态与调压阀地址混为一谈。

## PLC 导入

新增 [WTS_PC_Overview_TIA20.scl](WTS_PC_Overview_TIA20.scl)。它使用现有工程数据、调压阀及球阀块，不与 HMI 请求区共用序号。导入顺序：

1. 现有模拟量、球阀反馈和球阀控制源。
2. RS485 原始采集及工程数据源。
3. PC 总览源，生成各 FC、`DB_WTS_PC_Overview`、`FB_WTS_PC_Overview`，再生成实例 DB。
4. 记录 TIA 分配的 `DB_WTS_PC_Overview` 编号，保持该 DB 非优化、Buffer 起始字节为 0、长度为 512。DB 和 FB 实例不设保持。
5. 按现场安全策略配置允许 Snap7 访问的 PLC 通信权限。Snap7 的 S7 DB 访问与 SR40 PROFINET Smart Device 链路是两回事，不需要改变 SR40 通信方式。

OB1 每周期只调用一次 PC 总览 FB。顺序应为：RS485 原始采集及 `MB_MASTER` → 调压阀 AI/AO 换算 → SR40 反馈解码 → 控制权/联锁仲裁 → 球阀反馈/工程量聚合 → PC 总览 FB → 原球阀/模拟量执行 FB 与唯一物理输出映射。PC FB 从多个既有 DB 读取，只写 `DB_WTS_PC_Overview.Buffer` 及获许可的请求适配字段，不替代原设备 FB。发布上一周期工程结果最多造成一个扫描延迟；发布周期约 100 ms，请求处理每扫描执行。

输入 `ManualControlAllowed` 是唯一 PC 手动模式状态：自动测试占用设备时为 FALSE，自动流程待机时为 TRUE。急停由独立安全链处理；阀门自身 Busy/故障仍由阀控块检查。

桥接块只保留 `PumpMappingValid` 作为控制许可，不再接收临时 `PumpStatus` 输入。`PumpMappingValid=FALSE` 时，Buffer[362] 为 0，泵启停/频率请求仍被拒绝；但来自总工程 DB 的 I0 状态继续发布显示。

OB1 调用形式如下，实例 DB 由 TIA 生成；`#ManualControlAllowed` 必须来自自动测试 State/SubStep，不能固定写 TRUE。阀控 UDT 不再包含全局 Enable 或单阀许可字段：

```scl
// MoveTimeout[1..15] 的 DB 起始值为 40 秒；逐阀核对规格与实际行程。

"FB_WTS_PC_Overview_DB"(
    ManualControlAllowed := #ManualControlAllowed,
    PumpMappingValid := FALSE,
    PumpStartRequest => #PumpPcStartRequest,
    PumpFrequencyRequest_Hz => #PumpPcFrequencyRequest_Hz);

// 后续再调用 FB_WTS_SR40_ValveControl_DB，并按唯一输出映射写回 SMART_DO。
```

OB 临时变量需声明为 `ManualControlAllowed : BOOL`、`PumpPcStartRequest : ARRAY[0..1] OF BOOL`、`PumpPcFrequencyRequest_Hz : ARRAY[0..1] OF REAL`。泵状态从 `DB_WTS_Engineering` 发布；泵请求输出不得直接赋给 Q/QW。

升级时同步重新生成球阀控制 UDT、DB、单阀及聚合 FB、PC/HMI 适配器并更新实例 DB；删除现有 TIA 程序对旧 `ValvePermit` 的赋值和引用。UDT 布局已变化，核对绝对地址、监控表及现场参数，不要在未核实参数时直接覆盖运行中的数据。PC 或 HMI 许可撤销由各自适配器清零它所持有的命令；其他直接写入 `Command` 的来源必须由现场仲裁器负责撤权停阀，不能依赖已删除的字段。

必须满足：该分区处于手动模式、PC 拥有独占控制权、自动流程不占用、急停/超压等现场联锁允许；与 HMI 的手动许可互斥。控制权交接保留停止周期，不能靠 FB 调用先后解决同时写命令的问题。当前源提供许可输入和执行检查，不替代全站仲裁、安全回路或通信心跳策略。

任何分区许可变化时，适配器会取消待执行请求，并将本适配器当前/之前拥有的球阀命令清零。新许可不会重放旧请求。运动中反向请求拒绝；重新动作先送一个完整控制扫描的停止命令，机械换向死区仍由现场逻辑保证。

DN25/DN50 的 HMI 停止优先于同阀开关动作。OB1 须先调用两个 HMI 实例，再调用球阀控制和 PC 桥，并把各实例的 `StoppedValve` 输出接到桥的 `DN25StoppedValve`、`DN50StoppedValve` 输入（0 表示本扫无停止）。被停止取消的 PC 开关请求按原序号应答，结果码为 3；同一扫描邮箱里已有的同阀开关请求也不重放。重新操作需发新序号，不影响其他阀。更新 TIA 时须同步更新两个 HMI FB、PC 桥、对应实例 DB 及 OB1；HMI 命令 DB 和 PC 报文布局未变。

球阀运动超时 DB 起始值为 40 秒，须逐阀核对实际行程和允许通电时间；在线当前值不会因修改外部源自动改变，零值仍禁止动作。调压阀请求成功仅代表设定写入；AO 总许可、标定及其他共享通道有效性决定是否真正更新输出。失去 PC 许可不自动改变调压阀设定；停止 AO 写入可能保持原输出。

PC 断线不等于现场安全停止。已开始的球阀动作可能继续至到位或运动超时，模拟量可能保持。SR40 失联输出策略、泄压、泵停机、硬件急停以及是否需要 PLC 心跳撤销许可，均须现场落实后才允许带执行器联调。

## 固定协议

DB 仅含 `Buffer : ARRAY[0..511] OF BYTE`，避免猜测 UDT 对齐。多字节字段均为 S7 大端序，Real 使用 IEEE754 位解释，版本为 1。

| 字节 | 方向 | 内容 |
| --- | --- | --- |
| 0..1 | PLC → PC | UInt 版本 1 |
| 2 | PLC → PC | bit0..3 分区 PC 许可 |
| 4..7 | PLC → PC | 快照序号，奇数更新中、偶数完成 |
| 16..207 | PLC → PC | 24 个传感器，每个 8 字节 |
| 208..237 | PLC → PC | S1..S15，每个 2 字节：State、FaultCode |
| 240..323 | PLC → PC | T1..T7，每个 12 字节 |
| 336..350 | PLC → PC | S1..S15 的 Busy，各占 1 字节 |
| 352 | PLC → PC | 小泵运行反馈，bit0=`DB_WTS_Engineering.PumpRunning[0]`（I0.0） |
| 353 | PLC → PC | 大泵运行反馈，bit0=`DB_WTS_Engineering.PumpRunning[1]`（I0.1） |
| 354..357 | PLC → PC | 小泵频率给定，IEEE754 REAL，Hz；控制映射无效时为 0 |
| 358..361 | PLC → PC | 大泵频率给定，IEEE754 REAL，Hz；控制映射无效时为 0 |
| 362 | PLC → PC | 泵控制映射许可；只门控泵命令，不门控运行状态显示 |
| 383 | PLC → PC | 运行反馈有效位：bit0 小泵 I0.0，bit1 大泵 I0.1 |
| 363..365 | PLC → PC | DN25/DN50/DN100 气路电磁阀命令状态：0=关，1=开 |
| 366 | PLC → PC | DN25 夹装台输出接口标记：`16#D1` 表示支持操作 7 |
| 367 | PLC → PC | DN25 夹装台输出命令：0=断电，1=持续输出；不是阀位反馈 |
| 368 | PLC → PC | DN50/DN100 夹装台接口标记：`16#D2` 表示支持操作 7 |
| 369..370 | PLC → PC | DN50、DN100 夹装台输出命令：0=断电，1=持续输出；不是阀位反馈 |
| 384..385 | PC → PLC | 客户端版本 UInt=1 |
| 406..407 | PLC → PC | 自动测试趋势索引能力：`A5 D2` 为三线普通自动索引；`A5 D1` 为旧 DN25 索引 |
| 408..411 | PLC → PC | 当前/最近运行 `RunID`，UDInt 大端序；无测试时为 0 |
| 412 | PLC → PC | 当前自动测试 `State` |
| 413 | PLC → PC | 当前自动测试 `SubStep` |
| 414 | PLC → PC | 当前自动测试结果：0=未完成，1=PASS，2=FAIL，3=ABORT，4=FAULT |
| 415 | PLC → PC | D2 作业工位：`25`、`50`、`100`；`0` 表示无普通自动作业。D1 不读取该字节 |

传感器记录：相对 0..3 Real，4 Valid，5 ErrorCode，6..7 保留。记录索引 0..17=P1..P18，18..20=温度21..23，21..23=流量25..27。

调压阀记录：相对 0..3 Command_pct，4..7 Position_pct，8 CommandValid，9 PositionValid，10..11 保留。

桥接 FB 当前只提供泵请求输出接口，不拥有物理泵输出；因泵映射尚未确认，现阶段保持 `PumpMappingValid=FALSE` 且不得把请求接入 `%Q`/`%QW`。后续若确定泵由站号 99 远程 I/O 驱动，应在唯一 Modbus 调度器/控制块内实施仲裁，不得照搬旧 `%QW96/%QW98` 示例。状态位只有在现场点表确认后才可解释为运行/故障。

PC 仅写 384..395，其他字节只读。每个桥接 DB 同时只允许一个 PC 写入方。读取顺序为头序号、整个 Buffer、头序号；前后序号与快照头尾全部相等且为偶数才接受，避免分段读取混合两个扫描。

## 验证状态

C++ 使用现有 MSVC/Qt/Snap7 依赖构建，CTest 覆盖拓扑、字节序、命令参数、快照一致性、分区设备数量、离线点击锁定及不同窗口尺寸渲染。界面测试使用 stub，不连接 PLC。测试截图在构建目录的 `bin/Debug` 下。

PLC 源尚未在 TIA 编译、下载、PLCSIM 或真实执行器验证。现场还需确认桥接 DB 编号、总管独占许可、泵的最终 I/O/协议与状态含义、唯一写入仲裁、球阀运动超时和其余 AO/AI 标定。
