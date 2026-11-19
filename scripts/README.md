# 构建与启动脚本

当前 Windows 开发构建统一使用 `build-overview`（Visual Studio 2022 x64），Qt/Snap7 依赖从 `build/vcpkg_installed/x64-windows` 读取。

## 编译

```powershell
& ./scripts/build.ps1
```

默认构建 Debug 版，输出 `build-overview/bin/Debug/WaterTestSystem.exe`。Release 构建：

```powershell
& ./scripts/build.ps1 -BuildType Release
```

脚本会配置 CMake 并构建 `WaterTestSystem`，不会清理或删除构建缓存。也可通过 `-Target` 指定目标，例如：

```powershell
& ./scripts/build.ps1 -BuildType Debug -Target test_overview,test_overview_ui
```

## 运行/调试启动

启动已有 Debug 程序：

```powershell
& ./scripts/run_debug.ps1
```

先编译再启动：

```powershell
& ./scripts/run_debug.ps1 -Rebuild
```

只检查 EXE 和 Qt 插件是否就绪：

```powershell
& ./scripts/run_debug.ps1 -CheckOnly
```

`run_debug.ps1` 调用 `launch_overview.ps1` 设置 Qt 运行环境并启动总览。总览按配置自动连接 PLC；要使用 VS Code 断点调试仍需附加调试器或配置 `launch.json`。

## 测试

```powershell
cmake --build build-overview --config Debug --target test_overview test_database test_overview_ui
ctest --test-dir build-overview -C Debug --output-on-failure
& ./scripts/test_plc_engineering.ps1
```

`rebuild.ps1`、`clean.ps1`、`deploy.ps1` 是旧 `build` 目录工作流脚本，尚未迁移至当前目录结构；当前开发请使用上面的入口。`setup-cache.ps1` 仅用于配置 vcpkg 二进制缓存。
