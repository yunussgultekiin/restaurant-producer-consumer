#include "domain.hpp"
#include "event_log.hpp"
#include "order_ledger.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <format>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <unistd.h>

namespace {

constexpr int kDefaultOrdersPerWaiter = 6;
constexpr int kMaxOrdersPerWaiter = 50;
constexpr unsigned kDefaultSeed = 42;
constexpr int kExitPassed = 0;
constexpr int kExitVerificationFailed = 1;
constexpr int kExitUsageError = 2;
constexpr std::size_t kSummaryLabelWidth = 18;
constexpr std::size_t kOptionTokenWidth = 10;

template <typename Value>
struct NamedOption {
    std::string_view token;
    Value value;
    std::string_view description;
};

constexpr std::array kScenarioOptions{
    NamedOption<Scenario>{"balanced", Scenario::Balanced, "order and preparation rates are close"},
    NamedOption<Scenario>{"rush", Scenario::Rush, "rush hour: fast waiters, slow chefs → buffer fills up"},
    NamedOption<Scenario>{"quiet", Scenario::Quiet, "quiet hour: slow waiters, fast chefs → buffer drains"}
};

constexpr std::array kModeOptions{
    NamedOption<SyncMode>{"safe", SyncMode::Safe, "buffer access guarded by a mutex"},
    NamedOption<SyncMode>{"unsafe", SyncMode::Unsafe, "NO mutex, semaphores only → race condition"}
};

struct HelpRequested {};

using ParseOutcome = std::variant<SimulationConfig, HelpRequested>;

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Check {
    std::string description;
    bool passed;
};

template <typename Value, std::size_t Count>
using OptionTable = std::array<NamedOption<Value>, Count>;

template <typename Value, std::size_t Count>
Value findOption(const OptionTable<Value, Count>& options, std::string_view token, std::string_view flag) {
    const auto match = std::ranges::find(options, token, &NamedOption<Value>::token);
    if (match == options.end()) {
        throw UsageError(std::format("invalid value for {}: '{}'", flag, token));
    }
    return match->value;
}

template <typename Value, std::size_t Count>
const NamedOption<Value>& optionFor(const OptionTable<Value, Count>& options, Value value) {
    return *std::ranges::find(options, value, &NamedOption<Value>::value);
}

template <typename Number>
Number parseNumber(std::string_view text, std::string_view flag) {
    Number number{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw UsageError(std::format("{} expects a number, got '{}'", flag, text));
    }
    return number;
}

int parseOrderCount(std::string_view text) {
    const int count = parseNumber<int>(text, "--orders");
    if (count < 1 || count > kMaxOrdersPerWaiter) {
        throw UsageError(std::format("--orders must be between 1 and {}", kMaxOrdersPerWaiter));
    }
    return count;
}

ParseOutcome parseArguments(std::span<char* const> arguments) {
    SimulationConfig config{kDefaultOrdersPerWaiter, kDefaultSeed, Scenario::Balanced, SyncMode::Safe};
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view flag = arguments[index];
        if (flag == "--help" || flag == "-h") {
            return HelpRequested{};
        }
        if (index + 1 >= arguments.size()) {
            throw UsageError(std::format("unknown option or missing value: '{}'", flag));
        }
        const std::string_view value = arguments[++index];
        if (flag == "--orders") {
            config.ordersPerWaiter = parseOrderCount(value);
        } else if (flag == "--seed") {
            config.seed = parseNumber<unsigned>(value, flag);
        } else if (flag == "--scenario") {
            config.scenario = findOption(kScenarioOptions, value, flag);
        } else if (flag == "--mode") {
            config.mode = findOption(kModeOptions, value, flag);
        } else {
            throw UsageError(std::format("unknown option: '{}'", flag));
        }
    }
    return config;
}

template <typename Value, std::size_t Count>
void printOptionList(const OptionTable<Value, Count>& options) {
    for (const auto& option : options) {
        std::cout << "      " << padded(option.token, kOptionTokenWidth) << option.description << '\n';
    }
}

void printUsage() {
    std::cout << "Usage: ./restaurant [--orders N] [--seed S] [--scenario SCENARIO] [--mode MODE]\n\n"
              << "Restaurant order preparation system: 2 waiters (producers), 3 chefs (consumers), 5-slot buffer\n\n"
              << std::format("  --orders N     orders per waiter (1-{}, default {})\n",
                     kMaxOrdersPerWaiter,
                     kDefaultOrdersPerWaiter)
              << std::format("  --seed S       random seed (default {})\n", kDefaultSeed)
              << "  --scenario     speed scenario (default balanced)\n";
    printOptionList(kScenarioOptions);
    std::cout << "  --mode         synchronization mode (default safe)\n";
    printOptionList(kModeOptions);
    std::cout << "\nExit code: 0 verification passed, 1 verification failed, 2 usage error.\n";
}

void printRow(std::string_view label, std::string_view value) {
    std::cout << "  " << padded(label, kSummaryLabelWidth) << value << '\n';
}

void printTitle(std::string_view title, bool colored) {
    std::cout << paint(std::format("═══ {} ═══", title), Tone::Info, colored) << '\n';
}

void printHeader(const SimulationConfig& config, bool colored) {
    const auto& scenario = optionFor(kScenarioOptions, config.scenario);
    const auto& mode = optionFor(kModeOptions, config.mode);
    const Tone modeTone = config.mode == SyncMode::Unsafe ? Tone::Alert : Tone::Success;
    const int totalOrders = kProducerCount * config.ordersPerWaiter;
    const std::string staff = std::format("{} waiters · {} chefs · {}-slot buffer",
        kProducerCount,
        kConsumerCount,
        kBufferCapacity);
    const std::string orders = std::format("{} × {} = {}   seed: {}",
        kProducerCount,
        config.ordersPerWaiter,
        totalOrders,
        config.seed);

    printTitle("Restaurant Order Preparation System · Producer–Consumer", colored);
    printRow("Scenario", std::format("{} ({})", scenario.token, scenario.description));
    printRow("Mode", paint(std::format("{} ({})", mode.token, mode.description), modeTone, colored));
    printRow("Staff", staff);
    printRow("Orders", orders);
    std::cout << '\n';
}

template <std::size_t Count>
std::string tallyLine(const std::array<int, Count>& tallies, Role role) {
    std::string line;
    for (std::size_t index = 0; index < Count; ++index) {
        const std::string_view separator = line.empty() ? "" : "   ";
        line += std::format("{}{}: {}", separator, staffName({role, static_cast<int>(index) + 1}), tallies[index]);
    }
    return line;
}

std::string blockLine(const BlockTally& tally, std::string_view reason) {
    return std::format("{} times, {:.2f} s in total ({})", tally.count, toSeconds(tally.total), reason);
}

std::string_view shutdownDescription(bool forcedShutdown) {
    if (forcedShutdown) {
        return "Shift did not close cleanly: a closing ticket was lost, chefs were forcibly stopped";
    }
    return "Shift closed cleanly with closing tickets";
}

std::vector<Check> checksFor(const LedgerReport& report) {
    const bool allDelivered = report.deliveredOrders == report.expectedOrders;
    return {
        {std::format("Delivered = expected ({}/{})", report.deliveredOrders, report.expectedOrders), allDelivered},
        {std::format("No lost orders ({} lost)", report.lostOrders), report.lostOrders == 0},
        {std::format("No duplicate orders ({} duplicates)", report.duplicateOrders), report.duplicateOrders == 0},
        {std::format("No empty slot reads ({} empty reads)", report.phantomReads), report.phantomReads == 0},
        {std::string{shutdownDescription(report.forcedShutdown)}, !report.forcedShutdown}
    };
}

void printStatistics(const LedgerReport& report, bool colored) {
    const std::string orders = std::format("produced {}, delivered {}, expected {}",
        report.producedOrders,
        report.deliveredOrders,
        report.expectedOrders);
    const std::string buffer = std::format("peak occupancy {}/{}, average wait in buffer {:.2f} s",
        report.peakOccupancy,
        kBufferCapacity,
        toSeconds(report.averageQueueWait));

    printTitle("SUMMARY", colored);
    printRow("Orders", orders);
    printRow("Waiters", tallyLine(report.producedByWaiter, Role::Waiter));
    printRow("Chefs", tallyLine(report.takenByChef, Role::Chef));
    printRow("Buffer", buffer);
    printRow("Waiter blocking", blockLine(report.waiterBlocks, "buffer full"));
    printRow("Chef blocking", blockLine(report.chefBlocks, "buffer empty"));
}

bool printVerification(const LedgerReport& report, bool colored) {
    printTitle("VERIFICATION", colored);
    const std::vector<Check> checks = checksFor(report);
    for (const auto& [description, passed] : checks) {
        const std::string mark = paint(passed ? "✔" : "✘", passed ? Tone::Success : Tone::Alert, colored);
        std::cout << "  " << mark << ' ' << description << '\n';
    }
    const bool passed = std::ranges::all_of(checks, &Check::passed);
    const Tone verdictTone = passed ? Tone::Success : Tone::Alert;
    std::cout << '\n' << paint(passed ? "RESULT: PASSED" : "RESULT: FAILED", verdictTone, colored) << '\n';
    return passed;
}

int runSimulation(const SimulationConfig& config) {
    const bool colored = isatty(fileno(stdout)) != 0;
    printHeader(config, colored);
    const LedgerReport report = Simulation{config, colored}.run();
    std::cout << '\n';
    printStatistics(report, colored);
    std::cout << '\n';
    const bool passed = printVerification(report, colored);
    return passed ? kExitPassed : kExitVerificationFailed;
}

}

int main(int argc, char* argv[]) {
    try {
        const std::span<char* const> arguments(argv + 1, static_cast<std::size_t>(argc - 1));
        const ParseOutcome outcome = parseArguments(arguments);
        if (std::holds_alternative<HelpRequested>(outcome)) {
            printUsage();
            return kExitPassed;
        }
        return runSimulation(std::get<SimulationConfig>(outcome));
    } catch (const UsageError& error) {
        std::cerr << "error: " << error.what() << "\n\n";
        printUsage();
        return kExitUsageError;
    }
}
