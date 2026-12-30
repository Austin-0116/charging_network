#include "charging_data/charging_service.h"
#include "charging_data/in_memory_unit_of_work.h"
#include "charging_data/tariff_config.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "types.h"
#include "charging_data/unit_of_work.h"

namespace {

using charging::data::ChargingService;
using charging::data::InMemoryUnitOfWork;
using charging::data::loadTariffConfig;
using charging::data::parseTariffConfig;
using t06::ChargerRecord;
using t06::ChargerState;
using t06::CloseReason;
using t06::ErrorCode;
using t06::ReservationRecord;
using t06::ReservationStatus;
using t06::Result;
using t06::SiteType;
using t06::TariffConfig;

struct TestRun {
    int checks = 0;
    int failures = 0;

    void check(bool condition, const std::string &label)
    {
        ++checks;
        if (condition) {
            std::cout << "[PASS] " << label << "\n";
        } else {
            ++failures;
            std::cout << "[FAIL] " << label << "\n";
        }
    }
};

QJsonObject readValidRoot(const QString &path, TestRun &test)
{
    QFile file(path);
    const bool opened = file.open(QIODevice::ReadOnly);
    test.check(opened, "valid tariff.json can be opened");
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    test.check(parseError.error == QJsonParseError::NoError && document.isObject(),
               "valid tariff.json is a JSON object");
    return document.object();
}

QByteArray toJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

void mutateBand0(QJsonObject &root, const QString &key, const QJsonValue &value)
{
    QJsonArray bands = root.value(QStringLiteral("bands")).toArray();
    QJsonObject band = bands.at(0).toObject();
    band.insert(key, value);
    bands.replace(0, band);
    root.insert(QStringLiteral("bands"), bands);
}

void mutateHoliday0(QJsonObject &root, const QString &key, const QJsonValue &value)
{
    QJsonArray holidays = root.value(QStringLiteral("holidays")).toArray();
    QJsonObject holiday = holidays.at(0).toObject();
    holiday.insert(key, value);
    holidays.replace(0, holiday);
    root.insert(QStringLiteral("holidays"), holidays);
}

void expectConfigInvalid(TestRun &test, const QJsonObject &root, const std::string &fieldHint,
                         const std::string &label)
{
    const Result<TariffConfig> result = parseTariffConfig(toJson(root));
    test.check(!result.ok() && result.error == ErrorCode::InvalidInput
               && result.message.find(fieldHint) != std::string::npos, label);
}

void testTariffConfig(TestRun &test, const QJsonObject &validRoot, const QString &path)
{
    const Result<TariffConfig> loaded = loadTariffConfig(path);
    test.check(loaded.ok(), "loadTariffConfig reads the repository config/tariff.json");
    if (!loaded.ok()) {
        return;
    }
    const TariffConfig &config = *loaded;
    test.check(config.bands.size() == 3, "example tariff has three bands");
    test.check(config.bands[0].startMinuteOfDay == 0 && config.bands[0].endMinuteOfDay == 420
               && config.bands[0].rateCentsPerKwh == 30 && config.bands[0].name == "谷电",
               "example off-peak band [0,420) costs 30 cents/kWh");
    test.check(config.bands[1].startMinuteOfDay == 420 && config.bands[1].endMinuteOfDay == 1380
               && config.bands[1].rateCentsPerKwh == 90 && config.bands[1].name == "峰电",
               "example peak band [420,1380) costs 90 cents/kWh");
    test.check(config.bands[2].startMinuteOfDay == 1380 && config.bands[2].endMinuteOfDay == 1440
               && config.bands[2].rateCentsPerKwh == 30,
               "example off-peak band [1380,1440) costs 30 cents/kWh");
    test.check(config.holidays.size() == 2 && config.holidays[0].date == "2027-01-01"
               && config.holidays[0].percent == 120 && config.holidays[1].date == "2027-02-06"
               && config.holidays[1].percent == 120,
               "example holiday rules are read as documented demonstration data");
    test.check(config.checkInLeadMinutes == 15 && config.defaultBufferMinutes == 10
               && config.graceMinutes == 10 && config.overtimeCentsPerMinute == 5
               && config.highwayPriorityWeight == 10 && config.vipPriorityWeight == 20,
               "all six frozen numeric defaults come from config/tariff.json");

    QJsonObject reordered = validRoot;
    QJsonArray bands = reordered.value(QStringLiteral("bands")).toArray();
    QJsonArray reversed;
    for (int i = bands.size() - 1; i >= 0; --i) {
        reversed.append(bands.at(i));
    }
    reordered.insert(QStringLiteral("bands"), reversed);
    test.check(parseTariffConfig(toJson(reordered)).ok(), "band order in JSON is irrelevant; the sorted timeline is validated");

    QJsonObject zeros = validRoot;
    for (const char *key : {"checkInLeadMinutes", "defaultBufferMinutes", "graceMinutes",
                            "overtimeCentsPerMinute", "highwayPriorityWeight", "vipPriorityWeight"}) {
        zeros.insert(QString::fromLatin1(key), 0);
    }
    test.check(parseTariffConfig(toJson(zeros)).ok(), "zero is accepted for every nonnegative numeric parameter");

    QJsonObject bad = validRoot;
    bad.insert(QStringLiteral("unexpectedKey"), 1);
    expectConfigInvalid(test, bad, "unexpectedKey", "unknown top-level key is InvalidInput and names the field");

    bad = validRoot;
    bad.remove(QStringLiteral("graceMinutes"));
    expectConfigInvalid(test, bad, "graceMinutes", "missing top-level key is InvalidInput and names the field");

    bad = validRoot;
    bad.insert(QStringLiteral("checkInLeadMinutes"), QStringLiteral("15"));
    expectConfigInvalid(test, bad, "checkInLeadMinutes", "wrong numeric type is InvalidInput and names the field");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("unexpected"), 1);
    expectConfigInvalid(test, bad, "bands[0].unexpected", "unknown band key is InvalidInput with an indexed path");

    {
        QJsonArray original = validRoot.value(QStringLiteral("bands")).toArray();
        QJsonObject first = original.at(0).toObject();
        first.remove(QStringLiteral("rateCentsPerKwh"));
        original.replace(0, first);
        bad = validRoot;
        bad.insert(QStringLiteral("bands"), original);
        expectConfigInvalid(test, bad, "bands[0].rateCentsPerKwh", "missing band key is InvalidInput with an indexed path");
    }

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("rateCentsPerKwh"), 1.5);
    expectConfigInvalid(test, bad, "bands[0].rateCentsPerKwh", "fractional band rate is InvalidInput");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("rateCentsPerKwh"), -1);
    expectConfigInvalid(test, bad, "bands[0].rateCentsPerKwh", "negative band rate is InvalidInput and names the field");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("name"), QStringLiteral("   "));
    expectConfigInvalid(test, bad, "bands[0].name", "blank band name is InvalidInput");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("endMinuteOfDay"), 419);
    expectConfigInvalid(test, bad, "bands", "a gap in the all-day bands is InvalidInput and names bands");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("endMinuteOfDay"), 421);
    expectConfigInvalid(test, bad, "bands", "overlapping bands are InvalidInput and name bands");

    bad = validRoot;
    mutateBand0(bad, QStringLiteral("startMinuteOfDay"), 420);
    expectConfigInvalid(test, bad, "bands[0]", "band with start >= end is InvalidInput");

    bad = validRoot;
    mutateHoliday0(bad, QStringLiteral("date"), QStringLiteral("2027-02-30"));
    expectConfigInvalid(test, bad, "holidays[0].date", "nonexistent holiday calendar date is InvalidInput");

    {
        QJsonArray holidays = validRoot.value(QStringLiteral("holidays")).toArray();
        QJsonObject duplicate = holidays.at(0).toObject();
        holidays.replace(1, duplicate);
        bad = validRoot;
        bad.insert(QStringLiteral("holidays"), holidays);
        expectConfigInvalid(test, bad, "holidays[1].date", "duplicate holiday date is InvalidInput and names the indexed date");
    }

    bad = validRoot;
    mutateHoliday0(bad, QStringLiteral("percent"), 99);
    expectConfigInvalid(test, bad, "holidays[0].percent", "holiday percent below 100 is InvalidInput");

    bad = validRoot;
    mutateHoliday0(bad, QStringLiteral("name"), QStringLiteral(""));
    expectConfigInvalid(test, bad, "holidays[0].name", "blank holiday name is InvalidInput");

    for (const char *key : {"checkInLeadMinutes", "defaultBufferMinutes", "graceMinutes",
                            "overtimeCentsPerMinute", "highwayPriorityWeight", "vipPriorityWeight"}) {
        bad = validRoot;
        bad.insert(QString::fromLatin1(key), -1);
        expectConfigInvalid(test, bad, key, std::string("negative numeric parameter is InvalidInput: ") + key);
    }

    test.check(!parseTariffConfig(QByteArray("{")).ok(), "malformed JSON is InvalidInput");
    const Result<TariffConfig> topLevelArray = parseTariffConfig(QByteArray("[]"));
    test.check(!topLevelArray.ok() && topLevelArray.error == ErrorCode::InvalidInput
               && topLevelArray.message.find("JSON 对象") != std::string::npos,
               "non-object root is InvalidInput with a Chinese message");
    test.check(!parseTariffConfig(QByteArray()).ok(), "empty JSON is InvalidInput");
    const Result<TariffConfig> missingFile = loadTariffConfig(path + QStringLiteral(".does-not-exist"));
    test.check(!missingFile.ok() && missingFile.error == ErrorCode::InvalidInput
               && !missingFile.message.empty(),
               "loadTariffConfig returns InvalidInput for an unreadable file");
}

void testListsAndReserve(TestRun &test, const TariffConfig &config)
{
    InMemoryUnitOfWork unit;
    ChargingService service(unit, config);

    const Result<std::vector<ChargerRecord>> allChargers = service.listChargers();
    test.check(allChargers.ok() && allChargers->size() == 8, "InMemory listChargers returns the 8 seeded chargers");
    if (allChargers.ok()) {
        bool ascending = true;
        for (std::size_t i = 0; i < allChargers->size(); ++i) {
            ascending = ascending && (*allChargers)[i].id == static_cast<std::int64_t>(i + 1);
        }
        test.check(ascending && (*allChargers)[0].code == "GF-F01"
                   && (*allChargers)[0].siteName == "沪宁高速阳澄湖服务区"
                   && (*allChargers)[0].siteType == SiteType::Highway
                   && (*allChargers)[0].kind == t06::ChargerKind::Fast
                   && (*allChargers)[0].ratedPowerW == 120000,
                   "listChargers is ordered by id and maps seed fields");
    }
    const Result<std::vector<ChargerRecord>> highway = service.listChargers(SiteType::Highway);
    test.check(highway.ok() && highway->size() == 4, "listChargers filters Highway chargers");
    if (highway.ok()) {
        bool onlyHighway = true;
        for (const ChargerRecord &charger : *highway) onlyHighway = onlyHighway && charger.siteType == SiteType::Highway;
        test.check(onlyHighway, "Highway filter returns only Highway chargers");
    }
    const Result<std::vector<ChargerRecord>> urbanIdle =
        service.listChargers(SiteType::Urban, ChargerState::Idle);
    test.check(urbanIdle.ok() && urbanIdle->size() == 4, "listChargers combines siteType and state filters");
    const Result<std::vector<ChargerRecord>> none =
        service.listChargers(SiteType::Urban, ChargerState::FaultMaintenance);
    test.check(none.ok() && none->empty(), "listChargers returns an empty vector for a nonmatching filter");

    const auto emptyReservations = service.listReservations();
    test.check(emptyReservations.ok() && emptyReservations->empty(), "fresh InMemory has no reservations");

    const Result<std::int64_t> first = service.reserve(1, "  沪A12345  ", 600, 660, 500);
    test.check(first.ok() && *first == 1, "reserve returns new id 1 on charger 1 [600,660) now=500");
    const auto firstStored = service.listReservations(1, std::string("沪A12345"), ReservationStatus::Pending);
    test.check(firstStored.ok() && firstStored->size() == 1, "new reservation is listed as Pending and plate is trimmed");
    if (firstStored.ok() && !firstStored->empty()) {
        const ReservationRecord &record = firstStored->front();
        test.check(record.id == 1 && record.chargerId == 1 && record.plate == "沪A12345"
                   && record.startAt == 600 && record.endAt == 660 && record.status == ReservationStatus::Pending
                   && record.createdAt == 500 && record.bufferMinutes == config.defaultBufferMinutes,
                   "new reservation has exact id/charger/plate/range/status/createdAt/buffer fields");
        test.check(!record.checkedInAt.has_value() && !record.chargingStartedAt.has_value()
                   && !record.closedAt.has_value() && !record.closeReason.has_value()
                   && !record.energyWh.has_value() && !record.energyCents.has_value()
                   && !record.penaltyCents.has_value() && !record.totalCents.has_value()
                   && record.energySnapshotJson.empty(),
                   "new reservation leaves all later-lifecycle optional columns empty");
    }
    const auto stillIdle = service.listChargers(std::nullopt, ChargerState::Idle);
    test.check(stillIdle.ok() && stillIdle->size() == 8 && (*stillIdle)[0].state == ChargerState::Idle,
               "reserve Pending does not change charger state");

    const Result<std::int64_t> afterConflict = service.reserve(1, "沪C00001", 669, 700, 500);
    test.check(!afterConflict.ok() && afterConflict.error == ErrorCode::Conflict
               && afterConflict.conflictReservationId.has_value()
               && *afterConflict.conflictReservationId == 1 && afterConflict.message.find("冲突") != std::string::npos,
               "start 669 conflicts with [600,660) buffer 10 and returns conflicting reservation id 1");
    test.check(service.listReservations(1).value->size() == 1, "a conflicting reserve adds no reservation");

    const Result<std::int64_t> beforeConflict = service.reserve(1, "沪C00002", 551, 591, 500);
    test.check(!beforeConflict.ok() && beforeConflict.error == ErrorCode::Conflict
               && beforeConflict.conflictReservationId.has_value() && *beforeConflict.conflictReservationId == 1,
               "a new reservation ending 9 minutes before the old start also conflicts via the new buffer");

    const Result<std::int64_t> beforeOk = service.reserve(1, "沪C00003", 550, 590, 500);
    test.check(beforeOk.ok() && *beforeOk == 2, "new [550,590) is allowed exactly at the 10-minute buffer boundary");
    const Result<std::int64_t> afterOk = service.reserve(1, "沪B88888", 670, 700, 500);
    test.check(afterOk.ok() && *afterOk == 3, "new [670,700) is allowed exactly when the old buffered occupancy ends");
    const Result<std::int64_t> otherCharger = service.reserve(2, "沪A12345", 600, 620, 500);
    test.check(otherCharger.ok() && *otherCharger == 4, "same interval on another charger is allowed");

    const auto ordered = service.listReservations();
    test.check(ordered.ok() && ordered->size() == 4, "four reservations are listed after successful reserves");
    if (ordered.ok() && ordered->size() == 4) {
        test.check((*ordered)[0].id == 2 && (*ordered)[1].id == 1 && (*ordered)[2].id == 3 && (*ordered)[3].id == 4,
                   "listReservations sorts by chargerId, then startAt, then id");
    }
    const auto byCharger = service.listReservations(std::optional<std::int64_t>(1));
    test.check(byCharger.ok() && byCharger->size() == 3, "listReservations filters by chargerId");
    const auto byPlate = service.listReservations(std::nullopt, std::optional<std::string>("沪A12345"));
    test.check(byPlate.ok() && byPlate->size() == 2, "listReservations filters by exact plate across chargers");
    const auto byStatus = service.listReservations(std::nullopt, std::nullopt, ReservationStatus::Pending);
    test.check(byStatus.ok() && byStatus->size() == 4, "listReservations filters by Pending status");
    const auto noCompleted = service.listReservations(std::nullopt, std::nullopt, ReservationStatus::Completed);
    test.check(noCompleted.ok() && noCompleted->empty(), "listReservations status filter returns no false rows");
    const auto combined = service.listReservations(1, std::optional<std::string>("沪A12345"), ReservationStatus::Pending);
    test.check(combined.ok() && combined->size() == 1 && (*combined)[0].id == 1,
               "listReservations combines chargerId, plate and status filters");
}

void testBufferSnapshotAndZero(TestRun &test, TariffConfig config)
{
    InMemoryUnitOfWork unit;
    ChargingService ten(unit, config);
    const auto old = ten.reserve(1, "沪D00001", 600, 660, 500);
    test.check(old.ok() && *old == 1, "buffer=10 baseline reserve succeeds");

    TariffConfig zero = config;
    zero.defaultBufferMinutes = 0;
    ChargingService noBuffer(unit, zero);
    const auto blockedByOldSnapshot = noBuffer.reserve(1, "沪D00002", 665, 700, 500);
    test.check(!blockedByOldSnapshot.ok() && blockedByOldSnapshot.error == ErrorCode::Conflict
               && blockedByOldSnapshot.conflictReservationId.has_value() && *blockedByOldSnapshot.conflictReservationId == 1,
               "changing config buffer to 0 does not weaken the existing reservation buffer snapshot of 10");
    const auto exactBoundary = noBuffer.reserve(1, "沪D00003", 670, 700, 500);
    test.check(exactBoundary.ok() && *exactBoundary == 2, "with new buffer 0, [670,700) succeeds after old buffer 10 ends");
    const auto rows = noBuffer.listReservations(1);
    test.check(rows.ok() && rows->size() == 2 && (*rows)[0].bufferMinutes == 10 && (*rows)[1].bufferMinutes == 0,
               "each reservation keeps its own creation-time buffer snapshot");

    InMemoryUnitOfWork zeroUnit;
    ChargingService zeroService(zeroUnit, zero);
    const auto adjacent1 = zeroService.reserve(1, "沪E00001", 600, 660, 500);
    const auto adjacent2 = zeroService.reserve(1, "沪E00002", 660, 720, 500);
    test.check(adjacent1.ok() && adjacent2.ok() && *adjacent2 == 2,
               "buffer=0 allows two reservations to touch at 660 with no gap or overlap");
}

void testExpiry(TestRun &test, const TariffConfig &config)
{
    InMemoryUnitOfWork unit;
    ChargingService service(unit, config);
    const auto old = service.reserve(1, "沪F00001", 600, 660, 500);
    test.check(old.ok(), "expiry fixture reservation is created");
    const auto stillActive = service.reserve(1, "沪F00002", 600, 660, 659);
    test.check(!stillActive.ok() && stillActive.error == ErrorCode::Conflict
               && stillActive.conflictReservationId.has_value() && *stillActive.conflictReservationId == 1,
               "a Pending reservation is not expired at now=endAt-1");
    const auto replacement = service.reserve(1, "沪F00002", 600, 660, 660);
    test.check(replacement.ok() && *replacement == 2,
               "now=endAt expires overdue Pending in the write transaction and the freed slot is reservable");
    const auto rows = service.listReservations(1);
    test.check(rows.ok() && rows->size() == 2, "expired and replacement reservations are both retained");
    if (rows.ok() && rows->size() == 2) {
        const ReservationRecord &expired = (*rows)[0];
        const ReservationRecord &current = (*rows)[1];
        test.check(expired.id == 1 && expired.status == ReservationStatus::Expired
                   && expired.closedAt.has_value() && *expired.closedAt == 660
                   && expired.closeReason.has_value() && *expired.closeReason == CloseReason::Expired,
                   "expired Pending becomes Expired with closedAt=now and closeReason=Expired");
        test.check(current.id == 2 && current.status == ReservationStatus::Pending
                   && current.createdAt == 660 && current.startAt == 600 && current.endAt == 660,
                   "replacement after expiry is Pending with its own createdAt and requested range");
    }

    std::vector<ChargerRecord> chargers = charging::data::makeSeedChargerRecords();
    chargers[0].state = ChargerState::Reserved;
    ReservationRecord checkedIn;
    checkedIn.id = 1;
    checkedIn.chargerId = 1;
    checkedIn.plate = "沪G00001";
    checkedIn.startAt = 600;
    checkedIn.endAt = 660;
    checkedIn.bufferMinutes = 10;
    checkedIn.status = ReservationStatus::CheckedIn;
    checkedIn.createdAt = 500;
    checkedIn.checkedInAt = 605;
    InMemoryUnitOfWork expiring(std::move(chargers), std::vector<ReservationRecord>{checkedIn});
    ChargingService expiringService(expiring, config);
    const auto afterCheckedIn = expiringService.reserve(1, "沪G00002", 660, 720, 660);
    test.check(afterCheckedIn.ok() && *afterCheckedIn == 2,
               "checked-in expiry releases the Reserved charger and frees the slot for a new Pending");
    const auto afterRows = expiringService.listReservations(1);
    if (afterRows.ok() && afterRows->size() == 2) {
        test.check((*afterRows)[0].status == ReservationStatus::Expired
                   && (*afterRows)[0].closedAt.has_value() && *(*afterRows)[0].closedAt == 660
                   && (*afterRows)[0].closeReason.has_value() && *(*afterRows)[0].closeReason == CloseReason::Expired,
                   "overdue CheckedIn record becomes Expired with the transaction now");
        test.check((*afterRows)[1].status == ReservationStatus::Pending, "new record after CheckedIn expiry is Pending");
    }
    const auto afterChargers = expiringService.listChargers(std::nullopt, ChargerState::Idle);
    test.check(afterChargers.ok() && afterChargers->size() == 8,
               "all chargers are Idle after the only CheckedIn reservation expires and is released");

    std::vector<ChargerRecord> chargingFixture = charging::data::makeSeedChargerRecords();
    chargingFixture[1].state = ChargerState::Charging;
    ReservationRecord charging;
    charging.id = 1;
    charging.chargerId = 2;
    charging.plate = "沪H00001";
    charging.startAt = 600;
    charging.endAt = 660;
    charging.bufferMinutes = 10;
    charging.status = ReservationStatus::Charging;
    charging.createdAt = 500;
    InMemoryUnitOfWork chargingUnit(std::move(chargingFixture), std::vector<ReservationRecord>{charging});
    ChargingService chargingService(chargingUnit, config);
    const auto duringCharging = chargingService.reserve(2, "沪H00002", 620, 640, 1000);
    test.check(!duringCharging.ok() && duringCharging.error == ErrorCode::Conflict,
               "Charging is never auto-expired at now>endAt; its buffered interval still conflicts");
    const auto chargingRows = chargingService.listReservations(2);
    test.check(chargingRows.ok() && chargingRows->size() == 1
               && (*chargingRows)[0].status == ReservationStatus::Charging
               && !(*chargingRows)[0].closedAt.has_value(),
               "Charging record remains Charging with no close time after the rejected reserve");
}

void testInvalidInputs(TestRun &test, const TariffConfig &config)
{
    InMemoryUnitOfWork unit;
    ChargingService service(unit, config);
    auto expectInvalid = [&](const Result<std::int64_t> &result, const std::string &label) {
        test.check(!result.ok() && result.error == ErrorCode::InvalidInput && !result.message.empty(), label);
    };
    expectInvalid(service.reserve(0, "沪J00001", 600, 660, 500), "chargerId 0 is InvalidInput");
    expectInvalid(service.reserve(-7, "沪J00001", 600, 660, 500), "negative chargerId is InvalidInput");
    expectInvalid(service.reserve(1, "   ", 600, 660, 500), "blank plate is InvalidInput");
    expectInvalid(service.reserve(1, std::string(17, 'A'), 600, 660, 500), "plate longer than 16 characters is InvalidInput");
    expectInvalid(service.reserve(1, "沪J00001", -1, 10, 500), "negative startAt is InvalidInput");
    expectInvalid(service.reserve(1, "沪J00001", 600, 600, 500), "startAt == endAt is InvalidInput");
    expectInvalid(service.reserve(1, "沪J00001", 700, 600, 500), "startAt > endAt is InvalidInput");
    expectInvalid(service.reserve(1, "沪J00001", 600, 660, -1), "negative now is InvalidInput");
    const auto notFound = service.reserve(999, "沪J00001", 600, 660, 500);
    test.check(!notFound.ok() && notFound.error == ErrorCode::ChargerNotFound
               && notFound.message.find("999") != std::string::npos,
               "unknown chargerId returns ChargerNotFound and names the id");
    test.check(service.listReservations().ok() && service.listReservations()->empty(),
               "all rejected inputs leave zero reservations");
    test.check(service.reserve(1, "沪J00001", 600, 660, 500).ok(),
               "the connection is usable after invalid-input rejections (no stuck transaction)");

    std::vector<ChargerRecord> chargers = charging::data::makeSeedChargerRecords();
    chargers[0].state = ChargerState::FaultMaintenance;
    InMemoryUnitOfWork faultUnit(std::move(chargers));
    ChargingService faultService(faultUnit, config);
    const auto fault = faultService.reserve(1, "沪J00002", 600, 660, 500);
    test.check(!fault.ok() && fault.error == ErrorCode::IllegalChargerState
               && fault.message.find("故障维修") != std::string::npos,
               "FaultMaintenance charger returns IllegalChargerState with Chinese message");
    test.check(faultService.listReservations().ok() && faultService.listReservations()->empty(),
               "FaultMaintenance rejection leaves no reservation");
}

enum class Injection { None, FailAfterInsert, FailCommit, ThrowAfterInsert };

class TrackingUnitOfWork final : public charging::data::IUnitOfWork {
public:
    explicit TrackingUnitOfWork(Injection injection) : injection_(injection) {}

    void setInjection(Injection injection) { injection_ = injection; }
    int beginCalls() const { return begins_; }
    int commitCalls() const { return commits_; }
    int rollbackCalls() const { return rollbacks_; }
    int insertCalls() const { return inserts_; }

    t06::Result<std::vector<ChargerRecord>> listChargers(std::optional<SiteType> siteType,
                                                          std::optional<ChargerState> state) override
    { return inner_.listChargers(siteType, state); }
    t06::Result<std::vector<ReservationRecord>> listReservations(
        std::optional<std::int64_t> chargerId, std::optional<std::string> plate,
        std::optional<ReservationStatus> status) override
    { return inner_.listReservations(chargerId, plate, status); }
    t06::Result<void> beginTransaction() override
    {
        ++begins_;
        return inner_.beginTransaction();
    }
    t06::Result<void> commitTransaction() override
    {
        ++commits_;
        if (injection_ == Injection::FailCommit) {
            return t06::Result<void>::failure(ErrorCode::DatabaseFailure, "故障注入：提交失败");
        }
        return inner_.commitTransaction();
    }
    void rollbackTransaction() noexcept override
    {
        ++rollbacks_;
        inner_.rollbackTransaction();
    }
    t06::Result<ChargerRecord> lockChargerForUpdate(std::int64_t chargerId) override
    { return inner_.lockChargerForUpdate(chargerId); }
    t06::Result<ChargerRecord> expireOverdueForCharger(std::int64_t chargerId, std::int64_t now) override
    { return inner_.expireOverdueForCharger(chargerId, now); }
    t06::Result<std::vector<ReservationRecord>> listActiveReservationsForChargerForUpdate(
        std::int64_t chargerId) override
    { return inner_.listActiveReservationsForChargerForUpdate(chargerId); }
    t06::Result<std::int64_t> insertReservation(const ReservationRecord &record) override
    {
        ++inserts_;
        const t06::Result<std::int64_t> result = inner_.insertReservation(record);
        if (!result.ok()) {
            return result;
        }
        if (injection_ == Injection::FailAfterInsert) {
            return t06::Result<std::int64_t>::failure(ErrorCode::DatabaseFailure,
                                                      "故障注入：INSERT 成功后返回失败");
        }
        if (injection_ == Injection::ThrowAfterInsert) {
            throw std::runtime_error("故障注入：INSERT 后抛出异常");
        }
        return result;
    }

    t06::Result<ReservationRecord> getReservation(std::int64_t reservationId) override
    { return inner_.getReservation(reservationId); }
    t06::Result<void> updateReservation(const ReservationRecord &record) override
    { return inner_.updateReservation(record); }
    t06::Result<void> updateChargerState(std::int64_t chargerId, t06::ChargerState state) override
    { return inner_.updateChargerState(chargerId, state); }
    t06::Result<void> insertFeeLines(std::int64_t reservationId,
                                      const std::vector<t06::FeeLine> &lines) override
    { return inner_.insertFeeLines(reservationId, lines); }
    t06::Result<std::vector<t06::FeeLine>> listFeeLines(std::int64_t reservationId) override
    { return inner_.listFeeLines(reservationId); }
    t06::Result<std::vector<t06::WorkOrder>> listWorkOrders() override
    { return inner_.listWorkOrders(); }

private:
    InMemoryUnitOfWork inner_;
    Injection injection_;
    int begins_ = 0;
    int commits_ = 0;
    int rollbacks_ = 0;
    int inserts_ = 0;
};

void testRollbackGuard(TestRun &test, const TariffConfig &config)
{
    {
        TrackingUnitOfWork unit(Injection::None);
        ChargingService service(unit, config);
        const auto created = service.reserve(1, "沪K00001", 600, 660, 500);
        test.check(created.ok() && unit.beginCalls() == 1 && unit.commitCalls() == 1
                   && unit.rollbackCalls() == 0 && unit.listReservations(std::nullopt, std::nullopt, std::nullopt)->size() == 1,
                   "success path begins, commits once, never rolls back and persists the reservation");
        const auto conflict = service.reserve(1, "沪K00002", 650, 700, 500);
        test.check(!conflict.ok() && conflict.error == ErrorCode::Conflict
                   && unit.beginCalls() == 2 && unit.commitCalls() == 1 && unit.rollbackCalls() == 1
                   && unit.listReservations(std::nullopt, std::nullopt, std::nullopt)->size() == 1,
                   "Conflict path rolls back the transaction and keeps only the original row");
    }

    for (const Injection mode : {Injection::FailAfterInsert, Injection::FailCommit,
                                  Injection::ThrowAfterInsert}) {
        const char *name = mode == Injection::FailAfterInsert ? "insert-return-failure"
                         : mode == Injection::FailCommit ? "commit-failure" : "post-insert-exception";
        TrackingUnitOfWork unit(mode);
        ChargingService service(unit, config);
        const auto failed = service.reserve(1, "沪K00003", 600, 660, 500);
        test.check(!failed.ok() && failed.error == ErrorCode::DatabaseFailure && unit.insertCalls() == 1
                   && unit.rollbackCalls() == 1 && unit.listReservations(std::nullopt, std::nullopt, std::nullopt)->empty(),
                   std::string("rollback guard undoes the inserted row after ") + name);
        unit.setInjection(Injection::None);
        const auto retry = service.reserve(1, "沪K00003", 600, 660, 500);
        test.check(retry.ok() && *retry == 1 && unit.listReservations(std::nullopt, std::nullopt, std::nullopt)->size() == 1,
                   std::string("transaction is not left active after ") + name + "; retry succeeds with id 1");
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc < 2) {
        std::cerr << "usage: charging_data_d2_tests <path-to-config/tariff.json>\n";
        return 2;
    }
    TestRun test;
    const QJsonObject validRoot = readValidRoot(QString::fromLocal8Bit(argv[1]), test);
    if (!test.failures) {
        const Result<TariffConfig> loaded = loadTariffConfig(QString::fromLocal8Bit(argv[1]));
        if (loaded.ok()) {
            testTariffConfig(test, validRoot, QString::fromLocal8Bit(argv[1]));
            testListsAndReserve(test, *loaded);
            testBufferSnapshotAndZero(test, *loaded);
            testExpiry(test, *loaded);
            testInvalidInputs(test, *loaded);
            testRollbackGuard(test, *loaded);
        }
    }
    if (test.failures != 0) {
        std::cout << "charging_data D2 tests: FAIL (" << test.failures << " of " << test.checks << ")\n";
        return 1;
    }
    std::cout << "charging_data D2 tests: PASS (" << test.checks << " checks)\n";
    return 0;
}
