#include "order_buffer.hpp"

#include <thread>

namespace {

// widens the race window so unsafe mode reliably shows lost orders and empty reads
constexpr Milliseconds kSlipWriteTime{30};
constexpr Milliseconds kStopPollInterval{50};

template <typename Semaphore>
bool acquireVisibly(Semaphore& semaphore, std::stop_token token, const BufferCallbacks& callbacks) {
    if (semaphore.try_acquire()) {
        return true;
    }
    callbacks.onBlocked();
    const TimePoint blockedAt = Clock::now();
    while (!token.stop_requested()) {
        if (semaphore.try_acquire_for(kStopPollInterval)) {
            callbacks.onWoken(std::chrono::duration_cast<Milliseconds>(Clock::now() - blockedAt));
            return true;
        }
    }
    return false;
}

int nextSlot(int slot) {
    return (slot + 1) % kBufferCapacity;
}

}

OrderBuffer::OrderBuffer(SyncMode mode) : usesMutex_(mode == SyncMode::Safe) {}

// unsafe mode returns an unlocked lock: semaphores still count slots, but nothing guards slots_, head_ and tail_
std::unique_lock<std::mutex> OrderBuffer::enterCriticalSection() {
    std::unique_lock lock(mutex_, std::defer_lock);
    if (usesMutex_) {
        lock.lock();
    }
    return lock;
}

bool OrderBuffer::push(const Ticket& ticket, std::stop_token token, const BufferCallbacks& callbacks) {
    if (!acquireVisibly(emptySlots_, token, callbacks)) {
        return false;
    }
    {
        const auto lock = enterCriticalSection();
        const int slot = tail_;
        std::this_thread::sleep_for(kSlipWriteTime);
        slots_[slot] = ticket;
        tail_ = nextSlot(slot);
        callbacks.onCommitted({slot, ticket, slots_});
    }
    fullSlots_.release();
    return true;
}

std::optional<SlotEvent> OrderBuffer::pop(std::stop_token token, const BufferCallbacks& callbacks) {
    if (!acquireVisibly(fullSlots_, token, callbacks)) {
        return std::nullopt;
    }
    std::optional<SlotEvent> taken;
    {
        const auto lock = enterCriticalSection();
        const int slot = head_;
        std::this_thread::sleep_for(kSlipWriteTime);
        const Ticket ticket = slots_[slot];
        slots_[slot] = EmptySlot{};
        head_ = nextSlot(slot);
        taken = SlotEvent{slot, ticket, slots_};
        callbacks.onCommitted(*taken);
    }
    emptySlots_.release();
    return taken;
}
