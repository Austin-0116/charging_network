#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "types.h"

namespace charging::data {

// B 线数据访问边界：一个 IUnitOfWork 代表一个数据库连接（InMemory 代表一份内存库）。
// 业务写用例必须按约定顺序使用：
//   beginTransaction → lockChargerForUpdate → expireOverdueForCharger
//   → listActiveReservationsForChargerForUpdate → insertReservation → commitTransaction
// 任一步失败或抛异常都必须 rollbackTransaction。事务边界由 ChargingService 的作用域守卫负责。
//
// 查询方法不隐式修改数据；写方法不自行提交。错误码沿用 core::ErrorCode，
// 仅数据访问/连接问题由实现返回 DatabaseFailure；成功时 message 为空。
class IUnitOfWork {
public:
    virtual ~IUnitOfWork() = default;

    // 按 id 升序返回；siteType / state 为 nullopt 表示不过滤。
    virtual t06::Result<std::vector<t06::ChargerRecord>> listChargers(
        std::optional<t06::SiteType> siteType = std::nullopt,
        std::optional<t06::ChargerState> state = std::nullopt) = 0;

    // 可按桩/车牌/状态过滤；结果按 chargerId 升序、同桩 startAt 升序、id 升序。
    // plate 为精确匹配（service 在写入前会去除首尾空白）。
    virtual t06::Result<std::vector<t06::ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId = std::nullopt,
        std::optional<std::string> plate = std::nullopt,
        std::optional<t06::ReservationStatus> status = std::nullopt) = 0;

    virtual t06::Result<void> beginTransaction() = 0;
    virtual t06::Result<void> commitTransaction() = 0;
    // 无活动事务时是安全 no-op；析构路径可调用。
    virtual void rollbackTransaction() noexcept = 0;

    // 以下方法只允许在活动事务内调用，否则返回 DatabaseFailure。
    // MySQL 实现使用 SELECT … FOR UPDATE；InMemory 使用事务快照模拟。
    virtual t06::Result<t06::ChargerRecord> lockChargerForUpdate(std::int64_t chargerId) = 0;

    // 在已锁桩的事务内惰性回收该桩过期预约，返回更新后的桩记录：
    // Pending 且 endAt <= now → Expired；CheckedIn 且 endAt <= now → Expired，
    // 若紧随其后该桩不再有 CheckedIn，把 Reserved 桩释放为 Idle（仅当它是 Reserved）。
    virtual t06::Result<t06::ChargerRecord> expireOverdueForCharger(
        std::int64_t chargerId, std::int64_t now) = 0;

    // 当前读/锁定的同桩活跃预约（Pending / CheckedIn / Charging），按 startAt、id 升序。
    virtual t06::Result<std::vector<t06::ReservationRecord>>
    listActiveReservationsForChargerForUpdate(std::int64_t chargerId) = 0;

    // record.id 被忽略，由实现返回新分配的 id（MySQL AUTO_INCREMENT；InMemory 递增）。
    // record.status / bufferMinutes / createdAt 按调用方给的值写入，不做默认化。
    virtual t06::Result<std::int64_t> insertReservation(const t06::ReservationRecord &record) = 0;

    // D3：按 id 获取预约（不存在返回 ReservationNotFound）。只读，不隐式回收。
    virtual t06::Result<t06::ReservationRecord> getReservation(std::int64_t reservationId) = 0;

    // 以下写方法只允许在活动事务内调用，否则返回 DatabaseFailure。
    // 修改预约的整账字段（状态/签到/充电开始/结算金额/快照等）；id 不存在返回 ReservationNotFound。
    virtual t06::Result<void> updateReservation(const t06::ReservationRecord &record) = 0;
    // 只改充电桩状态，不改其他字段。
    virtual t06::Result<void> updateChargerState(std::int64_t chargerId, t06::ChargerState state) = 0;
    // 为一张预约一次写入固定三条费用行（line_no 1/2/3）；失败返回 DatabaseFailure。
    virtual t06::Result<void> insertFeeLines(std::int64_t reservationId,
                                             const std::vector<t06::FeeLine> &lines) = 0;
    // 读取费用行，按 line_no 升序；可只读调用。
    virtual t06::Result<std::vector<t06::FeeLine>> listFeeLines(std::int64_t reservationId) = 0;
    // 读取全部工单，按 priority DESC、reportedAt ASC、id ASC 排序；可只读调用。
    virtual t06::Result<std::vector<t06::WorkOrder>> listWorkOrders() = 0;
};

} // namespace charging::data
