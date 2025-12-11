// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file example_actor_request_response.cpp
 * @brief Example 3: Request-response pattern using ask()
 */

#include <trlc/threadsafe/patterns/actor.hpp>

#include <chrono>
#include <iostream>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace trlc::threadsafe::core;
using namespace std::chrono_literals;

// ============================================================================
// Calculator Actor
// ============================================================================

struct AddRequest {
    int a;
    int b;
};

class CalculatorActor : public Actor
{
  public:
    void onStart() override { std::cout << "[Calculator] Ready to compute\n"; }

    void onMessage(Message msg) override
    {
        if (auto* req = msg.as<Request<AddRequest, int>>()) {
            std::cout << "[Calculator] Computing " << req->payload.a << " + " << req->payload.b
                      << "\n";

            // Simulate computation
            std::this_thread::sleep_for(100ms);

            int result = req->payload.a + req->payload.b;
            req->respond(result);

            std::cout << "[Calculator] Responded with " << result << "\n";
        }
    }
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== Actor System Example: Request-Response (ask) ===\n\n";

    ActorSystem system(2);

    // Spawn calculator
    auto calculator = system.spawn<CalculatorActor>();

    // Give actor time to start
    std::this_thread::sleep_for(50ms);

    // Make synchronous requests using ask()
    std::cout << "[Client] Asking: 10 + 20 = ?\n";
    auto result1 = calculator.ask<AddRequest, int>(AddRequest{10, 20}, 1000ms);
    if (result1.isOk()) {
        std::cout << "[Client] Got answer: " << result1.value() << "\n\n";
    } else {
        std::cout << "[Client] Error: " << result1.error() << "\n\n";
    }

    std::cout << "[Client] Asking: 100 + 234 = ?\n";
    auto result2 = calculator.ask<AddRequest, int>(AddRequest{100, 234}, 1000ms);
    if (result2.isOk()) {
        std::cout << "[Client] Got answer: " << result2.value() << "\n\n";
    } else {
        std::cout << "[Client] Error: " << result2.error() << "\n\n";
    }

    std::cout << "[Client] Asking: -50 + 75 = ?\n";
    auto result3 = calculator.ask<AddRequest, int>(AddRequest{-50, 75}, 1000ms);
    if (result3.isOk()) {
        std::cout << "[Client] Got answer: " << result3.value() << "\n\n";
    } else {
        std::cout << "[Client] Error: " << result3.error() << "\n\n";
    }

    // Test timeout
    std::cout << "[Client] Testing timeout with 50ms deadline...\n";
    auto result4 = calculator.ask<AddRequest, int>(AddRequest{1, 2}, 50ms);
    if (result4.isOk()) {
        std::cout << "[Client] Got answer: " << result4.value() << "\n\n";
    } else {
        std::cout << "[Client] Error (expected): " << result4.error() << "\n\n";
    }

    std::cout << "=== Shutting down system ===\n";
    system.shutdown();

    return 0;
}
