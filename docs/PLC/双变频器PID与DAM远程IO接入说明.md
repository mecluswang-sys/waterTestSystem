# 双变频器 PID 与 DAM 远程 I/O 接入说明（TIA Portal V20）

适用设备：S7-1200、CB 1241 RS485、站号 99 的 ZQWL-DAM 串口版单极性模拟量 I/O、两台变频器。远程 I/O 串口参数应与主站一致：9600 bit/s、8 数据位、无校验、1 停止位。

## 本次新增

`WTS_DualVFD_PID_TIA20.scl` 包含：

- 两路独立、参数存于 `DB_WTS_DualVFD.Data.Config` 的 PID 控制器；比例、积分、微分、偏置、输出限值和正/反作用均可在线整定。
- 远程 I/O 模拟量写请求：站号 99，功能码 16（Write Multiple Registers），起始寄存器 `16#0070`，写 4 个寄存器。
- 通道 1 给流量变频器，通道 2 给压力变频器；每个给定为 0～20 mA IEEE-754 REAL。
- PLC 数字量输出 `FlowRunDO`、`PressureRunDO` 分别接至对应变频器的 DI 运行端子。
- 未使能、急停链不健康、远程 I/O 不在线、PID 输入无效、参数不合法或 AO 写入故障时，禁止对应运行 DO，并把该通道给定设为 0 mA。

DB 初始为禁用，运行请求为 FALSE，Kp/Ti/Td 为 0。它不会在导入后自动启动设备。PID 参数、设定值和单位必须在现场确认后再整定。

## TIA 导入和调用

1. 在 TIA Portal V20 的外部源中导入 `WTS_DualVFD_PID_TIA20.scl`，生成块并检查编译结果；DB 的优化访问已关闭，以便兼容固定 DB 布局。
2. 在每个 100 ms 周期调用一次 `FB_WTS_DualVFD_Control` 实例。`CycleTime_s` 必须与实际调用周期一致。
   ```pascal
   "FB_WTS_DualVFD_Control_DB"(
      FlowPV := #FlowPV,
      FlowPVValid := #FlowPVValid,
      PressurePV := #PressurePV,
      PressurePVValid := #PressurePVValid,
      EmergencyStopHealthy := #EmergencyStopHealthy,
      RemoteIOReady := #RemoteIOReady,
      WriteBusy := #AOWriteBusy,
      WriteDone := #AOWriteDone,
      WriteError := #AOWriteError,
      Db := "DB_WTS_DualVFD".Data,
      FlowRunDO => #FlowRunDO,
      PressureRunDO => #PressureRunDO,
      AOWriteReq => #AOWriteReq,
      AODeviceAddress => #AODeviceAddress,
      AOStartAddress => #AOStartAddress,
      AOWordCount => #AOWordCount,
      AORegisters => #AORegisters);
   ```
   `#AORegisters` 在调用块中声明为 `ARRAY[0..3] OF WORD`；实例名按项目内的 FB 调用约定修改。
3. 将 `FlowPV`、`PressurePV` 接到现有 Modbus 采集与换算结果，不要把原始 WORD 直接当作 REAL。
   - 流量反馈使用现有 DB1 流量缓冲：起始字偏移 136，寄存器索引 8/9（寄存器 98/99）。仅当流量计单位码为 3 时可直接作为 m³/h；其他单位先换算或将控制设定值统一为同一单位。
   - 压力反馈使用现有压力缓冲中已完成标定和单位换算的工程值。当前压力结构说明的单传感器步长为 34 字节，WORD[2]/WORD[3] 为低/高 16 位；具体传感器索引、数据有效位及转换逻辑以现场正在运行的 PLC 采集程序为准。
   - `FlowPVValid`/`PressurePVValid` 必须包含通讯新鲜度判断；断线或数据超时要置 FALSE，不能保持 TRUE 并继续使用过期 PV。
4. `EmergencyStopHealthy` 接实际安全链状态，`RemoteIOReady` 接站号 99 的通讯状态。急停必须由独立硬件安全回路保证；软件联锁不替代安全继电器、变频器 STO 或泄压保护。
5. 把 `FlowRunDO` 和 `PressureRunDO` 分别映射到实际 PLC DO 点，再接入相应变频器 DI。必须确认变频器 DI 控制模式、有效电平、急停/故障复位策略及断线后的安全状态。
6. 将 `AOWriteReq`、`AODeviceAddress`、`AOStartAddress`、`AOWordCount`、`AORegisters[0..3]` 接到现有 RS485 Modbus 主站调度器的写多个寄存器请求；把该 AO 请求自己的 `BUSY`、`DONE`、`ERROR` 分别回接到 `WriteBusy`、`WriteDone`、`WriteError`。这些反馈不可复用其他从站轮询的完成/错误信号。
   - 模块手册例子 `5.0` 的数据字节为 `00 00 40 A0`，因此本块按低 WORD 在前排列：`AORegisters[0]=低字`、`[1]=高字`；通道 2 同理。每次从 `16#0070` 连续写 4 个 WORD。
   - RS485 总线上传感器、流量计和远程 I/O 必须由一个调度器串行访问；不要并发调用多个 Modbus 主站事务。写请求脉冲为一个 PLC 扫描周期，数据在事务等待期间保持不变。
7. 先保持 `AutoEnable=FALSE` 和两个 `RunRequest=FALSE` 在线验证报文、浮点字序、20 mA 满量程和电流输出。确认驱动器模拟输入量程与 0～20 mA 匹配后，才允许受控试运行。

## PID 和工程量

- `Flow.Setpoint`、`FlowPV` 使用 m³/h；流量计单位码不是 3 时需先转换。
- `Pressure.Setpoint`、`PressurePV` 必须使用相同工程单位。现场“公斤”具体是 kgf/cm²、bar 还是其他单位，需与传感器配置核实，不应只凭显示文字换算。
- `Kp`、`Ti_s`、`Td_s` 分别为比例增益、积分时间（秒）、微分时间（秒）；`Ti_s=0` 或 `Td_s=0` 关闭对应项。`Bias_mA` 是输出偏置。
- 默认直接作用：PV 低于设定值时增大输出。若设备实际作用相反，将 `ReverseActing=TRUE`，并先在低风险条件下验证。
- `Min_mA`/`Max_mA` 限制在 0～20 mA。变频器模拟输入如何把电流转换为频率，由变频器参数决定；必须在变频器侧确认 0/20 mA 对应频率及最小运行频率。
- 先使用保守 Kp、关闭 I/D、低设定值进行现场整定。压力上限、流量上限、泵/管路允许范围以及独立超压联锁未在资料中给出，须在投运前由现场工程人员补齐。

## 现场待核对

- 项目现有 CB 1241 调度器接口与本块输出接口的具体连接；归档工程中没有可直接引用的 OB1/Modbus 源代码。
- 站号 99 的确切型号、模拟量通道配置、输出数据字序及故障/掉线行为；目前按用户提供的 5.0 报文示例采用低 WORD 在前。
- 压力传感器输入来源、换算后的单位和控制通道号，以及流量计当前轮询缓存确实对应站号/设备。
- 两个变频器 DO 接线地址、DI 极性、模拟输入缩放、RUN 许可和失联安全策略。
- 不能仅在 PLC 软件中假设急停、超压保护或驱动器故障保护已经具备。

本仓库没有 TIA Portal 编译器或现场硬件；导入生成块并通过离线编译、在线监控和受控低风险试运行后，才能确认最终工程可用。
