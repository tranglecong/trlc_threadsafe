// TRLC-ThreadSafe v2.0 - Pipeline Pattern Tests
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "trlc/threadsafe/patterns/pipeline.hpp"

using namespace trlc::threadsafe::patterns;
using namespace trlc::threadsafe::core;
using namespace std::chrono_literals;

// ============================================================================
// Basic Functionality Tests
// ============================================================================

TEST(PipelineTest, SingleStageProcessing)
{
    Pipeline<int, int> pipeline;

    // Add single stage that doubles input
    pipeline.addStage<int, int>([](int x) { return x * 2; });

    pipeline.start();

    ASSERT_TRUE(pipeline.submit(21).isOk());

    auto result = pipeline.receive();
    ASSERT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);

    pipeline.stop();
}

TEST(PipelineTest, MultiStageProcessing)
{
    Pipeline<int, std::string> pipeline;

    // Stage 1: int -> int (multiply by 2)
    pipeline.addStage<int, int>([](int x) { return x * 2; });

    // Stage 2: int -> int (add 10)
    pipeline.addStage<int, int>([](int x) { return x + 10; });

    // Stage 3: int -> string (convert)
    pipeline.addStage<int, std::string>([](int x) { return std::to_string(x); });

    pipeline.start();

    ASSERT_TRUE(pipeline.submit(10).isOk());

    auto result = pipeline.receive();
    ASSERT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "30");  // (10 * 2) + 10 = 30

    pipeline.stop();
}

TEST(PipelineTest, MultipleInputsProcessing)
{
    Pipeline<int, int> pipeline;

    pipeline.addStage<int, int>([](int x) {
        return x * x;  // Square
    });

    pipeline.start();

    // Submit multiple values
    for (int i = 1; i <= 5; ++i) {
        ASSERT_TRUE(pipeline.submit(i).isOk());
    }

    // Receive results
    std::vector<int> results;
    for (int i = 0; i < 5; ++i) {
        auto result = pipeline.receive();
        ASSERT_TRUE(result.isOk());
        results.push_back(result.value());
    }

    // Results might come in any order due to concurrency
    std::sort(results.begin(), results.end());
    EXPECT_EQ(results, (std::vector<int>{1, 4, 9, 16, 25}));

    pipeline.stop();
}

// ============================================================================
// Concurrency Tests
// ============================================================================

TEST(PipelineTest, ConcurrentWorkersInStage)
{
    Pipeline<int, int> pipeline;

    std::atomic<int> concurrent_count{0};
    std::atomic<int> max_concurrent{0};

    // Add stage with multiple workers
    Pipeline<int, int>::StageConfig config;
    config.workers = 3;
    pipeline.addStage<int, int>(
        [&](int x) {
            int current = concurrent_count.fetch_add(1, std::memory_order_relaxed) + 1;

            // Update max concurrency seen
            int max_val = max_concurrent.load(std::memory_order_relaxed);
            while (current > max_val && !max_concurrent.compare_exchange_weak(
                                            max_val, current, std::memory_order_relaxed)) {
                max_val = max_concurrent.load(std::memory_order_relaxed);
            }

            std::this_thread::sleep_for(10ms);  // Simulate work
            concurrent_count.fetch_sub(1, std::memory_order_relaxed);
            return x;
        },
        config);

    pipeline.start();

    // Submit many tasks to trigger concurrency
    for (int i = 0; i < 10; ++i) {
        pipeline.submit(i);
    }

    // Drain results
    for (int i = 0; i < 10; ++i) {
        pipeline.receive();
    }

    pipeline.stop();

    // Verify multiple workers executed concurrently
    EXPECT_GE(max_concurrent.load(), 2);
}

TEST(PipelineTest, LoadDistributionAcrossWorkers)
{
    Pipeline<int, int> pipeline;

    std::mutex worker_mutex;
    std::set<std::thread::id> worker_threads;

    Pipeline<int, int>::StageConfig config;
    config.workers = 2;
    config.buffer_size = 32;

    pipeline.addStage<int, int>(
        [&](int x) {
            std::lock_guard<std::mutex> lock(worker_mutex);
            worker_threads.insert(std::this_thread::get_id());
            return x;
        },
        config);

    pipeline.start();

    // Submit enough tasks to engage both workers
    for (int i = 0; i < 20; ++i) {
        pipeline.submit(i);
    }

    for (int i = 0; i < 20; ++i) {
        pipeline.receive();
    }

    pipeline.stop();

    // Verify both workers were used
    EXPECT_EQ(worker_threads.size(), 2U);
}

// ============================================================================
// Backpressure Tests
// ============================================================================

TEST(PipelineTest, BackpressureWithSlowConsumer)
{
    Pipeline<int, int> pipeline;

    std::atomic<int> stage2_started{0};

    // Fast producer stage
    Pipeline<int, int>::StageConfig config1;
    config1.buffer_size = 2;  // Very small buffer
    pipeline.addStage<int, int>([](int x) { return x; }, config1);

    // Slow consumer stage
    Pipeline<int, int>::StageConfig config2;
    config2.buffer_size = 2;
    pipeline.addStage<int, int>(
        [&](int x) {
            stage2_started.fetch_add(1);
            std::this_thread::sleep_for(50ms);  // Slow processing
            return x;
        },
        config2);

    pipeline.start();

    // Submit many items quickly
    for (int i = 0; i < 10; ++i) {
        pipeline.submit(i);
    }

    // Give time for some processing but not all
    std::this_thread::sleep_for(30ms);

    // Stage 2 should not have started all items yet due to slow processing
    int started = stage2_started.load();
    EXPECT_LT(started, 10);  // Should not have started all due to backpressure

    pipeline.stop();
}

// ============================================================================
// Error Handling Tests
// ============================================================================

TEST(PipelineTest, ExceptionInStageDoesNotCrash)
{
    Pipeline<int, int> pipeline;

    std::atomic<int> success_count{0};

    pipeline.addStage<int, int>([&](int x) {
        if (x == 5) {
            throw std::runtime_error("Test exception");
        }
        success_count.fetch_add(1);
        return x;
    });

    pipeline.start();

    // Submit values including one that throws
    for (int i = 0; i < 10; ++i) {
        pipeline.submit(i);
    }

    // Pipeline should continue operating
    // Note: Exception item is lost, but pipeline continues
    std::this_thread::sleep_for(100ms);

    pipeline.stop();

    // Should have processed 9 items (all except x == 5)
    EXPECT_EQ(success_count.load(), 9);
}

TEST(PipelineTest, CannotAddStageToRunningPipeline)
{
    Pipeline<int, int> pipeline;

    pipeline.addStage<int, int>([](int x) { return x; });
    pipeline.start();

    // Cannot add stage to running pipeline
    bool threw_exception = false;
    try {
        pipeline.addStage<int, int>([](int x) { return x * 2; });
    } catch (const std::logic_error&) {
        threw_exception = true;
    }
    EXPECT_TRUE(threw_exception);

    pipeline.stop();
}

TEST(PipelineTest, CannotStartEmptyPipeline)
{
    Pipeline<int, int> pipeline;

    EXPECT_THROW(pipeline.start(), std::logic_error);
}

// ============================================================================
// Lifecycle Tests
// ============================================================================

TEST(PipelineTest, StopAndRestart)
{
    Pipeline<int, int> pipeline;

    pipeline.addStage<int, int>([](int x) { return x * 2; });

    // First run
    pipeline.start();
    pipeline.submit(10);
    auto result1 = pipeline.receive();
    ASSERT_TRUE(result1.isOk());
    EXPECT_EQ(result1.value(), 20);
    pipeline.stop();

    // Restart
    pipeline.start();
    pipeline.submit(15);
    auto result2 = pipeline.receive();
    ASSERT_TRUE(result2.isOk());
    EXPECT_EQ(result2.value(), 30);
    pipeline.stop();
}

TEST(PipelineTest, GracefulShutdown)
{
    Pipeline<int, int> pipeline;

    std::atomic<int> completed{0};

    pipeline.addStage<int, int>([&](int x) {
        std::this_thread::sleep_for(10ms);
        completed.fetch_add(1);
        return x;
    });

    pipeline.start();

    // Submit tasks
    for (int i = 0; i < 5; ++i) {
        pipeline.submit(i);
    }

    // Stop should wait for in-flight tasks
    pipeline.stop();

    // All submitted tasks should complete
    EXPECT_EQ(completed.load(), 5);
}

// ============================================================================
// Complex Pipeline Tests
// ============================================================================

TEST(PipelineTest, FiveStageImageProcessingSimulation)
{
    Pipeline<std::string, std::string> pipeline;

    // Stage 1: Load (simulate file read)
    pipeline.addStage<std::string, std::string>(
        [](const std::string& filename) { return filename + "_loaded"; });

    // Stage 2: Decode (simulate image decode)
    pipeline.addStage<std::string, std::string>(
        [](const std::string& data) { return data + "_decoded"; });

    // Stage 3: Resize (simulate resize)
    Pipeline<std::string, std::string>::StageConfig resize_config;
    resize_config.workers = 2;
    pipeline.addStage<std::string, std::string>(
        [](const std::string& data) { return data + "_resized"; },
        resize_config);  // Parallel resize

    // Stage 4: Filter (simulate filter application)
    pipeline.addStage<std::string, std::string>(
        [](const std::string& data) { return data + "_filtered"; });

    // Stage 5: Encode (simulate image encode)
    pipeline.addStage<std::string, std::string>(
        [](const std::string& data) { return data + "_encoded"; });

    pipeline.start();

    pipeline.submit("image.jpg");

    auto result = pipeline.receive();
    ASSERT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "image.jpg_loaded_decoded_resized_filtered_encoded");

    pipeline.stop();
}

TEST(PipelineTest, HighThroughputStressTest)
{
    Pipeline<int, int> pipeline;

    // Simple passthrough pipeline
    Pipeline<int, int>::StageConfig config;
    config.workers = 2;
    pipeline.addStage<int, int>([](int x) { return x; }, config);
    pipeline.addStage<int, int>([](int x) { return x + 1; }, config);
    pipeline.addStage<int, int>([](int x) { return x * 2; }, config);

    pipeline.start();

    constexpr int NUM_ITEMS = 1000;

    // Submit in background thread
    std::thread producer([&] {
        for (int i = 0; i < NUM_ITEMS; ++i) {
            pipeline.submit(i);
        }
    });

    // Receive results
    std::vector<int> results;
    for (int i = 0; i < NUM_ITEMS; ++i) {
        auto result = pipeline.receive();
        if (result.isOk()) {
            results.push_back(result.value());
        }
    }

    producer.join();
    pipeline.stop();

    // Verify all items processed
    EXPECT_EQ(results.size(), NUM_ITEMS);
}

// ============================================================================
// API Tests
// ============================================================================

TEST(PipelineTest, TryReceiveNonBlocking)
{
    Pipeline<int, int> pipeline;

    pipeline.addStage<int, int>([](int x) {
        std::this_thread::sleep_for(50ms);  // Slow stage
        return x;
    });

    pipeline.start();

    pipeline.submit(42);

    // Try receive immediately - should fail (wouldBlock)
    auto result1 = pipeline.tryReceive();
    EXPECT_TRUE(result1.isErr());

    // Wait for processing
    std::this_thread::sleep_for(100ms);

    // Now should succeed
    auto result2 = pipeline.tryReceive();
    ASSERT_TRUE(result2.isOk());
    EXPECT_EQ(result2.value(), 42);

    pipeline.stop();
}

TEST(PipelineTest, StageCount)
{
    Pipeline<int, int> pipeline;

    EXPECT_EQ(pipeline.stageCount(), 0);

    pipeline.addStage<int, int>([](int x) { return x; });
    EXPECT_EQ(pipeline.stageCount(), 1);

    pipeline.addStage<int, int>([](int x) { return x * 2; });
    EXPECT_EQ(pipeline.stageCount(), 2);

    pipeline.addStage<int, int>([](int x) { return x + 1; });
    EXPECT_EQ(pipeline.stageCount(), 3);
}

TEST(PipelineTest, IsRunningStatus)
{
    Pipeline<int, int> pipeline;

    pipeline.addStage<int, int>([](int x) { return x; });

    EXPECT_FALSE(pipeline.isRunning());

    pipeline.start();
    EXPECT_TRUE(pipeline.isRunning());

    pipeline.stop();
    EXPECT_FALSE(pipeline.isRunning());
}

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
