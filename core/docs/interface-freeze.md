# D1 接口冻结记录（已冻结）

> **状态：已冻结（2026-12-28 D1 三方确认：A 提交、B 确认、C 确认）。** 依据 `T06-充电网6天执行手册.md` §2 / §4-D1、
> `T06-充电网6天设计书.md` §2–§5、`T06-充电网10天从零学习与实施方案.md` §4.3 / §6.1。
> 之后任何签名/字段/口径变更须先更新本页「变更记录」并通知另两方。
> A 负责范围：`core/**`、`core/tests/**`、`core/docs/**`；本页只定义契约，不代替 B 的 `sql/schema.sql` 与 C 的根 `CMakeLists.txt`。

## 0. 确认与变更记录

| 日期 | 事项 | 提出/确认 |
|---|---|---|
| 2026-12-28 | D1 接口冻结：四表映射、枚举照 core 原名、`tariff.json` camelCase 键、`DatabaseFailure` 仅 data 映射、`checkIn` 前置、所有用例显式传 `now`；C 确认 `Result::message`、`displayName()`、签到入口、显式 `now`、地图由 `listReservations` 派生 | A 提交，B、C 确认 |
| 2026-12-28 | 变更 1：`finishAndSettle` 同分钟口径统一——**要求 `now > chargingStartedAt`**，`now <= chargingStartedAt` 由 `validateFinishAndSettle` 直接返回 `InvalidInput`，与 `buildEnergySlices` 的 `finishAt > chargingStartedAt` 一致；同一分钟开始又结束不进入 0 分钟切片计算 | B 发现矛盾并推荐，A 定稿；B 不在 data 层绕开 |
| 2026-12-28 | 变更 2（评审整改）：A-1 `PricingStrategy::price` 改为返回 `Result<EnergyCharge>`，`buildBill` 检查 `ok()` 并用 `checkedAdd` 汇总总额/费用行，溢出返回 `Overflow`，全链路不抛异常；A-2 补回 `TimeRange::create`；A-3 同步 §5 实际签名（`computeOvertimePenalty`、`buildBill`）、§10 完整源文件清单与测试结果（23 组、305 项断言），并注明 D2–D4 已提前实现、D1 只验收基线；A-4 `validateReservationRecord` 拒绝 `endAt + bufferMinutes` 溢出并返回 `Overflow`，`makeCharger` 拒绝 `ratedPowerW <= 0` | A 依评审整改；同步 B、C 知悉 |
| 2026-12-29 | D2 验收：接口无变更；补齐 D2 不变式测试（仅 `Idle` 可签到、未来预约不改桩状态、维修桩回空闲只走工单、无权改状态不产生副作用、Charger 功率来自桩记录）与冲突真值表 C01–C19 逐行断言，自测更新为 **31 组、384 项断言** | A 提交；B、C 知悉 |

## 1. 通用口径（三条线一致）

| 项 | 冻结口径 |
|---|---|
| 时间 | `int64_t` epoch 分钟；区间 `[startAt, endAt)` 且 `0 <= startAt < endAt`，跨天合法。显示、日期解析、按本地日期查节假日时才在 UI/适配层按 `Asia/Shanghai` 转换。 |
| 金额 | `Money` 内部 `int64_t cents`（分），禁止 `double` 算或存金额。 |
| 桩状态 | `ChargerState`：`Idle / Reserved / Charging / FaultMaintenance`；主路径 `Idle → Reserved → Charging → Idle`；非故障态可报障，只有完成抢修回 `Idle`。未来预约不改桩状态。 |
| 预约状态 | `ReservationStatus`（执行手册 D1 行文中的 `ReservationState` 即此枚举）：`Pending / CheckedIn / Charging / Completed / Cancelled / Expired`；预约与充电单合为 `reservation` 一条记录。 |
| 关闭原因 | `CloseReason`：`UserFinish / FaultFinish / UserCancel / FaultCancel / Expired`。报障停充结算 `FaultFinish`，报障取消其他预约 `FaultCancel`。 |
| 费用种类 | `FeeKind`：`EnergyBase / HolidayPremium / OvertimePenalty`，每单固定三行（line_no 1/2/3），不适用写 0 不省略行，行和等于总账。 |
| 缓冲 | 预约成功只写 `Pending`，不改桩状态；创建时写入 `buffer_minutes` 与 `created_at` 快照，检测按快照，不读当前配置。 |
| 事务 | 所有写用例先 `SELECT … FOR UPDATE` 锁目标 `charger` 行；锁后回收过期、按当前读重查状态/冲突/堆顶；调用 core 纯规则；整单提交或回滚；内存堆/哈希只在提交成功后更新。 |

## 2. D1 已交付的可编译契约

统一入口 `#include "core.h"`；纯 C++17，**不链接 Qt**。

- 值对象：`Money{int64_t cents}`（`explicit` 构造、非负、溢出抛异常、全比较运算符；这是值对象不变量边界，业务链路不依赖捕获它）、`TimeRange{startAt,endAt}`（`valid()`、`minutes()`、`create()` 返回 `Result<TimeRange>` 做递增校验）。
- 枚举：`ChargerKind{Fast,Slow}`、`SiteType{Highway,Urban}`、`ChargerState`、`ReservationStatus`、`CloseReason`、`FeeKind`、`WorkOrderStatus{Open,Done}`。
- 配置值对象：`TariffBand`、`HolidayRule`、`TariffConfig`。
- 业务记录：`ChargerRecord`、`ReservationRecord`、`WorkOrder`（对应四表字段，供 B 映射）。
- 结果结构：`Interval`、`ConflictResult`、`EnergySlice`、`EnergyCharge`、`PenaltyResult`、`FeeLine`、`Bill`。
- 比较器契约：`WorkOrderHigherPriority` / `WorkOrderMaxHeap`（`priority DESC, reportedAt ASC, id ASC`）。
- 中文显示映射：`displayName(...)` 覆盖四态、预约六态、费用三类、关闭原因、桩类型与站点类型。
- 错误契约：`ErrorCode`、`Error`、`Result<T>`、`Result<void>`、`errorMessage()`、`checkedAdd/checkedMul`。

**异常与 Result 的边界**：值对象不变量被破坏（如 `Money(-1)`、`Money::max + 1`）抛 `std::invalid_argument` / `std::overflow_error`；一切业务规则失败一律返回 `Result<T>`，不向 UI 抛异常。两套机制不混用。`PricingStrategy::price` 也属于业务规则，统一返回 `Result<EnergyCharge>`，**不抛 `std::overflow_error`**；`buildBill` 以 `checkedAdd` 计算总额和费用行合计，溢出返回 `Overflow`。

## 3. ErrorCode 分类与 C 的中文提示映射

C 用 `Result::message` 直接显示中文，不向用户暴露英文枚举名；下表用于核对每类错误来源。

| ErrorCode | 中文文案（默认） | 典型触发场景 | 产生层 |
|---|---|---|---|
| `InvalidInput` | 输入参数不合法 | 时间不递增、负金额、负缓冲、配置非法 | core |
| `ChargerNotFound` | 充电桩不存在 | 桩号查无记录 | data |
| `ReservationNotFound` | 预约单不存在 | 预约 id 查无记录 | data |
| `WorkOrderNotFound` | 抢修工单不存在 | 工单 id 查无记录 | data |
| `Conflict` | 与同桩已有预约时段冲突，请调整时间 | 含缓冲冲突；**必带 `conflictReservationId`** | core（D2） |
| `IllegalChargerState` | 充电桩当前状态不允许此操作 | 向维修桩预约、非 `Idle` 签到、非 `Reserved` 开始等 | core（D2） |
| `IllegalReservationState` | 预约单当前状态不允许此操作 | 未签到直接开始、已签到后取消、非 `Charging` 结算 | core（D2） |
| `IllegalWorkOrderState` | 抢修工单当前状态不允许此操作 | 已完成工单重复抢修 | core（D4） |
| `OutsideCheckInWindow` | 不在允许签到时间窗内 | `now ∉ [startAt − checkInLeadMinutes, endAt)` | core（D2） |
| `OutsideChargingWindow` | 不在允许开始充电的时间窗内 | `startCharging` 时 `now < startAt` 或 `now >= endAt` | core（D2） |
| `NotTopOfHeap` | 该工单不是当前最高优先级，不能完成抢修 | 完成非堆顶 `Open` 工单 | core（D4） |
| `DuplicateFault` | 该桩已有未完成工单，不能重复报障 | 同桩已有 `Open` 工单 | data（锁桩后判） |
| `Overflow` | 数值超出整数范围，已拒绝计算 | 电量/金额分子溢出 | core（D3） |
| `DatabaseFailure` | 数据库操作失败 | SQL 异常、连接断开、事务失败 | **仅由 data 层把 Qt SQL 错误统一映射，core 不产生** |

## 4. Result<T> 失败语义

- 成功：`ok() == true`、`error == None`、`value` 有值（void 特化无 `value`）、`conflictReservationId` 为空。
- 失败：`ok() == false`、`error != None`、`message` 非空且为中文，`value` 为空；仅 `Conflict` 填充 `conflictReservationId`。
- `Result<void>::success()` 的 `ok()` 为 `true`；禁止把“无冲突”和“数据库挂掉”都表示成 `false`。
- 构造方式：`Result<T>::success(v)`、`Result<T>::failure(code, msg?)`、`Result<T>::conflict(reservationId, msg?)`。

## 5. 纯函数签名冻结（core，D1 冻结契约，D2–D4 已提前实现）

> D1 只验收基线契约；D2–D4 实现已提前完成并纳入当前分支，下表已同步为实际头文件签名（以 `core/include/core/*.h` 为准），便于 B/C 直接对接。

| 阶段 | 签名（示意，最终以头文件为准） | 语义 |
|---|---|---|
| D2 | `Charger` 抽象基类 + `FastCharger` / `SlowCharger`；`Result<unique_ptr<Charger>> makeCharger(const ChargerRecord&)` | 公共只读属性来自桩记录，额定功率不写死；`id<=0`、空桩号/站名、`ratedPowerW<=0` 返回 `InvalidInput`（与 schema `rated_power_w > 0` 一致） |
| D2 | 桩状态机 / 预约状态机迁移校验函数，返回 `Result<void>` | 拒绝非法迁移，无权改状态不产生副作用 |
| D2 | `ConflictResult findConflict(const vector<Interval>&, const TimeRange& proposed, int proposedBufferMinutes)` | 同桩快照缓冲冲突，返回是否冲突和 `conflictReservationId` |
| D2 | `ConflictResult findConflictInReservations(const vector<ReservationRecord>&, int64_t chargerId, const TimeRange& proposed, int proposedBufferMinutes)` | 先按桩 + 活跃状态过滤，再调用上式 |
| D2 | `Result<void> validateReservationRecord(const ReservationRecord&)` | 记录字段契约校验；`endAt + bufferMinutes` 溢出返回 `Overflow`；`findConflict` 内部用饱和加法避免有符号溢出未定义行为 |
| D2 | `Error validateFinishAndSettle(ChargerState, ReservationStatus, int64_t chargingStartedAt, int64_t now)` | 本单 `Charging` + 桩 `Charging` + **`now > chargingStartedAt`**；`now <= chargingStartedAt` 返回 `InvalidInput`（同分钟不允许，与 `buildEnergySlices` 一致） |
| D3 | `Result<EnergyCharge> PricingStrategy::price(const vector<EnergySlice>&) const`；`TimeOfUsePricingStrategy` 直接返回 `computeEnergyCharge()` 结果 | 峰谷 + 节假日倍率，整单只舍入一次；失败（`Overflow` / `InvalidInput`）返回 `Result`，不抛异常 |
| D3 | `Result<PenaltyResult> computeOvertimePenalty(int64_t finishAt, int64_t endAt, int graceMinutes, int overtimeCentsPerMinute, bool faultTerminated = false)` | `max(0, finishAt − (endAt+grace)) × centsPerMinute`；故障中止 `faultTerminated=true` 免罚、不乘假日倍率 |
| D3 | `Result<Bill> buildBill(const vector<EnergySlice>&, const PenaltyResult&, const PricingStrategy&)` | 拼固定三行账单并核对行和；计价失败原样向上返回，总额或行合计溢出返回 `Overflow`，不抛异常 |
| D4 | `WorkOrderHigherPriority` / 堆顶校验 / 活跃哈希索引 | 仅堆顶可完成；同车牌多条活跃单 |

**冲突真值表见 `docs/conflict-truth-table.md`**，为 D2 `findConflict` 的验收依据。

**金额公式（D3 冻结）**：`energyWh = ratedPowerW × chargingMinutes / 60`（整数除法）；
`N = Σ(wh_i × rate_i × percent_i)`，`energyCents = (N + 50000) / 100000`；
基础费令全部倍率为 100 同式算，节假日加价 = 最终能源费 − 基础费；
罚款 = `max(0, finishAt − (endAt + graceMinutes)) × overtimeCentsPerMinute`，不乘节假日倍率。

## 6. ChargingService 语义签名（data 层实现，B 提供最终头文件）

`now` 由注入的 `IClock` 提供；service 方法显式接收 `now`（见 §9 时钟方案）。

| 方法 | 输入 | 输出 / 错误码 |
|---|---|---|
| `reserve` | `chargerId, plate, startAt, endAt, now` | `Result<int64_t>` 预约 id；锁桩→回收→冲突→写 `Pending`，不改桩状态；可能 `InvalidInput / ChargerNotFound / IllegalChargerState / Conflict / DatabaseFailure` |
| `checkIn` | `reservationId, now` | `Result<void>`；本单 `Pending` + 桩 `Idle` + `now ∈ [startAt−15, endAt)`；写 `CheckedIn` + `checked_in_at`，桩 `Reserved`；可能 `OutsideCheckInWindow / IllegalChargerState / IllegalReservationState / DatabaseFailure` |
| `startCharging` | `reservationId, now` | `Result<void>`；`CheckedIn` + 桩 `Reserved` + `startAt ≤ now < endAt`；记 `charging_started_at`，两状态转 `Charging`；可能 `OutsideChargingWindow / Illegal* / DatabaseFailure` |
| `finishAndSettle` | `reservationId, now` | `Result<Bill>`；先经 `validateFinishAndSettle`：本单 `Charging` + 桩 `Charging` + **`now > chargingStartedAt`**（`now <= chargingStartedAt` 返回 `InvalidInput`，同一分钟开始又结束不算有效充电时长）；通过后按 `now` 停充、切片计费、写 `energy_snapshot_json` 与三行 `fee_line`、释放桩；可能 `InvalidInput / Illegal* / DatabaseFailure` |
| `cancel` | `reservationId, now` | `Result<void>`；仅 `Pending`，回收过期后再判定；可能 `IllegalReservationState / DatabaseFailure` |
| `reportFault` | `chargerId, reason, vipFlag, now` | `Result<int64_t>` 工单 id；锁桩、拒绝重复报障、正在充电按故障时刻免罚结算、其余未完成预约 `FaultCancel`、桩转 `FaultMaintenance`、生成 `Open` 工单；可能 `DuplicateFault / ChargerNotFound / DatabaseFailure` |
| `completeRepair` | `workOrderId, now` | `Result<void>`；仅 `Open` 且为堆顶，桩回 `Idle`、工单 `Done`、出堆；可能 `NotTopOfHeap / IllegalWorkOrderState / DatabaseFailure` |
| `expireOverdue` | `now` | `Result<void>`；`Pending` 到 `endAt ≤ now` → `Expired`；`CheckedIn` 到期仍未开始 → `Expired` 并释放 `Reserved`；`Charging` 不自动结束 |
| `listChargers` | 可选过滤（站点/状态） | `Result<vector<ChargerRecord>>`；地图页展示 8 桩状态文字+颜色 |
| `listReservations` | 可选过滤（桩/车牌/状态） | `Result<vector<ReservationRecord>>`；预约页列表与取消/签到入口；同时是地图页“当前/下一预约”的数据来源 |
| 当前/下一预约（**不设独立查询**） | C 用 `listChargers` + `listReservations` 按 `chargerId` 分组派生 | 从有序活跃预约中提取当前预约与下一预约；无记录显示「暂无」；不新增查询接口（C 确认） |
| `getBill` | `reservationId` | `Result<Bill>`；计费明细页展示三行明细与切片快照 |
| `listWorkOrders` | 无 | `Result<vector<WorkOrder>>`；按 `priority DESC, reportedAt ASC, id ASC` 顺序，并标记堆顶（首条 `Open` 单） |

## 7. 四表字段契约（core 记录 ↔ 数据库，B 已确认）

四表按 `ChargerRecord` / `ReservationRecord` / `FeeLine` / `WorkOrder` 一一映射。**枚举列在数据库存 core 枚举原名**（`Fast/Slow`、`Highway/Urban`、`Idle/Reserved/Charging/FaultMaintenance`、`Pending/CheckedIn/Charging/Completed/Cancelled/Expired`、`UserFinish/FaultFinish/UserCancel/FaultCancel/Expired`、`EnergyBase/HolidayPremium/OvertimePenalty`、`Open/Done`），大小写与拼写不得改写；B 按此提交 DDL 与映射。
DDL 由 B 定稿提交 `sql/schema.sql`；本节固定 core 侧字段语义，时间列一律 `BIGINT` epoch 分钟、金额列一律 `BIGINT` 分、状态用受控字符串。

- `charger` ↔ `ChargerRecord`：`id`、`code`、`site_name`、`site_type(Highway/Urban)`、`kind(Fast/Slow)`、`rated_power_w`、`state(Idle/Reserved/Charging/FaultMaintenance)`。
- `reservation` ↔ `ReservationRecord`：`id`、`charger_id`、`plate`、`start_at`、`end_at`、`buffer_minutes`（创建时快照）、`status`（六态）、`created_at`、`checked_in_at`、`charging_started_at`、`closed_at`、`close_reason`（五类）、`energy_wh`、`energy_cents`、`penalty_cents`、`total_cents`、`energy_snapshot_json`。
- `fee_line` ↔ `FeeLine`：`id`、`reservation_id`、`line_no(1/2/3)`、`kind(EnergyBase/HolidayPremium/OvertimePenalty)`、`description`、`amount_cents`；唯一约束 `UNIQUE(reservation_id, line_no)`。
- `work_order` ↔ `WorkOrder`：`id`、`charger_id`、`reported_at`、`priority`（报障时快照）、`vip_flag`、`reason`、`status(Open/Done)`、`completed_at`；同桩同时只有一张 `Open` 工单（生成列/唯一索引或应用锁规则，由 B 落地）。

## 8. 配置 JSON 键与校验（`config/tariff.json`，B 已确认）

`config/tariff.json` 直接使用 `TariffConfig` 的 camelCase 键（与 §2 字段同名，见下表），由 data 层严格校验（类型、范围、全天覆盖、日期合法、未知/缺失键报错并指出字段），解析成 `TariffConfig` 后注入 core；core 不解析 JSON。

| JSON 键 | 对应字段 | 校验 |
|---|---|---|
| `bands` | `vector<TariffBand>` | 非空；每段 `[startMinuteOfDay, endMinuteOfDay)`，0 ≤ start < end ≤ 1440；全天覆盖且不重叠；`rateCentsPerKwh >= 0`；`name` 非空 |
| `holidays` | `vector<HolidayRule>` | `date` 为合法 `YYYY-MM-DD` 且不重复；`percent >= 100`；`name` 非空 |
| `checkInLeadMinutes` | `int` | ≥ 0，默认 15 |
| `defaultBufferMinutes` | `int` | ≥ 0，默认 10 |
| `graceMinutes` | `int` | ≥ 0，默认 10 |
| `overtimeCentsPerMinute` | `int` | ≥ 0，默认 5 |
| `highwayPriorityWeight` | `int` | ≥ 0，默认 10 |
| `vipPriorityWeight` | `int` | ≥ 0，默认 20 |

校验失败返回 `InvalidInput` 并在 `message` 中指出具体字段；已结算订单不随配置变更重算。

## 9. D1 两项落地细节（已确认）

1. **签到入口（B、C 已确认）**：在四页内解决，不加第五页。签到放在**时段预约页**，选中 `Pending` 预约行后调用 `ChargingService::checkIn(reservationId, now)`，成功后刷新该行与地图，由服务层校验签到条件。前置口径：仅本单 `Pending`、桩 `Idle`、`now ∈ [startAt − checkInLeadMinutes, endAt)`（默认提前 15 分钟）可签到；未到窗口或桩非空闲时用 `Result::message` 显示中文原因。B 按此口径执行，C 按此入口接线。
2. **业务时间唯一来源（B、C 已确认）**：生产由 `IClock` 读系统时钟，测试用固定/推进时钟，GUI 的 `DemoClock` 只调整演示偏移；UI 不自己判断时间、不改数据库时间。冻结为 **所有用例显式传入 `now` 参数**，service 不自己取系统时间；组合根从 `IClock::now()` 取得并传入。四个页面共用同一个业务时钟，统一使用 `epoch` 分钟；顶部 `−1 / +1 / +30 / 回到现在` 只作用于 `DemoClock` 偏移。

## 10. 给 C 的源文件列表与 CMake 接入（当前完整实现：D1 基线 + 提前实现的 D2–D4）

> 说明：仓库目录重组后，core 代码位于 `core`、测试位于 `core/tests`。
> D1 基线只含 `core.h / errors.h / types.h / types.cpp` 与 `test_support.h / main.cpp / test_value_objects.cpp`；
> 下列清单为当前分支实际文件（**D2–D4 已提前实现，D1 只验收基线部分**）。

`charging_core` 静态库（纯 C++17，不链 Qt、不链 SQL），共 11 个头文件（含总入口 `core.h`）+ 9 个 `.cpp`：

```text
core/CMakeLists.txt
core/include/core/core.h
core/include/core/errors.h
core/include/core/types.h
core/include/core/charger.h
core/include/core/state_machine.h
core/include/core/conflict.h
core/include/core/time_converter.h
core/include/core/pricing.h
core/include/core/penalty.h
core/include/core/work_order.h
core/include/core/active_index.h
core/src/types.cpp
core/src/charger.cpp
core/src/state_machine.cpp
core/src/conflict.cpp
core/src/time_converter.cpp
core/src/pricing.cpp
core/src/penalty.cpp
core/src/work_order.cpp
core/src/active_index.cpp
```

`core_tests` 控制台测试（注册到 CTest；7 个 `.cpp`：入口 + 6 组用例，另加 `test_support.h`）：

```text
core/tests/CMakeLists.txt
core/tests/test_support.h
core/tests/main.cpp
core/tests/test_value_objects.cpp
core/tests/test_state_machine.cpp
core/tests/test_conflict.cpp
core/tests/test_pricing.cpp
core/tests/test_penalty.cpp
core/tests/test_work_order.cpp
```

根 `CMakeLists.txt`（C 维护）按实际目录加入：

```cmake
add_subdirectory(core)
```

<<<<<<< HEAD
`core_tests` 直接 `target_link_libraries(core_tests PRIVATE charging_core)`；`charging_core` 的 `target_include_directories(... PUBLIC include)` 已暴露头文件路径，`charging_data` 链 `charging_core` 即可 `#include "core/core.h"`。当前自测结果：**31 组、384 项断言全部通过**（`g++ -std=c++17 -O2 -Wall -Wextra -pedantic -Werror` 零警告；D1 基线时为 6 组、82 项断言）。
=======
`core_tests` 直接 `target_link_libraries(core_tests PRIVATE charging_core)`；`charging_core` 的 `target_include_directories(... PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` 已暴露 core/ 目录本身，`charging_data` 链 `charging_core` 即可 `#include "core.h"`。当前自测结果：**23 组、305 项断言全部通过**（`g++ -std=c++17 -O2 -Wall -Wextra -pedantic -Werror` 零警告；D1 基线时为 6 组、82 项断言）。
>>>>>>> main

## 11. 三方确认结果（2026-12-28，已全部确认）

- [x] **B**：四表按 `ChargerRecord / ReservationRecord / FeeLine / WorkOrder` 映射，枚举字符串照 core 原名（§7）。
- [x] **B**：`config/tariff.json` 使用 `TariffConfig` 的 camelCase 键并由 data 严格校验；`DatabaseFailure` 仅由 data 把 Qt SQL 错误统一映射（§8、§3）。
- [x] **B**：`checkIn` 按“`Pending` + 桩 `Idle` + `now ∈ [start − lead, end)`”执行；所有用例显式传入 `now`，service 不自己取系统时间（§9）。
- [x] **B 提出 → A 定稿**：`finishAndSettle` 必须 `now > chargingStartedAt`，同分钟返回 `InvalidInput`，与 `buildEnergySlices` 的 `finishAt > chargingStartedAt` 一致，不在 data 层绕开（变更 1）。
- [x] **C**：中文错误提示直接使用 `Result::message`，枚举中文显示统一使用 `displayName()`。
- [x] **C**：签到入口放在时段预约页，选中 `Pending` 预约后调用 `checkIn(reservationId, now)`，由服务层校验签到条件。
- [x] **C**：同意显式传入 `now`，四个页面共用同一个业务时钟，统一使用 `epoch` 分钟。
- [x] **C**：地图“当前预约/下一预约”不设独立查询，由 `listReservations` 按 `chargerId` 分组派生，从有序活跃预约中提取，无记录显示「暂无」（§6）。
- [x] **三方**：本页状态已由「草案」改为「已冻结」；后续变更须同步本页「变更记录」并通知另两方。
