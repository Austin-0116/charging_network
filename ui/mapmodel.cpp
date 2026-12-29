#include "mapmodel.h"
#include <limits>
#include <unordered_map>

t06::ChargerState ChargerCard::displayState() const
{
    using namespace t06;
    // reserve 不改变桩状态。只有当前时段的预约占用地图名额，未来预约不占用。
    if (charger.state != ChargerState::Idle || !current)
        return charger.state;
    return current->status == ReservationStatus::Charging
        ? ChargerState::Charging : ChargerState::Reserved;
}

MapResult buildMap(const std::vector<t06::ChargerRecord> &chargers,
                   const std::vector<t06::ReservationRecord> &reservations,
                   std::int64_t now)
{
    using namespace t06;
    if (chargers.empty())
        return MapResult::failure(ErrorCode::InvalidInput, "未找到充电桩，请检查站点数据。");

    std::vector<ChargerCard> cards;
    std::unordered_map<std::int64_t, std::size_t> index;
    for (const auto &charger : chargers) {
        if (charger.id <= 0 || charger.code.empty() || charger.siteName.empty()
            || charger.ratedPowerW <= 0 || !index.emplace(charger.id, cards.size()).second)
            return MapResult::failure(ErrorCode::InvalidInput, "充电桩资料不完整或编号重复。");
        cards.push_back({charger, {}, {}});
    }

    // 先标出实际占桩的单，提前签到和超时充电也应显示为当前预约。
    for (const auto &r : reservations) {
        if (!isActiveReservation(r.status))
            continue;
        const auto pos = index.find(r.chargerId);
        if (pos == index.end() || r.id <= 0 || r.startAt < 0 || r.endAt <= r.startAt
            || r.endAt > std::numeric_limits<std::int64_t>::max() / 60000)
            return MapResult::failure(ErrorCode::InvalidInput, "预约缺少对应的充电桩或有效时段。");
        if (r.status == ReservationStatus::Charging
            || (r.status == ReservationStatus::CheckedIn && now < r.endAt)) {
            auto &card = cards[pos->second];
            if (card.current)
                return MapResult::failure(ErrorCode::InvalidInput, "同一充电桩存在多条占用记录。");
            card.current = r;
        }
    }

    // 服务按开始时间排序。上一单超时占桩时，已到点的待签到单仍列为下一单。
    for (const auto &r : reservations) {
        if (r.status != ReservationStatus::Pending || r.endAt <= now)
            continue;
        auto &card = cards[index.at(r.chargerId)];
        if (!card.current && r.startAt <= now)
            card.current = r;
        else if (!card.next)
            card.next = r;
    }
    return MapResult::success(std::move(cards));
}

MapResult loadMap(charging::data::ChargingService &service, std::int64_t now)
{
    const auto chargers = service.listChargers();
    if (!chargers.ok())
        return MapResult::failure(chargers.error, chargers.message);
    const auto reservations = service.listReservations();
    if (!reservations.ok())
        return MapResult::failure(reservations.error, reservations.message);
    return buildMap(*chargers, *reservations, now);
}
