# DAM99 双变频泵手动 AO 接入

## 已冻结映射

| 设备 | AO 通道 | 频率输出 | RUN DO | 运行反馈 |
|---|---|---|---|---|
| Pump1 / 小泵 | AO2 | 0..50 Hz → 4..20 mA | `1200 Q0.0` | `1200 I0.0` |
| Pump2 / 大泵 | AO1 | 0..50 Hz → 4..20 mA | `1200 Q0.1` | `1200 I0.1` |

RS485 ID 为 99。单独设置大泵时向 `0x0050` 写 1 WORD；单独设置小泵时向 `0x0051` 写 1 WORD。若同一扫描同时应用两泵设定，则从 `0x0050` 连续写 2 WORD。当前按 `mA × 1000` 写入单 WORD；例如报文数据 `12000` 按此比例代表 `12.000 mA`。需用实际电流测量确认从站寄存器缩放。

VFD 块中的 `AOWriteStart` 保持 Modbus 原始偏移（大泵 `16#0050`、小泵 `16#0051`）；进入 Siemens `MB_MASTER.DATA_ADDR` 前，调度器转换为保持寄存器表示法 `40001 + 偏移`，因此小泵参数为 `40082`，大泵为 `40081`。线上请求帧中的地址仍分别是 `0x0051` 和 `0x0050`。

两台泵只有一个运行反馈 DI，没有独立故障反馈 DI。运行状态仅解释 `I0.0/I0.1`，不得把其余位当作故障。

## PLC 对接

`FB_WTS_VFD_ManualAO` 一次维护两台泵的 `Setpoint_mA[0..1]` 和 `RunRequest[0..1]`：索引 0 是小泵，索引 1 是大泵。单独修改频率只写目标泵的寄存器，不重写另一泵。

```scl
#PumpStatus[0] := %I0.0;
#PumpStatus[1] := %I0.1;

"FB_WTS_PC_Overview_DB"(
    ManualControlAllowed := #ManualControlAllowed,
    PumpStatus := #PumpStatus,
    PumpMappingValid := #DualPumpMappingValid,
    PumpStartRequest => #PumpPcStartRequest,
    PumpFrequencyRequest_Hz => #PumpPcFrequencyRequest_Hz,
    PumpFrequencyApplyRequest => #PumpPcFrequencyApplyRequest);

"FB_WTS_VFD_ManualAO_DB"(
    RemoteIOReady := #RemoteIOReady,
    RunningFeedback := ARRAY[0..1] OF BOOL["I0.0", "I0.1"],
    PCControlEnable := #ManualControlAllowed AND #DualPumpMappingValid,
    PCFrequency_Hz := #PumpPcFrequencyRequest_Hz,
    PCApplyRequest := #PumpPcFrequencyApplyRequest,
    PCRunRequest := #PumpPcStartRequest,
    Data := "DB_WTS_VFD_ManualAO".Data,
    RunDO => #PumpRunDO);

"Q0.0" := #PumpRunDO[0]; // 小泵
"Q0.1" := #PumpRunDO[1]; // 大泵
```

`CommissioningEnable` 初始为 FALSE。AO1 大泵和 AO2 小泵均按 4–20 mA 换算：0/25/50 Hz 对应 4/12/20 mA，即寄存器值 4000/12000/20000（按当前 `mA × 1000` 假设）。

## 联调

1. 保持 `CommissioningEnable=FALSE`，确认 `Q0.0/Q0.1=FALSE`；启用后启停由运行请求控制，与 AO 写入故障/过程状态分开。运行中应用新频率不应改变 RUN 输出；AO 写失败记录状态，但不锁死 RUN 或后续重试。
2. 分别设小泵 0/25/50 Hz，核对帧中 `0x0051` 为 4000/12000/20000，实测 AO2 为 4/12/20 mA，AO1 数据不变。
3. 分别设大泵 0/25/50 Hz，核对帧中 `0x0050` 为 4000/12000/20000，实测 AO1 为 4/12/20 mA，AO2 数据不变。
4. 验证 `I0.0/I0.1` 与小泵/大泵运行状态一一对应。
5. 验证控制权撤销、RS485 失联、写入故障和 PLC 重启均不会自动重启。
***