# D3 B线验证记录（2026-12-30）

> 结论：B 线 D3 的签到、开始充电、结束并结算、取消、账单读取、过期回收和内存索引/工单堆已在 `feat/data` 实现。无密码全量 CTest `7` 项中 **5 Passed、2 Skipped、0 Failed**；D3 InMemory 单元 **PASS 87 checks**；真实 MySQL 8.4.13 集成 **PASS 35/35 checks**。本轮不做 D4 的报障/抢修事务和双连接并发。

## 1. 环境、范围与基线

- 基线提交：`feat/data` 的 `f6664a7`（D2 收尾）；本轮只改 `data/` 内的数据层头文件/实现/测试/文档与 `data/CMakeLists.txt`，未改 `core/`、`ui/`、根 `CMakeLists.txt`。
- 工具链：Qt 6.12.1 MinGW 64-bit、g++ 15.1.0、CMake/CTest 3.30.5、MinGW Makefiles；临时空构建目录在系统 temp（验证后清理），不提交构建产物。
- MySQL：本机 Community Server 8.4.13，`127.0.0.1:3306/charging_network`，账号 `t06_app`。密码只在本轮测试子进程的运行期内存环境 `T06_DB_PASSWORD` 中使用，未写入仓库、命令参数或日志。
- **运行前库里已有 3 条预约**：`reservation` 的 id 4/5/6，属于 charger 3，状态为 Pending/Expired/Pending；`fee_line=0`、`work_order=0`、8 个 charger 全部 Idle。它们是此前留下的数据，本轮没有删除或修改。
- D3 MySQL 测试因此不要求整库 `reservation=0`：它要求 `charger=8 Idle=8` 且目标 charger 1/2/4 无既有预约；只在 1/2/4 上写入 `D3IT-*` 夹具，结束时先删 fee_line 再删这些预约；**清理后回到运行前完全相同的计数（reservation=3）**。旧的 D2 MySQL 测试仍按自己的严格空表门禁，在当前非空库上不会通过；本轮没有带密码重跑 D2 MySQL 测试（其 D2 InMemory 单测仍通过）。

## 2. 无密码构建与回归

- 根工程全新配置、`cmake --build <temp> --parallel 4` exit 0；UI AutoMoc 也成功，说明头文件改动没有破坏 C 线集成。
- `ctest --test-dir <temp> --output-on-failure`：`data_tests`、`core_tests`、`charging_data_d2_unit_tests`、`charging_data_d3_unit_tests`、`ui_map_tests` Passed；两个 MySQL 集成测试因未设置 `T06_DB_PASSWORD` 按设计 **Skipped**。`100% tests passed, 0 tests failed out of 7`。原样输出见 [day3-ctest.txt](day3-ctest.txt)。
- D3 单元程序直接运行末行：`charging_data D3 tests: PASS (87 checks)`；完整逐项输出见 [day3-unit-tests.txt](day3-unit-tests.txt)。覆盖：
  - 正常链 `reserve → checkIn → startCharging → finishAndSettle → getBill`：最早签到边界、开始前时间窗、同分钟结算 `InvalidInput`、二次签到/二次结算/签到后取消拒绝；
  - 算例：charger 1（120000 W）08:05→09:20 充 75 分钟 = 150000 Wh，峰电 90 分/kWh → 能源费 13500 分；超宽限 10 分钟 → 罚款 50 分，总计 13550 分；三行固定为 13500 / 0 / 50；
  - 取消 Pending 写 `Cancelled/UserCancel`、不改桩、不出账单，释放时段后可重约；
  - Pending 或 CheckedIn 在 `now == endAt` 过期（后者释放 Reserved 桩为 Idle）、Charging 不自动过期；
  - 写账单前故障注入（改桩状态失败、插入 fee_line 返回失败、fee_line 抛异常、COMMIT 失败）都 `DatabaseFailure` 且预约仍 Charging、桩仍 Charging、fee_line=0、内存索引仍保留；重试后恰好一单 Completed + Idle + 三行；
  - 活跃索引：同车牌两个不同桩的 id 集合、按桩查找、取消/结算后移除、过期后移除、显式 `rebuildIndexes()` 和重新构造服务均可从库重建；
  - `WorkOrderMaxHeap` 只收 Open，顺序按 priority DESC / reportedAt ASC / id ASC（含同分同刻按 id），`listWorkOrders` 包括 Done 的行按同键排序。

## 3. 真实 MySQL 8.4.13 结果（35/35 PASS）

原始逐项日志（含实际写入 id、SQL 合计、清理结果）见 [day3-mysql-verification.txt](day3-mysql-verification.txt)。本轮关键输出：

```text
baseline: charger=8 idle=8 reservation=3 fee_line=0 work_order=0
fixed_now=29976599 start=29976609 end=29976729 charging_start=29976614 finish=29976744 grace=10
created_reservation_id=10
sql_after_settle: reservation_total=23425 fee_line_count=3 fee_line_sum=23425 energy_wh=260000 energy_cents=23400 penalty_cents=25
sql_expected_line: line_no=1 kind=基础能源费 amount_cents=23400
sql_expected_line: line_no=2 kind=节假日加价 amount_cents=0
sql_expected_line: line_no=3 kind=超时罚款 amount_cents=25
expected_slice: [29976614,29976744) wh=260000 rate=90 percent=100 band=峰电
sql_cleanup=DELETE D3IT fee_line affected=3 reservation affected=3 charger reset=0
after_cleanup: charger=8 idle=8 reservation=3 fee_line=0 work_order=0
charging_data D3 MySQL integration: PASS (35/35 checks)
```

- 参数：`now=29976599`、start=now+10、end=start+120、从 start+5 开始充电、在 end+grace+5=finish 结算；charger 1 的额定功率 120000 W，130 分钟 → 260000 Wh。时间跨度为真实 epoch 分钟，fee 行用 admin 独立 QMYSQL 连接 SELECT 复核。
- `finishAndSettle` 前分别注入 **insertFeeLines 失败** 和 **COMMIT 失败**：两次都返回 DatabaseFailure、无活动事务；写事务期间已做的预约/桩状态/费用行写入全部 ROLLBACK，仍是 Charging + Charging 且无 fee_line。恢复后重试成功。
- 真库结算后：预约 Completed、close_reason UserFinish、closed_at=finish、energy_wh/energy_cents/penalty_cents/total_cents 与期望和 getBill 一致，charger 1 回 Idle；三行 fee_line 合计 23425 = reservation.total_cents。
- 关闭原 `MySqlUnitOfWork` 后新建独立连接和新 `ChargingService`，`getBill(id)` 读回相同 slices/三行/合计，证明重启可读。
- MySQL cancel：charger 2 Pending → `cancel` 成功写 Cancelled/UserCancel、无费用，二次取消拒绝；MySQL expire：charger 4 的已过期 Pending 经 `expireOverdue(now)` 变 Expired、桩 Idle、再取消被拒（IllegalReservationState）。
- 清理只删除前缀 `D3IT-` 的 3 个预约及相关 3 条 fee_line，charger 1/2/4 回原状态；**原来的 3 条 reservation 行未被触碰**，清理后计数与运行前一致。

## 4. 快照与接口补充

- `energy_snapshot_json` 保存 `{version:1, energyWh, energyCents, penaltyCents, totalCents, slices:[{startAt,endAt,wh,rateCentsPerKwh,holidayPercent,holidayName,bandName}]}`；`getBill` 读回该 JSON 的 slices + 数据库 `fee_line` 三行，并校验切片 Wh 合计、能源费+罚款=总价和行合计=总价，不一致返回 DatabaseFailure。
- `IUnitOfWork` 新增 `getReservation`、`updateReservation`、`updateChargerState`、`insertFeeLines`、`listFeeLines`、`listWorkOrders`；`ChargingService` 新增 D3 方法并维护 `ActiveReservationIndex` + `WorkOrderMaxHeap`，写入 COMMIT 成功后才重建；失败不改索引。
- UI/核心接口未改签名，C 可直接调用 `checkIn/startCharging/finishAndSettle/cancel/getBill/listWorkOrders`。

## 5. 未做/不要过度解读

- 未实现 D4 的 `reportFault`、`completeRepair`、故障免罚接口链、真实故障工单事务和真正的双连接并发竞争；D3 的故障免罚只保留给 A 的规则函数与后续 D4。
- `expireOverdue` 是逐个 charger 同事务锁桩+回收的 D3 版本；未做 D4 的双连接压力验证。
- 现库有三条历史预约，所以仅本轮 D3 MySQL 测试可独立通过并不代表 D2 旧测试的严格空库前置也满足；不要为本轮结果删除历史行。

## 6. 可执行测试包复核（2026-12-30 10:21）

- 已生成 `tests/d3-tests/` 可执行包：两个 D3 测试 exe、必要 Qt/MySQL 运行库、qsqlmysql 插件、config/tariff.json、launchers 与 README。两个测试入口在无参数时会向 exe 目录/上级查找 config/tariff.json，并在双击结束时等待回车。
- 在 PATH 只保留 `C:\Windows\System32;C:\Windows` 且无 T06_DB_PASSWORD 的进程中，直接运行包内 `charging_data_d3_unit_tests.exe`（无参数）exit 0，输出 `PASS (87 checks)`。
- 给包内 `charging_data_d3_mysql_tests.exe` 设置一次性错误密码探针且 PATH 仅系统目录，程序成功加载打包的 `qsqlmysql.dll` 和 `libmysql.dll` 并到达 MySQL 认证：`Access denied for user ... QMYSQL: Unable to connect`（exit 1，未写库）。完整 35/35 PASS 仍是此前同一源码在临时构建的实测结果；加入无参数查找/密码隐藏输入后只改了测试入口，没有改业务层。
