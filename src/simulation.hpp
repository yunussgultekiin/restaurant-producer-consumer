#pragma once

#include "domain.hpp"
#include "event_log.hpp"
#include "order_buffer.hpp"
#include "order_ledger.hpp"
#include "staff.hpp"

#include <atomic>
#include <thread>
#include <vector>

class Simulation {
public:
    Simulation(const SimulationConfig& config, bool colored);

    LedgerReport run();

private:
    bool kitchenStalled() const;
    void awaitChefs(std::vector<std::jthread>& chefThreads);

    OrderBuffer buffer_;
    OrderLedger ledger_;
    EventLog log_;
    std::atomic<int> nextOrderId_{1};
    std::atomic<int> finishedChefs_{0};
    StaffContext context_;
};
