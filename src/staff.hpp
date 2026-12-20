#pragma once

#include "domain.hpp"
#include "event_log.hpp"
#include "order_buffer.hpp"
#include "order_ledger.hpp"

#include <atomic>
#include <random>
#include <stop_token>

struct StaffContext {
    OrderBuffer& buffer;
    OrderLedger& ledger;
    EventLog& log;
    ScenarioTiming timing;
    int ordersPerWaiter;
    unsigned baseSeed;
    std::atomic<int>& nextOrderId;
};

class Waiter {
public:
    Waiter(int number, const StaffContext& context);

    void run(std::stop_token token);

private:
    Order takeOrder();
    Milliseconds nextInterval();

    StaffId id_;
    const StaffContext& context_;
    std::mt19937 random_;
};

class Chef {
public:
    Chef(int number, const StaffContext& context);

    void run(std::stop_token token);

private:
    void recordTaken(const SlotEvent& event);
    void prepare(const Order& order);

    StaffId id_;
    const StaffContext& context_;
};

class Manager {
public:
    explicit Manager(const StaffContext& context);

    void closeShift();

private:
    StaffId id_{Role::Manager, 0};
    const StaffContext& context_;
};
