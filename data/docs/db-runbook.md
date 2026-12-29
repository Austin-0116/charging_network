# T06 充电网 · B 线 D1 数据库运行手册（D1 阶段）

> **版本说明（2026-12-29）**：本文保留 D1 阶段（2026-12-28）的建库、seed、账号授权、连接探测与当时记录；其中“根 CMake 不存在”“D2 未实现”和当时的测试数量仅代表 D1 状态。D2 的配置/仓储/预约事务请看 [day2-runbook.md](day2-runbook.md)，真实验收见 [evidence/day2-mysql-verification.md](evidence/day2-mysql-verification.md)。
> 适用：`feat/data` 的 D1 数据线交付（2026-12-28）。本手册只写可重复的本地操作，不包含任何真实密码。
> 验证记录见 [`data/docs/evidence/day1-db-verification.md`](evidence/day1-db-verification.md)。
> 目录导航见 [data/README.md](../README.md)；整理后的当前路径以本手册和该目录地图为准。

## 1. 本阶段做到哪里

已完成：四张表的 DDL、8 个初始充电桩的可重复导入、`charging_data` 最小库（配置读取 + 只读连接探测）及独立自检。

**D1 当时尚未包含**：预约冲突查询的 DAO、锁桩建单事务与回滚、工单堆、动态计费、Qt 页面；这些属于 D2 及之后。D1 时根 `CMakeLists.txt` 尚未由 C 接入；`charging_data` 当时可独立构建，并已在临时顶层工程中验证可与 A 的 `charging_core` 同一构建树编译。不要把 D1 阶段表述为全组 D1 闸门已通过。

| 文件 | 作用 |
| --- | --- |
| `data/sql/schema.sql` | 四表 DDL：charger、reservation、fee_line、work_order |
| `data/sql/seed.sql` | 8 个初始桩，按 `code` 唯一键幂等写入 |
| `data/sql/migrations/2026-12-28_reservation_times_nonnegative.sql` | 已有 reservation 表的一次性迁移：补 `start_at`、`created_at` 非负 CHECK |
| `data/src/include/charging_data/database_connection.h` | 连接配置与只读连接探测的公开接口（正式功能库的公开头） |
| `data/src/database_connection.cpp` | QMYSQL 探测实现：VERSION()、@@datadir、DATABASE() |
| `data/tests/smoke/d1_data_smoke.cpp` | D1 自动自检：配置默认值/环境覆盖 + QMYSQL 驱动可用（不登录） |
| `data/tests/smoke/db-smoke/CMakeLists.txt` | 真实连接 GUI 冒烟的独立工程，目标 `db_smoke` |
| `data/tests/smoke/db-smoke/main.cpp` | 调用 `charging_data::probeMySqlConnection()` 的手动 GUI 验收工具：运行期输入密码后实连 MySQL，弹窗显示 `ok / serverVersion / dataDirectory / currentDatabase`；不是自动 CTest |
| `data/CMakeLists.txt` | `charging_data` 静态库及独立构建时的 D1 smoke |
| `data/README.md` | data 目录地图：正式功能、冒烟测试、脚本、文档和旧缓存归档 |
| `data/docs/db-runbook.md` | 本手册 |
| `data/docs/evidence/day1-db-verification.md` | 真实执行与构建证据、未验证边界 |
| `data/docs/开发日志.md` | 开发日志；历史条目中的旧路径是当时的路径 |
| `data/archive/test_MySQL/` | 旧 Qt Creator 生成缓存，无源码、不参与当前构建 |

## 2. 环境基线

- MySQL Community Server 8.4.13，数据目录 `D:\MySQL\Data`，程序目录 `D:\MySQL\Server 8.4`（不是 `D:\MySQL\bin`）。服务名 `MySQL84`。
- 项目数据库 `charging_network`（默认字符集 `utf8mb4`），项目账号 `t06_app`（TCP 连接场景还需 `127.0.0.1` 的账号）。
- Qt 6.12.1 MinGW 64-bit：`D:\Qt\6.12.1\mingw_64`；编译器 g++ 15.1.0：`D:\Qt\Tools\mingw1510_64\bin\g++.exe`；CMake 3.30.5：`D:\Qt\Tools\CMake_64\bin\cmake.exe`；生成器 `MinGW Makefiles`。
- QMYSQL 插件在 `D:\Qt\6.12.1\mingw_64\plugins\sqldrivers\qsqlmysql.dll`，运行时需要可加载的 `libmysql.dll`。随 db-smoke 一起移动的旧调试构建目录 `data/tests/smoke/db-smoke/build/Desktop_Qt_6_12_1_MinGW_64_bit_Debug/libmysql.dll` 可用于本机 PATH 验证；该 `build/` 内仍是整理前的绝对路径，重建要在空的构建目录重新配置。

先确认服务和客户端：

~~~powershell
sc.exe query MySQL84
& 'D:\MySQL\Server 8.4\bin\mysql.exe' --version
~~~

期望服务状态 `RUNNING`，客户端版本行包含 `8.4.13`。

## 3. 首次建库和项目账号（只在管理员初始化或补权限时做）

**不要改 root 密码，也不要把实际密码写进仓库/脚本/日志。** 用 MySQL 管理员 root 登录一次（`-p` 后交互输入）：

~~~powershell
& 'D:\MySQL\Server 8.4\bin\mysql.exe' -h 127.0.0.1 -P 3306 -u root -p
~~~

在 `mysql>` 中执行以下 SQL，把两处 `<应用密码>` 换成 `t06_app` 使用的实际密码（尖括号不要保留）：

~~~sql
CREATE DATABASE IF NOT EXISTS charging_network CHARACTER SET utf8mb4 COLLATE utf8mb4_0900_ai_ci;

CREATE USER IF NOT EXISTS 't06_app'@'localhost' IDENTIFIED BY '<应用密码>';
ALTER USER 't06_app'@'localhost' IDENTIFIED BY '<应用密码>';
CREATE USER IF NOT EXISTS 't06_app'@'127.0.0.1' IDENTIFIED BY '<应用密码>';
ALTER USER 't06_app'@'127.0.0.1' IDENTIFIED BY '<应用密码>';

GRANT SELECT, INSERT, UPDATE, DELETE, CREATE, ALTER, INDEX, DROP, REFERENCES
  ON charging_network.* TO 't06_app'@'localhost';
GRANT SELECT, INSERT, UPDATE, DELETE, CREATE, ALTER, INDEX, DROP, REFERENCES
  ON charging_network.* TO 't06_app'@'127.0.0.1';
~~~

说明：`REFERENCES` 不能漏——t06_app 没有它时，建 reservation 的外键会报 `ERROR 1142 (42000): REFERENCES command denied`。`CREATE USER IF NOT EXISTS` 对已存在的账号不改密码，所以随后用 `ALTER USER` 统一设为应用密码；若遇到 `ERROR 1396 CREATE USER failed`，说明账号已经存在，直接执行对应的 `ALTER USER`。完成后可用 root 执行 `SHOW GRANTS FOR 't06_app'@'127.0.0.1';` 核对，不必授权 `GRANT OPTION` 或全局权限。

当前这台机器在 13:56 已由管理员补过上述权限并通过真实测试；已经可用的环境**不必重新授权**。

## 4. 执行表结构和初始桩

在**仓库根目录** `D:\charging_network` 用 CMD（命令提示符；`<` 重定向不能在 PowerShell 里直接写）依次执行。每执行一条，按提示输入 `t06_app` 密码：

~~~bat
cd /d D:\charging_network
set MYSQL=D:\MySQL\Server 8.4\bin\mysql.exe
"%MYSQL%" -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network < data\sql\schema.sql
"%MYSQL%" -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network < data\sql\seed.sql
~~~

PowerShell 中可用 mysql 客户端自己的 `source`，避免 PowerShell 的编码管道问题：

~~~powershell
Set-Location D:\charging_network
$mysql = 'D:\MySQL\Server 8.4\bin\mysql.exe'
& $mysql -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network --execute "source data/sql/schema.sql"
& $mysql -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network --execute "source data/sql/seed.sql"
~~~

- `schema.sql` 使用 `CREATE TABLE IF NOT EXISTS`，可以重复执行；它只适合首次建基线，**不会迁移已存在的旧表结构**。需要改结构时另写迁移，先评审，不要删库重来。
- **已有 reservation 表的本地库需要执行一次迁移**（新库直接执行 schema 已包含该约束，不再执行迁移）：
  ```powershell
  & $mysql -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network --execute "source data/sql/migrations/2026-12-28_reservation_times_nonnegative.sql"
  ```
  CMD 写法：`"%MYSQL%" -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network < data\sql\migrations\2026-12-28_reservation_times_nonnegative.sql`。该 ALTER 只执行一次；若报 Duplicate check constraint name 说明已经迁移过。迁移后 `SHOW CREATE TABLE reservation` 应能看到 `chk_reservation_times_nonnegative`。**执行状态（2026-12-28）**：用户回报已在本地真实库执行成功；助手没有运行时密码，未独立连接或取得 `SHOW CREATE TABLE` 输出。
- `seed.sql` 按 `uq_charger_code` 判重并做无操作更新；可重复执行，不会产生第 9 个桩，也不会覆盖已有桩的 state/名称/功率。
- 两个文件都 `SET NAMES utf8mb4`，命令行也传了 `--default-character-set=utf8mb4`；在 CMD 中以退出码 0 为成功。

## 5. 用 SQL 复核 D1 初始状态

用 `t06_app` 登录 `charging_network` 后执行（只读）：

~~~sql
SELECT VERSION() AS server_version, @@datadir AS data_directory, DATABASE() AS current_database;
SELECT table_name FROM information_schema.tables WHERE table_schema = DATABASE() ORDER BY table_name;
SELECT COUNT(*) AS total,
       SUM(kind = 'Fast') AS fast, SUM(kind = 'Slow') AS slow,
       SUM(site_type = 'Highway') AS highway, SUM(site_type = 'Urban') AS urban,
       SUM(state = 'Idle') AS idle
FROM charger;
SELECT code, site_name, site_type, kind, rated_power_w, state FROM charger ORDER BY code;
~~~

D1 刚导入后的期望：`server_version=8.4.13`、`data_directory=D:\MySQL\Data\`、当前库 `charging_network`；恰好四张表 charger、reservation、fee_line、work_order；charger 共 8 行，Fast=4、Slow=4、Highway=4、Urban=4、Idle=8。`seed.sql` 连续执行两次后 charger 仍应为 8。具体约束核验数据见证据文档。

若还需要核对约束，可查看 `information_schema.table_constraints`，或对四张表分别执行 `SHOW CREATE TABLE`；13:56 的 D1 实测约束数是 CHECK 4/7/4/4，外键 3，唯一键 `uq_charger_code`、`uq_fee_line_reservation_line`、`uq_work_order_open_charger`。对齐修订后 reservation 又多了一条 `chk_reservation_times_nonnegative`，用户回报迁移已成功，当前库应核对到 8 条 CHECK；迁移前的旧基线仍是 7 条。

## 6. 编译并自测 charging_data（独立工程）

> D2 之后独立配置的 CTest 会多出两个 D2 目标（无密码时 MySQL 集成 Skipped），当前构建/验证请以 [day2-runbook.md](day2-runbook.md) 为准；下面保留 D1 当时的独立 smoke 记录与预期。

以下为与本机实测等价的 PowerShell 命令。构建目录放在仓库外，避免提交生成物；目录整理后的新布局已在 `.dsh-tmp/data-reorg-build-d1` 重新配置、构建并运行本节检查（配置/构建 exit=0，CTest 1/1，9 PASS，smoke exit=0），完成后已清理。

~~~powershell
$root = 'D:\charging_network'
$build = 'D:\charging_network-build\charging_data_d1'
$qt = 'D:\Qt\6.12.1\mingw_64'
$mingw = 'D:\Qt\Tools\mingw1510_64\bin'
$mysqlDllDir = 'D:\charging_network\data\tests\smoke\db-smoke\build\Desktop_Qt_6_12_1_MinGW_64_bit_Debug'
$cmake = 'D:\Qt\Tools\CMake_64\bin\cmake.exe'
$ctest = 'D:\Qt\Tools\CMake_64\bin\ctest.exe'
$env:PATH = "$build;$qt\bin;$mingw;$mysqlDllDir;" + $env:PATH

& $cmake -S "$root\data" -B $build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_PREFIX_PATH="D:/Qt/6.12.1/mingw_64" `
  -DCMAKE_CXX_COMPILER="D:/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_MAKE_PROGRAM="D:/Qt/Tools/mingw1510_64/bin/mingw32-make.exe"
if ($LASTEXITCODE -ne 0) { throw "charging_data configure failed" }
& $cmake --build $build --parallel 4
if ($LASTEXITCODE -ne 0) { throw "charging_data build failed" }

& $ctest --test-dir $build --output-on-failure
& "$build\charging_data_d1_smoke.exe"
~~~

期望：配置约数秒、构建 100%；CTest `1/1 Passed`；手动执行 smoke 有 9 个 `[PASS]`（默认配置 4 项、环境覆盖 4 项、QMYSQL 可用 1 项），末行是 `charging_data D1 smoke: PASS (configuration + QMYSQL availability; no database login)`。

**这个自动 smoke 不登录数据库**：它只检查环境变量配置与 QMYSQL 驱动可加载。要验收新的 `probeMySqlConnection()`，使用手动 GUI 工具 `data/tests/smoke/db-smoke`（非自动 CTest）：它现在通过 `DatabaseConnectionConfig::fromEnvironment()` 读取配置、通过密码框或 `T06_DB_PASSWORD` 取得密码，并真正调用公开的 `charging_data::probeMySqlConnection(config, password)`；成功后弹窗显示 `ok = true`、`serverVersion`、`dataDirectory`、`currentDatabase`。

手动验收步骤：在空的临时构建目录重新配置 `data/tests/smoke/db-smoke`（它的 CMake 会 `add_subdirectory` 正式的 `charging_data` 并链接库），构建目标 `db_smoke`，运行后输入 `t06_app` 的运行时密码。验收通过时弹窗应显示 `ok = true`、`serverVersion = 8.4.13...`、`dataDirectory = D:\MySQL\Data\`、`currentDatabase = charging_network`；不要把密码写入命令或证据。2026-12-28 16:24 助手已在临时目录编译该工具（exit=0）；约 18:41 用户用 Qt Creator 构建并运行，运行环境 PATH 已补 `D:\MySQL\Server 8.4\lib`（否则 QMYSQL 报 `Driver not loaded`），输入运行时密码后实连成功（详见验证记录第 6 节），本条验收已关闭。该工程使用 Qt6::Core、Qt6::Sql、Qt6::Widgets，不要复用随目录移动的旧 `build/` 缓存。

`Qt6::Core` 与 `Qt6::Sql` 由 `charging_data` 的 PUBLIC 链接关系自动传给调用方；不引入 Widgets。若路径不同（其他 Qt 安装位置/不同构建目录），只调整上面的路径和 `-DCMAKE_*` 值，生成器仍用 `MinGW Makefiles`。

## 7. 在业务代码里调用只读探测 API

~~~cpp
#include "charging_data/database_connection.h"

auto config = charging::data::DatabaseConnectionConfig::fromEnvironment();
// password 由上层在运行时取得（例如应用自己的密码输入框），不要写入源码/日志。
const auto info = charging::data::probeMySqlConnection(config, password);
if (!info.ok) {
    // 显示 info.errorMessage；其中不含实际密码。
} else {
    // info.serverVersion / info.dataDirectory / info.currentDatabase
}
~~~

- `fromEnvironment()` 读取 `T06_DB_HOST`、`T06_DB_PORT`、`T06_DB_NAME`、`T06_DB_USER`；空值回退默认值，端口只接受 1–65535。默认 host=`127.0.0.1`、port=`3306`、database=`charging_network`、user=`t06_app`。
- **读取密码这一段被故意排除**：`fromEnvironment()` 不读密码环境变量，`database_connection` 库 API 不读取、不保存密码。`probeMySqlConnection(config, password)` 只做 `VERSION()`、`@@datadir`、`DATABASE()` 的只读查询，不建表、不写数据。仅独立的手动工具 `data/tests/smoke/db-smoke` 为方便提供 `T06_DB_PASSWORD` 环境变量或密码框入口，不进入库 API。
- 默认连接名 `t06_d1_probe`；若该 Qt 连接名已存在或 `QMYSQL` 未加载会立即失败；调用返回前关闭并 `removeDatabase` 命名连接。

## 8. 接入根工程（D1 时的历史说明）

当前状态（2026-12-29）：根 `CMakeLists.txt` 已由 C 接入 `core`、`data`、`ui`，`data/CMakeLists.txt` 也注册了 D2 两个测试；当前构建方法以 [day2-runbook.md](day2-runbook.md) 为准。下面保留 D1 时的历史说明：

D1 当时根 `CMakeLists.txt` 尚不存在（由 C 负责）。C 建立根工程时，在找到 Qt6 的 Core/Sql 后写下 `add_subdirectory(data)` 即可得到目标 `charging_data`；根工程需链接 `charging_data` 才能使用 API。作为子目录时 `CMAKE_SOURCE_DIR` 不等于 `data/`，独立 `charging_data_d1_smoke` 不会生成，后续由根测试目标的 `data_tests` 接管。

已在临时顶层工程（只取 `origin/feat/core` 的 `src/core`、`tests/core` 加上本目录）验证：`charging_core`、`charging_data`、`core_tests` 与一个同时调用两边 API 的探针一起编译链接成功，CTest 2/2 通过。临时工程不提交、不代表根工程已经改好。

## 9. 常见问题

| 现象 | 处理 |
| --- | --- |
| 找不到 `D:\MySQL\bin\mysql.exe` | 程序实际在 `D:\MySQL\Server 8.4\bin\mysql.exe`，数据目录才是 `D:\MySQL\Data` |
| `ERROR 1142 ... REFERENCES command denied` | 管理员按第 3 节给 t06_app 两个 host 补 `REFERENCES` |
| `ERROR 1396 ... CREATE USER failed` | 账号已存在；用第 3 节的 `ALTER USER`，不要重复 CREATE |
| `Access denied ... using password: NO` | 没有提供密码；确认 `-p` 后输入 `t06_app` 的应用密码（不是 root 的），不要用 `-p密码` 方式 |
| smoke 最后一项 QMYSQL 不通过 | 先看输出的 Available drivers；把同架构 `libmysql.dll` 所在目录加入 PATH（本节上面的 `$mysqlDllDir`），并确认 Qt 的 `plugins/sqldrivers/qsqlmysql.dll` 存在 |
| 中文乱码 | 命令行带 `--default-character-set=utf8mb4`，并从仓库根执行脚本 |

## 10. 完成 D1 数据线后的交接记录

1. D1 时 C 把 `data` 接入根 CMake 并在根工程里构建验证；上层用真实密码调用 `probeMySqlConnection()` 查看 `info.ok/serverVersion/dataDirectory/currentDatabase`。该只读探测已由用户手动 db-smoke 验收。
2. D2（2026-12-29）已实现 `charging_data` 的费率加载、仓储抽象/InMemory、MySQL 锁桩 `reserve` 事务与回滚；D2 只做 `listChargers` / `listReservations` / `reserve`，真实验收 26/26 PASS。操作见 [day2-runbook.md](day2-runbook.md)，证据见 [day2-mysql-verification.md](evidence/day2-mysql-verification.md)。D3/D4 的签到、充电、结算、取消、故障工单与并发竞争仍留后续。
