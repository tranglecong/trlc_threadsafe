#include <trlc/threadsafe/core/memory/cache_aligned.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Basic Tests
// ============================================================================

TEST(CacheAligned, DefaultConstruction)
{
    CacheAligned<int> aligned;
    // Default-constructed (uninitialized for POD types like int)
    // Just verify we can access it without crash
    aligned.value = 42;
    EXPECT_EQ(aligned.value, 42);
}

TEST(CacheAligned, ValueConstruction)
{
    CacheAligned<int> aligned(42);
    EXPECT_EQ(aligned.value, 42);
}

TEST(CacheAligned, CopyConstruction)
{
    const int val = 123;
    CacheAligned<int> aligned(val);
    EXPECT_EQ(aligned.value, 123);
}

TEST(CacheAligned, MoveConstruction)
{
    std::string val = "Hello, World!";
    CacheAligned<std::string> aligned(std::move(val));
    EXPECT_EQ(aligned.value, "Hello, World!");
}

TEST(CacheAligned, PerfectForwarding)
{
    // Construct string with perfect forwarding
    CacheAligned<std::string> aligned(10, 'x');  // string(size_t, char)
    EXPECT_EQ(aligned.value, "xxxxxxxxxx");
}

// ============================================================================
// Assignment Tests
// ============================================================================

TEST(CacheAligned, CopyAssignment)
{
    CacheAligned<int> aligned;
    aligned = 999;
    EXPECT_EQ(aligned.value, 999);
}

TEST(CacheAligned, MoveAssignment)
{
    CacheAligned<std::string> aligned;
    aligned = std::string("moved");
    EXPECT_EQ(aligned.value, "moved");
}

// ============================================================================
// Conversion Tests
// ============================================================================

TEST(CacheAligned, DereferenceOperator)
{
    CacheAligned<int> aligned(42);
    EXPECT_EQ(*aligned, 42);
    *aligned = 100;
    EXPECT_EQ(*aligned, 100);
}

TEST(CacheAligned, ArrowOperator)
{
    struct Data {
        int x;
        int y;
    };

    CacheAligned<Data> aligned(Data{10, 20});
    EXPECT_EQ(aligned->x, 10);
    EXPECT_EQ(aligned->y, 20);
    aligned->x = 30;
    EXPECT_EQ(aligned->x, 30);
}

// ============================================================================
// Alignment Tests
// ============================================================================

TEST(CacheAligned, Alignment)
{
    CacheAligned<int> aligned1;
    CacheAligned<int> aligned2;
    CacheAligned<int> aligned3;

    // Each should be aligned to cache line
    EXPECT_EQ(reinterpret_cast<uintptr_t>(&aligned1) % CACHE_LINE_SIZE, 0u);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(&aligned2) % CACHE_LINE_SIZE, 0u);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(&aligned3) % CACHE_LINE_SIZE, 0u);
}

TEST(CacheAligned, Size)
{
    // CacheAligned<int> should be at least CACHE_LINE_SIZE bytes
    EXPECT_GE(sizeof(CacheAligned<int>), CACHE_LINE_SIZE);
}

// ============================================================================
// False Sharing Test
// ============================================================================

TEST(CacheAligned, FalseSharingPrevention)
{
    struct Counters {
        CacheAligned<std::atomic<uint64_t>> producer_count;
        CacheAligned<std::atomic<uint64_t>> consumer_count;
    };

    Counters counters{};
    counters.producer_count.value.store(0);
    counters.consumer_count.value.store(0);

    // Ensure counters are on different cache lines
    const auto producer_addr = reinterpret_cast<uintptr_t>(&counters.producer_count);
    const auto consumer_addr = reinterpret_cast<uintptr_t>(&counters.consumer_count);

    // Should be at least one cache line apart
    EXPECT_GE(std::abs(static_cast<intptr_t>(consumer_addr - producer_addr)),
              static_cast<intptr_t>(CACHE_LINE_SIZE));
}

// ============================================================================
// Multithreaded Test
// ============================================================================

TEST(CacheAligned, ConcurrentAccess)
{
    struct ThreadData {
        CacheAligned<std::atomic<uint64_t>> counter;
    };

    std::vector<ThreadData> data(4);
    for (auto& d : data) {
        d.counter.value.store(0);
    }

    std::vector<std::thread> threads;
    constexpr uint64_t iterations = 100'000;

    for (size_t i = 0; i < data.size(); ++i) {
        threads.emplace_back([&, i]() {
            for (uint64_t j = 0; j < iterations; ++j) {
                data[i].counter.value.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    for (size_t i = 0; i < data.size(); ++i) {
        EXPECT_EQ(data[i].counter.value.load(), iterations);
    }
}

// ============================================================================
// CachelinePad Tests
// ============================================================================

TEST(CachelinePad, Size)
{
    EXPECT_EQ(sizeof(CachelinePad<>), CACHE_LINE_SIZE);
    EXPECT_EQ(sizeof(CachelinePad<64>), 64u);
    EXPECT_EQ(sizeof(CachelinePad<128>), 128u);
}

TEST(CachelinePad, UsageInStruct)
{
    struct Node {
        int data;
        CachelinePad<> pad;
        std::atomic<Node*> next;
    };

    // Ensure padding prevents false sharing
    Node test_node{42, {}, nullptr};
    const auto data_addr = reinterpret_cast<uintptr_t>(&test_node.data);
    const auto next_addr = reinterpret_cast<uintptr_t>(&test_node.next);

    EXPECT_GE(sizeof(Node), CACHE_LINE_SIZE);
    EXPECT_GT(next_addr - data_addr, CACHE_LINE_SIZE);
}
