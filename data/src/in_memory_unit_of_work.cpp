#include "charging_data/in_memory_unit_of_work.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <utility>

#include "conflict.h"
#include "state_machine.h"

namespace charging::data {
namespace {

using t06::ChargerKind;
using t06::ChargerRecord;
using t06::ChargerState;
using t06::CloseReason;
using t06::ErrorCode;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::SiteType;

std::string chargerNotFoundMessage(std::int64_t chargerId)
{
    return "充电桩不存在：#" + std::to_string(chargerId);
}

} // namespace

std::vector<ChargerRecord> makeSeedChargerRecords()
{
    // 顺序与 data/sql/seed.sql 一致：4 个高速桩后 4 个城区桩。
    return {
        ChargerRecord{1, "GF-F01", "沪宁高速阳澄湖服务区", SiteType::Highway, ChargerKind::Fast, 120000, ChargerState::Idle},
        ChargerRecord{2, "GF-F02", "沪宁高速阳澄湖服务区", SiteType::Highway, ChargerKind::Fast, 120000, ChargerState::Idle},
        ChargerRecord{3, "GF-S01", "沪宁高速阳澄湖服务区", SiteType::Highway, ChargerKind::Slow, 7000, ChargerState::Idle},
        ChargerRecord{4, "GF-S02", "沪宁高速阳澄湖服务区", SiteType::Highway, ChargerKind::Slow, 11000, ChargerState::Idle},
        ChargerRecord{5, "CU-F01", "城区科技园充电站", SiteType::Urban, ChargerKind::Fast, 180000, ChargerState::Idle},
        ChargerRecord{6, "CU-F02", "城区科技园充电站", SiteType::Urban, ChargerKind::Fast, 120000, ChargerState::Idle},
        ChargerRecord{7, "CU-S01", "城区科技园充电站", SiteType::Urban, ChargerKind::Slow, 7000, ChargerState::Idle},
        ChargerRecord{8, "CU-S02", "城区科技园充电站", SiteType::Urban, ChargerKind::Slow, 11000, ChargerState::Idle},
    };
}

InMemoryUnitOfWork::InMemoryUnitOfWork()
    : InMemoryUnitOfWork(makeSeedChargerRecords())
{
}

InMemoryUnitOfWork::InMemoryUnitOfWork(std::vector<ChargerRecord> chargers,
                                       std::vector<ReservationRecord> reservations,
                                       std::vector<t06::WorkOrder> workOrders)
    : chargers_(std::move(chargers)), reservations_(std::move(reservations)),
      workOrders_(std::move(workOrders))
{
    std::int64_t largest = 0;
    for (const ReservationRecord &reservation : reservations_) {
        largest = std::max(largest, reservation.id);
    }
    if (largest >= std::numeric_limits<std::int64_t>::max()) {
        nextReservationId_ = 0; // 现有 id 已耗尽，后续 insert 返回 Overflow
    } else {
        nextReservationId_ = largest + 1;
    }
}

std::size_t InMemoryUnitOfWork::findChargerIndex(std::int64_t chargerId) const
{
    for (std::size_t i = 0; i < chargers_.size(); ++i) {
        if (chargers_[i].id == chargerId) {
            return i;
        }
    }
    return chargers_.size();
}

Result<std::vector<ChargerRecord>> InMemoryUnitOfWork::listChargers(
    std::optional<SiteType> siteType, std::optional<ChargerState> state)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ChargerRecord> rows;
    for (const ChargerRecord &charger : chargers_) {
        if (siteType.has_value() && charger.siteType != *siteType) {
            continue;
        }
        if (state.has_value() && charger.state != *state) {
            continue;
        }
        rows.push_back(charger);
    }
    std::sort(rows.begin(), rows.end(), [](const ChargerRecord &left, const ChargerRecord &right) {
        return left.id < right.id;
    });
    return Result<std::vector<ChargerRecord>>::success(std::move(rows));
}

Result<std::vector<ReservationRecord>> InMemoryUnitOfWork::listReservations(
    std::optional<std::int64_t> chargerId, std::optional<std::string> plate,
    std::optional<ReservationStatus> status)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ReservationRecord> rows;
    for (const ReservationRecord &reservation : reservations_) {
        if (chargerId.has_value() && reservation.chargerId != *chargerId) {
            continue;
        }
        if (plate.has_value() && reservation.plate != *plate) {
            continue;
        }
        if (status.has_value() && reservation.status != *status) {
            continue;
        }
        rows.push_back(reservation);
    }
    std::sort(rows.begin(), rows.end(), [](const ReservationRecord &left, const ReservationRecord &right) {
        if (left.chargerId != right.chargerId) {
            return left.chargerId < right.chargerId;
        }
        if (left.startAt != right.startAt) {
            return left.startAt < right.startAt;
        }
        return left.id < right.id;
    });
    return Result<std::vector<ReservationRecord>>::success(std::move(rows));
}

Result<void> InMemoryUnitOfWork::beginTransaction()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (inTransaction_) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "InMemory 事务已处于活动状态");
    }
    snapshot_ = Snapshot{chargers_, reservations_, feeLines_, workOrders_, nextReservationId_};
    inTransaction_ = true;
    return Result<void>::success();
}

Result<void> InMemoryUnitOfWork::commitTransaction()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "InMemory 没有可提交的事务");
    }
    snapshot_.reset();
    inTransaction_ = false;
    return Result<void>::success();
}

void InMemoryUnitOfWork::rollbackTransaction() noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return;
    }
    if (snapshot_.has_value()) {
        chargers_ = std::move(snapshot_->chargers);
        reservations_ = std::move(snapshot_->reservations);
        feeLines_ = std::move(snapshot_->feeLines);
        workOrders_ = std::move(snapshot_->workOrders);
        nextReservationId_ = snapshot_->nextReservationId;
    }
    snapshot_.reset();
    inTransaction_ = false;
}

Result<ChargerRecord> InMemoryUnitOfWork::lockChargerForUpdate(std::int64_t chargerId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<ChargerRecord>::failure(ErrorCode::DatabaseFailure, "锁桩必须在活动事务内调用");
    }
    const std::size_t index = findChargerIndex(chargerId);
    if (index == chargers_.size()) {
        return Result<ChargerRecord>::failure(ErrorCode::ChargerNotFound, chargerNotFoundMessage(chargerId));
    }
    return Result<ChargerRecord>::success(chargers_[index]);
}

Result<ChargerRecord> InMemoryUnitOfWork::expireOverdueForCharger(
    std::int64_t chargerId, std::int64_t now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<ChargerRecord>::failure(ErrorCode::DatabaseFailure, "过期回收必须在活动事务内调用");
    }
    if (now < 0) {
        return Result<ChargerRecord>::failure(ErrorCode::InvalidInput, "业务时间 now 不能为负。");
    }
    const std::size_t index = findChargerIndex(chargerId);
    if (index == chargers_.size()) {
        return Result<ChargerRecord>::failure(ErrorCode::ChargerNotFound, chargerNotFoundMessage(chargerId));
    }

    ChargerRecord charger = chargers_[index];
    bool expiredCheckedIn = false;
    for (ReservationRecord &reservation : reservations_) {
        if (reservation.chargerId != chargerId) {
            continue;
        }
        const t06::ExpireAction action = t06::expireDecision(
            reservation.status, reservation.endAt, now);
        if (action == t06::ExpireAction::None) {
            continue;
        }
        if (action == t06::ExpireAction::ExpireCheckedInAndReleaseCharger) {
            expiredCheckedIn = true;
        }
        reservation.status = ReservationStatus::Expired;
        reservation.closedAt = now;
        reservation.closeReason = CloseReason::Expired;
    }

    if (expiredCheckedIn && charger.state == ChargerState::Reserved) {
        bool stillCheckedIn = false;
        for (const ReservationRecord &reservation : reservations_) {
            if (reservation.chargerId == chargerId
                && reservation.status == ReservationStatus::CheckedIn) {
                stillCheckedIn = true;
                break;
            }
        }
        if (!stillCheckedIn) {
            charger.state = ChargerState::Idle;
        }
    }
    chargers_[index] = charger;
    return Result<ChargerRecord>::success(charger);
}

Result<std::vector<ReservationRecord>> InMemoryUnitOfWork::listActiveReservationsForChargerForUpdate(
    std::int64_t chargerId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<std::vector<ReservationRecord>>::failure(
            ErrorCode::DatabaseFailure, "当前读活跃预约必须在活动事务内调用");
    }
    std::vector<ReservationRecord> rows;
    for (const ReservationRecord &reservation : reservations_) {
        if (reservation.chargerId == chargerId && t06::isActiveReservation(reservation.status)) {
            rows.push_back(reservation);
        }
    }
    std::sort(rows.begin(), rows.end(), [](const ReservationRecord &left, const ReservationRecord &right) {
        if (left.startAt != right.startAt) {
            return left.startAt < right.startAt;
        }
        return left.id < right.id;
    });
    return Result<std::vector<ReservationRecord>>::success(std::move(rows));
}

Result<std::int64_t> InMemoryUnitOfWork::insertReservation(const ReservationRecord &record)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<std::int64_t>::failure(ErrorCode::DatabaseFailure, "插入预约必须在活动事务内调用");
    }
    if (findChargerIndex(record.chargerId) == chargers_.size()) {
        return Result<std::int64_t>::failure(ErrorCode::ChargerNotFound,
                                             chargerNotFoundMessage(record.chargerId));
    }
    if (nextReservationId_ <= 0) {
        return Result<std::int64_t>::failure(ErrorCode::Overflow, "预约 id 已耗尽");
    }
    ReservationRecord stored = record;
    stored.id = nextReservationId_;
    const Result<void> validation = t06::validateReservationRecord(stored);
    if (!validation.ok()) {
        return Result<std::int64_t>::failure(validation.error, validation.message);
    }
    reservations_.push_back(stored);
    if (nextReservationId_ == std::numeric_limits<std::int64_t>::max()) {
        nextReservationId_ = 0;
    } else {
        ++nextReservationId_;
    }
    return Result<std::int64_t>::success(stored.id);
}

Result<ReservationRecord> InMemoryUnitOfWork::getReservation(std::int64_t reservationId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const ReservationRecord &reservation : reservations_) {
        if (reservation.id == reservationId) {
            return Result<ReservationRecord>::success(reservation);
        }
    }
    return Result<ReservationRecord>::failure(
        ErrorCode::ReservationNotFound, "预约单不存在：#" + std::to_string(reservationId));
}

Result<void> InMemoryUnitOfWork::updateReservation(const ReservationRecord &record)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "更新预约必须在活动事务内调用");
    }
    const Result<void> validation = t06::validateReservationRecord(record);
    if (!validation.ok()) return validation;
    for (ReservationRecord &reservation : reservations_) {
        if (reservation.id == record.id) {
            reservation = record;
            return Result<void>::success();
        }
    }
    return Result<void>::failure(
        ErrorCode::ReservationNotFound, "预约单不存在：#" + std::to_string(record.id));
}

Result<void> InMemoryUnitOfWork::updateChargerState(std::int64_t chargerId, ChargerState state)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "更新充电桩必须在活动事务内调用");
    }
    const std::size_t index = findChargerIndex(chargerId);
    if (index == chargers_.size()) {
        return Result<void>::failure(ErrorCode::ChargerNotFound, chargerNotFoundMessage(chargerId));
    }
    chargers_[index].state = state;
    return Result<void>::success();
}

Result<void> InMemoryUnitOfWork::insertFeeLines(std::int64_t reservationId,
                                                 const std::vector<t06::FeeLine> &lines)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inTransaction_) {
        return Result<void>::failure(ErrorCode::DatabaseFailure, "写入账单明细必须在活动事务内调用");
    }
    bool reservationExists = false;
    for (const ReservationRecord &reservation : reservations_) {
        if (reservation.id == reservationId) { reservationExists = true; break; }
    }
    if (!reservationExists) {
        return Result<void>::failure(
            ErrorCode::ReservationNotFound, "预约单不存在：#" + std::to_string(reservationId));
    }
    if (lines.size() != 3) {
        return Result<void>::failure(ErrorCode::DatabaseFailure,
                                     "写入账单明细失败：每单必须固定写三条费用行。");
    }
    for (const FeeLineRow &existing : feeLines_) {
        if (existing.reservationId == reservationId) {
            return Result<void>::failure(ErrorCode::DatabaseFailure,
                                         "写入账单明细失败：该预约已存在费用行。");
        }
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const t06::FeeLine &line = lines[i];
        if (line.lineNo != static_cast<int>(i) + 1) {
            return Result<void>::failure(ErrorCode::DatabaseFailure,
                                         "写入账单明细失败：line_no 必须按 1、2、3 顺序提供。");
        }
        feeLines_.push_back(FeeLineRow{reservationId, line});
    }
    return Result<void>::success();
}

Result<std::vector<t06::FeeLine>> InMemoryUnitOfWork::listFeeLines(std::int64_t reservationId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<t06::FeeLine> rows;
    for (const FeeLineRow &row : feeLines_) {
        if (row.reservationId == reservationId) rows.push_back(row.line);
    }
    std::sort(rows.begin(), rows.end(), [](const t06::FeeLine &a, const t06::FeeLine &b) {
        return a.lineNo < b.lineNo;
    });
    return Result<std::vector<t06::FeeLine>>::success(std::move(rows));
}

Result<std::vector<t06::WorkOrder>> InMemoryUnitOfWork::listWorkOrders()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<t06::WorkOrder> rows = workOrders_;
    std::sort(rows.begin(), rows.end(), [](const t06::WorkOrder &a, const t06::WorkOrder &b) {
        if (a.priority != b.priority) return a.priority > b.priority;
        if (a.reportedAt != b.reportedAt) return a.reportedAt < b.reportedAt;
        return a.id < b.id;
    });
    return Result<std::vector<t06::WorkOrder>>::success(std::move(rows));
}

} // namespace charging::data
