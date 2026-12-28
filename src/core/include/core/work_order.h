#pragma once

#include <vector>

#include "core/types.h"

// ============================================================
// 抢修工单优先级、最大堆与堆顶规则
//
// 依据：
// - T06-充电网6天设计书.md §5.4 / §7.1
// - T06-充电网10天从零学习与实施方案.md §4.9（priority_queue 比较器）
//
// priority = (siteType==Highway ? highwayPriorityWeight : 0)
//          + (vipFlag ? vipPriorityWeight : 0)
// 排序：priority 大者先；同分 reportedAt 早者先；再按 id 小者先。
// 优先级是报障时计算并入库的快照，配置变更不重写已入堆工单。
// ============================================================

namespace t06 {

int computeWorkOrderPriority(SiteType siteType, bool vipFlag, const TariffConfig &config);

// 使用 WorkOrderMaxHeap 的唯一合法口径：只能完成堆顶。
// isTopOfHeap 由 data 层以数据库为准重建堆后判定。
Error validateTopOfRepair(const WorkOrder &order, bool isTopOfHeap);

// 从 Open 工单列表按最大堆顺序取出 id 序列（用于测试与重建核对）。
std::vector<std::int64_t> orderedWorkOrderIds(const std::vector<WorkOrder> &openOrders);

}  // namespace t06
