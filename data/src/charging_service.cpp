#include "charging_data/charging_service.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QString>

#include <exception>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "charging_data/unit_of_work.h"
#include "conflict.h"
#include "penalty.h"
#include "pricing.h"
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


using t06::Bill;
using t06::ChargerKind;
using t06::CloseReason;
using t06::EnergySlice;
using t06::FeeKind;
using t06::FeeLine;

struct LockedReservationCase {
    ReservationRecord reservation;
    ChargerRecord charger;
};

// 只在一个已经启动的事务里调用：先由预约 id 定位桩，锁桩并回收该桩过期记录，
// 再重读预约并核对仍属于刚锁定的桩。调用方在返回后按业务规则校验并决定提交或回滚。
Result<LockedReservationCase> lockReservationCase(IUnitOfWork &unitOfWork,
                                                   std::int64_t reservationId,
                                                   std::int64_t now)
{
    using Return = Result<LockedReservationCase>;
    if (reservationId <= 0) {
        return Return::failure(ErrorCode::InvalidInput, "预约单 id 必须为正整数。");
    }
    if (now < 0) {
        return Return::failure(ErrorCode::InvalidInput, "业务时间 now 不能为负。");
    }
    const Result<ReservationRecord> initial = unitOfWork.getReservation(reservationId);
    if (!initial.ok()) return failureFrom<LockedReservationCase>(initial);
    const Result<ChargerRecord> locked = unitOfWork.lockChargerForUpdate(initial->chargerId);
    if (!locked.ok()) return failureFrom<LockedReservationCase>(locked);
    const Result<ChargerRecord> refreshed = unitOfWork.expireOverdueForCharger(initial->chargerId, now);
    if (!refreshed.ok()) return failureFrom<LockedReservationCase>(refreshed);
    const Result<ReservationRecord> current = unitOfWork.getReservation(reservationId);
    if (!current.ok()) return failureFrom<LockedReservationCase>(current);
    if (current->chargerId != locked->id || refreshed->id != locked->id) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "预约所属充电桩与已锁定的充电桩不一致，事务已回滚。");
    }
    return Return::success(LockedReservationCase{*current, *refreshed});
}

QString snapshotJsonFromBill(const Bill &bill)
{
    QJsonArray slices;
    for (const EnergySlice &slice : bill.slices) {
        QJsonObject item;
        item.insert(QStringLiteral("startAt"), QJsonValue(slice.startAt));
        item.insert(QStringLiteral("endAt"), QJsonValue(slice.endAt));
        item.insert(QStringLiteral("wh"), QJsonValue(slice.wh));
        item.insert(QStringLiteral("rateCentsPerKwh"), slice.rateCentsPerKwh);
        item.insert(QStringLiteral("holidayPercent"), slice.holidayPercent);
        item.insert(QStringLiteral("holidayName"), QString::fromStdString(slice.holidayName));
        item.insert(QStringLiteral("bandName"), QString::fromStdString(slice.bandName));
        slices.append(item);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("energyWh"), QJsonValue(bill.energyWh));
    root.insert(QStringLiteral("energyCents"), QJsonValue(bill.energyCents.cents()));
    root.insert(QStringLiteral("penaltyCents"), QJsonValue(bill.penaltyCents.cents()));
    root.insert(QStringLiteral("totalCents"), QJsonValue(bill.totalCents.cents()));
    root.insert(QStringLiteral("slices"), slices);
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(bytes);
}

std::optional<std::int64_t> snapshotInteger(const QJsonObject &object, const QString &key)
{
    const QJsonValue value = object.value(key);
    if (!value.isDouble()) return std::nullopt;
    bool ok = false;
    const qlonglong number = value.toVariant().toLongLong(&ok);
    if (!ok) return std::nullopt;
    return static_cast<std::int64_t>(number);
}

Result<std::vector<EnergySlice>> slicesFromSnapshot(const std::string &json)
{
    using Return = Result<std::vector<EnergySlice>>;
    QJsonParseError parseError{};
    const QJsonDocument document =
        QJsonDocument::fromJson(QByteArray::fromStdString(json), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return Return::failure(ErrorCode::DatabaseFailure, "预约结算快照不是合法 JSON 对象。");
    }
    const QJsonValue slicesValue = document.object().value(QStringLiteral("slices"));
    if (!slicesValue.isArray()) {
        return Return::failure(ErrorCode::DatabaseFailure, "预约结算快照缺少 slices 数组。");
    }
    std::vector<EnergySlice> slices;
    for (const QJsonValue &value : slicesValue.toArray()) {
        if (!value.isObject()) {
            return Return::failure(ErrorCode::DatabaseFailure, "预约结算快照的切片不是对象。");
        }
        const QJsonObject object = value.toObject();
        const auto startAt = snapshotInteger(object, QStringLiteral("startAt"));
        const auto endAt = snapshotInteger(object, QStringLiteral("endAt"));
        const auto wh = snapshotInteger(object, QStringLiteral("wh"));
        const auto rate = snapshotInteger(object, QStringLiteral("rateCentsPerKwh"));
        const auto holidayPercent = snapshotInteger(object, QStringLiteral("holidayPercent"));
        const QJsonValue bandName = object.value(QStringLiteral("bandName"));
        const QJsonValue holidayName = object.value(QStringLiteral("holidayName"));
        if (!startAt || !endAt || !wh || !rate || !holidayPercent || !bandName.isString()
            || !holidayName.isString() || *startAt < 0 || *endAt <= *startAt || *wh < 0
            || *rate < 0 || *rate > std::numeric_limits<int>::max()
            || *holidayPercent < 100 || *holidayPercent > std::numeric_limits<int>::max()) {
            return Return::failure(ErrorCode::DatabaseFailure,
                                   "预约结算快照的切片字段缺失或取值非法。");
        }
        EnergySlice slice;
        slice.startAt = *startAt;
        slice.endAt = *endAt;
        slice.wh = *wh;
        slice.rateCentsPerKwh = static_cast<int>(*rate);
        slice.holidayPercent = static_cast<int>(*holidayPercent);
        slice.bandName = bandName.toString().toStdString();
        slice.holidayName = holidayName.toString().toStdString();
        slices.push_back(std::move(slice));
    }
    return Return::success(std::move(slices));
}
} // namespace

ChargingService::ChargingService(IUnitOfWork &unitOfWork, TariffConfig config)
    : unitOfWork_(unitOfWork), config_(std::move(config))
{
    (void)rebuildIndexes();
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
        rebuildIndexesAfterCommit();
        return Return::success(*inserted);
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("预约事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "预约事务发生未知内部异常，已回滚。");
    }
}

Result<void> ChargingService::checkIn(std::int64_t reservationId, std::int64_t now)
{
    using Return = Result<void>;
    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) return failureFrom<void>(begun);
        const Result<LockedReservationCase> loaded =
            lockReservationCase(unitOfWork_, reservationId, now);
        if (!loaded.ok()) return failureFrom<void>(loaded);

        ReservationRecord reservation = loaded->reservation;
        const ChargerRecord &charger = loaded->charger;
        const TimeRange range{reservation.startAt, reservation.endAt};
        const Error validation = t06::validateCheckIn(
            charger.state, reservation.status, range, now, config_.checkInLeadMinutes);
        if (!validation.ok()) return Return::failure(validation.error, validation.message);

        const Result<ReservationStatus> nextStatus =
            t06::applyReservationEvent(reservation.status, t06::ReservationEvent::CheckIn);
        if (!nextStatus.ok()) return failureFrom<void>(nextStatus);
        const Result<ChargerState> nextCharger =
            t06::applyChargerEvent(charger.state, t06::ChargerEvent::CheckIn);
        if (!nextCharger.ok()) return failureFrom<void>(nextCharger);

        reservation.status = *nextStatus;
        reservation.checkedInAt = now;
        const Result<void> updated = unitOfWork_.updateReservation(reservation);
        if (!updated.ok()) return failureFrom<void>(updated);
        const Result<void> chargerUpdated = unitOfWork_.updateChargerState(charger.id, *nextCharger);
        if (!chargerUpdated.ok()) return failureFrom<void>(chargerUpdated);
        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) return failureFrom<void>(committed);
        transaction.markCommitted();
        rebuildIndexesAfterCommit();
        return Return::success();
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("签到事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "签到事务发生未知内部异常，已回滚。");
    }
}

Result<void> ChargingService::startCharging(std::int64_t reservationId, std::int64_t now)
{
    using Return = Result<void>;
    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) return failureFrom<void>(begun);
        const Result<LockedReservationCase> loaded =
            lockReservationCase(unitOfWork_, reservationId, now);
        if (!loaded.ok()) return failureFrom<void>(loaded);

        ReservationRecord reservation = loaded->reservation;
        const ChargerRecord &charger = loaded->charger;
        const TimeRange range{reservation.startAt, reservation.endAt};
        const Error validation = t06::validateStartCharging(
            charger.state, reservation.status, range, now);
        if (!validation.ok()) return Return::failure(validation.error, validation.message);

        const Result<ReservationStatus> nextStatus =
            t06::applyReservationEvent(reservation.status, t06::ReservationEvent::StartCharging);
        if (!nextStatus.ok()) return failureFrom<void>(nextStatus);
        const Result<ChargerState> nextCharger =
            t06::applyChargerEvent(charger.state, t06::ChargerEvent::StartCharging);
        if (!nextCharger.ok()) return failureFrom<void>(nextCharger);

        reservation.status = *nextStatus;
        reservation.chargingStartedAt = now;
        const Result<void> updated = unitOfWork_.updateReservation(reservation);
        if (!updated.ok()) return failureFrom<void>(updated);
        const Result<void> chargerUpdated = unitOfWork_.updateChargerState(charger.id, *nextCharger);
        if (!chargerUpdated.ok()) return failureFrom<void>(chargerUpdated);
        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) return failureFrom<void>(committed);
        transaction.markCommitted();
        rebuildIndexesAfterCommit();
        return Return::success();
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("开始充电事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "开始充电事务发生未知内部异常，已回滚。");
    }
}

Result<Bill> ChargingService::finishAndSettle(std::int64_t reservationId, std::int64_t now)
{
    using Return = Result<Bill>;
    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) return failureFrom<Bill>(begun);
        const Result<LockedReservationCase> loaded =
            lockReservationCase(unitOfWork_, reservationId, now);
        if (!loaded.ok()) return failureFrom<Bill>(loaded);

        ReservationRecord reservation = loaded->reservation;
        const ChargerRecord &charger = loaded->charger;
        const std::int64_t startedAt = reservation.chargingStartedAt.value_or(-1);
        const Error validation = t06::validateFinishAndSettle(
            charger.state, reservation.status, startedAt, now);
        if (!validation.ok()) return Return::failure(validation.error, validation.message);

        const Result<std::vector<EnergySlice>> slices =
            t06::buildEnergySlices(startedAt, now, charger.ratedPowerW, config_);
        if (!slices.ok()) return failureFrom<Bill>(slices);
        const Result<t06::PenaltyResult> penalty = t06::computeOvertimePenalty(
            now, reservation.endAt, config_.graceMinutes, config_.overtimeCentsPerMinute, false);
        if (!penalty.ok()) return failureFrom<Bill>(penalty);
        const t06::TimeOfUsePricingStrategy pricing;
        const Result<Bill> billResult = t06::buildBill(*slices, *penalty, pricing);
        if (!billResult.ok()) return failureFrom<Bill>(billResult);
        const Bill bill = *billResult;

        const Result<ReservationStatus> nextStatus =
            t06::applyReservationEvent(reservation.status, t06::ReservationEvent::FinishAndSettle);
        if (!nextStatus.ok()) return failureFrom<Bill>(nextStatus);
        const Result<ChargerState> nextCharger =
            t06::applyChargerEvent(charger.state, t06::ChargerEvent::FinishAndSettle);
        if (!nextCharger.ok()) return failureFrom<Bill>(nextCharger);

        reservation.status = *nextStatus;
        reservation.closedAt = now;
        reservation.closeReason = CloseReason::UserFinish;
        reservation.energyWh = bill.energyWh;
        reservation.energyCents = bill.energyCents;
        reservation.penaltyCents = bill.penaltyCents;
        reservation.totalCents = bill.totalCents;
        reservation.energySnapshotJson = snapshotJsonFromBill(bill).toStdString();

        const Result<void> updated = unitOfWork_.updateReservation(reservation);
        if (!updated.ok()) return failureFrom<Bill>(updated);
        const Result<void> chargerUpdated = unitOfWork_.updateChargerState(charger.id, *nextCharger);
        if (!chargerUpdated.ok()) return failureFrom<Bill>(chargerUpdated);
        const Result<void> linesInserted = unitOfWork_.insertFeeLines(reservationId, bill.feeLines);
        if (!linesInserted.ok()) return failureFrom<Bill>(linesInserted);
        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) return failureFrom<Bill>(committed);
        transaction.markCommitted();
        rebuildIndexesAfterCommit();
        return Return::success(bill);
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("结束结算事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "结束结算事务发生未知内部异常，已回滚。");
    }
}

Result<void> ChargingService::cancel(std::int64_t reservationId, std::int64_t now)
{
    using Return = Result<void>;
    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) return failureFrom<void>(begun);
        const Result<LockedReservationCase> loaded =
            lockReservationCase(unitOfWork_, reservationId, now);
        if (!loaded.ok()) return failureFrom<void>(loaded);

        ReservationRecord reservation = loaded->reservation;
        const Error validation = t06::validateCancel(reservation.status);
        if (!validation.ok()) return Return::failure(validation.error, validation.message);
        const Result<ReservationStatus> nextStatus =
            t06::applyReservationEvent(reservation.status, t06::ReservationEvent::Cancel);
        if (!nextStatus.ok()) return failureFrom<void>(nextStatus);

        reservation.status = *nextStatus;
        reservation.closedAt = now;
        reservation.closeReason = CloseReason::UserCancel;
        const Result<void> updated = unitOfWork_.updateReservation(reservation);
        if (!updated.ok()) return failureFrom<void>(updated);
        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) return failureFrom<void>(committed);
        transaction.markCommitted();
        rebuildIndexesAfterCommit();
        return Return::success();
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("取消预约事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "取消预约事务发生未知内部异常，已回滚。");
    }
}

Result<Bill> ChargingService::getBill(std::int64_t reservationId)
{
    using Return = Result<Bill>;
    if (reservationId <= 0) {
        return Return::failure(ErrorCode::InvalidInput, "预约单 id 必须为正整数。");
    }
    const Result<ReservationRecord> found = unitOfWork_.getReservation(reservationId);
    if (!found.ok()) return failureFrom<Bill>(found);
    if (found->status != ReservationStatus::Completed) {
        return Return::failure(ErrorCode::IllegalReservationState,
                               "该预约尚未完成结算，暂无费用明细。");
    }
    if (!found->energyWh || !found->energyCents || !found->penaltyCents || !found->totalCents
        || found->energySnapshotJson.empty()) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "已结算预约缺少电量、金额或计费快照。");
    }
    const Result<std::vector<EnergySlice>> slices = slicesFromSnapshot(found->energySnapshotJson);
    if (!slices.ok()) return failureFrom<Bill>(slices);
    const Result<std::vector<FeeLine>> lines = unitOfWork_.listFeeLines(reservationId);
    if (!lines.ok()) return failureFrom<Bill>(lines);
    if (lines->size() != 3) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "预约账单明细不完整：结算后应存在三条费用行。");
    }
    std::int64_t lineSum = 0;
    std::int64_t sliceWh = 0;
    for (std::size_t i = 0; i < lines->size(); ++i) {
        const FeeLine &line = (*lines)[i];
        if (line.lineNo != static_cast<int>(i) + 1
            || (i == 0 && line.kind != FeeKind::EnergyBase)
            || (i == 1 && line.kind != FeeKind::HolidayPremium)
            || (i == 2 && line.kind != FeeKind::OvertimePenalty)) {
            return Return::failure(ErrorCode::DatabaseFailure,
                                   "预约账单明细的行号或费用类别不正确。");
        }
        std::int64_t next = 0;
        if (!t06::checkedAdd(lineSum, line.amountCents.cents(), next)) {
            return Return::failure(ErrorCode::Overflow, "账单费用行合计溢出。");
        }
        lineSum = next;
    }
    for (const EnergySlice &slice : *slices) {
        std::int64_t next = 0;
        if (!t06::checkedAdd(sliceWh, slice.wh, next)) {
            return Return::failure(ErrorCode::Overflow, "账单切片电量合计溢出。");
        }
        sliceWh = next;
    }
    if (lineSum != found->totalCents->cents() || sliceWh != *found->energyWh) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "已落库费用行/切片与预约结算合计不一致。");
    }
    std::int64_t sum = 0;
    if (!t06::checkedAdd(found->energyCents->cents(), found->penaltyCents->cents(), sum)
        || sum != found->totalCents->cents()) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               "已落库能源费、罚款与总价不一致。");
    }
    Bill bill;
    bill.energyWh = *found->energyWh;
    bill.energyCents = *found->energyCents;
    bill.penaltyCents = *found->penaltyCents;
    bill.totalCents = *found->totalCents;
    bill.slices = *slices;
    bill.feeLines = *lines;
    return Return::success(std::move(bill));
}

Result<void> ChargingService::expireOverdue(std::int64_t now)
{
    using Return = Result<void>;
    if (now < 0) {
        return Return::failure(ErrorCode::InvalidInput, "业务时间 now 不能为负。");
    }
    try {
        TransactionGuard transaction(unitOfWork_);
        const Result<void> begun = transaction.begin();
        if (!begun.ok()) return failureFrom<void>(begun);
        const Result<std::vector<ChargerRecord>> chargers = unitOfWork_.listChargers();
        if (!chargers.ok()) return failureFrom<void>(chargers);
        for (const ChargerRecord &charger : *chargers) {
            const Result<ChargerRecord> locked = unitOfWork_.lockChargerForUpdate(charger.id);
            if (!locked.ok()) return failureFrom<void>(locked);
            const Result<ChargerRecord> refreshed =
                unitOfWork_.expireOverdueForCharger(charger.id, now);
            if (!refreshed.ok()) return failureFrom<void>(refreshed);
        }
        const Result<void> committed = unitOfWork_.commitTransaction();
        if (!committed.ok()) return failureFrom<void>(committed);
        transaction.markCommitted();
        rebuildIndexesAfterCommit();
        return Return::success();
    } catch (const std::exception &exception) {
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("过期回收事务发生内部异常，已回滚：") + exception.what());
    } catch (...) {
        return Return::failure(ErrorCode::DatabaseFailure, "过期回收事务发生未知内部异常，已回滚。");
    }
}

Result<std::vector<t06::WorkOrder>> ChargingService::listWorkOrders()
{
    try {
        return unitOfWork_.listWorkOrders();
    } catch (const std::exception &exception) {
        return Result<std::vector<t06::WorkOrder>>::failure(
            ErrorCode::DatabaseFailure,
            std::string("读取抢修工单时发生内部异常：") + exception.what());
    } catch (...) {
        return Result<std::vector<t06::WorkOrder>>::failure(
            ErrorCode::DatabaseFailure, "读取抢修工单时发生未知内部异常。");
    }
}

Result<void> ChargingService::rebuildIndexes()
{
    using Return = Result<void>;
    activeIndex_.clear();
    workOrderHeap_ = t06::WorkOrderMaxHeap{};
    try {
        const Result<std::vector<ReservationRecord>> reservations = unitOfWork_.listReservations();
        if (!reservations.ok()) return failureFrom<void>(reservations);
        const Result<std::vector<t06::WorkOrder>> orders = unitOfWork_.listWorkOrders();
        if (!orders.ok()) return failureFrom<void>(orders);
        t06::ActiveReservationIndex rebuiltIndex;
        rebuiltIndex.rebuild(*reservations);
        t06::WorkOrderMaxHeap rebuiltHeap;
        for (const t06::WorkOrder &order : *orders) {
            if (order.status == t06::WorkOrderStatus::Open) rebuiltHeap.push(order);
        }
        activeIndex_ = std::move(rebuiltIndex);
        workOrderHeap_ = std::move(rebuiltHeap);
        return Return::success();
    } catch (const std::exception &exception) {
        activeIndex_.clear();
        workOrderHeap_ = t06::WorkOrderMaxHeap{};
        return Return::failure(ErrorCode::DatabaseFailure,
                               std::string("重建内存索引时发生内部异常：") + exception.what());
    } catch (...) {
        activeIndex_.clear();
        workOrderHeap_ = t06::WorkOrderMaxHeap{};
        return Return::failure(ErrorCode::DatabaseFailure, "重建内存索引时发生未知内部异常。");
    }
}

void ChargingService::rebuildIndexesAfterCommit() noexcept
{
    try {
        (void)rebuildIndexes();
    } catch (...) {
        activeIndex_.clear();
        workOrderHeap_ = t06::WorkOrderMaxHeap{};
    }
}

} // namespace charging::data
