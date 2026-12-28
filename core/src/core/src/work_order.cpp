#include "core/work_order.h"

#include "core/state_machine.h"

namespace t06 {

int computeWorkOrderPriority(SiteType siteType, bool vipFlag, const TariffConfig &config) {
    return (siteType == SiteType::Highway ? config.highwayPriorityWeight : 0)
           + (vipFlag ? config.vipPriorityWeight : 0);
}

Error validateTopOfRepair(const WorkOrder &order, bool isTopOfHeap) {
    if (order.status != WorkOrderStatus::Open) {
        return Error::fail(ErrorCode::IllegalWorkOrderState, "该工单已完成，不能重复抢修");
    }
    if (!isTopOfHeap) {
        return Error::fail(ErrorCode::NotTopOfHeap, "只能完成当前堆顶的抢修工单");
    }
    return Error::success();
}

std::vector<std::int64_t> orderedWorkOrderIds(const std::vector<WorkOrder> &openOrders) {
    WorkOrderMaxHeap heap;
    for (const WorkOrder &order : openOrders) {
        if (order.status == WorkOrderStatus::Open) {
            heap.push(order);
        }
    }
    std::vector<std::int64_t> ids;
    ids.reserve(heap.size());
    while (!heap.empty()) {
        ids.push_back(heap.top().id);
        heap.pop();
    }
    return ids;
}

}  // namespace t06
