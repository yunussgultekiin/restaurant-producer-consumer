#include "order_ledger.hpp"

#include <algorithm>

OrderLedger::OrderLedger(int expectedOrders) {
    counters_.expectedOrders = expectedOrders;
}

void OrderLedger::recordProduced(const Order& order, TimePoint addedAt) {
    const std::lock_guard lock(mutex_);
    addedAt_.emplace(order.id, addedAt);
    ++counters_.producedByWaiter[order.waiterNumber - 1];
    touch();
}

void OrderLedger::recordTaken(int chefNumber, const Order& order, TimePoint takenAt) {
    const std::lock_guard lock(mutex_);
    deliveries_.push_back({order.id, takenAt});
    ++counters_.takenByChef[chefNumber - 1];
    touch();
}

void OrderLedger::recordPhantomRead() {
    const std::lock_guard lock(mutex_);
    ++counters_.phantomReads;
    touch();
}

void OrderLedger::recordOccupancy(int occupied) {
    const std::lock_guard lock(mutex_);
    counters_.peakOccupancy = std::max(counters_.peakOccupancy, occupied);
}

void OrderLedger::recordBlocked(Role role, Milliseconds waited) {
    const std::lock_guard lock(mutex_);
    touch();
    switch (role) {
        case Role::Waiter: counters_.waiterBlocks.add(waited); break;
        case Role::Chef: counters_.chefBlocks.add(waited); break;
        case Role::Manager: break;
    }
}

void OrderLedger::recordActivity() {
    const std::lock_guard lock(mutex_);
    touch();
}

void OrderLedger::markForcedShutdown() {
    const std::lock_guard lock(mutex_);
    counters_.forcedShutdown = true;
}

TimePoint OrderLedger::lastActivity() const {
    const std::lock_guard lock(mutex_);
    return lastActivity_;
}

LedgerReport OrderLedger::report() const {
    const std::lock_guard lock(mutex_);
    LedgerReport result = counters_;
    std::unordered_map<int, int> deliveryCounts;
    Milliseconds totalQueueWait{0};
    for (const auto& [orderId, takenAt] : deliveries_) {
        ++deliveryCounts[orderId];
        if (const auto added = addedAt_.find(orderId); added != addedAt_.end()) {
            totalQueueWait += std::chrono::duration_cast<Milliseconds>(takenAt - added->second);
        }
    }
    for (const auto& [orderId, count] : deliveryCounts) {
        result.duplicateOrders += count - 1;
    }
    const auto wasNeverDelivered = [&](const auto& entry) { return !deliveryCounts.contains(entry.first); };
    result.producedOrders = static_cast<int>(addedAt_.size());
    result.deliveredOrders = static_cast<int>(deliveryCounts.size());
    result.lostOrders = static_cast<int>(std::ranges::count_if(addedAt_, wasNeverDelivered));
    if (!deliveries_.empty()) {
        result.averageQueueWait = totalQueueWait / static_cast<int>(deliveries_.size());
    }
    return result;
}

void OrderLedger::touch() {
    lastActivity_ = Clock::now();
}
