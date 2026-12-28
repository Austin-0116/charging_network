# T06 第一天 · C 页面与集成

2026-12-28，在 Windows 使用 Qt 6.12.1、MinGW 15.1.0、CMake 3.30.5、Ninja 1.12.1 验证。工程目录为 `D:\charging_network\project_playC`，本地分支为 `core`。

## 打开工程

Qt Creator 打开 `D:\charging_network\project_playC\CMakeLists.txt`，选择 Qt 6.12.1 MinGW 64 位套件和 `charging_ui` 目标。也可以在工程目录用 PowerShell 构建。

```powershell
Set-Location -LiteralPath 'D:\charging_network\project_playC'
$env:Path = 'D:\Qt\6.12.1\mingw_64\bin;D:\Qt\Tools\mingw1510_64\bin;D:\Qt\Tools\Ninja;D:\Qt\Tools\CMake_64\bin;' + $env:Path
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64
cmake --build build
ctest --test-dir build -V
.\build\charging_ui.exe
.\build\charging_ui.exe --inmemory
```

## 验证记录

- [干净构建日志](day1-ui-build.txt) 记录五个目标在 `build/day1-clean` 完成构建。当前分支缺 A、B 两个模块，根 CMake 在构建目录生成两个临时静态库，两个测试入口返回 77，CTest 将它们标为 Skipped。合入相应子目录后重新配置即可替换占位目标。
- [核心集成日志](day1-core-integration.txt) 记录单独导出 `origin/feat/core` 的 `8204b2c` 中 `src/core` 与 `tests/core` 到 `build/with-core`，搭配同一份 C 的根工程、界面和资源，在 `build/day1-integration` 构建。核心测试 22 组、277 项断言、0 项失败。数据测试仍跳过。未合并或改写 A 的分支。
- 已用本机 Qt 运行库启动 `build/charging_ui.exe`。仅保留 Windows 系统路径时，默认和 `--inmemory` 两种启动方式均找到主窗口，发送关闭消息后进程返回 0。
- 截图使用同一组应用目标文件，临时链接 Qt 启动回调，切换标签后调用窗口的 `grab()`。检查了四页切换、业务按钮禁用、模式标签、−1 / +1 / +30 / 回到现在的时间显示和冲突单号提示。验收后已将临时截图工具和编译产物移出工程，运行前请按上文重新构建。
- 未连接 MySQL，未加载费率配置。InMemory 只展示模式标识。预约、结算、报障操作保持禁用。签到入口和共享时钟详见[待确认记录](../interface-freeze.md)。

## 页面截图

[地图](day1-page1.png) · [预约](day1-page2.png) · [计费](day1-page3.png) · [工单](day1-page4.png) · [离线模式](day1-inmemory.png)

## 课堂示例对应关系

| 入口 | 课堂参考 | D1 使用方式 |
| --- | --- | --- |
| mainwindow.cpp | 02-SignalSlotLab、03-EventLoopLab、04-LayoutLab-02 | 主窗口、布局、按钮连接、GUI 定时器、状态栏 |
| pages.cpp | 04-LayoutLab-01、04-LayoutLab-02 | 布局、表单、空列表列头。接入数据后再使用 06-ModelViewLab |
| main.cpp、resources | 05-StyleLab | QRC 嵌入图标与插图，QFile 加载 QSS |
| CMakeLists.txt | 10-LayeredTaskLab | 分目标构建，核心层保持纯 C++ |

因项目要求补充 QTabWidget、QCheckBox、QTimeZone、QHash 和 CTest。未增加网络模块、工作线程或 UI 侧业务算法。
