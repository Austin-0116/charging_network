# 第三天 · 时段预约与计费明细

2026-12-30 在 Windows、Qt 6.12.1、MinGW 15.1 和独立的 MySQL 8.4.13 实例上验证。[测试输出与数据库读回记录](day3-tests.txt)中 6 项 CTest 全部通过。随后单独运行窗口写库测试，确认两笔预约落库。

## 真实 MySQL 窗口验证

| 操作 | 观察结果 |
| --- | --- |
| [选择 GF-F01 并提交 60 分钟的预约](day3-reservation.png) | 选中新增的 #4，状态为待签到。预约已进入当前时段，地图显示已预约。 |
| [再次提交相同时段](day3-conflict.png) | 状态栏显示服务返回的冲突预约号 #4，列表仍只有一行。 |
| [切换到计费明细](day3-billing.png) | 保留 #4，显示“尚无费用”，开始充电和结算均不可用。 |
| 另选 GF-S01，预约 23:45 至次日 00:15 | 读回 #5，时长为 30 分钟。两笔预约均为 Pending，缓冲各 10 分钟，费用行数为 0。 |

未选桩、空车牌和起止时间相同均触发中文提示。输入和显示采用上海时间，提交时转换为 Unix 纪元分钟。InMemory 测试还覆盖切换演示数据后恢复原预约，以及未连接时禁止提交。

## 结算界面与待联调项

当前数据层提供 `listChargers`、`listReservations` 和 `reserve`。[界面适配代码](../../orderactions.h)按[冻结接口](../../../core/docs/interface-freeze.md)逐项绑定。缺少接口时禁用相应操作并说明原因。B 提交后需重新编译，再逐项实测。

| 预约状态 | 允许操作 | 服务接口 |
| --- | --- | --- |
| Pending | 在时段预约页签到或取消 | `checkIn`、`cancel` |
| CheckedIn | 在计费明细页开始充电 | `startCharging` |
| Charging | 结束并结算，显示返回的账单 | `finishAndSettle` |
| Completed | 重查账单 | `getBill` |
| Cancelled、Expired | 只读 | 无 |

[界面测试样例](day3-bill-fixture.png)使用[测试程序](../../order_tests.cpp)提供的跨年账单，验证两段用电、总电量 60000 Wh、基础能源费 18.00 元、节假日加价 1.80 元、罚款 0.00 元和合计 19.80 元的展示。界面只做整数分到元的格式化，费用行不完整时清空金额并提示。样例不进入主程序，也没有写入 MySQL。

待 B 接口可用后，用独立实例实测取消、签到窗口、签到后禁止取消、开始充电、推进业务时间后结算，以及重启后查询同一账单。核对预约已完成、桩已空闲、三行费用与合计一致。

## 复测

在已配置 Qt、MinGW、CMake 和 Ninja 的仓库根目录运行以下命令。MySQL 集成测试需要可用的 QMYSQL 驱动和测试库环境变量，未配置时检查 CTest 的跳过项。

```powershell
cmake -S . -B ui/build/day3 -G Ninja -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64
cmake --build ui/build/day3 -j 6
ctest --test-dir ui/build/day3 --output-on-failure
./ui/build/day3/ui/ui_order_tests.exe --inmemory -platform offscreen --screenshots ui/build/day3
```

如需复测窗口写库，先在独立临时实例中准备名为 `charging_network_ui_test` 的库，按项目表结构和种子数据初始化为 8 个空闲桩、0 笔预约。设置 `T06_DB_HOST`、`T06_DB_PORT`、`T06_DB_NAME`、`T06_DB_USER` 和 `T06_DB_PASSWORD` 后运行下方命令。该测试会保留两笔预约供核对，预约号取决于自增序列。

```powershell
./ui/build/day3/ui/ui_order_tests.exe --write-test-db -platform offscreen --screenshots ui/build/day3
```
