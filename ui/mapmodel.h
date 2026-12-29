#pragma once

#include "core.h"
#include "charging_data/charging_service.h"
#include <optional>
#include <vector>

// 保留服务返回的原始桩记录，卡片和分区统计共用地图显示状态。
struct ChargerCard {
    t06::ChargerRecord charger;
    std::optional<t06::ReservationRecord> current;
    std::optional<t06::ReservationRecord> next;

    t06::ChargerState displayState() const;
};

using MapResult = t06::Result<std::vector<ChargerCard>>;

MapResult buildMap(const std::vector<t06::ChargerRecord> &chargers,
                   const std::vector<t06::ReservationRecord> &reservations,
                   std::int64_t now);

MapResult loadMap(charging::data::ChargingService &service, std::int64_t now);
