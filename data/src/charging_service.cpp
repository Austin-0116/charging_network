#include "charging_data/charging_service.h"

#include <QList>
#include <QString>

#include <exception>
#include <utility>
#include <vector>

#include "charging_data/unit_of_work.h"
#include "conflict.h"
#include "state_machine.h"

namespace charging::data {
namespace {

using t06::ChargerRecord;
using t06::ChargerState;
using t06::ConflictResult;
using t06::Error;
using t06::ErrorCode;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::SiteType;
using t06::TariffConfig;
using t06::TimeRange;

template <typename T, typename U>
Result<T> failureFrom(const Result<U> &source)
{
    Result<T> result = Result<T>::failure(source.error, source.message);
    result.conflictReservationId = source.conflictReservationId;
    return result;
}

// reserve 的事务作用域守卫：begin 成功置 active；只有 commit 成功才 markCommitted。
// 所有返回错误或异常路径离开函数时由析构函数 ROLLBACK。
class TransactionGuard {
public:
    explicit TransactionGuard(IUnitOfWork &unitOfWork) : unitOfWork_(unitOfWork) {}
    ~TransactionGuard()
    {
        if (active_) {
            unitOfWork_.rollbackTransaction();
        }
    }
    TransactionGuard(const TransactionGuard &) = delete;
    TransactionGuard &operator=(const TransactionGuard &) = delete;

    Result<void> begin()
    {
        const Result<void> result = unitOfWork_.beginTransaction();
        if (result.ok()) {
            active_ = true;
        }
        return result;
    }
    void markCommitted() { active_ = false; }

private:
    IUnitOfWork &unitOfWork_;
    bool active_ = false;
};

} // namespace

ChargingService::ChargingService(IUnitOfWork &unitOfWork, TariffConfig config)
    : unitOfWork_(unitOfWork), config_(std::move(config))
{
}

Result<std::vector<ChargerRecord>> ChargingService::listChargers(
    std::optional<SiteType> siteType, std::optional<ChargerState> state)
{
    try {
        return unitOfWork_.listChargers(siteType, state);
    } catch (const std::exception &exception) {
        return Result<std::vector<ChargerRecord>>::failure(
            ErrorCode::DatabaseFailure,
            std::string("读取充电桩时发生内部异常：") + exception.what());
    } catch (...) {
        return Result<std::vector<ChargerRecord>>::failure(
            ErrorCode::DatabaseFailure, "读取充电桩时发生未知内部异常。");
    }
}

Result<std::vector<ReservationRecord>> ChargingService::listReservations(
    std::optional<std::int64_t> chargerId, std::optional<std::string> plate,
    std::optional<ReservationStatus> status)
{
    try {
        return unitOfWork_.listReservations(chargerId, std::move(plate), status);
    } catch (const std::exception &exception) {
        return Result<std::vector<ReservationRecord>>::failure(
            ErrorCode::DatabaseFailure,
            std::string("读取预约时发生内部异常：") + exception.what());
    } catch (...) {
        return Result<std::vector<ReservationRecord>>::failure(
            ErrorCode::DatabaseFailure, "读取预约时发生未知内部异常。");
    }
}

Result<std::int64_t> ChargingService::reserve(std::int64_t chargerId, std::string plate,
                                              std::int64_t startAt, std::int64_t endAt,
                                              std::int64_t now)
{
    using Return = Result<std::int64_t>;
    if (chargerId <= 0) {
        return Return::failure(ErrorCode::InvalidInput, "充电桩 id 必须为正整数。");
    }
    if (config_.defaultBufferMinutes < 0) {
        return Return::failure(ErrorCode::InvalidInput, "配置字段 defaultBufferMinutes 不能为负。");
    }

    // 车牌去首尾空白后须为非空字符串，且不超过 MySQL VARCHAR(16) 的 16 个 Unicode 字符。
    const QString rawPlate = QString::fromStdString(plate);
    const QString normalizedPlate = rawPlate.trimmed();
    if (normalizedPlate.isEmpty()) {
        return Return::failure(ErrorCode::InvalidInput, "车牌号不能为空。");
    }
    for (const QChar character : normalizedPlate) {
        if (character.isSpace()) {
            return Return::failure(ErrorCode::InvalidInput, "车牌号不能包含空白字符。");
        }
    }
    if (normalizedPlate.toUcs4().size() > 16) {
        return Return::failure(ErrorCode::InvalidInput, "车牌号不能超过 16 个字符。");
    }
    const std::string storedPlate = normalizedPlate.toStdString();

    const Result<TimeRange> createdRange = TimeRange::create(startAt, endAt);
    if (!createdRange.ok()) {
        return failureFrom<std::int64_t>(createdRange);
    }
    const TimeRange range = *createdRange;

    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) {
            return failureFrom<std::int64_t>(begun);
        }

        const Result<ChargerRecord> locked = unitOfWork_.lockChargerForUpdate(chargerId);
        if (!locked.ok()) {
            return failureFrom<std::int64_t>(locked);
        }

        // 锁桩后先回收该桩过期预约；后续状态与冲突判断使用返回的当前桩记录。
        const Result<ChargerRecord> refreshed = unitOfWork_.expireOverdueForCharger(chargerId, now);
        if (!refreshed.ok()) {
            return failureFrom<std::int64_t>(refreshed);
        }

        const Error validation = t06::validateReserve(refreshed->state, range, now);
        if (!validation.ok()) {
            return Return::failure(validation.error, validation.message);
        }

        const Result<std::vector<ReservationRecord>> active =
            unitOfWork_.listActiveReservationsForChargerForUpdate(chargerId);
        if (!active.ok()) {
            return failureFrom<std::int64_t>(active);
        }

        const ConflictResult conflict = t06::findConflictInReservations(
            *active, chargerId, range, config_.defaultBufferMinutes);
        if (conflict.conflict) {
            const std::int64_t conflictId = conflict.conflictReservationId.value_or(0);
            return Return::conflict(
                conflictId,
                std::string(t06::errorMessage(ErrorCode::Conflict)) + "（冲突预约号：#"
                    + std::to_string(conflictId) + "）");
        }

        ReservationRecord record;
        record.chargerId = chargerId;
        record.plate = storedPlate;
        record.startAt = range.startAt;
        record.endAt = range.endAt;
        record.bufferMinutes = config_.defaultBufferMinutes;
        record.status = ReservationStatus::Pending;
        record.createdAt = now;
        const Result<std::int64_t> inserted = unitOfWork_.insertReservation(record);
        if (!inserted.ok()) {
            return failureFrom<std::int64_t>(inserted);
        }

        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) {
            return failureFrom<std::int64_t>(committed);
        }
        transaction.markCommitted();
        return Return::success(*inserted);
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("预约事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "预约事务发生未知内部异常，已回滚。");
    }
}

} // namespace charging::data
