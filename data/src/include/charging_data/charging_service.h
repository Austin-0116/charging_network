#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "active_index.h"
#include "types.h"

namespace charging::data {

class IUnitOfWork;

// D2/D3 数据层对 UI 的唯一业务入口：查询、预约与充电全链路事务脚本。
// - 不依赖 Qt Widgets；所有失败都用 Result 的 ErrorCode + 中文 message。
// - 不自己读系统时间：now 一律由调用方显式传入（epoch 分钟）。
// - reserve 在一个事务中按序：锁 charger 行 → 回收该桩过期预约 → 当前读活跃预约
//   → validateReserve → 含缓冲冲突检测（旧单 buffer 快照 + 新单配置 buffer）
//   → INSERT Pending → COMMIT；任何失败/异常由作用域守卫 ROLLBACK，桩状态保持不变。
// - listChargers 的过滤参数为 nullopt 表示不过滤，结果按 id 升序。
// - listReservations 可按 chargerId / plate（精确匹配）/ status 过滤，
//   按 chargerId、startAt、id 升序返回全部状态（过期回收是写用例的职责，不是查询的副作用）。
class ChargingService final {
public:
    // unitOfWork 的生命周期由调用方保证长于本对象；config 为严格校验后的费率配置。
    ChargingService(IUnitOfWork &unitOfWork, t06::TariffConfig config);

    t06::Result<std::vector<t06::ChargerRecord>> listChargers(
        std::optional<t06::SiteType> siteType = std::nullopt,
        std::optional<t06::ChargerState> state = std::nullopt);

    t06::Result<std::vector<t06::ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId = std::nullopt,
        std::optional<std::string> plate = std::nullopt,
        std::optional<t06::ReservationStatus> status = std::nullopt);

    // 成功：返回新预约 id，status=Pending，createdAt=now，
    // bufferMinutes=config.defaultBufferMinutes（创建时快照），不修改 charger.state。
    // 失败：InvalidInput / ChargerNotFound / IllegalChargerState / Conflict / DatabaseFailure。
    // Conflict 时 conflictReservationId 必有值。
    t06::Result<std::int64_t> reserve(std::int64_t chargerId, std::string plate,
                                      std::int64_t startAt, std::int64_t endAt, std::int64_t now);

    // D3 充电主流程：每个写用例先在事务内锁桩、回收过期、重读预约并校验，
    // 再写预约与桩状态/费用行；任一步失败全部回滚。所有时间均为调用方显式传入的 epoch 分钟。
    // checkIn: Pending + Idle + 签到窗 -> CheckedIn + Reserved。成功 Result<void>。
    t06::Result<void> checkIn(std::int64_t reservationId, std::int64_t now);
    // startCharging: CheckedIn + Reserved + 预约时段内 -> Charging + Charging，并记开始时刻。
    t06::Result<void> startCharging(std::int64_t reservationId, std::int64_t now);
    // finishAndSettle: Charging + Charging + now>chargingStartedAt -> 计费、三行费用与快照、
    // Completed + Idle 同事务；返回 core 计算并已落库的 Bill。失败回滚。
    t06::Result<t06::Bill> finishAndSettle(std::int64_t reservationId, std::int64_t now);
    // cancel: 回收后仅 Pending 可取消 -> Cancelled + UserCancel；不收费、不改桩状态。
    t06::Result<void> cancel(std::int64_t reservationId, std::int64_t now);
    // getBill: 读取已落库的三行费用与结算快照；未结算或不存在返回错误码与中文 message。
    t06::Result<t06::Bill> getBill(std::int64_t reservationId);
    // expireOverdue: 对全部桩锁内回收过期 Pending/CheckedIn 并提交；Charging 不自动结束。
    t06::Result<void> expireOverdue(std::int64_t now);
    // 工单列表只读查询，按 priority DESC、reportedAt ASC、id ASC 排序。
    t06::Result<std::vector<t06::WorkOrder>> listWorkOrders();

    // 从数据库重新清空并构建 D3 的活跃预约索引和 Open 工单最大堆。
    // 构造函数会尝试一次；数据库是唯一真相，失败时索引清空但不影响读写事务的数据库校验。
    t06::Result<void> rebuildIndexes();
    const t06::ActiveReservationIndex &activeReservationIndex() const { return activeIndex_; }
    const t06::WorkOrderMaxHeap &workOrderHeap() const { return workOrderHeap_; }

    const t06::TariffConfig &tariffConfig() const { return config_; }

private:
    void rebuildIndexesAfterCommit() noexcept;

    IUnitOfWork &unitOfWork_;
    t06::TariffConfig config_;
    t06::ActiveReservationIndex activeIndex_;
    t06::WorkOrderMaxHeap workOrderHeap_;
};

} // namespace charging::data
