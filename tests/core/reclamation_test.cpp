#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "trlc/threadsafe/core/atomic/reclamation.hpp"

using namespace trlc::threadsafe::core;

// Test node structure
struct TestNode {
    int value;
    std::atomic<TestNode*> next{nullptr};

    static std::atomic<int> construct_count;
    static std::atomic<int> destruct_count;

    explicit TestNode(int v) : value(v) { construct_count.fetch_add(1, std::memory_order_relaxed); }

    ~TestNode() { destruct_count.fetch_add(1, std::memory_order_relaxed); }
};

std::atomic<int> TestNode::construct_count{0};
std::atomic<int> TestNode::destruct_count{0};

// Reset counters before each test
class ReclamationTestFixture : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        TestNode::construct_count.store(0, std::memory_order_relaxed);
        TestNode::destruct_count.store(0, std::memory_order_relaxed);
    }
};

// =============================================================================
// EpochReclamation Tests
// =============================================================================

TEST_F(ReclamationTestFixture, EpochBasicPinUnpin)
{
    EpochReclamation reclamation;

    uint64_t epoch1 = reclamation.currentEpoch();

    {
        auto guard = reclamation.pin();
        EXPECT_EQ(guard.epoch(), epoch1);
        EXPECT_EQ(reclamation.activeThreads(), 1u);
    }  // Unpin

    EXPECT_EQ(reclamation.activeThreads(), 0u);
}

TEST_F(ReclamationTestFixture, EpochNestedPin)
{
    EpochReclamation reclamation;

    auto guard1 = reclamation.pin();
    EXPECT_EQ(reclamation.activeThreads(), 1u);

    {
        auto guard2 = reclamation.pin();
        EXPECT_EQ(reclamation.activeThreads(), 1u);  // Still 1 thread
    }

    EXPECT_EQ(reclamation.activeThreads(), 1u);  // Still pinned by guard1
}

TEST_F(ReclamationTestFixture, EpochSimpleRetire)
{
    EpochReclamation reclamation;

    auto* node = new TestNode(42);
    EXPECT_EQ(TestNode::construct_count.load(), 1);
    EXPECT_EQ(TestNode::destruct_count.load(), 0);

    {
        auto guard = reclamation.pin();
        reclamation.retire(node);

        // Node not yet reclaimed (still in current epoch)
        EXPECT_EQ(TestNode::destruct_count.load(), 0);
    }

    // Force reclamation attempts
    reclamation.tryReclaim();

    // May need multiple attempts to advance epochs
    for (int i = 0; i < 10; ++i) {
        reclamation.tryReclaim();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // Eventually should be reclaimed
    EXPECT_GT(TestNode::destruct_count.load(), 0);
}

TEST_F(ReclamationTestFixture, EpochMultipleRetire)
{
    EpochReclamation reclamation;

    constexpr int kNodes = 100;

    {
        auto guard = reclamation.pin();
        for (int i = 0; i < kNodes; ++i) {
            auto* node = new TestNode(i);
            reclamation.retire(node);
        }
    }

    EXPECT_EQ(TestNode::construct_count.load(), kNodes);

    // Force multiple reclamation cycles
    for (int i = 0; i < 20; ++i) {
        reclamation.tryReclaim();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // All should eventually be reclaimed
    EXPECT_EQ(TestNode::destruct_count.load(), kNodes);
}

TEST_F(ReclamationTestFixture, EpochConcurrentPinUnpin)
{
    EpochReclamation reclamation;
    constexpr int kThreads = 4;
    constexpr int kIterations = 1000;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&reclamation]() {
            for (int i = 0; i < kIterations; ++i) {
                auto guard = reclamation.pin();
                // Simulate some work
                std::this_thread::yield();
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // All threads should have unpinned
    EXPECT_EQ(reclamation.activeThreads(), 0u);
}

TEST_F(ReclamationTestFixture, EpochConcurrentRetire)
{
    EpochReclamation reclamation;
    constexpr int kThreads = 4;
    constexpr int kNodesPerThread = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&reclamation]() {
            auto guard = reclamation.pin();
            for (int i = 0; i < kNodesPerThread; ++i) {
                auto* node = new TestNode(i);
                reclamation.retire(node);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(TestNode::construct_count.load(), kThreads * kNodesPerThread);

    // Force reclamation
    for (int i = 0; i < 30; ++i) {
        reclamation.tryReclaim();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    // Eventually all should be reclaimed
    EXPECT_EQ(TestNode::destruct_count.load(), kThreads * kNodesPerThread);
}

TEST_F(ReclamationTestFixture, EpochGuardMoveable)
{
    EpochReclamation reclamation;

    auto guard1 = reclamation.pin();
    uint64_t epoch = guard1.epoch();
    EXPECT_EQ(reclamation.activeThreads(), 1u);

    // Move construct
    EpochGuard guard2(std::move(guard1));
    EXPECT_EQ(guard2.epoch(), epoch);
    EXPECT_EQ(reclamation.activeThreads(), 1u);

    // Move assign
    EpochGuard guard3 = std::move(guard2);
    EXPECT_EQ(guard3.epoch(), epoch);
    EXPECT_EQ(reclamation.activeThreads(), 1u);
}

TEST_F(ReclamationTestFixture, EpochMemoryLeak)
{
    // Test for memory leaks with AddressSanitizer
    {
        EpochReclamation reclamation;

        for (int i = 0; i < 1000; ++i) {
            auto guard = reclamation.pin();
            auto* node = new TestNode(i);
            reclamation.retire(node);
        }

        // Force reclamation
        for (int i = 0; i < 30; ++i) {
            reclamation.tryReclaim();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }  // Destructor should clean up remaining

    // All nodes should be destroyed
    EXPECT_EQ(TestNode::construct_count.load(), TestNode::destruct_count.load());
}

// =============================================================================
// HazardPointer Tests
// =============================================================================

TEST_F(ReclamationTestFixture, HazardPointerBasicProtect)
{
    HazardPointerManager mgr;
    std::atomic<TestNode*> ptr{new TestNode(42)};

    {
        auto hp = mgr.acquire();
        TestNode* safe_ptr = hp.protect(ptr);

        EXPECT_NE(safe_ptr, nullptr);
        EXPECT_EQ(safe_ptr->value, 42);
    }

    // Clean up
    delete ptr.load();
}

TEST_F(ReclamationTestFixture, HazardPointerReset)
{
    HazardPointerManager mgr;
    std::atomic<TestNode*> ptr{new TestNode(42)};

    auto hp = mgr.acquire();
    TestNode* safe_ptr = hp.protect(ptr);
    EXPECT_NE(safe_ptr, nullptr);

    hp.reset();

    // Can protect again
    safe_ptr = hp.protect(ptr);
    EXPECT_NE(safe_ptr, nullptr);

    delete ptr.load();
}

TEST_F(ReclamationTestFixture, HazardPointerRetireAndScan)
{
    HazardPointerManager mgr;

    auto* node = new TestNode(42);
    EXPECT_EQ(TestNode::construct_count.load(), 1);
    EXPECT_EQ(TestNode::destruct_count.load(), 0);

    mgr.retire(node);
    EXPECT_EQ(TestNode::destruct_count.load(), 0);  // Not yet reclaimed

    mgr.scan();
    EXPECT_EQ(TestNode::destruct_count.load(), 1);  // Reclaimed immediately
}

TEST_F(ReclamationTestFixture, HazardPointerProtectFromReclamation)
{
    HazardPointerManager mgr;
    std::atomic<TestNode*> ptr{new TestNode(42)};

    {
        auto hp = mgr.acquire();
        TestNode* safe_ptr = hp.protect(ptr);

        // Retire the pointer
        mgr.retire(ptr.load());
        EXPECT_EQ(TestNode::destruct_count.load(), 0);

        // Scan should NOT reclaim (protected by hazard)
        mgr.scan();
        EXPECT_EQ(TestNode::destruct_count.load(), 0);

        // Can still safely access
        EXPECT_EQ(safe_ptr->value, 42);
    }  // hp destroyed, protection removed

    // Now scan should reclaim
    mgr.scan();
    EXPECT_EQ(TestNode::destruct_count.load(), 1);
}

TEST_F(ReclamationTestFixture, HazardPointerMultipleHazards)
{
    HazardPointerManager mgr(3);  // 3 hazards per thread

    std::atomic<TestNode*> ptr1{new TestNode(1)};
    std::atomic<TestNode*> ptr2{new TestNode(2)};
    std::atomic<TestNode*> ptr3{new TestNode(3)};

    auto hp1 = mgr.acquire();
    auto hp2 = mgr.acquire();
    auto hp3 = mgr.acquire();

    TestNode* safe1 = hp1.protect(ptr1);
    TestNode* safe2 = hp2.protect(ptr2);
    TestNode* safe3 = hp3.protect(ptr3);

    EXPECT_EQ(safe1->value, 1);
    EXPECT_EQ(safe2->value, 2);
    EXPECT_EQ(safe3->value, 3);

    // Clean up
    delete ptr1.load();
    delete ptr2.load();
    delete ptr3.load();
}

TEST_F(ReclamationTestFixture, HazardPointerConcurrentProtect)
{
    HazardPointerManager mgr;
    std::atomic<TestNode*> shared_ptr{new TestNode(100)};

    constexpr int kThreads = 4;
    constexpr int kIterations = 100;
    std::atomic<int> success_count{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&mgr, &shared_ptr, &success_count]() {
            for (int i = 0; i < kIterations; ++i) {
                auto hp = mgr.acquire();
                TestNode* safe_ptr = hp.protect(shared_ptr);

                if (safe_ptr && safe_ptr->value == 100) {
                    success_count.fetch_add(1, std::memory_order_relaxed);
                }

                std::this_thread::yield();
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(success_count.load(), kThreads * kIterations);

    delete shared_ptr.load();
}

TEST_F(ReclamationTestFixture, HazardPointerConcurrentRetire)
{
    HazardPointerManager mgr;
    constexpr int kThreads = 4;
    constexpr int kNodesPerThread = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&mgr]() {
            for (int i = 0; i < kNodesPerThread; ++i) {
                auto* node = new TestNode(i);
                mgr.retire(node);
            }
            // Scan from each thread to reclaim its own retired list
            for (int i = 0; i < 5; ++i) {
                mgr.scan();
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(TestNode::construct_count.load(), kThreads * kNodesPerThread);

    // Additional scans from main thread
    for (int i = 0; i < 5; ++i) {
        mgr.scan();
    }

    EXPECT_EQ(TestNode::destruct_count.load(), kThreads * kNodesPerThread);
}

TEST_F(ReclamationTestFixture, HazardPointerMoveable)
{
    HazardPointerManager mgr;
    std::atomic<TestNode*> ptr{new TestNode(42)};

    auto hp1 = mgr.acquire();
    TestNode* safe1 = hp1.protect(ptr);

    // Move construct
    HazardPointer hp2(std::move(hp1));

    // Move assign
    HazardPointer hp3 = std::move(hp2);

    // Still protected
    EXPECT_EQ(safe1->value, 42);

    delete ptr.load();
}

TEST_F(ReclamationTestFixture, HazardPointerMemoryLeak)
{
    // Test for memory leaks with AddressSanitizer
    {
        HazardPointerManager mgr;

        for (int i = 0; i < 1000; ++i) {
            auto* node = new TestNode(i);
            mgr.retire(node);
        }

        // Scan multiple times
        for (int i = 0; i < 10; ++i) {
            mgr.scan();
        }
    }  // Destructor should clean up remaining

    // All nodes should be destroyed
    EXPECT_EQ(TestNode::construct_count.load(), TestNode::destruct_count.load());
}

// =============================================================================
// Lock-Free Stack with Reclamation (Integration Test)
// =============================================================================

template<typename Reclamation>
class SimpleLockFreeStack
{
  public:
    SimpleLockFreeStack() = default;

    ~SimpleLockFreeStack()
    {
        // Pop all remaining nodes
        while (auto node = tryPop()) {
            // Nodes cleaned up by reclamation
        }
    }

    void push(int value)
    {
        auto guard = _reclamation.pin();

        auto* new_node = new TestNode(value);
        TestNode* old_head = _head.load(std::memory_order_relaxed);

        do {
            new_node->next.store(old_head, std::memory_order_relaxed);
        } while (!_head.compare_exchange_weak(old_head, new_node, std::memory_order_release,
                                              std::memory_order_relaxed));
    }

    TestNode* tryPop()
    {
        auto guard = _reclamation.pin();

        TestNode* old_head = _head.load(std::memory_order_acquire);
        while (old_head) {
            TestNode* next = old_head->next.load(std::memory_order_relaxed);

            if (_head.compare_exchange_weak(old_head, next, std::memory_order_acquire,
                                            std::memory_order_relaxed)) {
                // Success - retire old head
                _reclamation.retire(old_head);
                return old_head;
            }
        }

        return nullptr;
    }

  private:
    std::atomic<TestNode*> _head{nullptr};
    Reclamation _reclamation;
};

TEST_F(ReclamationTestFixture, LockFreeStackWithEpochReclamation)
{
    SimpleLockFreeStack<EpochReclamation> stack;

    constexpr int kOps = 1000;

    // Push
    for (int i = 0; i < kOps; ++i) {
        stack.push(i);
    }

    // Pop
    for (int i = 0; i < kOps; ++i) {
        auto* node = stack.tryPop();
        EXPECT_NE(node, nullptr);
    }

    // Empty
    EXPECT_EQ(stack.tryPop(), nullptr);
}

TEST_F(ReclamationTestFixture, LockFreeStackConcurrent)
{
    SimpleLockFreeStack<EpochReclamation> stack;

    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 1000;

    // Concurrent push
    std::vector<std::thread> push_threads;
    for (int t = 0; t < kThreads; ++t) {
        push_threads.emplace_back([&stack, t]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                stack.push(t * kOpsPerThread + i);
            }
        });
    }

    for (auto& thread : push_threads) {
        thread.join();
    }

    // Concurrent pop
    std::atomic<int> pop_count{0};
    std::vector<std::thread> pop_threads;
    for (int t = 0; t < kThreads; ++t) {
        pop_threads.emplace_back([&stack, &pop_count]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                if (stack.tryPop()) {
                    pop_count.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    for (auto& thread : pop_threads) {
        thread.join();
    }

    EXPECT_EQ(pop_count.load(), kThreads * kOpsPerThread);
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
