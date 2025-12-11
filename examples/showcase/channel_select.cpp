/**
 * @file channel_select.cpp
 * @brief Go-style channel multiplexing (select pattern)
 * 
 * Demonstrates CSP patterns:
 * - tryRecv/trySend for non-blocking operations
 * - Multiplexing multiple channels
 * - Graceful shutdown with close()
 * - Buffered vs unbuffered channels
 */

#include <trlc/threadsafe/containers/channel.hpp>
#include <iostream>
#include <thread>
#include <chrono>

using namespace trlc::threadsafe::containers;
using namespace std::chrono_literals;

int main() {
    std::cout << "=== Channel Select Pattern ===\n\n";

    // Example 1: Unbuffered channel (rendezvous)
    std::cout << "1. Unbuffered Channel (Rendezvous):\n";
    {
        Channel<int, Unbuffered> ch;
        
        std::thread sender([&]() {
            std::cout << "   Sender: Waiting for receiver...\n";
            ch.send(42);
            std::cout << "   Sender: Sent 42 (rendezvous complete)\n";
        });
        
        std::this_thread::sleep_for(100ms);
        std::cout << "   Receiver: Ready to receive...\n";
        auto result = ch.recv();
        if (result.isOk()) {
            std::cout << "   Receiver: Got " << result.value() << "\n";
        }
        
        sender.join();
        std::cout << "\n";
    }

    // Example 2: Buffered channel
    std::cout << "2. Buffered Channel (Bounded<8>):\n";
    {
        Channel<int, Bounded<8>> ch;
        
        // Send without blocking (buffer not full)
        for (int i = 0; i < 5; ++i) {
            ch.send(i);
            std::cout << "   Sent: " << i << " (non-blocking)\n";
        }
        
        // Receive
        while (true) {
            auto result = ch.tryRecv();
            if (result.isErr()) break;
            std::cout << "   Received: " << result.value() << "\n";
        }
        std::cout << "\n";
    }

    // Example 3: Select pattern (multiplexing)
    std::cout << "3. Select Pattern (Multiplexing):\n";
    {
        Channel<int, Bounded<4>> ch1;
        Channel<int, Bounded<4>> ch2;
        Channel<int, Bounded<4>> ch3;
        
        // Producers
        std::thread t1([&]() {
            for (int i = 0; i < 3; ++i) {
                ch1.send(100 + i);
                std::this_thread::sleep_for(50ms);
            }
            ch1.close();
        });
        
        std::thread t2([&]() {
            for (int i = 0; i < 3; ++i) {
                ch2.send(200 + i);
                std::this_thread::sleep_for(70ms);
            }
            ch2.close();
        });
        
        std::thread t3([&]() {
            for (int i = 0; i < 3; ++i) {
                ch3.send(300 + i);
                std::this_thread::sleep_for(90ms);
            }
            ch3.close();
        });
        
        // Select-like consumer
        int closed_count = 0;
        while (closed_count < 3) {
            bool received = false;
            
            // Try ch1
            auto r1 = ch1.tryRecv();
            if (r1.isOk()) {
                std::cout << "   From ch1: " << r1.value() << "\n";
                received = true;
            } else if (r1.error() == ChannelStatus::channelClosed) {
                if (closed_count == 0) {
                    std::cout << "   ch1 closed\n";
                    closed_count++;
                }
            }
            
            // Try ch2
            auto r2 = ch2.tryRecv();
            if (r2.isOk()) {
                std::cout << "   From ch2: " << r2.value() << "\n";
                received = true;
            } else if (r2.error() == ChannelStatus::channelClosed) {
                if (closed_count == 1) {
                    std::cout << "   ch2 closed\n";
                    closed_count++;
                }
            }
            
            // Try ch3
            auto r3 = ch3.tryRecv();
            if (r3.isOk()) {
                std::cout << "   From ch3: " << r3.value() << "\n";
                received = true;
            } else if (r3.error() == ChannelStatus::channelClosed) {
                if (closed_count == 2) {
                    std::cout << "   ch3 closed\n";
                    closed_count++;
                }
            }
            
            if (!received && closed_count < 3) {
                std::this_thread::sleep_for(10ms);
            }
        }
        
        t1.join();
        t2.join();
        t3.join();
        std::cout << "\n";
    }

    // Example 4: Fan-out pattern
    std::cout << "4. Fan-Out Pattern (One producer, multiple consumers):\n";
    {
        Channel<int, Bounded<16>> ch;
        
        // Producer
        std::thread producer([&]() {
            for (int i = 0; i < 12; ++i) {
                ch.send(i);
            }
            ch.close();
        });
        
        // Consumers
        auto consumer = [&](int id) {
            int count = 0;
            while (true) {
                auto result = ch.recv();
                if (result.isErr()) break;
                std::cout << "   Consumer " << id << " got: " << result.value() << "\n";
                count++;
                std::this_thread::sleep_for(10ms);
            }
            std::cout << "   Consumer " << id << " processed " << count << " items\n";
        };
        
        std::thread c1([&]() { consumer(1); });
        std::thread c2([&]() { consumer(2); });
        std::thread c3([&]() { consumer(3); });
        
        producer.join();
        c1.join();
        c2.join();
        c3.join();
        std::cout << "\n";
    }

    std::cout << "=== Key Takeaways ===\n";
    std::cout << "- Unbuffered: Rendezvous synchronization (capacity 0)\n";
    std::cout << "- Bounded<N>: Fixed buffer, blocks when full\n";
    std::cout << "- tryRecv/trySend: Non-blocking operations for select\n";
    std::cout << "- close(): Signals all waiters, graceful shutdown\n";
    std::cout << "- CSP patterns: Fan-out, fan-in, multiplexing\n";

    return 0;
}
