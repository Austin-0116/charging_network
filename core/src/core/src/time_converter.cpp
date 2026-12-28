#include "core/time_converter.h"

#include <cstdio>

namespace t06 {

namespace {

// 公历日期 <-> 天数（Howard Hinnant 的 civil_from_days / days_from_civil 算法），
// 纯整数、无时区数据库依赖，适合 1970 年后的 epoch 分钟。
std::int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned mp = static_cast<unsigned>(static_cast<int>(m) + (m > 2 ? -3 : 9));
    const unsigned doy = (153 * mp + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civilFromDays(std::int64_t z, int &y, unsigned &m, unsigned &d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(static_cast<std::int64_t>(yoe) + era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = static_cast<unsigned>(static_cast<int>(mp) + (mp < 10 ? 3 : -9));
    y += (m <= 2) ? 1 : 0;
}

std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b != 0 && ((a < 0) != (b < 0))) --q;
    return q;
}

bool isLeapYear(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int daysInMonth(int y, int m) {
    static const int kDays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && isLeapYear(y)) return 29;
    return kDays[m];
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

}  // namespace

std::string LocalMinute::dateString() const {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
    return std::string(buf);
}

LocalMinute ShanghaiLocalTimeConverter::toLocal(std::int64_t epochMinute) const {
    // Asia/Shanghai 固定 UTC+08:00（1991 年后无夏令时）。
    const std::int64_t shifted = epochMinute + 8 * 60;
    const std::int64_t days = floorDiv(shifted, 1440);
    const int minuteOfDay = static_cast<int>(shifted - days * 1440);

    LocalMinute out;
    unsigned m = 0, d = 0;
    civilFromDays(days, out.year, m, d);
    out.month = static_cast<int>(m);
    out.day = static_cast<int>(d);
    out.minuteOfDay = minuteOfDay;
    return out;
}

std::int64_t ShanghaiLocalTimeConverter::toEpoch(const LocalMinute &local) const {
    return daysFromCivil(local.year, static_cast<unsigned>(local.month),
                         static_cast<unsigned>(local.day)) * 1440
           + local.minuteOfDay - 8 * 60;
}

bool isValidDateString(const std::string &date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (std::size_t i = 0; i < 10; ++i) {
        if (i == 4 || i == 7) continue;
        if (!isDigit(date[i])) return false;
    }
    const int y = (date[0] - '0') * 1000 + (date[1] - '0') * 100 +
                  (date[2] - '0') * 10 + (date[3] - '0');
    const int m = (date[5] - '0') * 10 + (date[6] - '0');
    const int d = (date[8] - '0') * 10 + (date[9] - '0');
    if (m < 1 || m > 12) return false;
    if (d < 1 || d > daysInMonth(y, m)) return false;
    return true;
}

}  // namespace t06
