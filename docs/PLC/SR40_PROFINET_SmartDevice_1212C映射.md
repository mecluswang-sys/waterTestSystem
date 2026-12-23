# SR40 PROFINET Smart Device 与 1212C 映射

## 当前联调记录（2026-11-12，优先于下文历史方案）

用户已确认 1212C 与 SR40 通信成功。最新 PLC 标签表截图列出以下 1212C 地址；标签名中的 DI/DO 以 1212C 的实际 I/Q 方向解释：

| 标签 | 类型 | 1212C 地址 | 方向 |
| --- | --- | --- | --- |
| AO_Raw_0 / AO_Raw_1 / AO_Raw_2 / AO_Raw_3 | INT | %QW96 / %QW98 / %QW100 / %QW102 | 1212C 本地模拟量输出，最新 T0..T3 |
| AO_0 / AO_1 / AO_2 | INT | %QW64 / %QW66 / %QW68 | 1212C → SR40 模拟量下发区，最新 T4..T6 |
| SMART_DO_0..SMART_DO_5 | Byte | %QB72..%QB77 | 1212C → SR40 |
| SMART_DI_0..SMART_DI_6 | Byte | %IB68..%IB74 | SR40 → 1212C |

用户已确认模拟量 PROFINET 配置成功，可以直接写 QW64 起始的输出字。最新表采用 T0..T6 编号，分别对应旧设计 T1..T7；后三路 T4/T5/T6（旧 T5/T6/T7）明确对应 QW64/QW66/QW68，QW70 不写。给定采用统一七路数组中的 `AO_RawOut[4..6]`，直接赋值给 INT 标签 `AO_0..2`，不需要 `INT_TO_WORD`。T4..T6 已确认使用 4 mA=`5530`、20 mA=`27648`，对应 `AO_RawAt4mA/20mA[4..6]`。完整调用见 [AO/AI 映射](1212C调压阀AO_AI映射_TIA_V20.md)。

用户随后确认按物理字节打包传输：例如 `IB0` 中 bit0..7 就是 `I0.0..I0.7`，不是每阀占一个 BYTE。完整数字量对应关系如下：

| 1212C 输入标签 | 1212C 地址 | SR40 物理输入 | 球阀反馈 |
| --- | --- | --- | --- |
| SMART_DI_0 | %IB68 | IB0 | S1..S4 |
| SMART_DI_1 | %IB69 | IB1 | S5..S8 |
| SMART_DI_2 | %IB70 | IB2 | S9..S12 |
| SMART_DI_3 | %IB71 | IB12（已损坏） | 不可用于阀反馈 |
| SMART_DI_4 | %IB72 | IB13（已损坏） | 不可用于阀反馈 |
| SMART_DI_5 | %IB73 | IB16 | bit0..5：S13..S15；进入 `DigitalStatus[3]` |
| SMART_DI_6 | %IB74 | IB17 | 进入 `DigitalStatus[4]`；当前阀反馈块不解码 |

| 1212C 输出标签 | 1212C 地址 | SR40 物理输出 | 球阀控制 |
| --- | --- | --- | --- |
| SMART_DO_0 | %QB72 | QB0 | S1..S4 |
| SMART_DO_1 | %QB73 | QB1 | S5..S8 |
| SMART_DO_2 | %QB74 | QB12 | S9..S12 |
| SMART_DO_3 | %QB75 | QB13 | bit0..3：不可用；bit4/5：S13；bit6/7：S14 |
| SMART_DO_4 | %QB76 | QB16 | bit0/1：S15；bit2..7 不属本块 |
| SMART_DO_5 | %QB77 | QB17 | 不属本块 |

2026-11-25 现场确认 DN25 夹装台输出电磁阀控制触点为 SR40 物理 `Q17.4`。按上述现有字节映射，候选传输位为 1212C `SMART_DO_5`（`%QB77`）的 bit4；必须在线核对 SR40 侧对应传输位到 `Q17.4` 的复制关系及有无其他程序写该输出。此电磁阀与现有 DN25 气路阀 `Q16.2` 是不同地址，不得直接复用其命令。PC 通过操作码 7、设备号 25 设置 `DB_WTS_HMI_DN25.OutputCommand`，OB1 只修改 `SMART_DO_5` 的 bit4，不改变其余位。当前按 1=持续得电、0=断电实现，必须现场确认实际电磁阀动作方式及失电状态。该状态为 PLC 命令，不是阀位反馈；断开执行器或采用安全负载验证后才能联调。

现场另指定 DN50 夹装台为 SR40 `Q17.5`、DN100 为 `Q17.6`。PC 操作码 7 分别使用设备号 50、100，命令分别存入 `DB_WTS_HMI_DN50.OutputCommand` 和 `DB_WTS_HMI_DN100.OutputCommand`；OB1 分别修改 `SMART_DO_5` bit5、bit6，不改变其余位。各夹装台命令与对应面板 DB 放在一起。需在线核对 SR40 的字节复制、线圈动作方式和失电状态；显示的是命令而非实测反馈。

每组阀按每阀两位排列，前一位为开，后一位为关。由于 QB13 的 bit0..3 损坏，S13 改用 bit4/5，S14 使用 bit6/7，S15 跨接到 QB16 的 bit0/1。其他点的业务用途尚未确认，本块不得覆盖。

SR40 的 `I12`、`I13` 输入字节已损坏；新接线分别由 `SMART_DI_5`（1212C `%IB73`）接收 `IB16`、`SMART_DI_6`（`%IB74`）接收 `IB17`。OB1 将这两字节复制到 `DigitalStatus[3]`、`[4]`；S13..S15 的开/关反馈在 `DigitalStatus[3]` 的 bit0..5。1212C 过程映像地址不变，只调整 OB1 选用的符号标签。`%QW68` 与 `%IB68` 分属输出和输入地址空间，不冲突；`%QW70` 占用 Q70、Q71，与 `%QB72` 不重叠。SR40 物理字节与通信传输区本地地址仍是不同概念。

下文第 3、4.1、4.2 节中的 Q104..Q151、I128..I183、I68..I83 和 48/56/16 BYTE 布局仅作历史方案记录，不可用于当前工程。`FB_WTS_SR40_ValveFeedback` 已改为接收 `ARRAY[0..6] OF BYTE`，按前四个字节解码 S1..S15，不再读取偏移 18 的就绪位；当前调用方法见第 4.3 节。升级时重新生成 FB 和关联实例 DB，并更新旧的 56 BYTE 调用参数。

用户已确认球阀驱动到开/关目标限位后，关闭该阀的开、关两路输出。正常动作不能因起始端限位仍有效就停止；双限位同时有效则按故障停输出。动作超时和 SR40 失联处置仍需现场确认；反馈解码按高电平有效实现，上线前须逐点验收。控制块与接线见第 4.4 节。SR40 模拟量下发地址已明确，本地 AO 地址不得与其混用；T4..T6 的端点已确认，通道顺序和实际电流输出仍需带负载验收。不能将 6 BYTE 数字下发区同时用作 15 路球阀命令和三路 WORD 模拟给定。

## 1. 方案结论

本项目优先采用 Siemens 官方示例中的连接方式：S7-200 SMART SR40 配置为 PROFINET IO Smart Device（I-Device），S7-1200 CPU 1212C 配置为 IO Controller。1212C 通过 PROFINET 周期过程映像统一发送阀门/AO 命令并读取 SR40 反馈；SR40 程序将接收区映射到本地 Q/AQ，将本地 I/AQ 状态复制到发送区。

该方案不是 S7 PUT/GET。PROFINET Smart Device 使用 Micro/WIN SMART 的 PROFINET 向导和导出的 GSDML；不使用伙伴 `DB1`、TSAP、GET/PUT 指令或之前提出的 V 区 S7 邮箱地址。

官方资料： [S7-1500 作控制器，S7-200 SMART 作智能设备](https://www.ad.siemens.com.cn/download/materialaggregation_561.html#-561)。该示例要求 S7-200 SMART V2.5，并以 SR40/ST40 固件 V2.5 为例。用户附带的 `SR40.smart` 文件头 `R02.04.00.00` 是工程文件格式信息，不能据此判定 CPU 固件版本；须在 Micro/WIN SMART 的系统块中确认 CPU 固件选项。若实际固件低于 V2.5 或 PROFINET 向导中没有“智能设备”角色，应先升级/确认型号支持，再决定是否退回 PUT/GET。

## 2. SR40 数字量物理点

| 阀号 | 管路 | 开到位 DI | 关到位 DI | 开控制 DO | 关控制 DO |
| --- | --- | --- | --- | --- | --- |
| S1 | 总路 | I0.0 | I0.1 | Q0.0 | Q0.1 |
| S2 | 总路 | I0.2 | I0.3 | Q0.2 | Q0.3 |
| S3 | 总路 | I0.4 | I0.5 | Q0.4 | Q0.5 |
| S4 | 总路 | I0.6 | I0.7 | Q0.6 | Q0.7 |
| S5 | 总路 | I1.0 | I1.1 | Q1.0 | Q1.1 |
| S6 | DN25 | I1.2 | I1.3 | Q1.2 | Q1.3 |
| S7 | DN25 | I1.4 | I1.5 | Q1.4 | Q1.5 |
| S8 | DN25 | I1.6 | I1.7 | Q1.6 | Q1.7 |
| S9 | DN50 | I2.0 | I2.1 | Q12.0 | Q12.1 |
| S10 | DN50 | I2.2 | I2.3 | Q12.2 | Q12.3 |
| S11 | DN50 | I2.4 | I2.5 | Q12.4 | Q12.5 |
| S12 | DN100 | I2.6 | I2.7 | Q12.6 | Q12.7 |
| S13 | DN100 | I16.0 | I16.1 | Q13.4 | Q13.5 |
| S14 | DN100 | I16.2 | I16.3 | Q13.6 | Q13.7 |
| S15 | DN100 | I16.4 | I16.5 | Q16.0 | Q16.1 |

S13..S15 的反馈已从损坏的 I12 字节迁移到 I16，保持原 bit 顺序；I13 其他用途迁至 I17。下载前仍需与 Micro/WIN SMART 当前系统块及端子接线逐点核实。输出方式已确认为驱动至目标到位后断电；输入有效电平仍须逐点验收。

## 3. 历史 PROFINET 传输区布局（不适用于当前数字量映射）

西门子示例在 SR40 侧设置一段输入传输区（示例起点 `IB1152`）和一段输出传输区（示例起点 `QB1152`）；其控制器侧方向对应为：

- SR40 的输入传输区 `IB`：由 IO Controller 的输出数据写入，对应 1212C 的 `Q` 区。
- SR40 的输出传输区 `QB`：由 SR40 发给 IO Controller，对应 1212C 的 `I` 区。

已导入的 GSDML（设备 `CPU SR40`，订货号 `6ES7 288-1SR40-0AA1`，软件发布版本 `V02.08.02`）确认了三个虚拟子模块：

| GSD 子模块 | 子槽 | 标识号 | GSD IO 方向 | 长度 | 本项目含义 |
| --- | ---: | --- | --- | ---: | --- |
| `VSM_2_1000`（DI） | 1000 | `0x10000030` | Output（Controller→Device） | 48 BYTE | 1212C Q 下发区；SR40 本地映射为 DI 输入传输区 |
| `VSM_2_1001`（DO） | 1001 | `0x20000038` | Input（Device→Controller） | 56 BYTE | SR40 数字状态回传区；映射到 1212C I |
| `VSM_2_1002`（AO） | 1002 | `0x20000010` | Input（Device→Controller） | 16 BYTE | SR40 模拟量状态回传区；映射到 1212C I |

当前新 GSDML 声明 `MaxInputLength=78`、`MaxOutputLength=54`、`MaxDataLength=132`。Controller 输入合计 `56+16=72 BYTE`、输出 `48 BYTE`，均在限制内。GSD 的 IO 方向是相对 Controller 定义：`Output` 是控制器输出，`Input` 是控制器输入。

### 历史 TIA 设备概览地址

| 子模块显示名 | 1212C 方向/范围 | 长度（按地址范围计算） |
| --- | --- | ---: |
| DI | Q104..Q151 | 48 BYTE |
| DO | I128..I183 | 56 BYTE |
| AO | I68..I83 | 16 BYTE |

新 GSDML 与 TIA 设备概览一致：DI 下发区为 `Q104..Q151`（48 BYTE），DO 数字状态为 `I128..I183`（56 BYTE），AO 状态为 `I68..I83`（16 BYTE）。这些地址按用户截图记录；工程下载前仍以当前 TIA 设备概览为准。

系统块截图中的 SR40 本地 DI 输入区起点为 `IB1152`；新 GSDML 中该子模块长度为 48 BYTE。DO/AO 本地输出地址在截图中显示为 `QB11...` 和 `QB12...`，具体范围应以更新后的系统块和 GSDML 为准。以下偏移均为对应 GSD 子模块内部偏移。

### 3.1 1212C → SR40 命令数据（SR40 DI 子模块，48 BYTE；控制器侧 Q104..Q151）

| 相对偏移 | 长度 | 定义 |
| ---: | ---: | --- |
| 0..14 | 15 BYTE | S1..S15 目标命令：0=停输出/撤销目标，1=开目标，2=关目标；其他值无效 |
| 15 | 1 BYTE | 保留，写 0 |
| 16..17 | 1 WORD | 数字阀命令序号，每次提交新帧递增 |
| 18 | 1 BYTE | 数字阀命令有效标志，0=无效，1=有效 |
| 19 | 1 BYTE | 保留，写 0 |
| 20..21 | 1 WORD | T5 给定，400..2000 表示 4.00..20.00 mA |
| 22..23 | 1 WORD | T6 给定，400..2000 表示 4.00..20.00 mA |
| 24..25 | 1 WORD | T7 给定，400..2000 表示 4.00..20.00 mA |
| 26 | 1 BYTE | T5..T7 AO 有效位掩码，bit0..2 对应 T5..T7，全部有效为 `16#07` |
| 27 | 1 BYTE | T5..T7 AO 总更新许可，0=禁止，1=允许 |
| 28..29 | 1 WORD | AO 命令序号，每次提交新帧递增 |
| 30..32 | 3 BYTE | 预留给 3 个两线制电磁阀命令；目前不使用 |
| 33..47 | 15 BYTE | 保留并写 0 |

SR40 DI 子模块本地输入区起点为 `IB1152`，按新 GSDML 长 48 BYTE；对应 1212C `Q104..Q151`。不要把 SR40 本地 `IB1152` 当成 Controller Q 地址。

### 3.2 SR40 → 1212C 数字状态（SR40 DO 子模块，56 BYTE；控制器侧 I128..I183）

SR40 系统块中该传输区地址显示为 `QB11...`；按新 GSDML 长 56 BYTE，对应 TIA 控制器侧 `I128..I183`。

| 相对偏移 | 长度 | 定义 |
| ---: | ---: | --- |
| 0..14 | 15 BYTE | S1..S15 到位状态：bit0=开到位 DI，bit1=关到位 DI |
| 15 | 1 BYTE | 保留，写 0 |
| 16..17 | 1 WORD | 最近接受的数字阀命令序号 |
| 18 | 1 BYTE | 数字阀状态：bit0=服务就绪，bit1=命令拒绝 |
| 19 | 1 BYTE | 数字阀故障码，编码需双方一致 |
| 20..32 | 13 BYTE | 预留给两线制阀状态及扩展，目前置 0 |
| 33..55 | 23 BYTE | 保留并写 0 |

SR40 数字 QB 传输区映射到 1212C 的 Controller I 输入过程映像；具体 I 地址由 TIA 设备概览分配。

### 3.3 SR40 → 1212C 模拟量状态（SR40 AO QB 区，16 BYTE；控制器侧 I）

SR40 系统块中该传输区地址显示为 `QB12...`，长度 16 BYTE；完整起始地址需从 Micro/WIN SMART 系统块读取。

| SR40 AO 区相对偏移 | 长度 | 定义 |
| ---: | ---: | --- |
| 0..1 | 1 WORD | T5 已应用的 AQ 原始输出值（若模块可读回） |
| 2..3 | 1 WORD | T6 已应用的 AQ 原始输出值（若模块可读回） |
| 4..5 | 1 WORD | T7 已应用的 AQ 原始输出值（若模块可读回） |
| 6..7 | 1 WORD | 最近接受的 AO 命令序号 |
| 8 | 1 BYTE | AO 状态：bit0=服务就绪，bit1=命令拒绝 |
| 9 | 1 BYTE | AO 故障码，编码需双方一致 |
| 10..15 | 6 BYTE | 保留并写 0 |

该 AO QB 区映射到独立的 1212C Controller I 输入区。若 AQ 原始输出值不能可靠读回，相关字节写 0 并标记反馈不可用，不能把命令给定伪装成实际电流反馈。

### 3.4 SR40 应用程序处理逻辑

1. 首次扫描关闭 S1..S15 的开/关 Q；清除内部目标和反馈状态。运行期间不要周期性清零来自控制器的传输区。
2. 每扫描按第 2 节当前点表读取球阀反馈（S13..S15 使用 I16.0..I16.5），复制到输出传输区相应状态字节，开到位放 bit0、关到位放 bit1；不得再读取已损坏的 I12/I13。
3. 新数字阀序号且有效标志为 1 时，先整体校验 15 个命令值都为 0/1/2；校验通过才复制到内部目标并更新确认序号。非法帧整体拒绝。
4. 目标 1 时驱动开 Q 直到开到位，目标 2 时驱动关 Q 直到关到位，目标 0 时两路 Q 都关闭。同阀开关到位同时有效时置故障并关闭两路 Q；开、关输出严格互斥。
5. 新 AO 序号且总许可为 1、掩码为 `16#07`、三路设定都在 400..2000 时，整体接受 T5..T7 给定，再按 SR40 EM AQ04 的真实量程换算输出。量程和 AO 地址必须来自 SR40 系统块/模块配置，不从 1212C 原始量程推断。
6. 1212C 周期刷新两个序号作为心跳。SR40 分别监测数字阀与 AO 数据新鲜度；超时行为须现场安全评审后确定。建议数字阀失联时清目标、关闭开关 Q；AO 失联时撤销更新许可，其输出安全值不能在未评审前臆定。
7. 3 个两线制阀的命令和反馈偏移已预留，但物理点地址和动作语义未确认前保持禁用。

## 4. 配置步骤

### 4.1 历史 SR40 / Micro/WIN SMART 配置

1. 已导入 GSDML 的设备身份为 `VendorID=0x002A`、`DeviceID=0x0119`、订货号 `6ES7 288-1SR40-0AA1`、软件发布 `V02.08.02`。另在系统块确认实际 SR40 CPU 固件为 V2.5 或更高，且 PROFINET 向导中支持 Smart Device 角色；GSDML 的软件发布和 `.smart` 工程格式版本都不能替代在线 CPU 固件核实。
2. 设置 SR40 的 PROFINET 设备名和 IP。设备名在 TIA 下载设备组态前后必须一致；现场在线分配设备名时核对 MAC 地址，避免写错设备。
3. 打开 PROFINET 向导，选择 Smart Device，生成/导入的新 GSDML 应包含上述三个传输子模块。按当前 GSD 配置 SR40 DI 输入区 48 BYTE、DO 输出区 56 BYTE、AO 输出区 16 BYTE。DI 输入起点为 `IB1152`；DO/AO 本地 QB 起始地址与长度以更新后的系统块为准，确保与 GSDML 子槽方向和长度一致。
4. 导出该 SR40 工程对应的 GSDML 文件，并保存生成的传输区地址/长度记录。
5. 在 SR40 梯形图中使用上述本地传输区地址、物理 I/Q 与 AQ 点，完成状态复制、命令校验、输出互锁、心跳和超时逻辑。

### 4.2 历史 1212C / TIA Portal V20 配置

1. 在 TIA 中管理/安装 SR40 导出的 GSDML；将该 GSD 设备放入网络视图，设置为 1212C 所属 PROFINET 子网的 IO Device，并将设备名/IP 与 SR40 系统块保持一致。
2. 在网络视图中把 GSD 设备分配给 1212C 作为 IO Controller，并设置 SR40 的 PROFINET 设备名。在线下载前核对设备名与 SR40 系统块中的名称一致。
3. 打开设备视图/设备概览，确认地址为 `VSM_2_1000` 48 BYTE → Controller Q（当前截图 `Q104..Q151`）、`VSM_2_1001` 56 BYTE → Controller I（当前截图 `I128..I183`）、`VSM_2_1002` 16 BYTE → Controller I（当前截图 `I68..I83`）。SR40 本地 `IB/QB` 地址不是 Controller 地址，二者不要混用。
4. 在 1212C PLC 标签表中按三个连续区域建立符号标签，建议命名为 `SR40_Cmd[0..47]`、`SR40_DigitalStatus[0..55]`、`SR40_AOStatus[0..15]`，数据类型为 BYTE 数组，绑定到上述实际 Q/I 起始地址。无需按每个阀位逐个建标签。
5. 在 1212C 建一个非优化访问 DB 作为工程侧命令/状态缓冲区。周期 OB 中把命令 DB 的 48 BYTE 复制到 `SR40_Cmd` Q 区，再把 `SR40_DigitalStatus` 的 56 BYTE 和 `SR40_AOStatus` 的 16 BYTE 两个 I 区复制回 DB。使用 TIA 支持的块复制指令/数组访问，确认长度和方向匹配。
6. 按第 3.1 节偏移解析/组装数据：`Cmd[0..14]` 是 S1..S15 的目标命令；`Cmd[16..17]` 是阀命令序号；`Cmd[18]` 是有效位；`Cmd[20..25]` 是 T5..T7 的三个 WORD 给定；`Cmd[26]` 为 AO 有效掩码，`Cmd[27]` 为许可，`Cmd[28..29]` 为 AO 序号。WORD 的字节序必须在两端按同一规则组装，并用测试图表验证序号与例如 `1200 = 12.00 mA` 的传输值。
7. SR40 数字反馈从 `DigitalStatus[0..14]` 读取，AO 状态从 `AOStatus[0..9]` 读取；解码偏移见第 3.2、3.3 节。状态区是 Controller I，只读。SR40 的物理 Q/AQ 不会作为 1212C 本地输出点直接出现。
8. 在未接执行器或安全负载下先验证 48 BYTE 下发、56 BYTE 数字状态回传、16 BYTE AO 状态回传，再逐项验证阀命令/反馈和 T5..T7 给定/确认。确认 PROFINET 设备名、IO Device 诊断和数据有效后，才进入现场动作测试。

### 4.3 1212C 球阀反馈解码 FB

`WTS_SR40_ValveFeedback_TIA20.scl` 提供 `FB_WTS_SR40_ValveFeedback`、结果 UDT 和非优化访问结果 DB `DB_WTS_SR40_ValveFeedback`。输入为 7 BYTE 物理输入快照，仅解码前四个字节中的 S1..S15，不控制 SR40 输出。结果 DB 在原有 `Data` 后追加 `DigitalStatus : ARRAY[0..6] OF BYTE` 输入缓冲区。导入外部源并生成块后，让 TIA 为 FB 创建或更新单实例 DB，例如 `FB_WTS_SR40_ValveFeedback_DB`。

沿用现有 `SMART_DI_0..6` BYTE 标签，地址为 `%IB68..%IB74`。另建 BOOL 标签 `SR40_IO_DeviceHealthy`，接当前 IO Device 和相关输入子模块的实际数据有效诊断；不得固定为 TRUE，也不能用“某个限位有信号”判断通信正常。当前物理字节协议没有服务就绪位或应用心跳，`SR40Ready` 只透传此有效性输入，不代表 SR40 阀门应用逻辑已就绪或具备独立的数据新鲜度检测。

在 OB1 每扫描先复制标签，再调用 FB：

```scl
"DB_WTS_SR40_ValveFeedback".DigitalStatus[0] := "SMART_DI_0";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[1] := "SMART_DI_1";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[2] := "SMART_DI_2";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[3] := "SMART_DI_5";
"DB_WTS_SR40_ValveFeedback".DigitalStatus[4] := "SMART_DI_6";

"FB_WTS_SR40_ValveFeedback_DB"(
 DeviceHealthy := "SR40_IO_DeviceHealthy",
 DigitalStatus := "DB_WTS_SR40_ValveFeedback".DigitalStatus,
 SR40Ready => "DB_WTS_SR40_ValveFeedback".Data.SR40Ready,
 ValveOpenLimit => "DB_WTS_SR40_ValveFeedback".Data.ValveOpenLimit,
 ValveCloseLimit => "DB_WTS_SR40_ValveFeedback".Data.ValveCloseLimit,
 ValveState => "DB_WTS_SR40_ValveFeedback".Data.ValveState,
 ValveDataValid => "DB_WTS_SR40_ValveFeedback".Data.ValveDataValid);
```

若实际实例 DB 名不同，将示例中的名称替换成 TIA 生成的实例名。结果保存在 `DB_WTS_SR40_ValveFeedback`.Data 中；数组下标 `1..15` 对应 S1..S15。状态值为：`0=输入数据无效/通信未就绪`、`1=两限位均未到位`、`2=关到位`、`3=开到位`、`4=开关限位同时有效的反馈冲突`。两位都为 0 不能当作关到位，也不能单独证明阀正在运动。`ValveDataValid` 在通信无效或反馈冲突时为 FALSE。当前解码沿用高电平有效假设，现场确认有效电平前，不得将解码结果用于自动动作联锁。

离线监控/仿真时先保持执行输出禁用，逐项验证以下输入；未列出的字节置 0，除掉线项外 `DeviceHealthy=TRUE`：

| 测试输入 | 预期结果 |
| --- | --- |
| `DigitalStatus[0]=16#01` / `16#02` / `16#03` | S1 开到位 / 关到位 / 冲突且无效 |
| `DigitalStatus[0]=16#40`，`DigitalStatus[1]=16#01` | S4 和 S5 开到位，跨字节正确 |
| `DigitalStatus[2]=16#80`，`DigitalStatus[3]=16#01` | S12 关到位、S13 开到位 |
| `DigitalStatus[3]=16#10` / `16#20` / `16#30` | S15 开到位 / 关到位 / 冲突且无效 |
| `DigitalStatus[3]=16#C0`，`DigitalStatus[4..6]=16#FF` | 所有球阀仍为状态 1，不受其他点影响 |
| 全部输入为 0 | 所有球阀状态 1，无冲突 |
| 输入保持旧值，`DeviceHealthy=FALSE` | 所有球阀状态 0、到位输出 FALSE、数据无效 |

还需在 TIA V20 重新生成并编译块，在线逐点核对限位，并断开 PROFINET 确认实际诊断能够撤销 `DeviceHealthy`。该 FB 不替代安全回路、动作超时或 SR40 侧输出互锁。

### 4.4 1212C 球阀动作控制与输出

先生成反馈源中的 UDT/DB/FB，再导入 [WTS_SR40_ValveControl_TIA20.scl](WTS_SR40_ValveControl_TIA20.scl)。新源提供控制 UDT、`DB_WTS_SR40_ValveControl`、单阀 FB 和 15 路聚合 FB。为 `FB_WTS_SR40_ValveControl` 创建单实例 DB，例如 `FB_WTS_SR40_ValveControl_DB`。每路以独立 TON 计时，不能条件跳过周期调用。单阀实例删除了 Armed，更新 FB 后须重新编译并核对实例 DB 及参数。

| `Data` 字段 | 含义 |
| --- | --- |
| `Command[1..15]` | 0=停止，1=开，2=关；其他值报错 |
| `MoveTimeout[1..15]` | 单阀最大连续动作时间，DB 起始值为 `T#40s`，必须逐阀核对；在线当前值为 0 时不允许动作 |
| `ResetFault[1..15]` | 上升沿复位；仅反馈/参数正常且命令为 0 时有效 |
| `OpenOutput/CloseOutput[1..15]` | 当前请求输出，同阀严格互斥 |
| `Busy[1..15]` | 当前有一路动作输出 |
| `Done[1..15]` | 本次目标已到位，保持至停止或故障；不是实时位置反馈 |
| `FaultCode[1..15]` | 锁存故障，排除原因并复位后才能再次动作 |
| `DigitalCommand[0..4]` | 球阀及气路电磁阀输出；S15 占 `[4]` bit0/1，DN25/DN50/DN100 气路阀分别占 `[4]` bit2/3/4 |
| `AirCommand[1..3]` | DN25、DN50、DN100 气路电磁阀命令；分别映射 SR40 `Q16.2/Q16.3/Q16.4` |

故障码：`0=无故障`、`1=超时参数无效`、`2=双限位冲突`、`3=非法命令`、`4=动作中直接换向`、`5=反馈/通信无效`、`6=动作超时`。控制权撤销时，上游必须清零命令；本 FB 不再接收单阀许可。

在反馈有效、超时已配置且无故障时，空闲阀接收到 `1=开` 或 `2=关` 即开始动作。目标命令可保持，到位扫描即关闭该阀两路输出；到位后限位抖动不会使旧命令重新启动。发送下一动作前必须回到 `0=停止`。动作中直接切换 1/2 会停输出并报故障 4；执行器要求的反向停顿时间还应由上层流程保证，不能把一个扫描周期当作已验证的机械换向延时。

取消 Armed 后，若 PLC 重启、实例初始化或下载后 `Command` 仍为 1/2，且其他条件正常，阀可能立即动作；本 FB 不再自行阻止残留命令启动。现场仲裁及启动逻辑必须先清零命令并确认输出安全，再允许新的动作请求。不能仅依靠 PC/HMI 程序或本说明替代现场验证的安全回路。

在第 4.3 节反馈调用之后，每扫描调用控制块，再无条件写回拥有的输出位，否则上次输出可能保留：

```scl
"FB_WTS_SR40_ValveControl_DB"(
 Feedback := "DB_WTS_SR40_ValveFeedback".Data,
 IOData := "DB_WTS_SR40_ValveControl".Data);

"SMART_DO_0" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[0];
"SMART_DO_1" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[1];
"SMART_DO_2" := "DB_WTS_SR40_ValveControl".Data.DigitalCommand[2];
"SMART_DO_3" := ("SMART_DO_3" AND BYTE#16#0F) OR
   ("DB_WTS_SR40_ValveControl".Data.DigitalCommand[3] AND BYTE#16#F0);
"SMART_DO_4" := ("SMART_DO_4" AND BYTE#16#E0) OR
   ("DB_WTS_SR40_ValveControl".Data.DigitalCommand[4] AND BYTE#16#1F);
```

不写 `SMART_DO_5`；保留 `SMART_DO_3` bit0..3 与 `SMART_DO_4` bit5..7。输出必须由统一的最终合成段写入，删除或迁移工程中其他对这些点的驱动网络，避免后续整字节赋值覆盖本块结果。单纯生成源文件不会自动替换在线程序。

现场接入前的必要条件：

1. 确认限位有效电平和每路最大行程时间，按执行器规格及现场测量设置超时；不要直接写入任意示例时间。
2. SR40 本地必须有开/关输出互锁、对应目标限位停输出以及通信失效/CPU STOP 时的输出撤销策略。仅在 1212C 清零无法保证断网后的 SR40 继电器断电。本源不包含 SR40 本地程序，也不替代硬件安全回路。
3. 先使用断开执行器的指示负载测试 S1，确保只有指定方向输出；依次触发开、关到位，确认两路都断电。再验证其余阀门，特别是 S9/S13 的非连续物理字节。
4. 检查目标到位后保持命令及限位抖动不重启；停止命令、撤销许可、双限位、非法命令、通信无效、超时均停止；故障清除后无新命令不自动恢复。
5. 验证停机复位和重新下发命令，并监控 `SMART_DO_3` bit6/7 及 `SMART_DO_4/5` 未被影响。断开链路时在 SR40 物理端确认输出撤销。

本地已对单阀 SCL 控制体进行受限语法转换后运行 178 项序列/打包断言，R_TRIG 和 TON 使用测试模型。该结果不是 Siemens 编译或 PLC 仿真结果；仍需 TIA V20 编译（包括数组多重实例及定时器支持）、PLCSIM 和现场验收，完成前不要使能执行器。

## 5. 尚待现场冻结

1. SR40 系统块中实际 CPU 固件是否达到 V2.5；若不是，确认该 CPU 是否可升级并支持 Smart Device。
2. PROFINET 设备名、SR40 IP、TIA 实际安装的 GSDML 版本、SR40 数字 QB/AO QB 两个被截图截断的完整本地起始地址。
3. 当前数字量 Controller 地址及 SR40 物理字节顺序已按文首表确认；尚需核实模拟量独立传输区和数字量其他点用途。
4. SR40 EM AQ04 的真实通道地址、4–20 mA 模块参数与 raw scaling。
5. 到位停输出已确认；仍需验收限位有效电平，确认动作超时、反向停顿和 SR40 断网安全策略。
6. 3 个两线制电磁阀的名称、物理 I/O 点和控制/反馈语义。

## 6. 资料与方案边界

- 西门子资料：[S7-1500 作控制器，S7-200 SMART 作智能设备](https://www.ad.siemens.com.cn/download/materialaggregation_561.html#-561)。官方示例说明使用 PROFINET 向导选择 Smart Device 并导出 GSDML。本项目实际导入的 GSDML 已明确给出 DI/DO/AO 子模块长度 56/48/16 BYTE；SR40 系统块本地起始地址和 TIA Controller 过程映像地址仍需在各自工程中核对。
- 旧文件 [SR40 数字阀 PUT/GET 映射](archive/legacy-io/SR40_数字阀S7_PUT_GET映射.md) 描述的是 PUT/GET 备选方案，不是本 PROFINET 传输区布局；选定 PROFINET 后不要同时照搬旧文件中的 VB/DB1 邮箱。
