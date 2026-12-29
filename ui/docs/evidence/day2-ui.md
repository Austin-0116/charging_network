# T06 第二天 · 充电桩地图

2026-12-29 在 `main` 的 `022d166` 基础上完成页面集成。使用 Qt 6.12.1、MinGW 15.1、CMake 和 Ninja，从空目录构建，49 步完成。[CTest 输出摘录](day2-tests.txt)记录了 5 项通过、0 项跳过。核心测试通过 384 项断言，数据层单元测试通过 99 项检查，MySQL 集成测试通过 26 项检查。

## 验收截图

- [MySQL 实库地图](day2-mysql.png)使用本机独立的 MySQL 8.4.13 临时实例。导入仓库的 [schema](../../../data/sql/schema.sql) 和 [seed](../../../data/sql/seed.sql) 后，高速服务区和城区各 4 个桩。数据层测试写入并读回 Pending，冲突请求没有增加行数，测试结束后清理了测试预约。截图时 8 个桩均空闲，当前和下一预约均为“暂无”。验证结束后已关闭临时实例。
- [InMemory 演示地图](day2-inmemory.png)勾选了“显示演示预约”。GF-F01 同时显示充电中的 101 号单和下一笔 104 号单。点击“+30 分钟”后，GF-S01 的 103 号单从下一预约移到当前预约，点击“回到现在”可复原。样例只在离线模式下提供。

- [待签到预约进入当前时段](day2-pending.png)记录了修复后离线演示推进 30 分钟并手动刷新的结果。测试还通过内存服务实际调用 `reserve()`，检查开始前、开始时、结束前和结束时的显示状态与原始桩状态。

截图由 `ui_map_tests` 使用主程序入口和同一组窗口组件，通过 Qt 离屏渲染和 `QWidget::grab()` 生成。测试还覆盖空桩、异常时段、跨日显示、提前签到、超时充电、切页、手动刷新、错误恢复和未连接状态。

## 页面行为

每次刷新各调用一次 `ChargingService::listChargers()` 和 `listReservations()`。按桩号分组后，优先显示充电中或仍在有效期内的已签到单。已有占桩单时显示后续第一笔待签到单。显示时间采用上海时区。

卡片和分区空闲数共用 `ChargerCard::displayState()`。当桩记录为空闲且待签到预约进入 `[startAt, endAt)` 时，卡片显示“已预约”，该桩从空闲数中扣除。仅有未来预约或待签到时段已经结束时，空闲桩仍计为空闲。地图保留原始桩状态，不会覆盖充电中或故障维修状态。

复核时勾选“显示演示预约”。GF-S01 初始空闲，高速服务区空闲 3 / 4。点击“+30 分钟”后，103 号单进入当前时段，GF-S01 显示“已预约”，高速服务区空闲 2 / 4。点击“刷新地图”后结果保持不变，点击“回到现在”后恢复为 3 / 4。城区始终为 2 / 4。

点击刷新、切回地图和调整业务时间都会重新查询。顶部定时器只更新时钟文字。界面不修改预约状态，不执行 SQL。读取失败会清空旧卡片并显示中文提示。预约、计费和工单操作保留第一天的占位状态。

## 目录核对

界面源码直接放在 [ui](../../) 下。主窗口使用 [mainwindow.cpp](../../mainwindow.cpp)，四页使用 [pages.cpp](../../pages.cpp)，地图模型使用 [mapmodel.cpp](../../mapmodel.cpp)，展示文本使用 [displaytext.cpp](../../displaytext.cpp)。[地图测试](../../map_tests.cpp)与源码同级，只编入测试程序。图标和样式位于 [resources](../../resources/)，截图和测试记录位于 [docs/evidence](./)。

本机可直接运行 `ui/build/day2/charging_ui.exe`，或双击同目录的“离线演示”快捷方式。运行包和构建缓存只留在本机。整理目录后，从空的 `ui/build/day2-check` 重新构建，4 项测试通过。此次没有设置数据库密码，MySQL 集成测试跳过。上方实库记录来自整理前的同日验证。

## 本机复现

在仓库根目录用 PowerShell 执行。下列路径匹配本机 Qt 套件。其他机器请设置自己的 Qt、编译器、数据库驱动和客户端库路径。

```powershell
$env:QT_PLUGIN_PATH = "$PWD/ui/build/day2"
$env:Path = "D:/Qt/6.12.1/mingw_64/bin;D:/Qt/Tools/mingw1510_64/bin;D:/Qt/Tools/Ninja;D:/Qt/Tools/CMake_64/bin;$env:QT_PLUGIN_PATH;" + $env:Path
cmake -S . -B ui/build/day2-check -G Ninja -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64
cmake --build ui/build/day2-check -j 6
ctest --test-dir ui/build/day2-check -R '^ui_map_tests$' --output-on-failure
./ui/build/day2-check/charging_ui.exe --inmemory
```

默认启动 `./ui/build/day2-check/charging_ui.exe` 后，点击“连接数据库”输入密码。连接参数由数据层读取，支持 `T06_DB_HOST`、`T06_DB_PORT`、`T06_DB_NAME`、`T06_DB_USER`。已在当前进程设置 `T06_DB_PASSWORD` 时会自动尝试连接。连接失败时保持 MySQL 模式。

完整 CTest 涉及数据库写入。按[数据层运行手册](../../../data/docs/day2-runbook.md)准备专用测试库和进程环境后，运行 `ctest --test-dir ui/build/day2-check --output-on-failure`。未设置密码时 MySQL 集成测试会跳过。额外用 `./ui/build/day2-check/ui/ui_map_tests.exe -platform offscreen --snapshot ui/build/day2-check/mysql.png` 只读检查实库页面，要求 8 个初始桩和空预约表。离屏截图需配置可用的中文字体。
