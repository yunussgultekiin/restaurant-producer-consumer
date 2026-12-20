#include "event_log.hpp"

#include <format>
#include <iostream>

namespace {

constexpr unsigned char kUtf8ContinuationMask = 0xC0;
constexpr unsigned char kUtf8ContinuationPrefix = 0x80;
constexpr std::size_t kActorWidth = 10;
constexpr std::size_t kLabelWidth = 11;
constexpr std::size_t kDetailWidth = 34;

constexpr std::string_view kAnsiReset = "\033[0m";

std::string_view ansiFor(Tone tone) {
    switch (tone) {
        case Tone::Success: return "\033[32m";
        case Tone::Info: return "\033[36m";
        case Tone::Waiting: return "\033[33m";
        case Tone::Alert: return "\033[1;31m";
        case Tone::Plain: break;
    }
    return "";
}

std::string describe(const Ticket& ticket) {
    return std::visit(Overloaded{
        [](const Order& order) { return std::format("#{:02} {}", order.id, order.dish.name); },
        [](const ShiftEnd&) { return std::string{"closing ticket"}; },
        [](const EmptySlot&) { return std::string{"slot empty, no order!"}; }
    }, ticket);
}

std::string cellFor(const Ticket& ticket) {
    return std::visit(Overloaded{
        [](const Order& order) { return std::format("#{:02}", order.id); },
        [](const ShiftEnd&) { return std::string{"END"}; },
        [](const EmptySlot&) { return std::string{" · "}; }
    }, ticket);
}

}

std::string paint(std::string_view text, Tone tone, bool colored) {
    if (!colored || tone == Tone::Plain) {
        return std::string{text};
    }
    return std::format("{}{}{}", ansiFor(tone), text, kAnsiReset);
}

std::string padded(std::string_view text, std::size_t width) {
    const auto isCharacterStart = [](char byte) {
        return (static_cast<unsigned char>(byte) & kUtf8ContinuationMask) != kUtf8ContinuationPrefix;
    };
    const auto length = static_cast<std::size_t>(std::ranges::count_if(text, isCharacterStart));
    return std::string{text} + std::string(width > length ? width - length : 0, ' ');
}

std::string staffName(const StaffId& who) {
    switch (who.role) {
        case Role::Waiter: return std::format("Waiter-{}", who.number);
        case Role::Chef: return std::format("Chef-{}", who.number);
        case Role::Manager: break;
    }
    return "Manager";
}

double toSeconds(Milliseconds duration) {
    return std::chrono::duration<double>(duration).count();
}

EventLog::EventLog(TimePoint startedAt, bool colored) : startedAt_(startedAt), colored_(colored) {}

void EventLog::added(const StaffId& who, const SlotEvent& event) {
    const bool isShiftEnd = std::holds_alternative<ShiftEnd>(event.ticket);
    const std::string_view label = isShiftEnd ? "CLOSING" : "ADDED";
    const Tone tone = isShiftEnd ? Tone::Info : Tone::Success;
    write({who, label, tone, std::format("{} → slot {}", describe(event.ticket), event.slot), event.snapshot});
}

void EventLog::taken(const StaffId& who, const SlotEvent& event) {
    const auto [label, tone] = std::visit(Overloaded{
        [](const Order&) { return std::pair{std::string_view{"TOOK"}, Tone::Plain}; },
        [](const ShiftEnd&) { return std::pair{std::string_view{"CLOSING"}, Tone::Info}; },
        [](const EmptySlot&) { return std::pair{std::string_view{"EMPTY READ"}, Tone::Alert}; }
    }, event.ticket);
    write({who, label, tone, std::format("slot {} → {}", event.slot, describe(event.ticket)), event.snapshot});
}

void EventLog::blocked(const StaffId& who, std::string_view reason) {
    write({who, "WAITING", Tone::Waiting, std::string{reason}, std::nullopt});
}

void EventLog::woken(const StaffId& who, Milliseconds waited) {
    write({who, "WOKE UP", Tone::Waiting, std::format("waited {:.2f} s", toSeconds(waited)), std::nullopt});
}

void EventLog::prepared(const StaffId& who, const Order& order, Milliseconds took) {
    const std::string detail = std::format("#{:02} {} ({:.2f} s)", order.id, order.dish.name, toSeconds(took));
    write({who, "READY", Tone::Success, detail, std::nullopt});
}

void EventLog::left(const StaffId& who, std::string_view reason) {
    write({who, "LEFT", Tone::Info, std::string{reason}, std::nullopt});
}

void EventLog::write(const Line& line) {
    const double elapsed = std::chrono::duration<double>(Clock::now() - startedAt_).count();
    std::string text = std::format("[{:6.2f} s] {} {} {}",
        elapsed,
        padded(staffName(line.who), kActorWidth),
        paint(padded(line.label, kLabelWidth), line.tone, colored_),
        padded(line.detail, kDetailWidth));
    if (line.snapshot) {
        text += formatSnapshot(*line.snapshot);
    }
    const std::lock_guard lock(mutex_);
    std::cout << text << '\n' << std::flush;
}

std::string EventLog::formatSnapshot(const BufferSnapshot& snapshot) const {
    std::string cells;
    for (const Ticket& ticket : snapshot) {
        cells += cellFor(ticket) + ' ';
    }
    const int occupied = occupiedSlots(snapshot);
    return std::format("[ {}] full={} empty={}", cells, occupied, kBufferCapacity - occupied);
}
