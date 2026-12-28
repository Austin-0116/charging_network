#pragma once

#include <vector>

#include "core/types.h"

// ============================================================
// 两套显式状态机 + 用例前置条件纯函数
//
// 依据：
// - T06-充电网6天设计书.md §2.2 / §2.3 / §2.4 / §3.3
// - T06-充电网6天执行手册.md §2 契约表、D2/D4 非法流转矩阵
//
// 约定：
// 1. 桩状态与预约状态各自独立，不共用枚举；未来预约不预占桩状态。
// 2. 桩合法主路径 Idle→Reserved→Charging→Idle；
//    非故障态可 reportFault→FaultMaintenance，只能由 completeRepair→Idle。
// 3. 所有校验都是纯函数，无数据库、无 Qt、无副作用；data 层先锁桩再调用。
// ============================================================

namespace t06 {

// 充电桩状态机事件。
enum class ChargerEvent {
    CheckIn,          // Idle -> Reserved
    StartCharging,    // Reserved -> Charging
    FinishAndSettle,  // Charging -> Idle
    ReportFault,      // Idle/Reserved/Charging -> FaultMaintenance
    CompleteRepair    // FaultMaintenance -> Idle
};

// 预约状态机事件。
enum class ReservationEvent {
    Reserve,          // (创建) -> Pending
    CheckIn,          // Pending -> CheckedIn
    StartCharging,    // CheckedIn -> Charging
    FinishAndSettle,  // Charging -> Completed
    Cancel,           // Pending -> Cancelled
    Expire,           // Pending/CheckedIn -> Expired
    FaultFinish,      // Charging -> Completed（故障停充结算，免罚）
    FaultCancel       // Pending/CheckedIn -> Cancelled（报障取消其他未完成预约）
};

// 显式迁移表：拒绝任何未列出的迁移，不产生副作用。
bool canApplyChargerEvent(ChargerState state, ChargerEvent event);
Result<ChargerState> applyChargerEvent(ChargerState state, ChargerEvent event);

bool canApplyReservationEvent(ReservationStatus status, ReservationEvent event);
Result<ReservationStatus> applyReservationEvent(ReservationStatus status, ReservationEvent event);

// 仅 Pending / CheckedIn / Charging 是活跃预约，占用同桩时间轴；
// Completed / Cancelled / Expired 不占位、不计入活跃哈希索引。
bool isActiveReservation(ReservationStatus status);

// 惰性过期回收的纯判定（在写事务入口与列表刷新时调用）：
// - Pending 且 endAt <= now -> ExpirePending
// - CheckedIn 且 endAt <= now -> ExpireCheckedInAndReleaseCharger（释放 Reserved 桩）
// - Charging 不自动结束；其余状态无动作
enum class ExpireAction { None, ExpirePending, ExpireCheckedInAndReleaseCharger };
ExpireAction expireDecision(ReservationStatus status, std::int64_t endAt, std::int64_t now);

// -------------------- 用例前置条件组合校验 --------------------

// 预约：桩存在且非维修态、区间合法、now 合法（不要求 now < startAt，允许补约已开始但未结束的时段）。
Error validateReserve(ChargerState chargerState, const TimeRange &range, std::int64_t now);

// 签到：本单 Pending、桩 Idle、now ∈ [startAt - lead, endAt)。
Error validateCheckIn(ChargerState chargerState, ReservationStatus status,
                      const TimeRange &range, std::int64_t now, int checkInLeadMinutes);

// 开始充电：本单 CheckedIn、桩 Reserved、now ∈ [startAt, endAt)。
Error validateStartCharging(ChargerState chargerState, ReservationStatus status,
                            const TimeRange &range, std::int64_t now);

// 结束并结算：本单 Charging、桩 Charging、now > chargingStartedAt。
// 口径与 buildEnergySlices（要求 finishAt > chargingStartedAt）一致：
// 同一分钟开始又结束视为非法输入（InvalidInput），不进入 0 分钟切片计算。
Error validateFinishAndSettle(ChargerState chargerState, ReservationStatus status,
                              std::int64_t chargingStartedAt, std::int64_t now);

// 取消：仅 Pending 可取消，不改桩状态；已签到后不允许取消。
Error validateCancel(ReservationStatus status);

// 报障：同桩已有 Open 工单则拒绝重复报障；桩非故障态。
Error validateReportFault(ChargerState chargerState,
                          const std::vector<WorkOrder> &openOrdersForCharger);

// 完成抢修：工单 Open、是当前堆顶、桩为 FaultMaintenance。
Error validateCompleteRepair(WorkOrderStatus orderStatus, bool isTopOfHeap,
                             ChargerState chargerState);

// 常量功率计算整数 Wh：ratedPowerW * chargingMinutes / 60（向下取整），溢出返回 Overflow。
Result<std::int64_t> computeEnergyWh(int ratedPowerW, std::int64_t chargingMinutes);

}  // namespace t06
