#include <trlc/threadsafe/core/memory/storage.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// NodeStorage Tests
// ============================================================================

TEST(NodeStorage, BasicAllocation)
{
    NodeStorage<int> storage;

    auto* node = storage.allocate();
    ASSERT_NE(node, nullptr);

    node->construct(42);
    EXPECT_EQ(*node->ptr(), 42);

    node->destroy();
    storage.deallocate(node);
}

TEST(NodeStorage, MultipleAllocations)
{
    NodeStorage<int> storage;

    constexpr size_t count = 10;
    std::vector<NodeStorage<int>::Node*> nodes;

    // Allocate nodes
    for (size_t i = 0; i < count; ++i) {
        auto* node = storage.allocate();
        ASSERT_NE(node, nullptr);
        node->construct(static_cast<int>(i * 10));
        nodes.push_back(node);
    }

    // Verify values
    for (size_t i = 0; i < count; ++i) {
        EXPECT_EQ(*nodes[i]->ptr(), static_cast<int>(i * 10));
    }

    // Deallocate all
    for (auto* node : nodes) {
        node->destroy();
        storage.deallocate(node);
    }
}

TEST(NodeStorage, AllocationRecycling)
{
    NodeStorage<int> storage;

    // Allocate and deallocate
    auto* node1 = storage.allocate();
    node1->construct(100);
    node1->destroy();
    storage.deallocate(node1);

    // Next allocation should reuse the freed node
    auto* node2 = storage.allocate();
    EXPECT_EQ(node1, node2) << "Free list should recycle nodes";

    node2->construct(200);
    EXPECT_EQ(*node2->ptr(), 200);

    node2->destroy();
    storage.deallocate(node2);
}

TEST(NodeStorage, NonTrivialType)
{
    struct TestType {
        int value;
        std::string name;

        TestType(int v, std::string n) : value(v), name(std::move(n)) {}

        ~TestType() = default;
    };

    NodeStorage<TestType> storage;

    auto* node = storage.allocate();
    node->construct(42, "test");

    EXPECT_EQ(node->ptr()->value, 42);
    EXPECT_EQ(node->ptr()->name, "test");

    node->destroy();
    storage.deallocate(node);
}

TEST(NodeStorage, NodeNextPointer)
{
    NodeStorage<int> storage;

    auto* node1 = storage.allocate();
    auto* node2 = storage.allocate();

    node1->construct(1);
    node2->construct(2);

    // Link nodes
    node1->next.store(node2, std::memory_order_relaxed);

    // Verify linkage
    EXPECT_EQ(node1->next.load(std::memory_order_relaxed), node2);
    EXPECT_EQ(*node1->next.load()->ptr(), 2);

    node1->destroy();
    node2->destroy();
    storage.deallocate(node1);
    storage.deallocate(node2);
}

TEST(NodeStorage, IntrusiveListPattern)
{
    NodeStorage<int> storage;

    // Build intrusive linked list
    NodeStorage<int>::Node* head = nullptr;

    for (int i = 0; i < 5; ++i) {
        auto* node = storage.allocate();
        node->construct(i);
        node->next.store(head, std::memory_order_relaxed);
        head = node;
    }

    // Traverse and verify
    int expected = 4;  // Pushed in reverse order
    auto* current = head;
    while (current != nullptr) {
        EXPECT_EQ(*current->ptr(), expected);
        --expected;
        current = current->next.load(std::memory_order_relaxed);
    }

    // Cleanup
    current = head;
    while (current != nullptr) {
        auto* next = current->next.load(std::memory_order_relaxed);
        current->destroy();
        storage.deallocate(current);
        current = next;
    }
}

TEST(NodeStorage, ConstPtr)
{
    NodeStorage<int> storage;

    auto* node = storage.allocate();
    node->construct(42);

    const auto* const_node = node;
    const int* const_ptr = const_node->ptr();
    EXPECT_EQ(*const_ptr, 42);

    node->destroy();
    storage.deallocate(node);
}

// ============================================================================
// ShardedStorage Tests
// ============================================================================

TEST(ShardedStorage, PowerOfTwoAssertion)
{
    // These should compile
    [[maybe_unused]] ShardedStorage<int, 1> storage1;
    [[maybe_unused]] ShardedStorage<int, 2> storage2;
    [[maybe_unused]] ShardedStorage<int, 4> storage4;
    [[maybe_unused]] ShardedStorage<int, 8> storage8;
    [[maybe_unused]] ShardedStorage<int, 16> storage16;
    [[maybe_unused]] ShardedStorage<int, 32> storage32;

    // Non-power-of-2 should fail to compile (tested manually)
    // ShardedStorage<int, 3> storage3;   // ❌ Compile error
    // ShardedStorage<int, 5> storage5;   // ❌ Compile error
    // ShardedStorage<int, 17> storage17; // ❌ Compile error

    SUCCEED();
}

TEST(ShardedStorage, NumShards)
{
    EXPECT_EQ((ShardedStorage<int, 1>::numShards()), 1u);
    EXPECT_EQ((ShardedStorage<int, 4>::numShards()), 4u);
    EXPECT_EQ((ShardedStorage<int, 16>::numShards()), 16u);
    EXPECT_EQ((ShardedStorage<int, 32>::numShards()), 32u);
}

TEST(ShardedStorage, DefaultShards)
{
    [[maybe_unused]] ShardedStorage<int> storage;  // Default: 16 shards
    EXPECT_EQ(ShardedStorage<int>::numShards(), 16u);
}

TEST(ShardedStorage, ShardAccess)
{
    ShardedStorage<int, 4> storage;

    // Initialize shards
    storage.shard(0) = 10;
    storage.shard(1) = 20;
    storage.shard(2) = 30;
    storage.shard(3) = 40;

    // Verify values
    EXPECT_EQ(storage.shard(0), 10);
    EXPECT_EQ(storage.shard(1), 20);
    EXPECT_EQ(storage.shard(2), 30);
    EXPECT_EQ(storage.shard(3), 40);
}

TEST(ShardedStorage, ConstShardAccess)
{
    ShardedStorage<int, 4> storage;

    storage.shard(0) = 100;
    storage.shard(1) = 200;

    const auto& const_storage = storage;
    EXPECT_EQ(const_storage.shard(0), 100);
    EXPECT_EQ(const_storage.shard(1), 200);
}

TEST(ShardedStorage, ShardIndex)
{
    using Storage = ShardedStorage<int, 16>;

    // Test hash distribution
    std::vector<size_t> indices;
    for (int i = 0; i < 100; ++i) {
        size_t idx = Storage::shardIndex(i);
        EXPECT_LT(idx, 16u) << "Shard index must be in range [0, 16)";
        indices.push_back(idx);
    }

    // Verify we hit multiple shards (not all same shard)
    std::sort(indices.begin(), indices.end());
    auto unique_end = std::unique(indices.begin(), indices.end());
    size_t unique_count = std::distance(indices.begin(), unique_end);
    EXPECT_GT(unique_count, 1u) << "Should distribute across multiple shards";
}

TEST(ShardedStorage, ShardForKey)
{
    ShardedStorage<int, 8> storage;

    // Initialize all shards
    for (size_t i = 0; i < 8; ++i) {
        storage.shard(i) = static_cast<int>(i * 100);
    }

    // Access by key
    int key1 = 42;
    int key2 = 123;

    int& shard1 = storage.shardFor(key1);
    int& shard2 = storage.shardFor(key2);

    // Same key should always map to same shard
    EXPECT_EQ(&storage.shardFor(key1), &shard1);
    EXPECT_EQ(&storage.shardFor(key2), &shard2);
}

TEST(ShardedStorage, StringKeySharding)
{
    ShardedStorage<int, 16> storage;

    // Initialize shards
    for (size_t i = 0; i < 16; ++i) {
        storage.shard(i) = 0;
    }

    // Distribute keys across shards
    std::vector<std::string> keys = {"user:1",    "user:2",    "user:3",    "user:4",
                                     "session:a", "session:b", "session:c", "session:d"};

    for (const auto& key : keys) {
        storage.shardFor(key) += 1;
    }

    // Verify distribution (not all in one shard)
    int non_zero_shards = 0;
    for (size_t i = 0; i < 16; ++i) {
        if (storage.shard(i) > 0) {
            ++non_zero_shards;
        }
    }

    EXPECT_GT(non_zero_shards, 1) << "Keys should distribute across shards";
}

TEST(ShardedStorage, ComplexType)
{
    struct ShardData {
        std::atomic<int> counter{0};
        std::string name;
    };

    ShardedStorage<ShardData, 4> storage;

    // Initialize shards
    storage.shard(0).name = "shard0";
    storage.shard(1).name = "shard1";

    EXPECT_EQ(storage.shard(0).name, "shard0");
    EXPECT_EQ(storage.shard(1).name, "shard1");
    EXPECT_EQ(storage.shard(0).counter.load(), 0);
}

TEST(ShardedStorage, CacheAlignment)
{
    ShardedStorage<int, 4> storage;

    // Verify shards are on different cache lines
    uintptr_t addr0 = reinterpret_cast<uintptr_t>(&storage.shard(0));
    uintptr_t addr1 = reinterpret_cast<uintptr_t>(&storage.shard(1));

    intptr_t distance = static_cast<intptr_t>(addr1 - addr0);
    EXPECT_GE(std::abs(distance), static_cast<intptr_t>(CACHE_LINE_SIZE))
        << "Shards should be on different cache lines";
}

TEST(ShardedStorage, ShardDistributionQuality)
{
    using Storage = ShardedStorage<int, 16>;

    std::vector<int> counts(16, 0);

    // Hash many keys
    for (int i = 0; i < 1600; ++i) {
        size_t shard = Storage::shardIndex(i);
        ++counts[shard];
    }

    // Check distribution is reasonably uniform
    // (not perfect, but should be within 50% of ideal)
    constexpr int ideal = 1600 / 16;  // 100 per shard
    for (int count : counts) {
        EXPECT_GT(count, ideal / 2);
        EXPECT_LT(count, ideal * 2);
    }
}

// ============================================================================
// Concurrent Access Pattern Tests
// ============================================================================

TEST(ShardedStorage, ConcurrentMapPattern)
{
    struct Shard {
        std::atomic<int> counter{0};
    };

    ShardedStorage<Shard, 16> storage;

    constexpr size_t num_threads = 4;
    constexpr size_t increments_per_thread = 10000;

    std::vector<std::thread> threads;
    for (size_t t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t]() {
            for (size_t i = 0; i < increments_per_thread; ++i) {
                // Each thread accesses different keys
                int key = static_cast<int>(t * increments_per_thread + i);
                auto& shard = storage.shardFor(key);
                shard.counter.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Sum all shard counters
    int total = 0;
    for (size_t i = 0; i < 16; ++i) {
        total += storage.shard(i).counter.load();
    }

    EXPECT_EQ(total, static_cast<int>(num_threads * increments_per_thread));
}

TEST(NodeStorage, ConcurrentLockFreeStackPattern)
{
    NodeStorage<int> storage;
    std::atomic<NodeStorage<int>::Node*> head{nullptr};

    constexpr size_t num_threads = 4;
    constexpr size_t pushes_per_thread = 100;

    std::vector<std::thread> threads;
    for (size_t t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t]() {
            for (size_t i = 0; i < pushes_per_thread; ++i) {
                auto* node = storage.allocate();
                node->construct(static_cast<int>(t * pushes_per_thread + i));

                // Lock-free push
                auto* old_head = head.load(std::memory_order_relaxed);
                do {
                    node->next.store(old_head, std::memory_order_relaxed);
                } while (!head.compare_exchange_weak(old_head, node, std::memory_order_release,
                                                     std::memory_order_relaxed));
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Count nodes
    size_t count = 0;
    auto* current = head.load(std::memory_order_acquire);
    while (current != nullptr) {
        ++count;
        current = current->next.load(std::memory_order_relaxed);
    }

    EXPECT_EQ(count, num_threads * pushes_per_thread);

    // Cleanup
    current = head.load(std::memory_order_acquire);
    while (current != nullptr) {
        auto* next = current->next.load(std::memory_order_relaxed);
        current->destroy();
        storage.deallocate(current);
        current = next;
    }
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
