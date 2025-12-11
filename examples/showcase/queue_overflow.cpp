/**
 * @file queue_overflow.cpp
 * @brief BoundedQueue overflow policies demonstration
 * 
 * Demonstrates 5 overflow behaviors:
 * - Block: Producer blocks when full (default)
 * - Fail: Returns error when full
 * - DropNewest: Discards new items when full
 * - DropOldest: Discards old items when full
 * - Overwrite: Ring buffer behavior
 */

#include <trlc/threadsafe/containers/bounded_queue.hpp>
#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::containers;

template<typename Queue>
void fillQueue(Queue& queue, const std::string& name) {
    std::cout << "\n" << name << ":\n";
    std::cout << "   Capacity: " << queue.capacity() << "\n";
    
    // Try to push 8 items (capacity is 4)
    for (int i = 1; i <= 8; ++i) {
        auto result = queue.tryPush(i);
        if (result.isOk()) {
            std::cout << "   Pushed: " << i << " (size=" << queue.size() << ")\n";
        } else {
            std::cout << "   Failed: " << i << " (queue full or error)\n";
        }
    }
    
    // Show final contents
    std::cout << "   Final contents: ";
    std::vector<int> contents;
    while (true) {
        auto result = queue.tryPop();
        if (result.isErr()) {
            break;
        }
        contents.push_back(result.value());
    }
    for (int v : contents) {
        std::cout << v << " ";
    }
    std::cout << "\n";
}

int main() {
    std::cout << "=== BoundedQueue Overflow Policies ===\n";

    // Example 1: Fail policy (returns error)
    {
        BoundedQueue<int, 4, OverflowPolicy::Fail> queue;
        fillQueue(queue, "1. Fail Policy (returns error when full)");
    }

    // Example 2: DropNewest policy (discards new items)
    {
        BoundedQueue<int, 4, OverflowPolicy::DropNewest> queue;
        fillQueue(queue, "2. DropNewest Policy (discards new items)");
    }

    // Example 3: DropOldest policy (discards old items)
    {
        BoundedQueue<int, 4, OverflowPolicy::DropOldest> queue;
        fillQueue(queue, "3. DropOldest Policy (discards old items)");
    }

    // Example 4: Overwrite policy (ring buffer)
    {
        BoundedQueue<int, 4, OverflowPolicy::Overwrite> queue;
        fillQueue(queue, "4. Overwrite Policy (ring buffer, overwrites oldest)");
    }

    // Example 5: Block policy (default) - non-blocking tryPush
    {
        BoundedQueue<int, 4, OverflowPolicy::Block> queue;
        std::cout << "\n5. Block Policy (default, tryPush returns wouldBlock):\n";
        std::cout << "   Capacity: " << BoundedQueue<int, 4>::capacity() << "\n";
        
        // Fill queue
        for (int i = 1; i <= 4; ++i) {
            queue.tryPush(i);
            std::cout << "   Pushed: " << i << "\n";
        }
        
        // Try to push when full
        auto result = queue.tryPush(5);
        if (result.isErr()) {
            std::cout << "   Failed: 5 (would block)\n";
        }
        
        // Using blocking push() in another thread
        std::cout << "   Starting blocking push() in background...\n";
        std::thread producer([&]() {
            std::cout << "   Background: Calling push(5) - will block...\n";
            queue.push(5);
            std::cout << "   Background: push(5) succeeded!\n";
        });
        
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::cout << "   Main: Consuming to make space...\n";
        queue.pop();
        
        producer.join();
        std::cout << "   Final size: " << queue.size() << "\n";
    }

    std::cout << "\n=== Use Cases ===\n";
    std::cout << "- Fail: Error handling, fail-fast systems\n";
    std::cout << "- DropNewest: Logging, event streams (keep history)\n";
    std::cout << "- DropOldest: Sensor data, metrics (keep latest)\n";
    std::cout << "- Overwrite: Circular buffers, sliding windows\n";
    std::cout << "- Block: Backpressure, flow control (default)\n";

    return 0;
}
