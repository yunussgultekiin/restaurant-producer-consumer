#include "simulation.hpp"

namespace {

constexpr Milliseconds kWatchdogTick{100};
constexpr Milliseconds kStallTimeout{2000};

template <typename Staff>
std::vector<Staff> hire(int count, const StaffContext& context) {
    std::vector<Staff> staff;
    staff.reserve(static_cast<std::size_t>(count));
    for (int number = 1; number <= count; ++number) {
        staff.emplace_back(number, context);
    }
    return staff;
}

}

Simulation::Simulation(const SimulationConfig& config, bool colored)
    : buffer_(config.mode),
      ledger_(config.ordersPerWaiter * kProducerCount),
      log_(Clock::now(), colored),
      context_{buffer_, ledger_, log_, timingFor(config.scenario), config.ordersPerWaiter, config.seed, nextOrderId_} {}

LedgerReport Simulation::run() {
    std::vector<Chef> chefs = hire<Chef>(kConsumerCount, context_);
    std::vector<Waiter> waiters = hire<Waiter>(kProducerCount, context_);

    std::vector<std::jthread> chefThreads;
    for (Chef& chef : chefs) {
        chefThreads.emplace_back([this, &chef](std::stop_token token) {
            chef.run(token);
            ++finishedChefs_;
        });
    }
    std::vector<std::jthread> waiterThreads;
    for (Waiter& waiter : waiters) {
        waiterThreads.emplace_back([&waiter](std::stop_token token) { waiter.run(token); });
    }
    for (std::jthread& waiterThread : waiterThreads) {
        waiterThread.join();
    }

    Manager{context_}.closeShift();
    awaitChefs(chefThreads);
    return ledger_.report();
}

bool Simulation::kitchenStalled() const {
    return Clock::now() - ledger_.lastActivity() > kStallTimeout;
}

void Simulation::awaitChefs(std::vector<std::jthread>& chefThreads) {
    while (finishedChefs_ < kConsumerCount && !kitchenStalled()) {
        std::this_thread::sleep_for(kWatchdogTick);
    }
    if (finishedChefs_ < kConsumerCount) {
        ledger_.markForcedShutdown();
        for (std::jthread& chefThread : chefThreads) {
            chefThread.request_stop();
        }
    }
    for (std::jthread& chefThread : chefThreads) {
        chefThread.join();
    }
}
