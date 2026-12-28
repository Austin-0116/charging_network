# T06 第一天 · C 界面与根工程验证

2026-12-28 在 `feat/ui` 的代码提交 `e09520a` 验证，合入的 `main` 基线为 `a150627`。C 的构建和界面检查通过。D1 三方集成结论仍需 B 的 MySQL 实连记录和 A 的最终复核。

## 验证结果

| 项目 | 本次结果 |
| --- | --- |
| [根工程干净构建](day1-ui-build.txt) | 使用全新目录完成 31 步构建，生成真实 core、data 库、两个测试程序和 `charging_ui.exe`。另用仅含根 CMakeLists 的临时目录复测，缺模块时配置失败，退出码 1。 |
| [详细 CTest 输出](day1-core-integration.txt) | 2/2 通过，0 跳过。`core_tests` 共 22 组、278 项断言，0 失败。`data_tests` 共 9 项通过，覆盖连接参数和 QMYSQL 驱动可用性，未登录数据库。 |
| 启动与交互 | 默认和 `--inmemory` 两种方式均找到主窗口，正常关闭后退出码为 0。四页切换、时间调整和复位通过，未接入的业务按钮保持禁用。 |
| 中文提示 | 关闭原因 `FaultCancel` 显示“报障取消”，`Expired` 显示“过期回收”。服务原文保留，冲突单号缺失时补充，已有时不重复。 |
| 手动连接检测 | 默认显示“未检测”。已检查密码遮蔽和取消后状态不变。确认输入后由 B 的 `probeMySqlConnection()` 做只读检测，成功时显示版本、数据库名及临时连接已关闭的提示。离线模式隐藏检测按钮。 |

[地图](day1-page1.png) · [预约](day1-page2.png) · [计费](day1-page3.png) · [工单](day1-page4.png) · [离线模式](day1-inmemory.png)

启动检查使用根工程生成的可执行文件。截图和交互检查使用同一次构建的 UI 目标文件，临时链接 Qt 启动回调，逐页切换后调用 `QWidget::grab()`。费率配置与预约、计费、工单服务尚未接入。接口约定见[冻结记录](../interface-freeze.md)。

## 本机复现

Qt Creator 打开仓库[根 CMakeLists.txt](../../../CMakeLists.txt)，选择 Qt 6.12.1 MinGW 64 位套件和 `charging_ui` 目标。本次使用 MinGW 15.1.0、CMake 3.30.5 和 Ninja 1.12.1。

在仓库根目录执行以下 PowerShell 命令。本机另将 QMYSQL 插件放在 `build/local-qt/sqldrivers`，客户端运行库放在 `build/local-qt`，这些二进制文件未提交。其他机器若已配置匹配的驱动和客户端库，可省略对应的环境变量设置。

```powershell
$env:Path = 'D:/Qt/6.12.1/mingw_64/bin;D:/Qt/Tools/mingw1510_64/bin;D:/Qt/Tools/Ninja;D:/Qt/Tools/CMake_64/bin;' + $env:Path
$env:QT_PLUGIN_PATH = "$PWD/build/local-qt"
$env:Path = "$env:QT_PLUGIN_PATH;" + $env:Path
cmake -S . -B build/day1-final -G Ninja -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64
cmake --build build/day1-final -j 6
ctest --test-dir build/day1-final --output-on-failure -V
./build/day1-final/charging_ui.exe
./build/day1-final/charging_ui.exe --inmemory
```

课堂参考包括 `02-SignalSlotLab` 的按钮连接、`03-EventLoopLab` 的定时器、`04-LayoutLab` 的页面布局、`05-StyleLab` 的资源与样式，以及 `10-LayeredTaskLab` 的分层构建。
