#include "core/charger.h"

#include <utility>

namespace t06 {

Charger::Charger(std::int64_t id, std::string code, std::string siteName,
                 SiteType siteType, int ratedPowerW, ChargerState state)
    : id_(id),
      code_(std::move(code)),
      siteName_(std::move(siteName)),
      siteType_(siteType),
      ratedPowerW_(ratedPowerW),
      state_(state) {}

FastCharger::FastCharger(const ChargerRecord &record)
    : Charger(record.id, record.code, record.siteName, record.siteType,
              record.ratedPowerW, record.state),
      ratedPowerW_(record.ratedPowerW) {}

SlowCharger::SlowCharger(const ChargerRecord &record)
    : Charger(record.id, record.code, record.siteName, record.siteType,
              record.ratedPowerW, record.state),
      ratedPowerW_(record.ratedPowerW) {}

Result<std::unique_ptr<Charger>> makeCharger(const ChargerRecord &record) {
    if (record.id <= 0 || record.code.empty() || record.siteName.empty() || record.ratedPowerW <= 0) {
        return Result<std::unique_ptr<Charger>>::failure(
            ErrorCode::InvalidInput, "充电桩记录非法：id 需为正、桩号/站名不能为空、额定功率必须为正");
    }
    if (record.kind == ChargerKind::Fast) {
        return Result<std::unique_ptr<Charger>>::success(std::make_unique<FastCharger>(record));
    }
    if (record.kind == ChargerKind::Slow) {
        return Result<std::unique_ptr<Charger>>::success(std::make_unique<SlowCharger>(record));
    }
    return Result<std::unique_ptr<Charger>>::failure(ErrorCode::InvalidInput, "未知充电桩类型");
}

}  // namespace t06
