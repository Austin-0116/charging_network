# T06 充电网 · B 线 D2 数据层运行手册

> 适用：`feat/data`，2026-12-29。D2 在 D1 的表结构/连接探测之上新增费率加载、InMemory/MySQL 仓储、`ChargingService` 的列表查询与 `reserve`。
> 验收记录见 [evidence/day2-mysql-verification.md](evidence/day2-mysql-verification.md)；目录地图与未实现边界见 [data/README.md](../README.md)。
> D1 的建库、seed、账号授权与连接探测见 [db-runbook.md](db-runbook.md)（D1 阶段手册）。本手册不含任何真实密码。

## 1. 当前入口与边界

- 公开头在 `data/src/include/charging_data/`：`tariff_config.h`、`unit_of_work.h`、`in_memory_unit_of_work.h`、`mysql_unit_of_work.h`、`charging_service.h`。
- `ChargingService` 的 D2 方法只有 `listChargers`、`listReservations`、`reserve`。`reserve` 在一个事务里锁 charger 行、回收该桩过期预约、当前读活跃预约、校验、查含缓冲冲突、插入 Pending、提交。成功不改 `charger.state`。
- **本阶段没有** 签到、开始/结束充电、结算、取消、故障工单、抢修堆、账单/工单查询，也没有双连接并发验收；这些属于 D3/D4。D2 的 InMemory 测试不是 MySQL 验收。

## 2. 前置条件

- MySQL Community Server 8.4.13 在 `127.0.0.1:3306` 的 `charging_network` 库，`t06_app` 可用；D1 的 `schema.sql` 与 `seed.sql` 已导入：`charger=8` 全部 `Idle`，`reservation/fee_line/work_order=0`。不足时先看 [db-runbook.md](db-runbook.md) 的 D1 建库/导入步骤，**不要用 D2 测试补库或清业务数据**。
- 本机基线：Qt 6.12.1 MinGW 64-bit 在 `D:\Qt\6.12.1\mingw_64`；g++ 15.1.0 在 `D:\Qt\Tools\mingw1510_64\bin`；CMake/CTest 3.30.5 在 `D:\Qt\Tools\CMake_64\bin`；`libmysql.dll` 在 `D:\MySQL\Server 8.4\lib`；生成器 `MinGW Makefiles`。
- 运行 QMYSQL 程序时 PATH 要含 `Qt6 bin`、MinGW `bin`、MySQL `lib`。密码只能由调用方在运行时传入；不写入仓库、命令参数、脚本或日志。

## 3. 根工程构建与自动测试（不需要真实密码）

以下是本轮根工程实测的命令口径，构建目录在仓库内忽略的 `.dsh-tmp/d2-build`；也可换到仓库外空目录。不要复用旧 build 缓存。

```powershell
$root = 'D:\charging_network'
$build = "$root\.dsh-tmp\d2-build"
$qt = 'D:\Qt\6.12.1\mingw_64'
$mingw = 'D:\Qt\Tools\mingw1510_64\bin'
$mysqlLib = 'D:\MySQL\Server 8.4\lib'
$env:PATH = "$qt\bin;$mingw;$mysqlLib;" + $env:PATH
$cmake = 'D:\Qt\Tools\CMake_64\bin\cmake.exe'
$ctest = 'D:\Qt\Tools\CMake_64\bin\ctest.exe'

& $cmake -S $root -B $build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_PREFIX_PATH="D:/Qt/6.12.1/mingw_64" `
  -DCMAKE_CXX_COMPILER="D:/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_MAKE_PROGRAM="D:/Qt/Tools/mingw1510_64/bin/mingw32-make.exe"
if ($LASTEXITCODE -ne 0) { throw 'configure failed' }
& $cmake --build $build --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'build failed' }
Remove-Item Env:T06_DB_PASSWORD -ErrorAction SilentlyContinue
& $ctest --test-dir $build --output-on-failure
```

期望（2026-12-29 根工程实测）：`data_tests`、`core_tests`、`charging_data_d2_unit_tests` Passed，`charging_data_d2_mysql_tests` Skipped；CTest 汇总 `100% tests passed, 0 tests failed out of 4`，同时列出 **1 项 do not run (Skipped)**。单元测试直接输出 `PASS 99 checks`（无失败）。

没有 `T06_DB_PASSWORD` 时 MySQL 集成测试打印 `[SKIP]` 并以 77 返回，只能证明跳过，不能当作真实数据库已通过。根工程同时从 `data/CMakeLists.txt` 得到两个 D2 测试目标；独立配置 `data/` 时仍会生成 D1 的 `charging_data_d1_smoke`。

## 4. 在有密码的进程里跑真实 MySQL 验收

先确认数据库已回到第 2 节的基线；在一个一次性本机窗口/进程里让 `T06_DB_PASSWORD` 只存在于该进程环境（不落盘、不打印），再运行：

```powershell
& $ctest --test-dir $build --output-on-failure -R '^charging_data_d2_mysql_tests$' -V
```

测试会：

1. 用一个独立 QMYSQL 连接做诊断，打印 MySQL 版本与各表 COUNT；要求 `charger=8、Idle=8、reservation=fee_line=work_order=0` 且没有 `D2IT-%` 残留。基线不符在写入前失败。
2. 用第二个/第三个独立连接（writer + reader）验证：`D2IT-A1` 写 Pending 后另一条连接能读到相同字段；对同桩有缓冲冲突的 `D2IT-A2` 返回 `Conflict` 且数据库中该车牌 0 行；`endAt+defaultBufferMinutes` 的 `D2IT-A3` 可成功预约。
3. 手工开始事务、锁桩、INSERT `D2IT-ROLL`；提交前 reader 看不到该行，回滚后 writer/reader 都查无此行。
4. 正常结束或异常时清理本测试的 `D2IT-%` 预约；最终要求 `charger=8、Idle=8、reservation=0、fee_line=0、work_order=0`。

期望末行：`charging_data D2 MySQL integration: PASS (26/26 checks)`，CTest `1/1 Passed`（本轮约 0.20 秒）。若看到失败，保留完整错误输出复查，不要把本次成功记录当作这次运行的结论。

若测试进程被强杀留下 `D2IT-` 行，下一次会因基线检查拒绝执行。先确认残留确为集成测试数据，再只用 `WHERE plate LIKE 'D2IT-%'` 清理（不要清空业务表或放宽 WHERE）。真实执行记录、时间、SQL 结果和本次发现的缺陷见 [D2 验证记录](evidence/day2-mysql-verification.md)。

## 5. 调用关系（给 UI/联调）

- 配置：先 `charging::data::loadTariffConfig(QString)` 或 `parseTariffConfig(QByteArray)`，检查 `Result` 后把 `TariffConfig` 交给 `ChargingService`；错误 message 指明字段。
- MySQL：`charging::data::MySqlUnitOfWork::create(config, password)` 返回 `Result<std::unique_ptr<MySqlUnitOfWork>>`。每个实例独立连接且仅由创建线程使用；析构会回滚未完成事务并清理连接名。
- 业务：`ChargingService(unitOfWork, tariff)`，`listChargers(siteType, state)`、`listReservations(chargerId, plate, status)` 的参数传 `std::nullopt` 表示不过滤；`reserve(...)` 的 `now/startAt/endAt` 都是 epoch 分钟。冲突返回的 `conflictReservationId` 必填。
- 测试/演示：`InMemoryUnitOfWork` 默认 8 桩、0 预约；同实例方法串行，但事务是多行快照的模拟，不是 MySQL 的 `READ COMMITTED` 或 `FOR UPDATE`。
- 不要绕过 `ChargingService` 自己用 QSqlQuery 写预约，也不要把 `ErrorCode` 转成字符串后丢掉；UI 不写 SQL。

## 6. 常见问题

| 现象 | 处理 |
| --- | --- |
| QMYSQL `Driver not loaded` / 0xC0000135 | 补 PATH：Qt、MinGW、MySQL `lib`；确认 Qt SQL 驱动和 `libmysql.dll` 同架构；别复用旧 CMakeCache |
| MySQL 测试 Skipped / `[SKIP]` | 当前进程没有 `T06_DB_PASSWORD`；跳过不是通过 |
| baseline 校验失败 | 不要改测试去跳过检查；先只读 COUNT 并确认是否上次中断的 `D2IT-%` 残留或其他业务数据，再报告 |
| 数据库错误里出现 QMYSQL/QSqlError 文本 | message 是排障用中文说明，重试前确认事务已回滚；代码不会把密码写进 message |
| 事务/并发结果存疑 | D2 只验锁桩事务边界与单进程写读；真正的双连接竞争归 D4，不把本轮 26 项当并发证明 |
