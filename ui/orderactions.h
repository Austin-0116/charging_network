#pragma once

#include "types.h"
#include <functional>
#include <type_traits>

// 按冻结接口逐项绑定。D2 的服务只有 reserve，缺少的方法保持为空，界面禁用对应操作。
struct OrderActions {
    using Id = std::int64_t;
    using Action = std::function<t06::Result<void>(Id, Id)>;
    Action checkIn, cancel, startCharging;
    std::function<t06::Result<t06::Bill>(Id, Id)> finishAndSettle;
    std::function<t06::Result<t06::Bill>(Id)> getBill;

    template <class Service>
    static OrderActions from(Service &service)
    {
        OrderActions actions;
        bind(actions.checkIn, service, [](auto &s, Id id, Id now) -> decltype(s.checkIn(id, now)) {
            return s.checkIn(id, now);
        });
        bind(actions.cancel, service, [](auto &s, Id id, Id now) -> decltype(s.cancel(id, now)) {
            return s.cancel(id, now);
        });
        bind(actions.startCharging, service, [](auto &s, Id id, Id now) -> decltype(s.startCharging(id, now)) {
            return s.startCharging(id, now);
        });
        bind(actions.finishAndSettle, service, [](auto &s, Id id, Id now) -> decltype(s.finishAndSettle(id, now)) {
            return s.finishAndSettle(id, now);
        });
        bind(actions.getBill, service, [](auto &s, Id id) -> decltype(s.getBill(id)) {
            return s.getBill(id);
        });
        return actions;
    }

private:
    template <class R, class... Args, class Service, class Call>
    static void bind(std::function<R(Args...)> &action, Service &service, Call call)
    {
        if constexpr (std::is_invocable_r_v<R, Call, Service &, Args...>)
            action = [&service, call](Args... args) { return call(service, args...); };
    }
};
