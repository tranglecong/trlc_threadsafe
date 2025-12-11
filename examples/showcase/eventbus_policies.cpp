/**
 * @file eventbus_policies.cpp
 * @brief EventBus with runtime policy switching
 * 
 * Demonstrates type-erased execution policies:
 * - InlineExecutionPolicy: Synchronous, <1μs latency
 * - ThreadPoolExecutionPolicy: Asynchronous, ~100μs latency
 * - Runtime switching between policies
 */

#include <trlc/threadsafe/patterns/event_bus.hpp>
#include <trlc/threadsafe/exec/thread_pool.hpp>
#include <iostream>
#include <chrono>
#include <thread>

using namespace trlc::threadsafe;
using namespace std::chrono_literals;

// Event types
struct SensorData {
    int sensor_id;
    double value;
};

struct AlertTriggered {
    std::string message;
    int severity;
};

void printThreadInfo(const std::string& context) {
    std::cout << "   [" << context << "] Thread: " 
              << std::this_thread::get_id() << "\n";
}

int main() {
    std::cout << "=== EventBus Execution Policies ===\n\n";
    printThreadInfo("Main");
    std::cout << "\n";

    // Example 1: Inline execution (synchronous)
    std::cout << "1. Inline Execution Policy (Synchronous):\n";
    {
        auto bus = patterns::makeInlineEventBus<SensorData, AlertTriggered>();
        
        auto handle = bus->subscribe<SensorData>([](const SensorData& data) {
            printThreadInfo("Handler");
            std::cout << "   Sensor " << data.sensor_id 
                      << " = " << data.value << "\n";
        });

        std::cout << "   Publishing event...\n";
        bus->publish(SensorData{1, 23.5});
        std::cout << "   Returned immediately (sync execution)\n\n";
    }

    // Example 2: ThreadPool execution (asynchronous)
    std::cout << "2. ThreadPool Execution Policy (Asynchronous):\n";
    {
        auto pool = std::make_shared<exec::ThreadPool>(4);
        auto bus = patterns::makeThreadPoolEventBus<SensorData, AlertTriggered>(pool);
        
        auto handle = bus->subscribe<SensorData>([](const SensorData& data) {
            printThreadInfo("Handler");
            std::this_thread::sleep_for(100ms);  // Simulate work
            std::cout << "   Processed sensor " << data.sensor_id << "\n";
        });

        std::cout << "   Publishing event...\n";
        bus->publish(SensorData{2, 45.7});
        std::cout << "   Returned immediately (async execution)\n";
        std::cout << "   Waiting for async handler...\n";
        
        std::this_thread::sleep_for(150ms);  // Wait for async completion
        pool->shutdown();
        std::cout << "\n";
    }

    // Example 3: Multiple subscribers with different latencies
    std::cout << "3. Multiple Subscribers:\n";
    {
        auto bus = patterns::makeInlineEventBus<AlertTriggered>();
        
        auto h1 = bus->subscribe<AlertTriggered>([](const AlertTriggered& alert) {
            std::cout << "   Logger: " << alert.message << "\n";
        });
        
        auto h2 = bus->subscribe<AlertTriggered>([](const AlertTriggered& alert) {
            std::cout << "   Monitor: Severity = " << alert.severity << "\n";
        });
        
        auto h3 = bus->subscribe<AlertTriggered>([](const AlertTriggered& /*alert*/) {
            std::cout << "   Notifier: Sending alert...\n";
        });

        bus->publish(AlertTriggered{"Temperature high", 5});
        std::cout << "\n";
    }

    // Example 4: RAII auto-unsubscribe
    std::cout << "4. RAII Auto-Unsubscribe:\n";
    {
        auto bus = patterns::makeInlineEventBus<SensorData>();
        
        {
            auto handle = bus->subscribe<SensorData>([](const SensorData& data) {
                std::cout << "   Handler active: " << data.value << "\n";
            });
            
            bus->publish(SensorData{3, 10.0});
            std::cout << "   Handle going out of scope...\n";
        }  // handle destroyed, auto-unsubscribe
        
        std::cout << "   Publishing after unsubscribe...\n";
        bus->publish(SensorData{3, 20.0});  // No handler called
        std::cout << "   (No output - handler was unsubscribed)\n\n";
    }

    // Example 5: Manual cancel
    std::cout << "5. Manual Cancel:\n";
    {
        auto bus = patterns::makeInlineEventBus<SensorData>();
        
        auto handle = bus->subscribe<SensorData>([](const SensorData& data) {
            std::cout << "   Received: " << data.value << "\n";
        });
        
        bus->publish(SensorData{4, 30.0});
        
        handle.cancel();
        std::cout << "   Cancelled subscription\n";
        
        bus->publish(SensorData{4, 40.0});  // No handler called
        std::cout << "   (No output after cancel)\n\n";
    }

    std::cout << "=== Key Takeaways ===\n";
    std::cout << "- Inline: <1μs latency, synchronous execution\n";
    std::cout << "- ThreadPool: ~100μs latency, async execution\n";
    std::cout << "- Runtime policy selection (no template bloat)\n";
    std::cout << "- RAII auto-unsubscribe on handle destruction\n";
    std::cout << "- Multiple subscribers, exception isolation\n";

    return 0;
}
