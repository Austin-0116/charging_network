#include "core/state_machine.h"

#include "core/conflict.h"

namespace t06 {

// -------------------- 充电桩状态机显式迁移表 --------------------
// 主路径：Idle -> Reserved -> Charging -> Idle
// 报障：Idle/Reserved/Charging -> FaultMaintenance
// 抢修：FaultMaintenance -> Idle（唯一恢复路径）
bool canApplyChargerEvent(ChargerState state, ChargerEvent event) {
    switch (event) {
        case ChargerEvent::CheckIn:
            return state == ChargerState::Idle;
        case ChargerEvent::StartCharging:
            return state == ChargerState::Reserved;
        case ChargerEvent::FinishAndSettle:
            return state == ChargerState::Charging;
        case ChargerEvent::ReportFault:
            return state == ChargerState::Idle ||
                   state == ChargerState::Reserved ||
                   state == ChargerState::Charging;
        case ChargerEvent::CompleteRepair:
            return state == ChargerState::FaultMaintenance;
    }
    return false;
}

Result<ChargerState> applyChargerEvent(ChargerState state, ChargerEvent event) {
    if (!canApplyChargerEvent(state, event)) {
        return Result<ChargerState>::failure(
            ErrorCode::IllegalChargerState,
            "充电桩当前为「" + std::string(displayName(state)) + "」，不允许该状态迁移");
    }
    ChargerState next = state;
    switch (event) {
        case ChargerEvent::CheckIn: next = ChargerState::Reserved; break;
        case ChargerEvent::StartCharging: next = ChargerState::Charging; break;
        case ChargerEvent::FinishAndSettle: next = ChargerState::Idle; break;
        case ChargerEvent::ReportFault: next = ChargerState::FaultMaintenance; break;
        case ChargerEvent::CompleteRepair: next = ChargerState::Idle; break;
    }
    return Result<ChargerState>::success(next);
}

// -------------------- 预约状态机显式迁移表 --------------------
// Pending -> CheckedIn / Cancelled / Expired / FaultCancel
// CheckedIn -> Charging / Expired / FaultCancel
// Charging -> Completed / FaultFinish
// 终态 Completed / Cancelled / Expired 不再迁移
bool canApplyReservationEvent(ReservationStatus status, ReservationEvent event) {
    switch (event) {
        case ReservationEvent::Reserve:
            return false;  // 创建由仓储 INSERT，非迁移
        case ReservationEvent::CheckIn:
            return status == ReservationStatus::Pending;
        case ReservationEvent::StartCharging:
            return status == ReservationStatus::CheckedIn;
        case ReservationEvent::FinishAndSettle:
            return status == ReservationStatus::Charging;
        case ReservationEvent::Cancel:
            return status == ReservationStatus::Pending;
        case ReservationEvent::Expire:
            return status == ReservationStatus::Pending ||
                   status == ReservationStatus::CheckedIn;
        case ReservationEvent::FaultFinish:
            return status == ReservationStatus::Charging;
        case ReservationEvent::FaultCancel:
            return status == ReservationStatus::Pending ||
                   status == ReservationStatus::CheckedIn;
    }
    return false;
}

Result<ReservationStatus> applyReservationEvent(ReservationStatus status, ReservationEvent event) {
    if (!canApplyReservationEvent(status, event)) {
        return Result<ReservationStatus>::failure(
            ErrorCode::IllegalReservationState,
            "预约单当前为「" + std::string(displayName(status)) + "」，不允许该状态迁移");
    }
    ReservationStatus next = status;
    switch (event) {
        case ReservationEvent::CheckIn: next = ReservationStatus::CheckedIn; break;
        case ReservationEvent::StartCharging: next = ReservationStatus::Charging; break;
        case ReservationEvent::FinishAndSettle:
        case ReservationEvent::FaultFinish: next = ReservationStatus::Completed; break;
        case ReservationEvent::Cancel:
        case ReservationEvent::FaultCancel: next = ReservationStatus::Cancelled; break;
        case ReservationEvent::Expire: next = ReservationStatus::Expired; break;
        case ReservationEvent::Reserve: break;
    }
    return Result<ReservationStatus>::success(next);
}

bool isActiveReservation(ReservationStatus status) {
    return status == ReservationStatus::Pending ||
           status == ReservationStatus::CheckedIn ||
           status == ReservationStatus::Charging;
}

ExpireAction expireDecision(ReservationStatus status, std::int64_t endAt, std::int64_t now) {
    if (now < endAt) {
        return ExpireAction::None;
    }
    if (status == ReservationStatus::Pending) {
        return ExpireAction::ExpirePending;
    }
    if (status == ReservationStatus::CheckedIn) {
        return ExpireAction::ExpireCheckedInAndReleaseCharger;
    }
    // Charging 不自动结束；终态无动作。
    return ExpireAction::None;
}

// -------------------- 用例前置条件组合校验 --------------------

Error validateReserve(ChargerState chargerState, const TimeRange &range, std::int64_t now) {
    if (now < 0 || !range.valid()) {
        return Error::fail(ErrorCode::InvalidInput, "预约时间区间非法或业务时间非法");
    }
    if (chargerState == ChargerState::FaultMaintenance) {
        return Error::fail(ErrorCode::IllegalChargerState, "故障维修中的充电桩不接受预约");
    }
    return Error::success();
}

Error validateCheckIn(ChargerState chargerState, ReservationStatus status,
                      const TimeRange &range, std::int64_t now, int checkInLeadMinutes) {
    if (now < 0 || checkInLeadMinutes < 0 || !range.valid()) {
        return Error::fail(ErrorCode::InvalidInput, "签到输入参数非法");
    }
    if (status != ReservationStatus::Pending) {
        return Error::fail(ErrorCode::IllegalReservationState,
                           "只有待签到预约可以签到，当前为「" + std::string(displayName(status)) + "」");
    }
    if (chargerState != ChargerState::Idle) {
        return Error::fail(ErrorCode::IllegalChargerState,
                           "只有空闲充电桩可以签到，当前为「" + std::string(displayName(chargerState)) + "」");
    }
    const std::int64_t earliest = range.startAt - checkInLeadMinutes;
    if (now < earliest || now >= range.endAt) {
        return Error::fail(ErrorCode::OutsideCheckInWindow,
                           "不在签到时间窗内（允许提前 " + std::to_string(checkInLeadMinutes) +
                               " 分钟至预约结束前签到）");
    }
    return Error::success();
}

Error validateStartCharging(ChargerState chargerState, ReservationStatus status,
                            const TimeRange &range, std::int64_t now) {
    if (now < 0 || !range.valid()) {
        return Error::fail(ErrorCode::InvalidInput, "开始充电输入参数非法");
    }
    if (status != ReservationStatus::CheckedIn) {
        return Error::fail(ErrorCode::IllegalReservationState,
                           "只有已签到待充预约可以开始充电，当前为「" + std::string(displayName(status)) + "」");
    }
    if (chargerState != ChargerState::Reserved) {
        return Error::fail(ErrorCode::IllegalChargerState,
                           "充电桩须为「已预约」才能开始充电，当前为「" +
                               std::string(displayName(chargerState)) + "」");
    }
    if (now < range.startAt || now >= range.endAt) {
        return Error::fail(ErrorCode::OutsideChargingWindow,
                           "须在预约时段 [开始, 结束) 内开始充电");
    }
    return Error::success();
}

Error validateFinishAndSettle(ChargerState chargerState, ReservationStatus status,
                              std::int64_t chargingStartedAt, std::int64_t now) {
    if (now < 0 || chargingStartedAt < 0 || now <= chargingStartedAt) {
        return Error::fail(ErrorCode::InvalidInput,
                           "停充时刻必须晚于开始充电时刻（同一分钟不能开始又结束）");
    }
    if (status != ReservationStatus::Charging) {
        return Error::fail(ErrorCode::IllegalReservationState,
                           "只有充电中的预约可以结束并结算");
    }
    if (chargerState != ChargerState::Charging) {
        return Error::fail(ErrorCode::IllegalChargerState,
                           "充电桩须为「充电中」才能结束并结算");
    }
    return Error::success();
}

Error validateCancel(ReservationStatus status) {
    if (status != ReservationStatus::Pending) {
        return Error::fail(ErrorCode::IllegalReservationState,
                           "只有待签到（未签到）预约可以取消");
    }
    return Error::success();
}

Error validateReportFault(ChargerState chargerState,
                          const std::vector<WorkOrder> &openOrdersForCharger) {
    if (chargerState == ChargerState::FaultMaintenance) {
        return Error::fail(ErrorCode::IllegalChargerState, "该桩已在故障维修中");
    }
    if (!openOrdersForCharger.empty()) {
        return Error::fail(ErrorCode::DuplicateFault, "该桩已有未完成工单，不能重复报障");
    }
    return Error::success();
}

Error validateCompleteRepair(WorkOrderStatus orderStatus, bool isTopOfHeap,
                             ChargerState chargerState) {
    if (orderStatus != WorkOrderStatus::Open) {
        return Error::fail(ErrorCode::IllegalWorkOrderState, "该工单已完成，不能重复抢修");
    }
    if (!isTopOfHeap) {
        return Error::fail(ErrorCode::NotTopOfHeap, "只能完成当前堆顶的抢修工单");
    }
    if (chargerState != ChargerState::FaultMaintenance) {
        return Error::fail(ErrorCode::IllegalChargerState, "充电桩不处于故障维修态");
    }
    return Error::success();
}

Result<std::int64_t> computeEnergyWh(int ratedPowerW, std::int64_t chargingMinutes) {
    if (ratedPowerW < 0 || chargingMinutes < 0) {
        return Result<std::int64_t>::failure(ErrorCode::InvalidInput, "额定功率或充电分钟数不能为负");
    }
    std::int64_t product = 0;
    if (!checkedMul(ratedPowerW, chargingMinutes, product)) {
        return Result<std::int64_t>::failure(ErrorCode::Overflow, "电量计算溢出");
    }
    return Result<std::int64_t>::success(product / 60);
}

}  // namespace t06
