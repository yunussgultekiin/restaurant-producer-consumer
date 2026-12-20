#include "staff.hpp"

#include <format>
#include <thread>

namespace {

BufferCallbacks waitCallbacks(const StaffId& who, const StaffContext& context, std::string_view blockedReason) {
    return {
        .onBlocked = [&context, who, blockedReason] { context.log.blocked(who, blockedReason); },
        .onWoken = [&context, who](Milliseconds waited) {
            context.ledger.recordBlocked(who.role, waited);
            context.log.woken(who, waited);
        },
        .onCommitted = {}
    };
}

}

Waiter::Waiter(int number, const StaffContext& context)
    : id_{Role::Waiter, number}, context_(context), random_(context.baseSeed + static_cast<unsigned>(number)) {}

void Waiter::run(std::stop_token token) {
    BufferCallbacks callbacks = waitCallbacks(id_, context_, "buffer full, no empty slot");
    callbacks.onCommitted = [this](const SlotEvent& event) {
        context_.ledger.recordProduced(std::get<Order>(event.ticket), Clock::now());
        context_.ledger.recordOccupancy(occupiedSlots(event.snapshot));
        context_.log.added(id_, event);
    };
    for (int taken = 0; taken < context_.ordersPerWaiter; ++taken) {
        std::this_thread::sleep_for(nextInterval());
        if (!context_.buffer.push(takeOrder(), token, callbacks)) {
            context_.log.left(id_, "forcibly stopped");
            return;
        }
    }
    context_.log.left(id_, std::format("took {} orders, shift over", context_.ordersPerWaiter));
}

Order Waiter::takeOrder() {
    std::uniform_int_distribution<std::size_t> pickDish(0, kMenu.size() - 1);
    return {context_.nextOrderId.fetch_add(1), id_.number, kMenu[pickDish(random_)]};
}

Milliseconds Waiter::nextInterval() {
    const auto [shortest, longest] = context_.timing.orderInterval;
    std::uniform_int_distribution<Milliseconds::rep> pickInterval(shortest.count(), longest.count());
    return Milliseconds{pickInterval(random_)};
}

Chef::Chef(int number, const StaffContext& context) : id_{Role::Chef, number}, context_(context) {}

void Chef::run(std::stop_token token) {
    BufferCallbacks callbacks = waitCallbacks(id_, context_, "buffer empty, no order");
    callbacks.onCommitted = [this](const SlotEvent& event) { recordTaken(event); };
    while (true) {
        const std::optional<SlotEvent> taken = context_.buffer.pop(token, callbacks);
        if (!taken) {
            context_.log.left(id_, "forcibly stopped, closing ticket never arrived");
            return;
        }
        if (std::holds_alternative<ShiftEnd>(taken->ticket)) {
            context_.log.left(id_, "took the closing ticket, shift over");
            return;
        }
        if (const auto* order = std::get_if<Order>(&taken->ticket)) {
            prepare(*order);
        }
    }
}

void Chef::recordTaken(const SlotEvent& event) {
    context_.ledger.recordOccupancy(occupiedSlots(event.snapshot));
    std::visit(Overloaded{
        [&](const Order& order) { context_.ledger.recordTaken(id_.number, order, Clock::now()); },
        [&](const EmptySlot&) { context_.ledger.recordPhantomRead(); },
        [](const ShiftEnd&) {}
    }, event.ticket);
    context_.log.taken(id_, event);
}

void Chef::prepare(const Order& order) {
    const auto scaledPrepTime = order.dish.prepTime * context_.timing.prepTimeFactor;
    const auto prepTime = std::chrono::duration_cast<Milliseconds>(scaledPrepTime);
    std::this_thread::sleep_for(prepTime);
    context_.ledger.recordActivity();
    context_.log.prepared(id_, order, prepTime);
}

Manager::Manager(const StaffContext& context) : context_(context) {}

void Manager::closeShift() {
    BufferCallbacks callbacks = waitCallbacks(id_, context_, "buffer full, closing ticket waiting");
    callbacks.onCommitted = [this](const SlotEvent& event) { context_.log.added(id_, event); };
    for (int chef = 0; chef < kConsumerCount; ++chef) {
        // chefs keep draining the buffer, so the manager never needs a stop request
        context_.buffer.push(ShiftEnd{}, {}, callbacks);
    }
}
