#include "core/active_index.h"

#include <algorithm>

#include "core/state_machine.h"

namespace t06 {

void ActiveReservationIndex::eraseFromMaps(const Entry &entry, std::int64_t reservationId) {
    const auto plateIt = byPlate_.find(entry.plate);
    if (plateIt != byPlate_.end()) {
        plateIt->second.erase(reservationId);
        if (plateIt->second.empty()) byPlate_.erase(plateIt);
    }
    const auto chargerIt = byCharger_.find(entry.chargerId);
    if (chargerIt != byCharger_.end()) {
        chargerIt->second.erase(reservationId);
        if (chargerIt->second.empty()) byCharger_.erase(chargerIt);
    }
}

void ActiveReservationIndex::add(const ReservationRecord &record) {
    if (!isActiveReservation(record.status)) return;
    if (meta_.find(record.id) != meta_.end()) return;  // 幂等

    Entry entry{record.plate, record.chargerId};
    meta_.emplace(record.id, entry);
    byPlate_[entry.plate].insert(record.id);
    byCharger_[entry.chargerId].insert(record.id);
}

void ActiveReservationIndex::remove(std::int64_t reservationId) {
    const auto it = meta_.find(reservationId);
    if (it == meta_.end()) return;
    eraseFromMaps(it->second, reservationId);
    meta_.erase(it);
}

void ActiveReservationIndex::clear() {
    byPlate_.clear();
    byCharger_.clear();
    meta_.clear();
}

void ActiveReservationIndex::rebuild(const std::vector<ReservationRecord> &records) {
    clear();
    for (const ReservationRecord &r : records) {
        add(r);
    }
}

std::vector<std::int64_t> ActiveReservationIndex::byPlate(const std::string &plate) const {
    const auto it = byPlate_.find(plate);
    if (it == byPlate_.end()) return {};
    return std::vector<std::int64_t>(it->second.begin(), it->second.end());
}

std::vector<std::int64_t> ActiveReservationIndex::byCharger(std::int64_t chargerId) const {
    const auto it = byCharger_.find(chargerId);
    if (it == byCharger_.end()) return {};
    return std::vector<std::int64_t>(it->second.begin(), it->second.end());
}

}  // namespace t06
