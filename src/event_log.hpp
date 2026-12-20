#pragma once

#include "domain.hpp"
#include "order_buffer.hpp"

#include <mutex>
#include <optional>
#include <string>
#include <string_view>

enum class Tone { Plain, Success, Info, Waiting, Alert };

std::string paint(std::string_view text, Tone tone, bool colored);
std::string padded(std::string_view text, std::size_t width);
std::string staffName(const StaffId& who);
double toSeconds(Milliseconds duration);

class EventLog {
public:
    EventLog(TimePoint startedAt, bool colored);

    void added(const StaffId& who, const SlotEvent& event);
    void taken(const StaffId& who, const SlotEvent& event);
    void blocked(const StaffId& who, std::string_view reason);
    void woken(const StaffId& who, Milliseconds waited);
    void prepared(const StaffId& who, const Order& order, Milliseconds took);
    void left(const StaffId& who, std::string_view reason);

private:
    struct Line {
        StaffId who;
        std::string_view label;
        Tone tone;
        std::string detail;
        std::optional<BufferSnapshot> snapshot;
    };

    void write(const Line& line);
    std::string formatSnapshot(const BufferSnapshot& snapshot) const;

    std::mutex mutex_;
    TimePoint startedAt_;
    bool colored_;
};
