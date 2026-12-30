#pragma once

#include <QDateTime>
#include <cstdint>

// 只调整界面共用的偏移量。测试可注入固定的分钟源，不改变系统时间。
class DemoClock {
public:
    using Source = std::int64_t (*)();

    DemoClock() = default;
    explicit DemoClock(Source source) : m_source(source) {}
    std::int64_t now() const { return m_source() + m_offset; }
    void advance(int minutes) { m_offset += minutes; }
    void reset() { m_offset = 0; }

private:
    Source m_source = []() -> std::int64_t { return QDateTime::currentSecsSinceEpoch() / 60; };
    std::int64_t m_offset = 0;
};
