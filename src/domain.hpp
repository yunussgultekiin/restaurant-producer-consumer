#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <string_view>
#include <variant>

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using Milliseconds = std::chrono::milliseconds;

constexpr int kProducerCount = 2;
constexpr int kConsumerCount = 3;
constexpr int kBufferCapacity = 5;

struct Dish {
    std::string_view name;
    Milliseconds prepTime;
};

inline constexpr std::array kMenu{
    Dish{"Lahmacun", Milliseconds{350}},
    Dish{"Adana Kebab", Milliseconds{650}},
    Dish{"Lentil Soup", Milliseconds{250}},
    Dish{"Stuffed Eggplant", Milliseconds{550}},
    Dish{"Minced Meat Pide", Milliseconds{450}},
    Dish{"Kunefe", Milliseconds{400}}
};

struct Order {
    int id;
    int waiterNumber;
    Dish dish;
};

struct EmptySlot {};
struct ShiftEnd {};

using Ticket = std::variant<EmptySlot, Order, ShiftEnd>;
using BufferSnapshot = std::array<Ticket, kBufferCapacity>;

template <typename... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

enum class Role { Waiter, Chef, Manager };

struct StaffId {
    Role role;
    int number;
};

enum class SyncMode { Safe, Unsafe };
enum class Scenario { Balanced, Rush, Quiet };

struct DurationRange {
    Milliseconds shortest;
    Milliseconds longest;
};

struct ScenarioTiming {
    DurationRange orderInterval;
    double prepTimeFactor;
};

struct SimulationConfig {
    int ordersPerWaiter;
    unsigned seed;
    Scenario scenario;
    SyncMode mode;
};

constexpr ScenarioTiming timingFor(Scenario scenario) {
    switch (scenario) {
        case Scenario::Rush: return {{Milliseconds{40}, Milliseconds{100}}, 1.5};
        case Scenario::Quiet: return {{Milliseconds{600}, Milliseconds{1000}}, 0.4};
        case Scenario::Balanced: break;
    }
    return {{Milliseconds{150}, Milliseconds{300}}, 1.0};
}

inline int occupiedSlots(const BufferSnapshot& snapshot) {
    const auto isOccupied = [](const Ticket& ticket) { return !std::holds_alternative<EmptySlot>(ticket); };
    return static_cast<int>(std::ranges::count_if(snapshot, isOccupied));
}
