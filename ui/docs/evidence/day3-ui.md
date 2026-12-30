# 第三天 · 预约、充电和结算联调

2026 年 12 月 30 日，基于 `main` 的 `e3c9368` 完成联调。该版本已包含 A 的[计价和罚款验证](../../../core/docs/d3-verification.md)（`d435ed4`）与 B 的[充电事务及账单查询](../../../data/docs/day3-runbook.md)（`79b4b36`）。

**8 项 CTest 全部通过，无跳过。** 核心层通过 419 项断言，D3 数据层通过 87 项单元检查与 35 项 MySQL 检查。另用两个独立的界面测试进程分别完成写入和重启查账。详见[测试输出及数据库读回结果](day3-tests.txt)。

## MySQL 界面验收

[窗口测试](../../order_tests.cpp)操作主程序的控件，调用同一套 [ChargingService](../../../data/src/include/charging_data/charging_service.h)。为复现跨年费率，测试将[业务时钟](../../democlock.h)固定从上海时间 2026 年 12 月 31 日 23:15 开始，未改系统时间。正常启动使用系统时间，四个页面共用分钟偏移。

| 业务时间 | 操作与截图 | 验证结果 |
| --- | --- | --- |
| 23:15 | [预约 GF-F01](day3-reservation.png)，[重复提交](day3-conflict.png) | #7 预约 23:45 至次日 00:04。重复提交显示冲突单号 #7，未增加记录。 |
| 23:15 | [提前签到](day3-early.png)，[切换到计费页](day3-billing.png) | 服务提示未到签到窗口，计费页显示“尚无费用”，不能开充或结算。 |
| 23:44 | [签到成功](day3-checkin.png) | 桩变为已预约，#7 不再允许取消。提前开充被拒绝。 |
| 23:45 | [开始充电](day3-charging.png) | 预约与地图均显示充电中。同一分钟结算被拒绝，保留充电状态。 |
| 次日 00:15 | [#8 签到遇到占桩](day3-busy.png)，[取消 #8](day3-cancel.png) | #8 预约 00:14 至 00:44。服务返回桩仍在充电的中文提示。取消 #8 后没有产生费用，#7 继续充电。 |
| 次日 00:15 | [结束并结算 #7](day3-settled.png) | 预约为 Completed，关闭原因为 UserFinish，GF-F01 回到 Idle，地图 8 个桩均空闲。 |
| 次日 00:15 | [重启界面后查账](day3-history.png) | 退出第一个进程，第二个进程通过 getBill 读回相同的两段用电和三项费用。 |

### 账单核对

实充 30 分钟，跨午夜两段各 30000 Wh，单价均为 30 分/kWh。第一段倍率为 100%，第二段按项目配置的元旦演示倍率 120% 计费。预约 00:04 结束，宽限 10 分钟，00:15 停充超出宽限 1 分钟。

| 费用 | 数据库金额（分） | 界面金额（元） |
| --- | ---: | ---: |
| 基础能源费 | 1800 | 18.00 |
| 节假日加价 | 180 | 1.80 |
| 超时罚款 | 5 | 0.05 |
| **合计** | **1985** | **19.85** |

[界面](../../pages.cpp)展示服务返回的用电切片和费用行，用整数分格式化金额。切换到无账单的预约或费用行不完整时清空旧金额。界面不执行 SQL，也不重算费率。

## 复测

在配置好 Qt、MinGW、CMake 和 Ninja 的仓库根目录运行。未配置测试数据库时，数据层 MySQL 用例会跳过。内存模式覆盖完整结算流程、已过期预约只读、切换演示数据后恢复原订单等场景。

```powershell
cmake -S . -B ui/build/day3 -G Ninja -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64
cmake --build ui/build/day3 -j 6
ctest --test-dir ui/build/day3 --output-on-failure
./ui/build/day3/charging_ui.exe --inmemory
```

本轮数据库复测使用独立的 MySQL 8.4.13 临时实例和 QMYSQL 驱动。准备名为 `charging_network_ui_test` 的测试库，按仓库表结构和种子数据初始化为 8 个空闲桩、0 笔预约。设置进程环境变量 `T06_DB_HOST`、`T06_DB_PORT`、`T06_DB_NAME`、`T06_DB_USER`、`T06_DB_PASSWORD`，依次运行下列命令。第一条会保留一笔已完成和一笔已取消的预约供第二条核对，实际编号取决于自增序列。

```powershell
./ui/build/day3/ui/ui_order_tests.exe --write-test-db -platform offscreen --screenshots ui/build/day3
./ui/build/day3/ui/ui_order_tests.exe --read-test-db -platform offscreen --screenshots ui/build/day3
```
