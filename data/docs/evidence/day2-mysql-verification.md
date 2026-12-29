# D2 真实 MySQL 验收记录（2026-12-29）

> 结论先行：在根工程构建后的 `charging_data_d2_mysql_tests` 中，真实 MySQL 8.4.13 验收 **PASS 26/26 checks**，CTest `1/1 Passed`（约 0.20 秒）；测试前后库回到基线 `charger=8、Idle=8、reservation=fee_line=work_order=0`。这证明 D2 的配置/仓储/reserve 事务边界在真库可用，不代表 D3/D4 或双连接并发竞争已经验收。

## 1. 时间、代码与环境

| 项 | 值 |
| --- | --- |
| 实测时间 | 2026-12-29 10:01:33（Asia/Shanghai，测试进程 `started_at_local=2026-12-29T10:01:33`） |
| 代码基线 | `feat/data` 的 HEAD `2a28a77` + 本轮 D2 交付改动（随本记录所在提交交付）；未合 main |
| 操作系统 | Windows 11 Version 26H2 |
| 工具链 | Qt 6.12.1 MinGW 64-bit；g++ 15.1.0；CMake/CTest 3.30.5；MinGW Makefiles |
| 数据库 | MySQL Community Server 8.4.13；`127.0.0.1:3306/charging_network`；应用账号 `t06_app` |
| 密码来源 | 只在测试子进程的运行期环境 `T06_DB_PASSWORD`（一次性本机窗口输入）；未写文件/命令参数/日志，本文不含密码 |
| 构建目录 | 忽略的 `.dsh-tmp/d2-build`，最后修复后 `cmake --build … --parallel 4` exit=0，全部目标成功 |

`data/sql/schema.sql` 与 `seed.sql` 在 D1 已执行；本轮**没有重新建表或改 seed**。测试用 `QSqlDatabase`/QMYSQL 走正式 `MySqlUnitOfWork` 和 `ChargingService`，另有独立诊断连接做 COUNT 与清理。

## 2. 执行命令与总结果

在根工程空构建目录重新配置/构建后（PATH 前置 Qt `bin`、MinGW `bin`、`D:\MySQL\Server 8.4\lib`），带进程内密码运行：

```powershell
& $ctest --test-dir D:\charging_network\.dsh-tmp\d2-build --output-on-failure -R '^charging_data_d2_mysql_tests$' -V
```

结果：

```text
1/1 Test #4: charging_data_d2_mysql_tests .....   Passed    0.20 sec
100% tests passed, 0 tests failed out of 1
```

程序末行：`charging_data D2 MySQL integration: PASS (26/26 checks)`，退出码 0。

同轮修复后的无密码全量 CTest（故意不设 `T06_DB_PASSWORD`）的结果：`data_tests` Passed 0.05 s、`core_tests` Passed 0.01 s、`charging_data_d2_unit_tests` Passed 0.04 s、`charging_data_d2_mysql_tests` **Skipped** 0.04 s。CTest 汇总 `100% tests passed, 0 tests failed out of 4`，同时列出 1 项 did not run（Skipped）。这个 Skipped **不是**数据库通过证据。D2 单元程序单独运行输出 `PASS 99 checks`，failures=0。

收尾复核（2026-12-29 10:08，Asia/Shanghai）：对根构建目录执行 `cmake --build … --clean-first --parallel 4`，从零重新编译全部目标 exit=0；随后无密码 CTest 仍是 3 Passed + 1 Skipped（`data_tests` 0.09 s、`core_tests` 0.10 s、D2 unit 0.14 s、MySQL 集成 0.14 s Skipped，exit=0）。另以空目录 `-S data -B .dsh-tmp/d2-standalone` 独立配置/构建（CMake 自动引入 `charging_core`），CTest `charging_data_d1_smoke`、`charging_data_d2_unit_tests` 通过、MySQL 集成 Skipped，3 项中 0 失败。独立构建的 MySQL Skipped 同样不是数据库通过证据；真实连接证据只有第 3 节的 26/26。

## 3. 真库输出摘录（同一轮）

```text
started_at_local=2026-12-29T10:01:33
os=Windows 11 Version 26H2
qt=6.12.1
target=127.0.0.1:3306/charging_network user=t06_app password_source=T06_DB_PASSWORD(value not logged)
mysql_version=8.4.13
baseline: charger=8 idle=8 reservation=0 fee_line=0 work_order=0
fixture now=29975161 (2026-12-29T10:01:00) start_at=29975281 end_at=29975341
first reservation id=1
read_back_by_second_connection: id=1 charger_id=1 plate=D2IT-A1 start_at=29975281 end_at=29975341 buffer_minutes=10 status=待签到 created_at=29975161
after_commit: charger=8 idle=8 reservation=1 fee_line=0 work_order=0
conflict_sql_result: plate=D2IT-A2 count=0
after_conflict: charger=8 idle=8 reservation=1 fee_line=0 work_order=0
sql_manual_rollback=beginTransaction -> lockChargerForUpdate(2) -> expireOverdueForCharger -> insertReservation(D2IT-ROLL) -> rollbackTransaction
uncommitted_insert_id=3 (will be rolled back)
before_cleanup: charger=8 idle=8 reservation=2 fee_line=0 work_order=0
sql_cleanup=DELETE FROM reservation WHERE plate LIKE 'D2IT-%' affected=2
after_cleanup: charger=8 idle=8 reservation=0 fee_line=0 work_order=0
charging_data D2 MySQL integration: PASS (26/26 checks)
```

以上时间是测试当次由 `QDateTime::currentDateTime()` 打出的本地时间；`now=29975161` 是 epoch 分钟（2026-12-29T10:01:00+08:00），不是秒。表列枚举以 core 英文原名写库（`Pending`），终端回显的 `status=待签到` 是 `displayName` 中文显示。

## 4. 26 项检查覆盖了什么

| 组 | 关键观察 / 断言 |
| --- | --- |
| 基线与连接 | 诊断连接 `SELECT VERSION()` 得 8.4.13；`charger=8、Idle=8`，三张业务表空；`D2IT-%` 无残留；writer/reader 是两个独立的已打开连接，初始均无活动事务。 |
| 列表 | `ChargingService::listChargers` 走 MySQL 返回 8 行且都 Idle。 |
| 真实写入与读回 | 对 1 号桩 `reserve(1, "  D2IT-A1  ", start, end, now)` 成功，返回 `id=1`；writer 事务已结束、charger 仍 8 个 Idle；第二连接按 `chargerId=1, plate=D2IT-A1, Pending` 读回，id/桩号/trim 后车牌/startAt/endAt/buffer=10/status=Pending/createdAt=now 全一致，后续签到、充电、关闭、金额、Snapshot JSON 等 optional 均为空。第三条诊断连接 `SELECT COUNT(*)` 看到 reservation 恰好增加 1。 |
| 缓冲冲突不落库 | 对新预约 `D2IT-A2` 取 `[endAt+5, endAt+35)`（旧单 buffer 10，仍占至 endAt+10）→ 返回 `Conflict`，`conflictReservationId=1`，message 含“冲突”；writer 无活动事务；按车牌直查 `COUNT(*)=0`，总 reservation 仍 1。 |
| 缓冲边界 | `D2IT-A3` 从 `endAt + defaultBufferMinutes` 开始、加 30 分钟，成功后返回 id>1 且事务结束；这说明按旧单 buffer 快照到边界可约、提前 5 分钟冲突。 |
| 手工事务/回滚 | writer 显式 `beginTransaction → SELECT … FOR UPDATE 锁 charger 2 → expireOverdueForCharger → insertReservation(D2IT-ROLL)` 成功并返回 id=3；**未提交时** reader 按桩 2+车牌+Pending 查为空；`rollbackTransaction()` 后 writer 与 reader 都查无该行，`hasActiveTransaction=false`；rollback 消耗自增值不影响后续。 |
| 清理恢复 | 清理前 reservation=2（只余 A1、A3 两个已提交夹具，回滚行确无）；`DELETE FROM reservation WHERE plate LIKE 'D2IT-%'` affected=2；清理后回到 `charger=8 idle=8 reservation=0 fee_line=0 work_order=0`。CleanupGuard 在失败/异常析构也会兜底删除同前缀；本次正常清理完成。 |
| 事务守卫（同轮单元测试） | D2 单元测试用包装 UoW 注入 INSERT 后错误、COMMIT 失败、INSERT 抛异常：均返回 DatabaseFailure、rollback 计数为 1、没有残留行，重试 id=1；还有过期回收、缓冲快照边界、非法输入与 ChargerNotFound/FaultMaintenance。 |

逐项标签与断言代码在 `data/tests/mysql_d2_tests.cpp`；它只清理 `plate LIKE 'D2IT-%'`，写入前若基线不是 8 Idle + 三表空或有 D2IT 残留会直接拒绝执行，**不会清业务数据**。

## 5. 首次真连发现的缺陷、根因与修复

第一次和第二次带密码运行在 `reserve` 与手工 INSERT 处失败，报：`reserve_error: code=1 message=预约记录 id/桩号/车牌非法`，手工插入同样报错，随后检查未通过。根因是 `MySqlUnitOfWork::insertReservation` 把调用方给的新建 `ReservationRecord` 直接交给 `t06::validateReservationRecord(record)`；core 校验要求 `id>0`，但插入前 id 要由数据库 AUTO_INCREMENT 分配、调用方默认填 0。

修复（仅 `data/src/mysql_unit_of_work.cpp` 的 `insertReservation`）：复制 `candidate = record; candidate.id = 1;` 仅用哨兵通过 core 的形态校验，真实 SQL 仍不写 `id`，用 `lastInsertId` 取新 id；读回映射里对已有记录的 `validateReservationRecord(record)` 保持不变。另在 `data/tests/mysql_d2_tests.cpp` 的两处插入失败分支加了 `reserve_error` / `manual_insert_error`（只在失败时打印 code/message），方便下次排障。修复后全量重建，再进行上面第 2–4 节的 26/26 验收；数据库在结束回到基线。

## 6. 未验证边界 / 不要过度解读

- D2 只实现并验证 `listChargers` / `listReservations` / `reserve`（含过期回收）。签到、开始/结束充电、结算、取消、报障抢修、工单堆与账单查询属于 D3/D4，本轮没有实现或测试。
- 本轮有 writer/reader 两条独立连接的单进程事务可见性/回滚观察，**没有做两线程同时争抢同一桩的并发竞争测试**（按确认范围留 D4）。不能拿 26/26 当并发安全证明。
- 没有改 `core/`、`ui/`、根 `CMakeLists.txt`，没有重新执行 schema/seed，没有写任何真实密码到文件、命令、日志或提交。测试结束已销毁一次性密码进程环境；本次运行的口令未保存，今后重跑需重新在运行时输入。
- 本次验收的临时构建目录与一次性口令窗口脚本在收尾时清理，不提交；可复验步骤、无密码回归结果与限制均写在本记录和 [day2-runbook.md](../day2-runbook.md)。
