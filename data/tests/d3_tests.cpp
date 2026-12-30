#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "charging_data/charging_service.h"
#include "charging_data/in_memory_unit_of_work.h"
#include "charging_data/tariff_config.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QTimeZone>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "active_index.h"
#include "types.h"

namespace {

using charging::data::ChargingService;
using charging::data::IUnitOfWork;
using charging::data::InMemoryUnitOfWork;
using charging::data::loadTariffConfig;
using t06::ActiveReservationIndex;
using t06::Bill;
using t06::ChargerRecord;
using t06::ChargerState;
using t06::CloseReason;
using t06::ErrorCode;
using t06::FeeKind;
using t06::FeeLine;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::TariffConfig;
using t06::WorkOrder;
using t06::WorkOrderMaxHeap;
using t06::WorkOrderStatus;

struct Checks {
    int passed = 0;
    int failed = 0;
    void check(bool condition, const std::string &label)
    {
        if (condition) {
            ++passed;
            std::cout << "[PASS] " << label << "\n";
        } else {
            ++failed;
            std::cout << "[FAIL] " << label << "\n";
        }
    }
};

std::int64_t localMinute(int year, int month, int day, int hour, int minute)
{
    const QDateTime local(QDate(year, month, day), QTime(hour, minute), QTimeZone("Asia/Shanghai"));
    return local.toSecsSinceEpoch() / 60;
}

std::optional<ReservationRecord> reservationOf(IUnitOfWork &store, std::int64_t id)
{
    const Result<ReservationRecord> result = store.getReservation(id);
    if (!result.ok()) return std::nullopt;
    return *result;
}

std::optional<ChargerState> chargerStateOf(ChargingService &service, std::int64_t id)
{
    const auto rows = service.listChargers();
    if (!rows.ok()) return std::nullopt;
    for (const ChargerRecord &row : *rows) {
        if (row.id == id) return row.state;
    }
    return std::nullopt;
}

bool sameBill(const Bill &a, const Bill &b)
{
    if (a.energyWh != b.energyWh || a.energyCents != b.energyCents
        || a.penaltyCents != b.penaltyCents || a.totalCents != b.totalCents
        || a.slices.size() != b.slices.size() || a.feeLines.size() != b.feeLines.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.slices.size(); ++i) {
        const auto &x = a.slices[i];
        const auto &y = b.slices[i];
        if (x.startAt != y.startAt || x.endAt != y.endAt || x.wh != y.wh
            || x.rateCentsPerKwh != y.rateCentsPerKwh || x.holidayPercent != y.holidayPercent
            || x.holidayName != y.holidayName || x.bandName != y.bandName) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.feeLines.size(); ++i) {
        const auto &x = a.feeLines[i];
        const auto &y = b.feeLines[i];
        if (x.lineNo != y.lineNo || x.kind != y.kind || x.description != y.description
            || x.amountCents != y.amountCents) {
            return false;
        }
    }
    return true;
}

bool lineHas(const std::vector<FeeLine> &lines, int lineNo, FeeKind kind,
             std::int64_t amountCents)
{
    for (const FeeLine &line : lines) {
        if (line.lineNo == lineNo) {
            return line.kind == kind && line.amountCents.cents() == amountCents;
        }
    }
    return false;
}

void testCheckInStartAndSettlement(Checks &checks, const TariffConfig &config)
{
    InMemoryUnitOfWork store;
    ChargingService service(store, config);
    const std::int64_t start = localMinute(2026, 12, 30, 8, 0);
    const std::int64_t end = start + 60;
    checks.check(service.activeReservationIndex().size() == 0 && service.workOrderHeap().empty(),
                 "fresh service rebuilds empty active index and work-order heap");

    const auto created = service.reserve(1, "D3-UNIT-01", start, end, start - 20);
    checks.check(created.ok(), "normal flow reserve succeeds");
    const std::int64_t id = created.ok() ? *created : 0;
    checks.check(service.activeReservationIndex().byPlate("D3-UNIT-01").size() == 1,
                 "reserve success adds the new Pending id to the active index");

    const auto earlyStart = service.startCharging(id, start - 5);
    checks.check(!earlyStart.ok() && earlyStart.error == ErrorCode::IllegalReservationState,
                 "startCharging on Pending fails with IllegalReservationState");
    const auto earlyCheckIn = service.checkIn(id, start - 16);
    checks.check(!earlyCheckIn.ok() && earlyCheckIn.error == ErrorCode::OutsideCheckInWindow,
                 "checkIn one minute before the lead window returns OutsideCheckInWindow");
    auto after = reservationOf(store, id);
    checks.check(after && after->status == ReservationStatus::Pending
                     && chargerStateOf(service, 1) == ChargerState::Idle,
                 "failed checkIn/start leave reservation Pending and charger Idle");

    const auto checkedIn = service.checkIn(id, start - 15);
    checks.check(checkedIn.ok(), "checkIn at the earliest boundary succeeds");
    after = reservationOf(store, id);
    checks.check(after && after->status == ReservationStatus::CheckedIn
                     && after->checkedInAt && *after->checkedInAt == start - 15
                     && chargerStateOf(service, 1) == ChargerState::Reserved,
                 "checkIn atomically sets CheckedIn/checkedInAt=now and charger Reserved");
    const auto againCheckIn = service.checkIn(id, start - 14);
    checks.check(!againCheckIn.ok() && againCheckIn.error == ErrorCode::IllegalReservationState,
                 "second checkIn on CheckedIn is rejected");
    const auto cancelAfterCheckIn = service.cancel(id, start - 14);
    checks.check(!cancelAfterCheckIn.ok()
                     && cancelAfterCheckIn.error == ErrorCode::IllegalReservationState,
                 "cancel after checkIn is rejected");
    const auto beforeStart = service.startCharging(id, start - 1);
    checks.check(!beforeStart.ok() && beforeStart.error == ErrorCode::OutsideChargingWindow,
                 "startCharging before startAt returns OutsideChargingWindow");
    const auto noBillYet = service.getBill(id);
    checks.check(!noBillYet.ok() && noBillYet.error == ErrorCode::IllegalReservationState,
                 "getBill before settlement returns IllegalReservationState");

    const auto started = service.startCharging(id, start + 5);
    checks.check(started.ok(), "startCharging inside the reserved interval succeeds");
    after = reservationOf(store, id);
    checks.check(after && after->status == ReservationStatus::Charging
                     && after->chargingStartedAt && *after->chargingStartedAt == start + 5
                     && chargerStateOf(service, 1) == ChargerState::Charging,
                 "startCharging writes Charging/chargingStartedAt and charger Charging");
    const auto sameMinute = service.finishAndSettle(id, start + 5);
    checks.check(!sameMinute.ok() && sameMinute.error == ErrorCode::InvalidInput,
                 "finishAndSettle in the charging start minute returns InvalidInput");
    checks.check(service.getBill(id).error == ErrorCode::IllegalReservationState
                     && store.listFeeLines(id).ok() && store.listFeeLines(id)->empty(),
                 "invalid same-minute finish creates no fee lines or settlement fields");

    const auto settled = service.finishAndSettle(id, start + 80);
    checks.check(settled.ok(), "finishAndSettle after charging succeeds");
    if (settled.ok()) {
        const Bill &bill = *settled;
        checks.check(bill.energyWh == 150000 && bill.energyCents.cents() == 13500
                         && bill.penaltyCents.cents() == 50 && bill.totalCents.cents() == 13550,
                     "150000 Wh at 90 cents/kWh plus 10 overtime minutes = 13550 cents");
        checks.check(bill.slices.size() == 1 && bill.slices[0].startAt == start + 5
                         && bill.slices[0].endAt == start + 80
                         && bill.slices[0].wh == 150000 && bill.slices[0].rateCentsPerKwh == 90
                         && bill.slices[0].bandName == "峰电"
                         && bill.slices[0].holidayPercent == 100,
                     "settlement returns the persisted full-period peak slice");
        checks.check(bill.feeLines.size() == 3
                         && lineHas(bill.feeLines, 1, FeeKind::EnergyBase, 13500)
                         && lineHas(bill.feeLines, 2, FeeKind::HolidayPremium, 0)
                         && lineHas(bill.feeLines, 3, FeeKind::OvertimePenalty, 50),
                     "settlement returns fixed three fee lines with zero holiday premium kept");
    }
    after = reservationOf(store, id);
    checks.check(after && after->status == ReservationStatus::Completed
                     && after->closedAt && *after->closedAt == start + 80
                     && after->closeReason && *after->closeReason == CloseReason::UserFinish
                     && after->energyWh && *after->energyWh == 150000
                     && after->energyCents && after->energyCents->cents() == 13500
                     && after->penaltyCents && after->penaltyCents->cents() == 50
                     && after->totalCents && after->totalCents->cents() == 13550
                     && !after->energySnapshotJson.empty(),
                 "reservation persists Completed/UserFinish totals and snapshot");
    checks.check(chargerStateOf(service, 1) == ChargerState::Idle,
                 "finishAndSettle releases charger to Idle in the same transaction");
    const auto savedLines = store.listFeeLines(id);
    checks.check(savedLines.ok() && savedLines->size() == 3
                     && (*savedLines)[0].lineNo == 1 && (*savedLines)[1].lineNo == 2
                     && (*savedLines)[2].lineNo == 3,
                 "three fee lines are stored with line_no 1/2/3");
    const auto readBill = service.getBill(id);
    checks.check(readBill.ok() && settled.ok() && sameBill(*settled, *readBill),
                 "getBill reads back the same slices, three lines and totals");
    checks.check(service.activeReservationIndex().size() == 0
                     && service.activeReservationIndex().byPlate("D3-UNIT-01").empty(),
                 "settlement removes the Completed reservation from the active index");

    TariffConfig changed = config;
    for (auto &band : changed.bands) {
        if (band.name == "峰电") band.rateCentsPerKwh = 199;
    }
    changed.graceMinutes = 0;
    ChargingService reloaded(store, changed);
    const auto oldBill = reloaded.getBill(id);
    checks.check(oldBill.ok() && settled.ok() && sameBill(*settled, *oldBill),
                 "a later config change does not rewrite a settled bill");
    const auto finishedAgain = reloaded.finishAndSettle(id, start + 100);
    checks.check(!finishedAgain.ok()
                     && finishedAgain.error == ErrorCode::IllegalReservationState,
                 "a Completed reservation cannot be settled a second time");
    checks.check(service.getBill(999999).error == ErrorCode::ReservationNotFound,
                 "getBill for an unknown reservation returns ReservationNotFound");
}

void testCancellationAndInvalidInputs(Checks &checks, const TariffConfig &config)
{
    InMemoryUnitOfWork store;
    ChargingService service(store, config);
    const std::int64_t start = localMinute(2026, 12, 30, 10, 0);
    const std::int64_t end = start + 60;
    const auto created = service.reserve(2, "D3-CANCEL-01", start, end, start - 5);
    checks.check(created.ok(), "reserve for cancellation succeeds");
    const std::int64_t id = created.ok() ? *created : 0;
    checks.check(service.activeReservationIndex().byCharger(2).size() == 1,
                 "active index records Pending reservation under its charger");
    const auto cancelled = service.cancel(id, start - 5);
    checks.check(cancelled.ok(), "Pending reservation can be cancelled");
    auto after = reservationOf(store, id);
    checks.check(after && after->status == ReservationStatus::Cancelled
                     && after->closedAt && *after->closedAt == start - 5
                     && after->closeReason && *after->closeReason == CloseReason::UserCancel
                     && !after->energyWh && !after->energyCents && !after->penaltyCents
                     && !after->totalCents && after->energySnapshotJson.empty(),
                 "cancel writes Cancelled/UserCancel with no charges");
    checks.check(chargerStateOf(service, 2) == ChargerState::Idle
                     && store.listFeeLines(id).ok() && store.listFeeLines(id)->empty(),
                 "cancel leaves charger Idle and creates no fee lines");
    checks.check(service.activeReservationIndex().size() == 0,
                 "cancel removes the reservation from the active index");
    const auto cancelledAgain = service.cancel(id, start - 4);
    checks.check(!cancelledAgain.ok()
                     && cancelledAgain.error == ErrorCode::IllegalReservationState,
                 "cancelling an already Cancelled reservation is rejected");
    const auto billAfterCancel = service.getBill(id);
    checks.check(!billAfterCancel.ok()
                     && billAfterCancel.error == ErrorCode::IllegalReservationState,
                 "getBill for Cancelled reservation returns IllegalReservationState");
    const auto again = service.reserve(2, "D3-CANCEL-02", start, end, start - 5);
    checks.check(again.ok(), "cancelled time slot can be reserved again");
    checks.check(service.checkIn(0, start).error == ErrorCode::InvalidInput
                     && service.cancel(-1, start).error == ErrorCode::InvalidInput
                     && service.startCharging(0, start).error == ErrorCode::InvalidInput
                     && service.finishAndSettle(0, start).error == ErrorCode::InvalidInput
                     && service.getBill(0).error == ErrorCode::InvalidInput,
                 "all D3 write/read APIs reject non-positive reservation ids");
    checks.check(service.checkIn(999999, start).error == ErrorCode::ReservationNotFound
                     && service.cancel(999999, start).error == ErrorCode::ReservationNotFound
                     && service.startCharging(999999, start).error == ErrorCode::ReservationNotFound
                     && service.finishAndSettle(999999, start).error
                            == ErrorCode::ReservationNotFound,
                 "all D3 write APIs return ReservationNotFound for unknown ids");
    checks.check(service.expireOverdue(-1).error == ErrorCode::InvalidInput,
                 "expireOverdue rejects negative now");
}

void testExpiryReleasesAndKeepsCharging(Checks &checks, const TariffConfig &config)
{
    InMemoryUnitOfWork store;
    ChargingService service(store, config);
    const std::int64_t start = localMinute(2026, 12, 30, 12, 0);
    const std::int64_t end = start + 30;

    const auto pending = service.reserve(3, "D3-EXPIRE-P", start, end, start - 20);
    const auto chargedIn = service.reserve(4, "D3-EXPIRE-C", start, end, start - 20);
    const auto charging = service.reserve(5, "D3-EXPIRE-G", start, end, start - 20);
    checks.check(pending.ok() && chargedIn.ok() && charging.ok(), "three expiry fixtures reserved");
    if (!pending.ok() || !chargedIn.ok() || !charging.ok()) return;
    checks.check(service.checkIn(*chargedIn, start).ok()
                     && chargerStateOf(service, 4) == ChargerState::Reserved,
                 "CheckedIn fixture reaches Reserved");
    checks.check(service.checkIn(*charging, start).ok()
                     && service.startCharging(*charging, start).ok()
                     && chargerStateOf(service, 5) == ChargerState::Charging,
                 "Charging fixture reaches Charging state");
    checks.check(service.activeReservationIndex().size() == 3,
                 "three active fixtures are indexed before expiry");

    const auto expired = service.expireOverdue(end);
    checks.check(expired.ok(), "expireOverdue returns success at endAt boundary");
    const auto p = reservationOf(store, *pending);
    const auto ci = reservationOf(store, *chargedIn);
    const auto g = reservationOf(store, *charging);
    checks.check(p && p->status == ReservationStatus::Expired
                     && p->closedAt && *p->closedAt == end
                     && p->closeReason && *p->closeReason == CloseReason::Expired,
                 "Pending expires at now==endAt with closedAt/Expired reason");
    checks.check(ci && ci->status == ReservationStatus::Expired
                     && ci->closedAt && *ci->closedAt == end
                     && ci->closeReason && *ci->closeReason == CloseReason::Expired
                     && chargerStateOf(service, 4) == ChargerState::Idle,
                 "CheckedIn expiry writes Expired and releases Reserved charger to Idle");
    checks.check(g && g->status == ReservationStatus::Charging
                     && chargerStateOf(service, 5) == ChargerState::Charging,
                 "expireOverdue never auto-finishes a Charging reservation");
    checks.check(service.activeReservationIndex().size() == 1
                     && service.activeReservationIndex().byCharger(5).size() == 1
                     && service.activeReservationIndex().byCharger(3).empty()
                     && service.activeReservationIndex().byCharger(4).empty(),
                 "expiry removes expired ids from the active index but keeps Charging");
    const auto cancelExpired = service.cancel(*pending, end);
    checks.check(!cancelExpired.ok()
                     && cancelExpired.error == ErrorCode::IllegalReservationState,
                 "cancel after expiry rejection uses the recycled status, not Pending");
}

enum class Fault { None, FailChargerState, FailFeeLines, ThrowFeeLines, FailCommit };

class FaultUnitOfWork final : public IUnitOfWork {
public:
    explicit FaultUnitOfWork(Fault fault) : fault_(fault) {}
    void setFault(Fault fault) { fault_ = fault; }

    Result<std::vector<ChargerRecord>> listChargers(
        std::optional<t06::SiteType> siteType = std::nullopt,
        std::optional<ChargerState> state = std::nullopt) override
    { return inner_.listChargers(siteType, state); }
    Result<std::vector<ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId = std::nullopt,
        std::optional<std::string> plate = std::nullopt,
        std::optional<ReservationStatus> status = std::nullopt) override
    { return inner_.listReservations(chargerId, plate, status); }
    Result<ReservationRecord> getReservation(std::int64_t id) override
    { return inner_.getReservation(id); }
    Result<void> beginTransaction() override { return inner_.beginTransaction(); }
    Result<void> commitTransaction() override
    {
        if (fault_ == Fault::FailCommit) {
            return Result<void>::failure(ErrorCode::DatabaseFailure, "故障注入：提交失败");
        }
        return inner_.commitTransaction();
    }
    void rollbackTransaction() noexcept override { inner_.rollbackTransaction(); }
    Result<ChargerRecord> lockChargerForUpdate(std::int64_t id) override
    { return inner_.lockChargerForUpdate(id); }
    Result<ChargerRecord> expireOverdueForCharger(std::int64_t id, std::int64_t now) override
    { return inner_.expireOverdueForCharger(id, now); }
    Result<std::vector<ReservationRecord>> listActiveReservationsForChargerForUpdate(
        std::int64_t id) override
    { return inner_.listActiveReservationsForChargerForUpdate(id); }
    Result<std::int64_t> insertReservation(const ReservationRecord &record) override
    { return inner_.insertReservation(record); }
    Result<void> updateReservation(const ReservationRecord &record) override
    { return inner_.updateReservation(record); }
    Result<void> updateChargerState(std::int64_t id, ChargerState state) override
    {
        if (fault_ == Fault::FailChargerState) {
            return Result<void>::failure(ErrorCode::DatabaseFailure, "故障注入：改桩状态失败");
        }
        return inner_.updateChargerState(id, state);
    }
    Result<void> insertFeeLines(std::int64_t id, const std::vector<FeeLine> &lines) override
    {
        if (fault_ == Fault::FailFeeLines) {
            return Result<void>::failure(ErrorCode::DatabaseFailure, "故障注入：写费用行失败");
        }
        if (fault_ == Fault::ThrowFeeLines) {
            throw std::runtime_error("故障注入：写费用行异常");
        }
        return inner_.insertFeeLines(id, lines);
    }
    Result<std::vector<FeeLine>> listFeeLines(std::int64_t id) override
    { return inner_.listFeeLines(id); }
    Result<std::vector<WorkOrder>> listWorkOrders() override
    { return inner_.listWorkOrders(); }

private:
    InMemoryUnitOfWork inner_;
    Fault fault_;
};

void testSettlementRollback(Checks &checks, const TariffConfig &config)
{
    const std::pair<Fault, const char *> faults[] = {
        {Fault::FailChargerState, "charger-state failure"},
        {Fault::FailFeeLines, "fee-line failure"},
        {Fault::ThrowFeeLines, "fee-line exception"},
        {Fault::FailCommit, "commit failure"},
    };
    for (const auto &entry : faults) {
        FaultUnitOfWork unit(Fault::None);
        ChargingService service(unit, config);
        const std::int64_t start = localMinute(2026, 12, 30, 16, 0);
        const auto created = service.reserve(6, "D3-ROLL-01", start, start + 60, start - 20);
        if (!created.ok()) { checks.check(false, std::string("setup reserve for ") + entry.second); continue; }
        const std::int64_t id = *created;
        const auto in = service.checkIn(id, start - 15);
        const auto st = service.startCharging(id, start + 5);
        if (!in.ok() || !st.ok()) { checks.check(false, std::string("setup charging for ") + entry.second); continue; }
        unit.setFault(entry.first);
        const auto failed = service.finishAndSettle(id, start + 65);
        checks.check(!failed.ok() && failed.error == ErrorCode::DatabaseFailure,
                     std::string("finishAndSettle reports DatabaseFailure on ") + entry.second);
        auto rec = reservationOf(unit, id);
        auto lines = unit.listFeeLines(id);
        auto charger = chargerStateOf(service, 6);
        checks.check(rec && rec->status == ReservationStatus::Charging
                         && !rec->closedAt && !rec->totalCents
                         && rec->energySnapshotJson.empty()
                         && lines.ok() && lines->empty()
                         && charger == ChargerState::Charging,
                     std::string("failed settlement is fully rolled back on ") + entry.second);
        checks.check(service.activeReservationIndex().byCharger(6).size() == 1,
                     std::string("failed settlement leaves active index intact on ") + entry.second);
        unit.setFault(Fault::None);
        const auto retry = service.finishAndSettle(id, start + 65);
        checks.check(retry.ok() && service.getBill(id).ok(),
                     std::string("retry after rollback succeeds on ") + entry.second);
        rec = reservationOf(unit, id);
        lines = unit.listFeeLines(id);
        checks.check(rec && rec->status == ReservationStatus::Completed
                         && lines.ok() && lines->size() == 3
                         && chargerStateOf(service, 6) == ChargerState::Idle
                         && service.activeReservationIndex().byCharger(6).empty(),
                     std::string("retry produces one clean Completed settlement on ") + entry.second);
    }
}

void testIndexesAndHeap(Checks &checks, const TariffConfig &config)
{
    InMemoryUnitOfWork store;
    ChargingService service(store, config);
    const std::int64_t start = localMinute(2026, 12, 31, 8, 0);
    const auto a = service.reserve(1, "D3-INDEX-01", start, start + 60, start - 20);
    const auto b = service.reserve(2, "D3-INDEX-01", start, start + 60, start - 20);
    checks.check(a.ok() && b.ok(), "two chargers reserve the same plate and slot");
    if (!a.ok() || !b.ok()) return;
    const auto shared = service.activeReservationIndex().byPlate("D3-INDEX-01");
    checks.check(shared.size() == 2 && shared[0] == *a && shared[1] == *b,
                 "plate index maps one plate to a set of both active ids");
    checks.check(service.activeReservationIndex().byCharger(1).size() == 1
                     && service.activeReservationIndex().byCharger(1)[0] == *a
                     && service.activeReservationIndex().byCharger(2).size() == 1
                     && service.activeReservationIndex().byCharger(2)[0] == *b,
                 "charger index maps each charger to its active reservation id");
    const auto cancelled = service.cancel(*a, start - 20);
    const auto afterCancel = service.activeReservationIndex().byPlate("D3-INDEX-01");
    checks.check(cancelled.ok() && afterCancel.size() == 1 && afterCancel[0] == *b,
                 "cancel removes only its own id from the plate/charger indexes");
    checks.check(service.checkIn(*b, start - 15).ok()
                     && service.startCharging(*b, start).ok()
                     && service.finishAndSettle(*b, start + 20).ok()
                     && service.activeReservationIndex().size() == 0,
                 "finish removes the final active id from both indexes");

    const std::int64_t lateStart = start + 120;
    const auto pending = service.reserve(3, "D3-INDEX-02", lateStart, lateStart + 60, lateStart - 20);
    checks.check(pending.ok() && service.activeReservationIndex().byCharger(3).size() == 1,
                 "a pending reservation is in the charger index before rebuild");
    if (pending.ok()) {
        const auto expired = service.expireOverdue(lateStart + 60);
        checks.check(expired.ok() && service.activeReservationIndex().byCharger(3).empty(),
                     "expireOverdue rebuild removes expired ids from the active index");
    }

    // Use a fresh store and write an active row behind the service's back, then rebuild.
    InMemoryUnitOfWork externalStore;
    ChargingService staleService(externalStore, config);
    checks.check(staleService.activeReservationIndex().size() == 0,
                 "new service starts from an empty database index");
    const auto begin = externalStore.beginTransaction();
    ReservationRecord raw;
    raw.chargerId = 3;
    raw.plate = "D3-REBUILD";
    raw.startAt = start;
    raw.endAt = start + 60;
    raw.bufferMinutes = 10;
    raw.createdAt = start - 10;
    const auto inserted = externalStore.insertReservation(raw);
    const auto committed = externalStore.commitTransaction();
    checks.check(begin.ok() && inserted.ok() && committed.ok(),
                 "insert an active reservation directly to simulate database change");
    checks.check(staleService.activeReservationIndex().size() == 0,
                 "existing in-memory index does not automatically see out-of-band DB write");
    const auto rebuilt = staleService.rebuildIndexes();
    checks.check(rebuilt.ok() && staleService.activeReservationIndex().size() == 1
                     && staleService.activeReservationIndex().byPlate("D3-REBUILD").size() == 1,
                 "explicit rebuildIndexes loads active reservations from database");
    ChargingService restarted(externalStore, config);
    checks.check(restarted.activeReservationIndex().size() == 1
                     && restarted.activeReservationIndex().byPlate("D3-REBUILD").size() == 1,
                 "constructing a fresh service rebuilds the same active reservation index");

    auto makeOrder = [](std::int64_t id, std::int64_t chargerId, std::int64_t reportedAt,
                        int priority, WorkOrderStatus status) {
        WorkOrder o;
        o.id = id;
        o.chargerId = chargerId;
        o.reportedAt = reportedAt;
        o.priority = priority;
        o.vipFlag = false;
        o.reason = "D3 heap fixture";
        o.status = status;
        if (status == WorkOrderStatus::Done) o.completedAt = reportedAt + 1;
        return o;
    };
    std::vector<WorkOrder> fixtures{
        makeOrder(1, 1, 100, 20, WorkOrderStatus::Open),
        makeOrder(2, 2, 100, 20, WorkOrderStatus::Open),
        makeOrder(3, 3, 90, 20, WorkOrderStatus::Open),
        makeOrder(4, 4, 120, 30, WorkOrderStatus::Open),
        makeOrder(5, 5, 50, 10, WorkOrderStatus::Open),
        makeOrder(6, 6, 1, 99, WorkOrderStatus::Done),
    };
    InMemoryUnitOfWork orderStore(std::vector<ChargerRecord>{}, std::vector<ReservationRecord>{}, fixtures);
    // An empty charger list is enough for this pure heap/list rebuild check.
    ChargingService orderService(orderStore, config);
    checks.check(orderService.workOrderHeap().size() == 5,
                 "work-order heap contains exactly the five Open fixtures");
    WorkOrderMaxHeap heap = orderService.workOrderHeap();
    std::vector<std::int64_t> heapIds;
    while (!heap.empty()) { heapIds.push_back(heap.top().id); heap.pop(); }
    checks.check(heapIds == std::vector<std::int64_t>({4, 3, 1, 2, 5}),
                 "max heap order is priority DESC, reportedAt ASC, id ASC");
    const auto listed = orderService.listWorkOrders();
    checks.check(listed.ok() && listed->size() == 6 && (*listed)[0].id == 6,
                 "listWorkOrders returns persisted rows sorted for display including Done");
    checks.check(orderService.rebuildIndexes().ok() && orderService.workOrderHeap().size() == 5,
                 "rebuildIndexes retains only Open orders in the heap");
    ChargingService orderRestarted(orderStore, config);
    checks.check(orderRestarted.workOrderHeap().size() == 5
                     && orderRestarted.workOrderHeap().top().id == 4,
                 "fresh service rebuilds the work-order heap from stored rows");
}

QString resolveD3ConfigPath(int argc, char **argv)
{
    if (argc >= 2) return QString::fromLocal8Bit(argv[1]);
    QDir directory(QCoreApplication::applicationDirPath());
    for (int level = 0; level < 6; ++level) {
        const QString candidate = directory.absoluteFilePath(QStringLiteral("config/tariff.json"));
        if (QFileInfo::exists(candidate)) return candidate;
        if (!directory.cdUp()) break;
    }
    const QString fromCwd = QDir::current().absoluteFilePath(QStringLiteral("config/tariff.json"));
    if (QFileInfo::exists(fromCwd)) return fromCwd;
    return {};
}

int pauseOnlyForDoubleClick(int exitCode, int argc)
{
    if (argc < 2) {
        std::cout << "\n按回车键退出...";
        std::cin.get();
    }
    return exitCode;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const QString configPath = resolveD3ConfigPath(argc, argv);
    if (configPath.isEmpty()) {
        std::cerr << "cannot find config/tariff.json (put config next to exe or pass its path)\n";
        return pauseOnlyForDoubleClick(2, argc);
    }
    const auto loaded = loadTariffConfig(configPath);
    if (!loaded.ok()) {
        std::cerr << "cannot load tariff config: " << loaded.message << "\n";
        return pauseOnlyForDoubleClick(1, argc);
    }
    Checks checks;
    testCheckInStartAndSettlement(checks, *loaded);
    testCancellationAndInvalidInputs(checks, *loaded);
    testExpiryReleasesAndKeepsCharging(checks, *loaded);
    testSettlementRollback(checks, *loaded);
    testIndexesAndHeap(checks, *loaded);
    if (checks.failed != 0) {
        std::cout << "charging_data D3 tests: FAIL (" << checks.failed << " failed, "
                  << checks.passed << " passed)\n";
        return pauseOnlyForDoubleClick(1, argc);
    }
    std::cout << "charging_data D3 tests: PASS (" << checks.passed << " checks)\n";
    return pauseOnlyForDoubleClick(0, argc);
}
