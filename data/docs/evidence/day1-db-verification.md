# T06 充电网 · D1 数据线验证记录

- 日期：2026-12-28（Asia/Shanghai）
- 记录对象：`feat/data` 的 B 线 D1（四表、seed、`charging_data` 最小库）。**不是全组 D1 闸门结论**。
- 改动前代码基线：`feat/data` 的 HEAD/origin 为 `efb2c1ac608edc4316a3e48d38b3dc906d76c433`；只读参照的 `origin/feat/core` 为 `8204b2cd1563f58d37b0f0474ea86376ce0d10fa`，`origin/main` 为 `73a3d998786898cd2359b966571245286ff04cdc`。本轮收尾提交位于该基线之后，未推送。
- 口径：下面只记真实执行或实际构建看到的结果；不记录密码、令牌。日期时间均为 Asia/Shanghai。

> **目录整理注记（2026-12-28）**：后来 `data/` 内做过一次只为分组的移动；本记录里的 `data/include/...`、`data/tests/d1_data_smoke.cpp`、`data/tools/db-smoke`、`data/开发日志.md` 是整理前路径。当前对应路径为 `data/src/include/...`、`data/tests/smoke/d1_data_smoke.cpp`、`data/tests/smoke/db-smoke`、`data/docs/开发日志.md`，旧 `data/test_MySQL` 归档到 `data/archive/test_MySQL`。下面保留当时的验证结果与时间；这次整理没有重跑数据库，也没有改变这些结论。

> **契约对齐修订注记（2026-12-28）**：本次修订为 `data/sql/schema.sql` 的 reservation 增加了 `chk_reservation_times_nonnegative`（`start_at >= 0 AND created_at >= 0`），并为已有库新增 `data/sql/migrations/2026-12-28_reservation_times_nonnegative.sql`；同时修正了 `database_connection.h` 的密码来源注释。下面第 1–4 节的真实数据库结果、约束数量（reservation 7 条 CHECK）和 SQL 文件哈希都是**修订前基线**的历史记录。该迁移随后由用户自行在本地真实库执行并回报成功；助手没有数据库密码，未独立复核输出。详见第 6 节。

## 1. MySQL 实际执行结果（13:56）

执行环境：MySQL Community Server **8.4.13**，`@@datadir=D:\MySQL\Data\`，库 `charging_network`，MySQL 命令行以 `t06_app@127.0.0.1` 连接，密码经本机密码框只在该次进程中提供。此次操作在文件被团队移动到 `data/sql/` 之前，语句体相同（当时路径 `sql/schema.sql`、`sql/seed.sql`）；见第 2 节的路径注释改动。

| 验证 | 结果 |
| --- | --- |
| 执行 `schema.sql` | 退出码 0 |
| 连续执行 `seed.sql` 两次 | 两次退出码均为 0，charger 仍为 8 行 |
| `SHOW TABLES` | 只有 charger、reservation、fee_line、work_order |
| charger 数量 | 总数 8；Fast=4、Slow=4、Highway=4、Urban=4、Idle=8 |
| 主键 / CHECK 约束 | 四表主键 4；CHECK 数量按 charger / reservation / fee_line / work_order = 4 / 7 / 4 / 4 |
| 外键 / 唯一约束 | 外键 `fk_reservation_charger`、`fk_fee_line_reservation`、`fk_work_order_charger`；`uq_charger_code`、`uq_fee_line_reservation_line`、`uq_work_order_open_charger` |
| 特殊列和索引 | `work_order.open_charger_id` 为 STORED GENERATED；堆索引 `idx_work_order_heap(status, priority DESC, reported_at ASC, id ASC)` 等查询索引已建立 |

**真实约束负例**（都在同一 MySQL 实例上实际提交语句，结果被 MySQL 拒绝）：

- `start_at = end_at` → `ERROR 3819`，被 `chk_reservation_range` 拒绝。
- `energy_cents=100, penalty_cents=0, total_cents=101` → `ERROR 3819`，被 `chk_reservation_total` 拒绝。
- 同一桩第二张 `Open` 工单 → `ERROR 1062`，被唯一索引 `uq_work_order_open_charger` 拒绝。

**正例与回滚**：同一桩插入两张 `Done` 工单可成功，因为 `open_charger_id` 生成列为 NULL，事务内查询得 2。执行 `ROLLBACK` 后，测试预约 `D1CHECK` 为 0 行、测试工单 `D1-VERIFY` 为 0 行。

权限事实：13:56 首次用 t06_app 建表时，`reservation` 外键因缺少 REFERENCES 被 `ERROR 1142` 拒绝；管理员 root 为 `t06_app@localhost` 和 `t06_app@127.0.0.1` 仅补授 `charging_network.*` 的 REFERENCES 后成功。最终两账号权限为 SELECT、INSERT、UPDATE、DELETE、CREATE、DROP、REFERENCES、INDEX、ALTER；未改 root 密码。

现有连接证据：11:06 用户经 Qt 密码框用工程的 `data/tools/db-smoke` 实连 MySQL 成功（QMYSQL）；14:40 复核 `mysql.exe --version` 为 8.4.13、`sc.exe query MySQL84` 为 RUNNING。

## 2. 文件完整性与本轮改动（14:48–14:50）

团队已把原 `sql/` 移至 `data/sql/`。本轮只把两份 SQL 头部注释中的相对路径改成新路径（schema 第 2、4 行；seed 第 2 行），**没有改任何 DDL/DML 语句**：

| 文件 | 行数 | 字节数 | SHA-256（当前文件） |
| --- | ---: | ---: | --- |
| `data/sql/schema.sql` | 115 | 8124 | `BDDADCE455576AD23FEFDD21814DF2E985CAA831F5E3A0706222C6E9D4F1ECC1` |
| `data/sql/seed.sql` | 25 | 1447 | `954C29DCE02234470D24F404882FDC16B9613D0D943BFC85C66699DFD083F57E` |

`git diff --numstat -- data/sql/schema.sql data/sql/seed.sql` 为 `2 2` 和 `1 1`，全部是注释。改注释后**没有重新执行数据库**（本轮没有可用的数据库密码）；数据库真实结果仍是 13:56 对未改语句的验证。

## 3. charging_data 独立构建与 D1 smoke（14:43–14:46）

新增文件：`data/CMakeLists.txt`、`data/include/charging_data/database_connection.h`、`data/src/database_connection.cpp`、`data/tests/d1_data_smoke.cpp`。CMake 3.30.5、g++ 15.1.0、Qt 6.12.1 MinGW 64-bit、生成器 `MinGW Makefiles`，独立 -S `data` 构建。

| 验证 | 实际结果 |
| --- | --- |
| CMake 配置 | 退出码 0，约 3.4 秒 |
| 构建 | 退出码 0；`charging_data` 静态库、`charging_data_d1_smoke.exe` 均生成 |
| smoke 手动运行 | 退出码 0，9 个 `[PASS]`（默认 host/port/db/user 4 项、4 个环境变量覆盖 4 项、QMYSQL 驱动可用 1 项） |
| smoke 结尾 | `charging_data D1 smoke: PASS (configuration + QMYSQL availability; no database login)` |
| CTest | `1/1 Test Passed`，`100% tests passed, 0 tests failed out of 1`，0.05 秒 |

关键边界：**smoke 没有登录数据库**。它测试环境变量配置读取与 `QSqlDatabase::isDriverAvailable("QMYSQL")`，因此证明“骨架能编译链接、配置默认值/覆盖正确、QMYSQL 和 libmysql.dll 可加载”，不证明新的 C++ 探测函数已与真实 MySQL 完成登录。

## 4. 与 A 的 core 临时集成构建（14:48）

从 `git archive origin/feat/core` 只取 `src/core/`、`tests/core/` 到仓库根未跟踪的临时目录 `.dsh-tmp/core-data-integration`，加临时顶层 CMake：`add_subdirectory(src/core)`、`add_subdirectory(tests/core)`、`add_subdirectory("D:/charging_network/data")`。另写临时 `integration_probe.cpp`，同时 include `core/core.h` 和 `charging_data/database_connection.h`，检查配置默认值并调用 `t06::overlaps` 验证 `[0,60)` 与 `[60,120)` 不相交、`[0,60)` 与 `[59,120)` 相交。临时工程和探针均已清理，**未提交**。

| 验证 | 实际结果 |
| --- | --- |
| 临时顶层 CMake 配置 | 退出码 0，1.8 秒 |
| 构建 | 退出码 0，100%；charging_core、charging_data、core_tests、integration_probe 全部链接成功 |
| CTest | 2/2 通过（integration_probe、core_tests），总计 0.19 秒 |
| 探针输出 | `charging_core + charging_data integration probe: PASS`，退出码 0 |

这只证明两个库可以通过同一顶层 CMake 构建并链接。**仓库根 `CMakeLists.txt` 仍未接入 data（由 C 负责）**，本轮没有改它，也没有把 A 的源码加入 feat/data 的提交。

## 5. 尚未验证 / 不做的事

- ~~未用新的 `probeMySqlConnection(config, password)` 对真实 MySQL 执行一次成功 login~~ **已关闭（2026-12-28 约 18:41，见第 6 节）**：用户用更新后的手动 `db_smoke` 在运行环境补齐 `libmysql.dll` PATH 后，输入 `t06_app` 运行时密码实连成功并回报“已连通”。
- 未做全组 D1 的根工程集成、UI 页面联通或 D2 的 DAO/预约事务/回滚/工单堆；`charging_data` 当前只有配置与只读探测。
- 未动 `.memsearch/`、A/C 源码、根 CMake、现有 SQL 语义和已有 tools；未用 `git add -A`。

**本记录结论**：B 线 D1 的 SQL 真实执行、约束验证、`charging_data` 独立构建/自检、临时 core 集成验证与新 `probeMySqlConnection()` 真实登录验收均通过（后者为用户回报，助手未查看弹窗文本、未接触密码）；全组 D1 闸门仍需 C 接入根工程。

## 6. 契约对齐修订（2026-12-28）

- 修订文件：`data/sql/schema.sql` 新增命名约束 `chk_reservation_times_nonnegative CHECK (start_at >= 0 AND created_at >= 0)`；新库重新执行 schema 即包含。
- 已有 reservation 表的库（包括本机 13:56 建好的库）需单独执行一次 `data/sql/migrations/2026-12-28_reservation_times_nonnegative.sql`；迁移命令和预期见运行手册第 4 节。
- **执行记录与边界**：助手本轮没有可用运行时数据库密码，未连接或修改 MySQL、未执行迁移；**用户随后自行执行迁移脚本并回报成功（2026-12-28）**。助手未取得 mysql 退出码、`SHOW CREATE TABLE` 输出或负例结果，以上仅为用户回报，助手未独立复核；建议用 `SHOW CREATE TABLE reservation` 核对存在 `chk_reservation_times_nonnegative`，并补负例（`start_at = -1` 或 `created_at = -1` 应被 MySQL 拒绝）。
- `charging_data` 代码未改；本节仅做头文件注释澄清：库 API 不读取密码环境变量，独立手动工具 `db-smoke` 可从 `T06_DB_PASSWORD` 或密码框取得密码。
- **新 probe API 真实登录验收（2026-12-28 约 18:41）**：首次运行报 `Driver not loaded`，根因是运行环境 PATH 缺 `libmysql.dll`；补 PATH 后用户在 Qt Creator 构建并运行 `db_smoke`，密码框输入 `t06_app` 运行时密码，看到成功弹窗并回报“已连通”。助手未直接查看弹窗文本、未接触密码，成功判定以用户确认为准。至此本文件第 5 节“新 probe API 真实登录”待验收项关闭；`data/tests/smoke/db-smoke/build/` 的 67 个旧缓存文件随本次提交从版本库移除。
- **新 probe API 的手动验收工具已更新（2026-12-28 16:24）**：`data/tests/smoke/db-smoke/main.cpp` 改为调用公开的 `charging_data::probeMySqlConnection(config, password)`，不再自行直接使用 `QSqlDatabase`；CMake 通过 `add_subdirectory` 链接正式 `charging_data` 静态库。助手用 Qt 6.12.1 MinGW、g++ 15.1.0、CMake 3.30.5、MinGW Makefiles 在临时目录重新配置并构建 `db_smoke.exe`，配置/构建 exit=0，编译无警告，临时目录已清理。随后于 2026-12-28 约 18:37–18:41 完成真实登录验收：用户在 Qt Creator 构建并运行该工具（运行环境 PATH 已补 `D:\MySQL\Server 8.4\lib` 与 `D:\Qt\6.12.1\mingw_64\bin` 以加载 QMYSQL 依赖的 `libmysql.dll`），密码框输入运行时密码后看到成功弹窗并回报“已连通”。助手未直接查看弹窗文本、未记录密码；详见本节末条与第 5 节的关闭说明。
