# DN25 原生面板组态工具（V20，锁定交付）

## 1. 调用

在 Windows 64 位 PowerShell、仓库根目录执行。需要本机 TIA Portal V20 PublicAPI、.NET Framework 4.x 编译器；使用工程时还需要 WinCC Unified Engineering、相应设备支持及 Openness 授权。

```powershell
# 默认行为：编译工具并加载 Siemens DLL，不启动 TIA，无需工程。
& .\scripts\unified\Invoke-Dn25Panel.ps1 -Verify

# 仅供副本负责人以后执行。以下路径、名称、坐标均为示例。
& .\scripts\unified\Invoke-Dn25Panel.ps1 -Apply `
  -CopyProject 'D:\TIA-copies\closed\panel.ap20' -OutputParent 'D:\TIA-output' `
  -Device 'HMI_1' -Screen '工艺/DN25' -Connection 'PLC_1_HMI' -X 16 -Y 320
```

输入须为完整、独立、已关闭且复制期间无人修改的工程目录，不是单独一个 `.ap20` 文件。输出父目录须预先存在。两个位置都必须在仓库外；不要传原工程。工具复制整个输入目录至输出父目录下新建的 `DN25-<GUID>` 目录，只用新的无界面 TIA 会话打开后者。不附加已有会话，不上线、不下载。失败时丢弃打印的整个输出目录，输入无需回滚。

## 2. 生成契约

- 设备名是项目顶层设备的精确名称，其下须恰有一个 Unified 软件容器。画面可为根画面名或用 `/` 分隔的组路径；连接必须已存在。工具不按 IP 猜测、创建或改变连接。
- 在指定已有画面的 `(X,Y)` 追加固定 `480 × 248` 区域。不清屏、不删除或移动已有对象。拒绝越界、与已枚举对象边界相交、已识别的旋转对象或不能读取边界的对象。工程背景图元也可能占满画面，此时不要绕过冲突检查：在工作副本中准备独立 DN25 自动测试画面，或在编辑器按既有图层手动排版。已有模板、弹窗、动态位置等须另外目视核对。
- 新建专用标签表 `WTS_DN25_Auto`。每个 HMI 名为 `WTS_DN25_Auto_<字段>`，`Connection` 指定已有连接，`AccessMode=SymbolicAccess`，`PlcTag=DB_WTS_DN25_AutoTest.<字段>`。表或标签已存在则拒绝重复安装。

| 字段 | PLC 类型 | 面板行为 |
| --- | --- | --- |
| Start、Abort、Confirm | Bool | 各有原生按钮及对应命令标签；按钮固定禁用，无事件，无写入。Abort 不是急停。 |
| State、SubStep、WaitReason、FirstFault、Result | Int | 独立原生输出域，`ProcessValue` 绑定对应 HMI 标签，只读，不解释未核实的枚举。 |
| SafeToRemove | Bool | 只读原始位，标明 `NOT A PERMIT`；不是可操作许可，在线也不放行。 |

所有命令均无按住重复、周期写、画面加载写、断线缓存或重连补写逻辑。通信异常时普通读数可能为旧值；本工具没有宣称能判断其新鲜度。原有画面上任何既有操作和许可不在本工具控制范围内。

## 3. 验证边界与接手验收

本机依据：`Portal V20/PublicAPI/V20` 内的 `Siemens.Engineering.xml`、`Siemens.Engineering.Hmi.xml` 和对应 DLL。Unified 的 `HmiSoftware`、`HmiButton`、`HmiTagComposition.Create(name,tagTableName)`、`TagDynamization` 在主工程 API 内，不能用经典 WinCC API 替代。`-Verify` 编译和加载强类型调用，不打开工程，不证明特定 MTP1000 Unified Basic 设备固件接受所有属性。

1. 在副本确认连接对端、实例 DB、九个字段及 HMI 访问属性。对照 TIA 选择器生成的实际符号路径逐项交叉引用，不能仅凭相似的 HMI 标签名验收。工具只在承载 HMI 的设备项提供 `ICompilable` 且编译无错误、无警告后调用保存。此结果不能替代在编辑器执行 **HMI 软件完整编译**。
2. 在编辑器比较原画面与输出；检查三按钮、六个只读域、各运行语言、图层遮挡及触摸区域。若 Basic 设备或 Openness 拒绝工厂、属性或编译服务，弃用该输出；在另一工作副本内用原生“按钮／I/O 域／HMI 变量”按上表建组态并完整编译，不用 HTML 或猜测 XML 导入格式。
3. 要使按钮真正可操作，需先由 PLC 负责人确认会话、新鲜度、单次命令确认与超时作废契约。现有三个 Bool 的上升沿检测本身不能识别迟到的旧命令。不要简单地把 Press/Release 直接绑为置位/复位。设备不支持所需质量或握手机制时，保留锁定版。
4. 开放许可前，在隔离仿真中以 `SafeToRemove=TRUE` 断开连接：过期或质量未知时有效许可必须为假；重连后仍须取得本次会话的新鲜有效采样。分别在按下前、命令发送后确认前、按钮释放前断线，并测试重连、页面切换和面板重启：无新人工动作时 PLC 新接受命令计数必须为零。未通过不得启用控件或将原始位解释为拆卸许可。