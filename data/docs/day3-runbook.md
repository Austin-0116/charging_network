# T06 充电网 · B 线 D3 数据层运行手册

> 适用：`feat/data`，2026-12-30。D3 在 D2 的配置/仓储/`reserve` 之上新增签到、开始充电、结束结算、取消、账单查询、过期回收、活跃预约索引与工单最大堆。
> 验证结论与逐项输出：[evidence/day3-verification.md](evidence/day3-verification.md)、[evidence/day3-mysql-verification.txt](evidence/day3-mysql-verification.txt)。D2 环境、建库与旧流程见 [day2-runbook.md](day2-runbook.md)、[db-runbook.md](db-runbook.md)。本手册不含真实密码。

## 1. D3 公开接口（`ChargingService`）

- `checkIn(reservationId, now) -> Result<void>`：锁该预约的 charger，锁内回收过期，重读预约；仅本单 `Pending` + 桩 `Idle` + `now ∈ [startAt−checkInLeadMinutes, endAt)` 可成功。写 `CheckedIn`、`checked_in_at=now`、charger `Reserved`。
- `startCharging(reservationId, now) -> Result<void>`：同上锁序；要求 `CheckedIn`、`Reserved`、`startAt <= now < endAt`；写 `Charging`、`charging_started_at=now`、charger `Charging`。
- `finishAndSettle(reservationId, now) -> Result<Bill>`：要求 `Charging` + charger `Charging` + `now > chargingStartedAt`（同一分钟 `InvalidInput`）。调用 core `buildEnergySlices` → `computeOvertimePenalty(..., faultTerminated=false)` → `buildBill`；同事务写预约 `Completed`、`closed_at=now`、`close_reason=UserFinish`、电量/金额/快照，charger 回 `Idle`，插入三行 `fee_line`。任何一步失败整体回滚，返回 DatabaseFailure；成功返回 core 的 Bill。
- `cancel(reservationId, now) -> Result<void>`：回收过期后仅 `Pending` 可取消；写 `Cancelled`、`closed_at=now`、`close_reason=UserCancel`，无费用、不改桩状态。已过期/已签到/已取消/已完成均拒绝。
- `getBill(reservationId) -> Result<Bill>`：仅 `Completed` 可读；读 `fee_line` 固定三行和 `energy_snapshot_json` 的 slices，校验 `Σwh=energy_wh`、三行合计=total、energy+penalty=total，返回 `Bill`；未结算为 `IllegalReservationState`，不存在为 `ReservationNotFound`。
- `expireOverdue(now) -> Result<void>`：在一个事务内按 charger 升序逐个锁桩、回收该桩所有到期 Pending/CheckedIn 并提交；CheckedIn 到期且无剩余 CheckedIn 时 Reserved→Idle；Charging 不自动结束。`now<0` 返回 InvalidInput。
- `listWorkOrders() -> Result<vector<WorkOrder>>`：只读，按 priority DESC、reportedAt ASC、id ASC 返回；Open 工单入 `workOrderHeap()`，`activeReservationIndex()` 可按 plate/charger 查活跃 id 集合。
- `rebuildIndexes() -> Result<void>`：清空并重读数据库重建两个内存结构；构造函数自动尝试一次，事务提交成功后也会重建；索引只是加速，数据库状态和锁内重读始终是判定依据。

## 2. 事务与错误口径

- 所有 D3 写方法：先开始事务；`getReservation(id)` 定位 charger → `lockChargerForUpdate(chargerId)` → `expireOverdueForCharger` → 重新 `getReservation(id)` 验证 chargerId 与已锁桩一致并取最新状态 → core 校验 → UPDATE 预约/charger/INSERT fee_line → COMMIT。失败或异常由作用域守卫 ROLLBACK。
- `reservationId<=0` 是 InvalidInput；不存在是 ReservationNotFound；`now<0` 是 InvalidInput；业务拒绝沿用 core ErrorCode 与中文 message。`Conflict` 仍仅在 `reserve` 返回并带 conflictReservationId。
- 金额只用 `int64_t` 分；不做 double 算费；data 不重算 core 计费、不自行改状态（用 core `applyReservationEvent/applyChargerEvent` 的结果）。
- 新 `IUnitOfWork` 方法（D3）：`getReservation`、`updateReservation`、`updateChargerState`、`insertFeeLines`、`listFeeLines`、`listWorkOrders`；新增写方法都必须活动事务（否则 DatabaseFailure）。

## 3. 快照 JSON（`reservation.energy_snapshot_json`，Compact JSON）

```json
{"version":1,"energyWh":260000,"energyCents":23400,"penaltyCents":25,"totalCents":23425,"slices":[{"startAt":29976614,"endAt":29976744,"wh":260000,"rateCentsPerKwh":90,"holidayPercent":100,"holidayName":"","bandName":"峰电"}]}
```

- 字段：逐片 startAt/endAt/wh/rateCentsPerKwh/holidayPercent/holidayName/bandName；整单一次舍入后的 energyCents、penaltyCents、totalCents、energyWh。金额单位分，时间为 epoch 分钟。
- 已结算订单只读该快照与 fee_line；改 config 不会重算旧单。写入由 Qt JSON 完成（data 已链接 Qt6::Core/Sql，未改根工程/未加依赖）。

## 4. 构建与测试

根 CMake 的新目标/测试均由 `data/CMakeLists.txt` 注册；在全新空目录用 MinGW Makefiles（命令同 [day2-runbook.md](day2-runbook.md) 第 3 节）。无密码全量 CTest 期望：7 项中 `data_tests`、`core_tests`、`charging_data_d2_unit_tests`、`charging_data_d3_unit_tests`、`ui_map_tests` 通过；`charging_data_d2_mysql_tests` 和 `charging_data_d3_mysql_tests` 均 Skipped，0 failed。

直接跑 D3 单元：

```powershell
& <build>\data\charging_data_d3_unit_tests.exe D:\charging_network\config\tariff.json
```

期望末行 `charging_data D3 tests: PASS (87 checks)`。输出文件：[day3-unit-tests.txt](evidence/day3-unit-tests.txt)，CTest 输出：[day3-ctest.txt](evidence/day3-ctest.txt)。

## 5. 真实 MySQL 的 D3 集成测试

- 需运行时密码：只在进程环境 `T06_DB_PASSWORD`（不写入文件、命令参数、日志）。连接参数仍由 `DatabaseConnectionConfig::fromEnvironment()` 读取；默认 `127.0.0.1:3306/charging_network`。
- 测试程序 `<build>\data\charging_data_d3_mysql_tests.exe D:\charging_network\config\tariff.json`（或 `ctest -R ^charging_data_d3_mysql_tests$`）。无密码打印 SKIP 并返回77（CTest Skipped），不是通过。
- 前置：8 个 charger 全部 Idle；**目标 charger 1/2/4 不能已有预约**；若不放宽整库空表门槛，库中保留的 charger3 历史预约不会被改动。当前本机确有 3 条历史 reservation（id4-6）；测试仍通过并在日志首行/末行分别打印 baseline 与 after_cleanup 均为 `reservation=3`。如果其他带预约占用了1/2/4，测试会在写入前拒绝；不要因此删除别人的记录。
- 测试写入前缀 `D3IT-`；清理先删关联 fee_line 再删 reservation，并只重置1/2/4的状态；完成后必须恢复运行前计数。测试使用真实 `MySqlUnitOfWork`，注入失败由测试包装器完成（insertFeeLines失败与COMMIT失败）。
- 本轮实测 `PASS (35/35 checks)`，真实值：now=29976599、start=29976609、end=29976729、充电开始=29976614、finish=29976744；`energy_wh=260000`、`energy_cents=23400`、`penalty_cents=25`、`total_cents=23425`，fee_line 三行为 23400/0/25，`COUNT=3`,`SUM(amount_cents)=23425`。
- 原始输出见 [day3-mysql-verification.txt](evidence/day3-mysql-verification.txt)。

## 6. 可直接运行的测试包（tests/d3-tests）

- 可执行包在仓库的 `tests/d3-tests/`：`charging_data_d3_unit_tests.exe`、`charging_data_d3_mysql_tests.exe`、所需 Qt/MySQL/VC 运行库、`plugins/sqldrivers/qsqlmysql.dll`、`config/tariff.json`、两个 `run-d3-*.cmd` 和 `README.md`。**要复制/上传整个目录**，不是单个 exe。
- 单元测试：直接双击 `charging_data_d3_unit_tests.exe`（或 `run-d3-unit-tests.cmd`）。无参数时自动在 exe 目录或上级目录找 `config/tariff.json`；运行结束后等回车再关窗口。仍可传路径参数给 CTest。已验证：仅用 Windows 系统 PATH 运行、无参数，exit 0，输出 PASS (87 checks)。
- MySQL：双击 `charging_data_d3_mysql_tests.exe`（或 `run-d3-mysql-tests.cmd`），控制台出现 `Enter t06_app MySQL password (input hidden):` 后输入密码；或提前在进程环境设好 `T06_DB_PASSWORD`。无环境变量且无交互控制台时保持返回 77/Skipped。已验证打包后的 QMYSQL 驱动能加载（错误密码探针得到 Access denied，没有写库）；此前同源码临时构建的完整真库验收为 35/35 PASS。
- 包内无密码、无构建缓存；它只是测试可执行文件，不替代源码。重新编译后要更新整个目录。

## 7. 边界 / 还没做

- D3 不实现 `reportFault`/`completeRepair`/故障免罚完整事务，也不做 D4 双连接并发；`activeReservationIndex`/`workOrderHeap` 的自动重建和单元测试已过，但不等同 D4 重建/并发验收。
- `finishAndSettle` 使用正常结束 `UserFinish` 并罚款；`FaultFinish`/`FaultCancel` 留给 D4。
- 本轮未带密码重跑 D2 的 MySQL 集成；因为它要求 reservation 空表，而当前库有三条历史数据。D2 的 InMemory 单测仍通过；此前 D2 真库证据保留在 [day2-mysql-verification.md](evidence/day2-mysql-verification.md)，不要覆盖。
