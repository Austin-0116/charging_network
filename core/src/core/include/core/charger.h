#pragma once

#include <memory>

#include "core/types.h"

// ============================================================
// Charger 抽象基类与 FastCharger / SlowCharger
//
// 依据：
// - T06-充电网6天设计书.md §4.2（Charger 抽象基类、kind/ratedPowerW、公共只读属性）
// - T06-充电网10天从零学习与实施方案.md §4.7（虚析构、override、unique_ptr）
//
// 约定：额定功率来自桩记录，不写死两类固定瓦数；状态变更须经状态机校验后调用。
// ============================================================

namespace t06 {

class Charger {
public:
    virtual ~Charger() = default;

    virtual ChargerKind kind() const = 0;
    virtual int ratedPowerW() const = 0;

    std::int64_t id() const { return id_; }
    const std::string &code() const { return code_; }
    const std::string &siteName() const { return siteName_; }
    SiteType siteType() const { return siteType_; }
    ChargerState state() const { return state_; }

    // 仅用于 data 层在事务内应用已通过状态机校验的结果；不在此类内自行判断合法性。
    void setState(ChargerState state) { state_ = state; }

protected:
    Charger(std::int64_t id, std::string code, std::string siteName,
            SiteType siteType, int ratedPowerW, ChargerState state);

private:
    std::int64_t id_;
    std::string code_;
    std::string siteName_;
    SiteType siteType_;
    int ratedPowerW_;
    ChargerState state_;
};

class FastCharger final : public Charger {
public:
    explicit FastCharger(const ChargerRecord &record);
    ChargerKind kind() const override { return ChargerKind::Fast; }
    int ratedPowerW() const override { return ratedPowerW_; }

private:
    int ratedPowerW_;
};

class SlowCharger final : public Charger {
public:
    explicit SlowCharger(const ChargerRecord &record);
    ChargerKind kind() const override { return ChargerKind::Slow; }
    int ratedPowerW() const override { return ratedPowerW_; }

private:
    int ratedPowerW_;
};

// 按桩记录构造对应多态对象；非法记录（id<=0、空桩号、空站名、额定功率<=0）返回 InvalidInput。
Result<std::unique_ptr<Charger>> makeCharger(const ChargerRecord &record);

}  // namespace t06
