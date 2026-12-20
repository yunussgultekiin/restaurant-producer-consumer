#pragma once

#include "domain.hpp"

#include <array>
#include <mutex>
#include <unordered_map>
#include <vector>

struct BlockTally {
    int count = 0;
    Milliseconds total{0};

    void add(Milliseconds waited) {
        ++count;
        total += waited;
    }
};

struct LedgerReport {
    int expectedOrders = 0;
    int producedOrders = 0;
    int deliveredOrders = 0;
    int lostOrders = 0;
    int duplicateOrders = 0;
    int phantomReads = 0;
    int peakOccupancy = 0;
    Milliseconds averageQueueWait{0};
    BlockTally waiterBlocks;
    BlockTally chefBlocks;
    std::array<int, kProducerCount> producedByWaiter{};
    std::array<int, kConsumerCount> takenByChef{};
    bool forcedShutdown = false;
};

class OrderLedger {
public:
    explicit OrderLedger(int expectedOrders);

    void recordProduced(const Order& order, TimePoint addedAt);
    void recordTaken(int chefNumber, const Order& order, TimePoint takenAt);
    void recordPhantomRead();
    void recordOccupancy(int occupied);
    void recordBlocked(Role role, Milliseconds waited);
    void recordActivity();
    void markForcedShutdown();

    TimePoint lastActivity() const;
    LedgerReport report() const;

private:
    struct Delivery {
        int orderId;
        TimePoint takenAt;
    };

    void touch();

    mutable std::mutex mutex_;
    LedgerReport counters_;
    std::unordered_map<int, TimePoint> addedAt_;
    std::vector<Delivery> deliveries_;
    TimePoint lastActivity_ = Clock::now();
};
