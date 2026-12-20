#pragma once

#include "domain.hpp"

#include <functional>
#include <mutex>
#include <optional>
#include <semaphore>
#include <stop_token>

struct SlotEvent {
    int slot;
    Ticket ticket;
    BufferSnapshot snapshot;
};

struct BufferCallbacks {
    std::function<void()> onBlocked;
    std::function<void(Milliseconds)> onWoken;
    std::function<void(const SlotEvent&)> onCommitted;
};

class OrderBuffer {
public:
    explicit OrderBuffer(SyncMode mode);

    bool push(const Ticket& ticket, std::stop_token token, const BufferCallbacks& callbacks);
    std::optional<SlotEvent> pop(std::stop_token token, const BufferCallbacks& callbacks);

private:
    using SlotSemaphore = std::counting_semaphore<kBufferCapacity>;

    std::unique_lock<std::mutex> enterCriticalSection();

    bool usesMutex_;
    std::mutex mutex_;
    SlotSemaphore emptySlots_{kBufferCapacity};
    SlotSemaphore fullSlots_{0};
    BufferSnapshot slots_{};
    int head_ = 0;
    int tail_ = 0;
};
