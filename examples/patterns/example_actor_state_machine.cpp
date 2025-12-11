// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file example_actor_state_machine.cpp
 * @brief Example 4: State machine pattern (order processing)
 */

#include <trlc/threadsafe/patterns/actor.hpp>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

// ============================================================================
// Order State Machine
// ============================================================================

enum class OrderState {
    PENDING,
    VALIDATED,
    PAYMENT_PROCESSING,
    PAID,
    SHIPPING,
    DELIVERED,
    CANCELLED
};

const char* stateToString(OrderState state)
{
    switch (state) {
        case OrderState::PENDING:
            return "PENDING";
        case OrderState::VALIDATED:
            return "VALIDATED";
        case OrderState::PAYMENT_PROCESSING:
            return "PAYMENT_PROCESSING";
        case OrderState::PAID:
            return "PAID";
        case OrderState::SHIPPING:
            return "SHIPPING";
        case OrderState::DELIVERED:
            return "DELIVERED";
        case OrderState::CANCELLED:
            return "CANCELLED";
        default:
            return "UNKNOWN";
    }
}

struct ValidateOrder {
};
struct ProcessPayment {
};
struct Ship {
};
struct Deliver {
};
struct Cancel {
    std::string reason;
};
struct QueryState {
};

// ============================================================================
// Order Actor
// ============================================================================

class OrderActor : public Actor
{
  public:
    explicit OrderActor(int order_id) : _order_id(order_id), _state(OrderState::PENDING) {}

    void onStart() override
    {
        std::cout << "[Order-" << _order_id << "] Created in state: " << stateToString(_state)
                  << "\n";
    }

    void onMessage(Message msg) override
    {
        if (msg.as<ValidateOrder>()) {
            handleValidate();
        } else if (msg.as<ProcessPayment>()) {
            handleProcessPayment();
        } else if (msg.as<Ship>()) {
            handleShip();
        } else if (msg.as<Deliver>()) {
            handleDeliver();
        } else if (auto* cancel = msg.as<Cancel>()) {
            handleCancel(cancel->reason);
        } else if (msg.as<QueryState>()) {
            handleQuery();
        }
    }

  private:
    void handleValidate()
    {
        if (_state == OrderState::PENDING) {
            std::cout << "[Order-" << _order_id << "] Validating order...\n";
            std::this_thread::sleep_for(200ms);
            _state = OrderState::VALIDATED;
            std::cout << "[Order-" << _order_id << "] -> " << stateToString(_state) << "\n";
        } else {
            std::cout << "[Order-" << _order_id
                      << "] Cannot validate from state: " << stateToString(_state) << "\n";
        }
    }

    void handleProcessPayment()
    {
        if (_state == OrderState::VALIDATED) {
            std::cout << "[Order-" << _order_id << "] Processing payment...\n";
            _state = OrderState::PAYMENT_PROCESSING;
            std::this_thread::sleep_for(300ms);
            _state = OrderState::PAID;
            std::cout << "[Order-" << _order_id << "] -> " << stateToString(_state) << "\n";
        } else {
            std::cout << "[Order-" << _order_id
                      << "] Cannot process payment from state: " << stateToString(_state) << "\n";
        }
    }

    void handleShip()
    {
        if (_state == OrderState::PAID) {
            std::cout << "[Order-" << _order_id << "] Shipping...\n";
            _state = OrderState::SHIPPING;
            std::this_thread::sleep_for(250ms);
            std::cout << "[Order-" << _order_id << "] -> " << stateToString(_state) << "\n";
        } else {
            std::cout << "[Order-" << _order_id
                      << "] Cannot ship from state: " << stateToString(_state) << "\n";
        }
    }

    void handleDeliver()
    {
        if (_state == OrderState::SHIPPING) {
            std::cout << "[Order-" << _order_id << "] Delivering...\n";
            std::this_thread::sleep_for(200ms);
            _state = OrderState::DELIVERED;
            std::cout << "[Order-" << _order_id << "] -> " << stateToString(_state) << "\n";
        } else {
            std::cout << "[Order-" << _order_id
                      << "] Cannot deliver from state: " << stateToString(_state) << "\n";
        }
    }

    void handleCancel(const std::string& reason)
    {
        if (_state != OrderState::DELIVERED && _state != OrderState::CANCELLED) {
            std::cout << "[Order-" << _order_id << "] Cancelling (reason: " << reason << ")\n";
            _state = OrderState::CANCELLED;
            std::cout << "[Order-" << _order_id << "] -> " << stateToString(_state) << "\n";
        } else {
            std::cout << "[Order-" << _order_id
                      << "] Cannot cancel from state: " << stateToString(_state) << "\n";
        }
    }

    void handleQuery()
    {
        std::cout << "[Order-" << _order_id << "] Current state: " << stateToString(_state) << "\n";
    }

    int _order_id;
    OrderState _state;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== Actor System Example: State Machine (Order Processing) ===\n\n";

    ActorSystem system(2);

    // Scenario 1: Normal order flow
    std::cout << "--- Scenario 1: Normal Order ---\n";
    auto order1 = system.spawn<OrderActor>(1001);
    std::this_thread::sleep_for(100ms);

    order1.send(Message(ValidateOrder{}));
    std::this_thread::sleep_for(300ms);

    order1.send(Message(ProcessPayment{}));
    std::this_thread::sleep_for(400ms);

    order1.send(Message(Ship{}));
    std::this_thread::sleep_for(300ms);

    order1.send(Message(Deliver{}));
    std::this_thread::sleep_for(300ms);

    // Scenario 2: Cancelled order
    std::cout << "\n--- Scenario 2: Cancelled Order ---\n";
    auto order2 = system.spawn<OrderActor>(1002);
    std::this_thread::sleep_for(100ms);

    order2.send(Message(ValidateOrder{}));
    std::this_thread::sleep_for(300ms);

    order2.send(Message(Cancel{"Customer requested cancellation"}));
    std::this_thread::sleep_for(300ms);

    order2.send(Message(ProcessPayment{}));  // Should fail
    std::this_thread::sleep_for(100ms);

    // Scenario 3: Invalid transitions
    std::cout << "\n--- Scenario 3: Invalid Transitions ---\n";
    auto order3 = system.spawn<OrderActor>(1003);
    std::this_thread::sleep_for(100ms);

    order3.send(Message(Ship{}));  // Can't ship before payment
    std::this_thread::sleep_for(100ms);

    order3.send(Message(ValidateOrder{}));
    std::this_thread::sleep_for(300ms);

    order3.send(Message(Ship{}));  // Can't ship before payment
    std::this_thread::sleep_for(100ms);

    order3.send(Message(ProcessPayment{}));
    std::this_thread::sleep_for(400ms);

    order3.send(Message(Ship{}));  // Now should work
    std::this_thread::sleep_for(300ms);

    std::cout << "\n=== Shutting down system ===\n";
    system.shutdown();

    return 0;
}
