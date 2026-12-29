#pragma once

#include "core.h"
#include "charging_data/charging_service.h"
#include <optional>
#include <vector>

// 一次刷新生成一份展示快照。状态和功率只取自桩记录。
struct ChargerCard {
    t06::ChargerRecord charger;
    std::optional<t06::ReservationRecord> current;
    std::optional<t06::ReservationRecord> next;
};

using MapResult = t06::Result<std::vector<ChargerCard>>;

MapResult buildMap(const std::vector<t06::ChargerRecord> &chargers,
                   const std::vector<t06::ReservationRecord> &reservations,
                   std::int64_t now);

MapResult loadMap(charging::data::ChargingService &service, std::int64_t now);
