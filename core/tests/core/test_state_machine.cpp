#include "test_support.h"

#include <limits>
#include <vector>

#include "core/core.h"

namespace t06 {
namespace test {

void runStateMachineTests() {
    runner().section("充电桩状态机显式迁移表");
    CHECK(canApplyChargerEvent(ChargerState::Idle, ChargerEvent::CheckIn));
    CHECK((*applyChargerEvent(ChargerState::Idle, ChargerEvent::CheckIn)) == ChargerState::Reserved);
    CHECK(canApplyChargerEvent(ChargerState::Reserved, ChargerEvent::StartCharging));
    CHECK((*applyChargerEvent(ChargerState::Reserved, ChargerEvent::StartCharging)) ==
          ChargerState::Charging);
    CHECK(canApplyChargerEvent(ChargerState::Charging, ChargerEvent::FinishAndSettle));
    CHECK((*applyChargerEvent(ChargerState::Charging, ChargerEvent::FinishAndSettle)) ==
          ChargerState::Idle);
    CHECK((*applyChargerEvent(ChargerState::Idle, ChargerEvent::ReportFault)) ==
          ChargerState::FaultMaintenance);
    CHECK((*applyChargerEvent(ChargerState::Reserved, ChargerEvent::ReportFault)) ==
          ChargerState::FaultMaintenance);
    CHECK((*applyChargerEvent(ChargerState::Charging, ChargerEvent::ReportFault)) ==
          ChargerState::FaultMaintenance);
    CHECK((*applyChargerEvent(ChargerState::FaultMaintenance, ChargerEvent::CompleteRepair)) ==
          ChargerState::Idle);

    // 非法迁移一律拒绝，不改状态
    CHECK(!canApplyChargerEvent(ChargerState::Idle, ChargerEvent::StartCharging));
    CHECK(!canApplyChargerEvent(ChargerState::Idle, ChargerEvent::FinishAndSettle));
    CHECK(!canApplyChargerEvent(ChargerState::Reserved, ChargerEvent::CheckIn));
    CHECK(!canApplyChargerEvent(ChargerState::Reserved, ChargerEvent::FinishAndSettle));
    CHECK(!canApplyChargerEvent(ChargerState::Charging, ChargerEvent::CheckIn));
    CHECK(!canApplyChargerEvent(ChargerState::Charging, ChargerEvent::CompleteRepair));
    CHECK(!canApplyChargerEvent(ChargerState::FaultMaintenance, ChargerEvent::CheckIn));
    CHECK(!canApplyChargerEvent(ChargerState::FaultMaintenance, ChargerEvent::ReportFault));
    CHECK(applyChargerEvent(ChargerState::Idle, ChargerEvent::StartCharging).error ==
          ErrorCode::IllegalChargerState);

    runner().section("预约状态机显式迁移表");
    CHECK((*applyReservationEvent(ReservationStatus::Pending, ReservationEvent::CheckIn)) ==
          ReservationStatus::CheckedIn);
    CHECK((*applyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::StartCharging)) ==
          ReservationStatus::Charging);
    CHECK((*applyReservationEvent(ReservationStatus::Charging,
                                  ReservationEvent::FinishAndSettle)) ==
          ReservationStatus::Completed);
    CHECK((*applyReservationEvent(ReservationStatus::Charging, ReservationEvent::FaultFinish)) ==
          ReservationStatus::Completed);
    CHECK((*applyReservationEvent(ReservationStatus::Pending, ReservationEvent::Cancel)) ==
          ReservationStatus::Cancelled);
    CHECK((*applyReservationEvent(ReservationStatus::Pending, ReservationEvent::Expire)) ==
          ReservationStatus::Expired);
    CHECK((*applyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::Expire)) ==
          ReservationStatus::Expired);
    CHECK((*applyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::FaultCancel)) ==
          ReservationStatus::Cancelled);

    CHECK(!canApplyReservationEvent(ReservationStatus::Pending, ReservationEvent::StartCharging));
    CHECK(!canApplyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::Cancel));
    CHECK(!canApplyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::FinishAndSettle));
    CHECK(!canApplyReservationEvent(ReservationStatus::Completed, ReservationEvent::Cancel));
    CHECK(!canApplyReservationEvent(ReservationStatus::Cancelled, ReservationEvent::Expire));
    CHECK(!canApplyReservationEvent(ReservationStatus::Expired, ReservationEvent::CheckIn));
    CHECK(applyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::Cancel).error ==
          ErrorCode::IllegalReservationState);

    CHECK(isActiveReservation(ReservationStatus::Pending));
    CHECK(isActiveReservation(ReservationStatus::CheckedIn));
    CHECK(isActiveReservation(ReservationStatus::Charging));
    CHECK(!isActiveReservation(ReservationStatus::Completed));
    CHECK(!isActiveReservation(ReservationStatus::Cancelled));
    CHECK(!isActiveReservation(ReservationStatus::Expired));

    runner().section("惰性过期回收判定 expireDecision");
    CHECK(expireDecision(ReservationStatus::Pending, 1000, 999) == ExpireAction::None);
    CHECK(expireDecision(ReservationStatus::Pending, 1000, 1000) == ExpireAction::ExpirePending);
    CHECK(expireDecision(ReservationStatus::Pending, 1000, 1001) == ExpireAction::ExpirePending);
    CHECK(expireDecision(ReservationStatus::CheckedIn, 1000, 999) == ExpireAction::None);
    CHECK(expireDecision(ReservationStatus::CheckedIn, 1000, 1000) ==
          ExpireAction::ExpireCheckedInAndReleaseCharger);
    CHECK(expireDecision(ReservationStatus::Charging, 1000, 5000) == ExpireAction::None);
    CHECK(expireDecision(ReservationStatus::Completed, 1000, 5000) == ExpireAction::None);

    runner().section("预约入口前置校验");
    const TimeRange range{1000, 1060};
    // reserve：维修桩拒绝；未来预约不改桩状态
    CHECK(validateReserve(ChargerState::Idle, range, 900).ok());
    CHECK(validateReserve(ChargerState::Charging, range, 1000).ok());
    CHECK(validateReserve(ChargerState::FaultMaintenance, range, 900).error ==
          ErrorCode::IllegalChargerState);
    CHECK(validateReserve(ChargerState::Idle, TimeRange{1060, 1060}, 900).error ==
          ErrorCode::InvalidInput);

    // checkIn：提前 15 分钟到结束前；只有 Idle + Pending
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, range, 985, 15).ok());
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, range, 1000, 15).ok());
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, range, 1059, 15).ok());
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, range, 984, 15).error ==
          ErrorCode::OutsideCheckInWindow);
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, range, 1060, 15).error ==
          ErrorCode::OutsideCheckInWindow);
    CHECK(validateCheckIn(ChargerState::Reserved, ReservationStatus::Pending, range, 1000, 15)
              .error == ErrorCode::IllegalChargerState);
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::CheckedIn, range, 1000, 15)
              .error == ErrorCode::IllegalReservationState);

    // startCharging：CheckedIn + Reserved + [startAt, endAt)
    CHECK(validateStartCharging(ChargerState::Reserved, ReservationStatus::CheckedIn, range, 1000)
              .ok());
    CHECK(validateStartCharging(ChargerState::Reserved, ReservationStatus::CheckedIn, range, 1059)
              .ok());
    CHECK(validateStartCharging(ChargerState::Reserved, ReservationStatus::CheckedIn, range, 999)
              .error == ErrorCode::OutsideChargingWindow);
    CHECK(validateStartCharging(ChargerState::Reserved, ReservationStatus::CheckedIn, range, 1060)
              .error == ErrorCode::OutsideChargingWindow);
    CHECK(validateStartCharging(ChargerState::Idle, ReservationStatus::CheckedIn, range, 1000)
              .error == ErrorCode::IllegalChargerState);
    CHECK(validateStartCharging(ChargerState::Reserved, ReservationStatus::Pending, range, 1000)
              .error == ErrorCode::IllegalReservationState);

    // finishAndSettle：须 now > chargingStartedAt，与 buildEnergySlices 的 start < finish 一致
    CHECK(validateFinishAndSettle(ChargerState::Charging, ReservationStatus::Charging, 1000, 1020)
              .ok());
    CHECK(validateFinishAndSettle(ChargerState::Charging, ReservationStatus::Charging, 1000, 1001)
              .ok());
    // 同一分钟开始又结束：状态校验即拒绝，不进入 buildEnergySlices 的 0 分钟切片
    CHECK(validateFinishAndSettle(ChargerState::Charging, ReservationStatus::Charging, 1000, 1000)
              .error == ErrorCode::InvalidInput);
    CHECK(validateFinishAndSettle(ChargerState::Charging, ReservationStatus::Charging, 1000, 999)
              .error == ErrorCode::InvalidInput);
    CHECK(validateFinishAndSettle(ChargerState::Idle, ReservationStatus::Charging, 1000, 1020)
              .error == ErrorCode::IllegalChargerState);
    CHECK(validateFinishAndSettle(ChargerState::Charging, ReservationStatus::CheckedIn, 1000, 1020)
              .error == ErrorCode::IllegalReservationState);

    // cancel：仅 Pending
    CHECK(validateCancel(ReservationStatus::Pending).ok());
    CHECK(validateCancel(ReservationStatus::CheckedIn).error ==
          ErrorCode::IllegalReservationState);
    CHECK(validateCancel(ReservationStatus::Charging).error ==
          ErrorCode::IllegalReservationState);

    // reportFault / completeRepair
    WorkOrder openOrder;
    openOrder.id = 1;
    openOrder.status = WorkOrderStatus::Open;
    CHECK(validateReportFault(ChargerState::Idle, {}).ok());
    CHECK(validateReportFault(ChargerState::Charging, {}).ok());
    CHECK(validateReportFault(ChargerState::Idle, {openOrder}).error ==
          ErrorCode::DuplicateFault);
    CHECK(validateReportFault(ChargerState::FaultMaintenance, {}).error ==
          ErrorCode::IllegalChargerState);
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, true, ChargerState::FaultMaintenance).ok());
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, false, ChargerState::FaultMaintenance)
              .error == ErrorCode::NotTopOfHeap);
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, true, ChargerState::Idle).error ==
          ErrorCode::IllegalChargerState);
    CHECK(validateCompleteRepair(WorkOrderStatus::Done, true, ChargerState::FaultMaintenance)
              .error == ErrorCode::IllegalWorkOrderState);

    runner().section("恒定功率整数电量 computeEnergyWh");
    Result<std::int64_t> wh = computeEnergyWh(120000, 10);
    CHECK(wh.ok() && *wh == 20000);  // 120kW * 10min = 20kWh = 20000Wh
    wh = computeEnergyWh(7000, 1);
    CHECK(wh.ok() && *wh == 116);  // 7000*1/60 向下取整
    CHECK(computeEnergyWh(7000, 0).ok() && *computeEnergyWh(7000, 0) == 0);
    CHECK(computeEnergyWh(-1, 10).error == ErrorCode::InvalidInput);
    CHECK(computeEnergyWh(std::numeric_limits<int>::max(),
                          std::numeric_limits<std::int64_t>::max() / 2)
              .error == ErrorCode::Overflow);

    runner().section("D2 不变式：仅 Idle 可签到");
    const TimeRange inWindow{1000, 1060};
    const ChargerState allChargerStates[] = {
        ChargerState::Idle, ChargerState::Reserved,
        ChargerState::Charging, ChargerState::FaultMaintenance};
    for (ChargerState state : allChargerStates) {
        const Error e = validateCheckIn(state, ReservationStatus::Pending, inWindow, 1000, 15);
        if (state == ChargerState::Idle) {
            CHECK(e.ok());
        } else {
            CHECK(e.error == ErrorCode::IllegalChargerState);
        }
        // 桩状态机同样只有 Idle + CheckIn 一条路径可进入 Reserved
        const Result<ChargerState> next = applyChargerEvent(state, ChargerEvent::CheckIn);
        if (state == ChargerState::Idle) {
            CHECK(next.ok() && *next == ChargerState::Reserved);
        } else {
            CHECK(next.error == ErrorCode::IllegalChargerState);
        }
    }

    runner().section("D2 不变式：未来预约不改桩状态");
    ChargerRecord idleRecord{1, "HW-F01", "京沪高速服务区", SiteType::Highway,
                             ChargerKind::Fast, 120000, ChargerState::Idle};
    Result<std::unique_ptr<Charger>> idleCharger = makeCharger(idleRecord);
    CHECK(idleCharger.ok());
    if (idleCharger.ok()) {
        const TimeRange future{2000, 2060};
        // 预约入口只做合法性校验，不产生副作用；未来预约不把桩改成 Reserved
        CHECK(validateReserve((*idleCharger)->state(), future, 1000).ok());
        CHECK((*idleCharger)->state() == ChargerState::Idle);
        // 已预约/充电中的桩仍可被查询式校验，但同样不改状态
        CHECK(validateReserve(ChargerState::Reserved, future, 1000).ok());
        CHECK(validateReserve(ChargerState::Charging, future, 1000).ok());
        CHECK((*idleCharger)->state() == ChargerState::Idle);
    }
    // 创建预约不是状态迁移（由仓储 INSERT），任何状态都不能用 Reserve 事件“改状态”
    const ReservationStatus allReservationStates[] = {
        ReservationStatus::Pending, ReservationStatus::CheckedIn,
        ReservationStatus::Charging, ReservationStatus::Completed,
        ReservationStatus::Cancelled, ReservationStatus::Expired};
    for (ReservationStatus status : allReservationStates) {
        CHECK(!canApplyReservationEvent(status, ReservationEvent::Reserve));
        CHECK(applyReservationEvent(status, ReservationEvent::Reserve).error ==
              ErrorCode::IllegalReservationState);
    }
    // 穷举全部（桩状态 × 事件）：产出 Reserved 的唯一组合是 Idle + CheckIn
    const ChargerEvent allChargerEvents[] = {
        ChargerEvent::CheckIn, ChargerEvent::StartCharging,
        ChargerEvent::FinishAndSettle, ChargerEvent::ReportFault,
        ChargerEvent::CompleteRepair};
    for (ChargerState state : allChargerStates) {
        for (ChargerEvent event : allChargerEvents) {
            const Result<ChargerState> next = applyChargerEvent(state, event);
            if (next.ok() && *next == ChargerState::Reserved) {
                CHECK(state == ChargerState::Idle && event == ChargerEvent::CheckIn);
            }
        }
    }

    runner().section("D2 不变式：维修桩回空闲只走工单");
    for (ChargerEvent event : allChargerEvents) {
        const Result<ChargerState> next =
            applyChargerEvent(ChargerState::FaultMaintenance, event);
        if (event == ChargerEvent::CompleteRepair) {
            CHECK(next.ok() && *next == ChargerState::Idle);
        } else {
            CHECK(next.error == ErrorCode::IllegalChargerState);
        }
    }
    // 仅 FaultMaintenance + CompleteRepair 能回到 Idle 于维修路径；且须工单 Open + 堆顶
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, true,
                                 ChargerState::FaultMaintenance)
              .ok());
    CHECK(validateCompleteRepair(WorkOrderStatus::Done, true,
                                 ChargerState::FaultMaintenance)
              .error == ErrorCode::IllegalWorkOrderState);
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, false,
                                 ChargerState::FaultMaintenance)
              .error == ErrorCode::NotTopOfHeap);
    CHECK(validateCompleteRepair(WorkOrderStatus::Open, true, ChargerState::Idle)
              .error == ErrorCode::IllegalChargerState);

    runner().section("D2 不变式：无权改状态不产生副作用");
    if (idleCharger.ok()) {
        const ChargerState before = (*idleCharger)->state();
        const Result<ChargerState> denied =
            applyChargerEvent((*idleCharger)->state(), ChargerEvent::StartCharging);
        CHECK(denied.error == ErrorCode::IllegalChargerState);
        CHECK(!denied.value.has_value());
        CHECK(!denied.message.empty());
        // 校验失败不调用 setState，桩状态保持原值
        if (denied.ok()) (*idleCharger)->setState(*denied);
        CHECK((*idleCharger)->state() == before);
        CHECK((*idleCharger)->state() == ChargerState::Idle);
    }
    // 预约状态迁移失败同样返回错误且不带新状态
    const Result<ReservationStatus> deniedReservation =
        applyReservationEvent(ReservationStatus::CheckedIn, ReservationEvent::Cancel);
    CHECK(deniedReservation.error == ErrorCode::IllegalReservationState);
    CHECK(!deniedReservation.value.has_value());
    CHECK(validateCancel(ReservationStatus::CheckedIn).error ==
          ErrorCode::IllegalReservationState);
    // 签到被拒（非 Idle 桩 / 不在窗口）时，前置校验返回错误，不产生新状态
    CHECK(validateCheckIn(ChargerState::Reserved, ReservationStatus::Pending, inWindow, 1000, 15)
              .error == ErrorCode::IllegalChargerState);
    CHECK(validateCheckIn(ChargerState::Idle, ReservationStatus::Pending, inWindow, 900, 15)
              .error == ErrorCode::OutsideCheckInWindow);
}

}  // namespace test
}  // namespace t06
