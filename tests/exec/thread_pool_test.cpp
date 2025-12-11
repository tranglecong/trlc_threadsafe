#include <trlc/threadsafe/exec/thread_pool.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::exec;
using namespace std::chrono_literals;

class ThreadPoolTest : public ::testing::Test
{
  protected:
    void SetUp() override {}

    void TearDown() override {}
};

// === Basic Functionality Tests ===

TEST_F(ThreadPoolTest, ConstructAndDestroy)
{
    ThreadPool pool(4);
    EXPECT_EQ(pool.size(), 4);
}

TEST_F(ThreadPoolTest, DefaultConstructorUsesHardwareConcurrency)
{
    ThreadPool pool;
    EXPECT_GT(pool.size(), 0);
}

TEST_F(ThreadPoolTest, SubmitSingleTask)
{
    ThreadPool pool(2);

    auto counter = std::make_shared<std::atomic<int>>(0);
    pool.submit([counter] { counter->fetch_add(1); });

    pool.shutdown();

    EXPECT_EQ(counter->load(), 1) << "Task must complete before shutdown returns";
}

TEST_F(ThreadPoolTest, SubmitMultipleTasks)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 100) << "All tasks must complete - 100% guarantee";
}

// === Coordination Tests ===

TEST_F(ThreadPoolTest, GuaranteesAllTasksComplete)
{
    ThreadPool pool(4);

    constexpr int NUM_TASKS = 1000;
    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < NUM_TASKS; ++i) {
        pool.submit([counter] {
            std::this_thread::yield();  // Introduce scheduling variance
            counter->fetch_add(1);
        });
    }

    pool.shutdown();

    // Must be 100% - no relaxed threshold
    EXPECT_EQ(counter->load(), NUM_TASKS) << "Hybrid design guarantees 100% task completion";
}

TEST_F(ThreadPoolTest, CompletesAllTasksSubmittedBeforeShutdown)
{
    ThreadPool pool(4);

    auto phase1_done = std::make_shared<std::atomic<int>>(0);
    auto phase2_done = std::make_shared<std::atomic<int>>(0);

    // Phase 1: Submit long-running tasks
    for (int i = 0; i < 10; ++i) {
        pool.submit([phase1_done] {
            std::this_thread::sleep_for(5ms);
            phase1_done->fetch_add(1);
        });
    }

    // Phase 2: Submit quick tasks
    for (int i = 0; i < 10; ++i) {
        pool.submit([phase2_done] { phase2_done->fetch_add(1); });
    }

    // All tasks submitted - now shutdown and wait
    pool.shutdown();

    EXPECT_EQ(phase1_done->load(), 10) << "All phase 1 tasks must complete";
    EXPECT_EQ(phase2_done->load(), 10) << "All phase 2 tasks must complete";
}

TEST_F(ThreadPoolTest, DrainPhaseWithConcurrentSubmission)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    // Submit initial batch
    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] {
            std::this_thread::sleep_for(1ms);
            counter->fetch_add(1);
        });
    }

    // Concurrent thread submitting more tasks
    std::thread submitter([&pool, counter] {
        std::this_thread::sleep_for(5ms);  // Let some tasks start
        for (int i = 0; i < 100; ++i) {
            pool.submit([counter] { counter->fetch_add(1); });
        }
    });

    submitter.join();
    pool.shutdown();

    EXPECT_EQ(counter->load(), 200) << "Tasks submitted during execution must all complete";
}

// === Work-Stealing Tests ===

TEST_F(ThreadPoolTest, WorkStealingDistributesLoad)
{
    ThreadPool pool(4);

    std::vector<std::shared_ptr<std::atomic<int>>> counters;
    for (size_t i = 0; i < pool.size(); ++i) {
        counters.push_back(std::make_shared<std::atomic<int>>(0));
    }

    // Submit many tasks - work-stealing should distribute them
    for (int i = 0; i < 1000; ++i) {
        size_t worker_id = i % pool.size();
        pool.submit([counter = counters[worker_id]] {
            std::this_thread::sleep_for(1ms);
            counter->fetch_add(1);
        });
    }

    pool.shutdown();

    int total = 0;
    for (const auto& counter : counters) {
        total += counter->load();
    }

    EXPECT_EQ(total, 1000) << "All tasks must complete despite distribution";
}

// === Edge Cases ===

TEST_F(ThreadPoolTest, EmptyPoolShutdown)
{
    ThreadPool pool(2);
    pool.shutdown();  // No tasks submitted
    // Should not hang or crash
}

TEST_F(ThreadPoolTest, MultipleShutdownsAreIdempotent)
{
    ThreadPool pool(2);

    auto counter = std::make_shared<std::atomic<int>>(0);
    pool.submit([counter] { counter->fetch_add(1); });

    pool.shutdown();
    pool.shutdown();  // Second call should be no-op

    EXPECT_EQ(counter->load(), 1);
}

TEST_F(ThreadPoolTest, SubmitAfterShutdownIsNoOp)
{
    ThreadPool pool(2);

    auto counter = std::make_shared<std::atomic<int>>(0);
    pool.submit([counter] { counter->fetch_add(1); });

    pool.shutdown();

    // Submit after shutdown - should be ignored
    pool.submit([counter] { counter->fetch_add(1); });

    EXPECT_EQ(counter->load(), 1) << "Tasks submitted after shutdown must be rejected";
}

TEST_F(ThreadPoolTest, HandlesEmptyTasks)
{
    ThreadPool pool(2);

    pool.submit(nullptr);  // Empty task
    pool.submit([] {});    // Valid task

    pool.shutdown();
    // Should not crash
}

TEST_F(ThreadPoolTest, SingleWorkerPool)
{
    ThreadPool pool(1);

    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 100) << "Single worker must complete all tasks";
}

// === Stress Tests ===

TEST_F(ThreadPoolTest, HighConcurrencyStress)
{
    ThreadPool pool(8);

    constexpr int NUM_TASKS = 10000;
    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < NUM_TASKS; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), NUM_TASKS)
        << "High concurrency stress test must complete 100% of tasks";
}

TEST_F(ThreadPoolTest, ManySmallTasks)
{
    ThreadPool pool(4);

    constexpr int NUM_TASKS = 100000;
    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < NUM_TASKS; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), NUM_TASKS) << "Many small tasks must all complete";
}

TEST_F(ThreadPoolTest, MixedDurationTasks)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    // Mix of fast and slow tasks
    for (int i = 0; i < 100; ++i) {
        if (i % 10 == 0) {
            // Slow task
            pool.submit([counter] {
                std::this_thread::sleep_for(10ms);
                counter->fetch_add(1);
            });
        } else {
            // Fast task
            pool.submit([counter] { counter->fetch_add(1); });
        }
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 100) << "Mixed duration tasks must all complete";
}

// === Exception Safety ===

TEST_F(ThreadPoolTest, ExceptionsDoNotTerminateWorkers)
{
    ThreadPool pool(2);

    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < 10; ++i) {
        pool.submit([counter, i] {
            if (i % 2 == 0) {
                throw std::runtime_error("Test exception");
            }
            counter->fetch_add(1);
        });
    }

    pool.shutdown();

    // Even tasks should complete despite odd tasks throwing
    EXPECT_EQ(counter->load(), 5) << "Non-throwing tasks must complete";
}

// === Performance Tests ===

TEST_F(ThreadPoolTest, ShutdownCompletesQuickly)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    auto start = std::chrono::steady_clock::now();
    pool.shutdown();
    auto duration = std::chrono::steady_clock::now() - start;

    EXPECT_EQ(counter->load(), 100);
    EXPECT_LT(duration, 100ms) << "Shutdown should complete quickly with coordinated drain";
}

TEST_F(ThreadPoolTest, FastPathSubmissionIsEfficient)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < 10000; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    auto submit_duration = std::chrono::steady_clock::now() - start;

    pool.shutdown();

    EXPECT_EQ(counter->load(), 10000);
    EXPECT_LT(submit_duration, 100ms) << "Submission should be efficient (lock-free fast path)";
}

// === Correctness Tests ===

TEST_F(ThreadPoolTest, TasksExecuteExactlyOnce)
{
    ThreadPool pool(4);

    constexpr int NUM_TASKS = 1000;
    auto execution_flags = std::make_shared<std::vector<std::atomic<int>>>(NUM_TASKS);

    for (int i = 0; i < NUM_TASKS; ++i) {
        pool.submit([execution_flags, i] { (*execution_flags)[i].fetch_add(1); });
    }

    pool.shutdown();

    for (int i = 0; i < NUM_TASKS; ++i) {
        EXPECT_EQ((*execution_flags)[i].load(), 1) << "Task " << i << " must execute exactly once";
    }
}

TEST_F(ThreadPoolTest, RoundRobinDistribution)
{
    ThreadPool pool(4);

    constexpr int NUM_TASKS = 100;
    auto counter = std::make_shared<std::atomic<int>>(0);

    // Submit tasks that will be distributed round-robin
    for (int i = 0; i < NUM_TASKS; ++i) {
        pool.submit([counter] {
            std::this_thread::sleep_for(1ms);
            counter->fetch_add(1);
        });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), NUM_TASKS) << "Round-robin distribution must not lose tasks";
}

// === Global Completion Detection ===

TEST_F(ThreadPoolTest, DetectsGlobalCompletionCorrectly)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);
    auto phase1_done = std::make_shared<std::atomic<bool>>(false);

    // Phase 1: Submit tasks
    for (int i = 0; i < 100; ++i) {
        pool.submit([counter, phase1_done] { counter->fetch_add(1); });
    }

    // Give time for phase 1 to complete
    std::this_thread::sleep_for(10ms);
    phase1_done->store(true);

    // Phase 2: Submit more after phase 1 completes
    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 200) << "Global completion must account for all submitted tasks";
}

TEST_F(ThreadPoolTest, IdleWorkersWakeOnNewWork)
{
    ThreadPool pool(4);

    auto counter = std::make_shared<std::atomic<int>>(0);

    // Submit initial task to make workers go idle
    pool.submit([counter] { counter->fetch_add(1); });

    std::this_thread::sleep_for(10ms);  // Let workers go idle

    // Submit more work - idle workers should wake up
    for (int i = 0; i < 100; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 101) << "Idle workers must wake and process new tasks";
}

// === Shutdown Coordination ===

TEST_F(ThreadPoolTest, LastWorkerExitsProtocol)
{
    ThreadPool pool(2);

    auto counter = std::make_shared<std::atomic<int>>(0);

    for (int i = 0; i < 10; ++i) {
        pool.submit([counter] { counter->fetch_add(1); });
    }

    pool.shutdown();

    EXPECT_EQ(counter->load(), 10) << "Last-worker-exits protocol must complete all tasks";
}

TEST_F(ThreadPoolTest, BoundedDrainWithNoWork)
{
    ThreadPool pool(4);

    // Submit no tasks - drain should exit quickly
    auto start = std::chrono::steady_clock::now();
    pool.shutdown();
    auto duration = std::chrono::steady_clock::now() - start;

    EXPECT_LT(duration, 500ms) << "Bounded drain must exit quickly when no work present";
}
