#pragma once

#include <cstdint>
#include <string>

#include "core/types.h"

// ============================================================
// Asia/Shanghai 本地时间转换（纯 C++17，不依赖 Qt/时区数据库）
//
// 依据：
// - T06-充电网6天设计书.md §2.1 / §3.1（核心用 epoch 分钟，
//   仅显示、解析日期和按本地日期判断节假日时转 Asia/Shanghai）
// - T06-充电网10天从零学习与实施方案.md §2.1（固定 Asia/Shanghai、无夏令时）
//
// 设计取舍：core 不链接 Qt，但切片必须知道峰谷边界与节假日日期，
// 因此定义 ILocalTimeConverter 接口；默认提供固定 UTC+08:00 的纯算法实现，
// data/UI 适配层也可注入自己的实现。核心规则只处理整数分钟。
// ============================================================

namespace t06 {

struct LocalMinute {
    int year = 1970;
    int month = 1;
    int day = 1;
    int minuteOfDay = 0;  // [0, 1439]

    // YYYY-MM-DD，用于匹配 HolidayRule::date。
    std::string dateString() const;
};

class ILocalTimeConverter {
public:
    virtual ~ILocalTimeConverter() = default;
    virtual LocalMinute toLocal(std::int64_t epochMinute) const = 0;
    virtual std::int64_t toEpoch(const LocalMinute &local) const = 0;
};

class ShanghaiLocalTimeConverter final : public ILocalTimeConverter {
public:
    LocalMinute toLocal(std::int64_t epochMinute) const override;
    std::int64_t toEpoch(const LocalMinute &local) const override;
};

// 校验 YYYY-MM-DD 是否为合法公历日期（含闰年与月份天数）。
bool isValidDateString(const std::string &date);

}  // namespace t06
