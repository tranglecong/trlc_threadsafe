/**
 * @file pipeline_backpressure.cpp
 * @brief Pipeline with automatic backpressure control
 * 
 * Demonstrates staged data processing:
 * - Multi-stage pipeline with type safety
 * - Per-stage concurrency control
 * - Automatic backpressure via bounded channels
 * - Graceful shutdown
 */

#include <trlc/threadsafe/patterns/pipeline.hpp>
#include <iostream>
#include <string>
#include <chrono>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

int main() {
    std::cout << "=== Pipeline with Backpressure ===\n\n";

    // Example 1: Simple 2-stage pipeline
    std::cout << "1. Simple 2-Stage Pipeline (int -> string):\n";
    {
        Pipeline<int, std::string> pipeline;
        
        // Stage 1: Multiply by 2
        Pipeline<int, std::string>::StageConfig config1;
        config1.workers = 2;
        config1.buffer_size = 16;
        pipeline.addStage<int, int>(
            [](int x) {
                std::this_thread::sleep_for(10ms);
                return x * 2;
            },
            config1
        );
        
        // Stage 2: Convert to string
        Pipeline<int, std::string>::StageConfig config2;
        config2.workers = 1;
        config2.buffer_size = 8;
        pipeline.addStage<int, std::string>(
            [](int x) {
                return "Value: " + std::to_string(x);
            },
            config2
        );
        
        pipeline.start();
        
        // Submit data
        for (int i = 1; i <= 5; ++i) {
            auto result = pipeline.submit(i);
            if (result.isOk()) {
                std::cout << "   Submitted: " << i << "\n";
            }
        }
        
        // Receive results
        for (int i = 0; i < 5; ++i) {
            auto result = pipeline.receive();
            if (result.isOk()) {
                std::cout << "   Received: " << result.value() << "\n";
            }
        }
        
        pipeline.stop();
        std::cout << "\n";
    }

    // Example 2: Backpressure demonstration
    std::cout << "2. Backpressure Demo (fast producer, slow consumer):\n";
    {
        Pipeline<int, int> pipeline;
        
        // Slow stage to trigger backpressure
        Pipeline<int, int>::StageConfig config;
        config.workers = 1;
        config.buffer_size = 2;
        pipeline.addStage<int, int>(
            [](int x) {
                std::this_thread::sleep_for(100ms);  // Slow processing
                return x * 2;
            },
            config
        );
        
        pipeline.start();
        
        // Fast submitter
        for (int i = 1; i <= 8; ++i) {
            auto start = std::chrono::steady_clock::now();
            auto result = pipeline.submit(i);
            auto elapsed = std::chrono::steady_clock::now() - start;
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
            
            if (result.isOk()) {
                if (ms > 50) {
                    std::cout << "   Submit " << i << " blocked for " << ms << "ms (backpressure)\n";
                } else {
                    std::cout << "   Submit " << i << " succeeded immediately\n";
                }
            }
        }
        
        std::cout << "   Draining pipeline...\n";
        std::this_thread::sleep_for(1s);
        
        pipeline.stop();
        std::cout << "\n";
    }

    // Example 3: Multi-stage with different concurrency
    std::cout << "3. Multi-Stage with Per-Stage Concurrency:\n";
    {
        Pipeline<int, std::string> pipeline;
        
        // Fast stage (4 workers)
        Pipeline<int, std::string>::StageConfig c1;
        c1.workers = 4;
        c1.buffer_size = 16;
        pipeline.addStage<int, int>(
            [](int x) {
                std::this_thread::sleep_for(20ms);
                return x + 100;
            },
            c1
        );
        
        // Medium stage (2 workers)
        Pipeline<int, std::string>::StageConfig c2;
        c2.workers = 2;
        c2.buffer_size = 8;
        pipeline.addStage<int, int>(
            [](int x) {
                std::this_thread::sleep_for(30ms);
                return x * 2;
            },
            c2
        );
        
        // Slow stage (1 worker)
        Pipeline<int, std::string>::StageConfig c3;
        c3.workers = 1;
        c3.buffer_size = 4;
        pipeline.addStage<int, std::string>(
            [](int x) {
                std::this_thread::sleep_for(40ms);
                return "Result: " + std::to_string(x);
            },
            c3
        );
        
        pipeline.start();
        
        std::cout << "   Submitting 10 items to 3-stage pipeline...\n";
        for (int i = 1; i <= 10; ++i) {
            pipeline.submit(i);
        }
        
        std::cout << "   Receiving results:\n";
        for (int i = 0; i < 10; ++i) {
            auto result = pipeline.receive();
            if (result.isOk()) {
                std::cout << "   " << i+1 << ". " << result.value() << "\n";
            }
        }
        
        pipeline.stop();
    }

    std::cout << "\n=== Key Takeaways ===\n";
    std::cout << "- Type-safe stage composition (compile-time checked)\n";
    std::cout << "- Per-stage concurrency (independent worker counts)\n";
    std::cout << "- Automatic backpressure via bounded channels\n";
    std::cout << "- Graceful shutdown (drains pipeline)\n";
    std::cout << "- No manual synchronization needed\n";

    return 0;
}
