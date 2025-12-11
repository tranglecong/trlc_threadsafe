#include <trlc/threadsafe/containers/concurrent_map.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::containers;
using namespace trlc::threadsafe::core;

// ============================================================================
// Basic Operations Tests
// ============================================================================

TEST(ConcurrentMapBasicTest, DefaultConstruction)
{
    ConcurrentMap<int, int> map;

    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.size(), 0u);
    EXPECT_EQ(map.numShards(), 16u);
}

TEST(ConcurrentMapBasicTest, InsertAndGet)
{
    ConcurrentMap<int, std::string> map;

    bool inserted = map.insert(42, "answer");
    EXPECT_TRUE(inserted);

    auto value = map.get(42);
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), "answer");
}

TEST(ConcurrentMapBasicTest, InsertDuplicate)
{
    ConcurrentMap<int, int> map;

    bool first = map.insert(1, 100);
    EXPECT_TRUE(first);

    bool duplicate = map.insert(1, 200);
    EXPECT_FALSE(duplicate);

    // Original value preserved
    auto value = map.get(1);
    EXPECT_EQ(value.value(), 100);
}

TEST(ConcurrentMapBasicTest, InsertOrAssign)
{
    ConcurrentMap<std::string, int> map;

    // First insert
    map.insertOrAssign("key", 1);
    EXPECT_EQ(map.get("key").value(), 1);

    // Update
    map.insertOrAssign("key", 2);
    EXPECT_EQ(map.get("key").value(), 2);

    // Another update
    map.insertOrAssign("key", 3);
    EXPECT_EQ(map.get("key").value(), 3);
}

TEST(ConcurrentMapBasicTest, Contains)
{
    ConcurrentMap<int, int> map;

    EXPECT_FALSE(map.contains(42));

    map.insert(42, 100);
    EXPECT_TRUE(map.contains(42));

    EXPECT_FALSE(map.contains(99));
}

TEST(ConcurrentMapBasicTest, Erase)
{
    ConcurrentMap<int, std::string> map;

    map.insert(1, "one");
    map.insert(2, "two");
    map.insert(3, "three");

    EXPECT_EQ(map.size(), 3u);

    // Erase existing
    bool removed = map.erase(2);
    EXPECT_TRUE(removed);
    EXPECT_EQ(map.size(), 2u);
    EXPECT_FALSE(map.contains(2));

    // Erase non-existing
    bool not_found = map.erase(99);
    EXPECT_FALSE(not_found);
    EXPECT_EQ(map.size(), 2u);

    // Verify remaining
    EXPECT_TRUE(map.contains(1));
    EXPECT_TRUE(map.contains(3));
}

TEST(ConcurrentMapBasicTest, SizeAndEmpty)
{
    ConcurrentMap<int, int> map;

    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.size(), 0u);

    map.insert(1, 10);
    EXPECT_FALSE(map.empty());
    EXPECT_EQ(map.size(), 1u);

    map.insert(2, 20);
    map.insert(3, 30);
    EXPECT_EQ(map.size(), 3u);

    map.erase(2);
    EXPECT_EQ(map.size(), 2u);

    map.erase(1);
    map.erase(3);
    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.size(), 0u);
}

TEST(ConcurrentMapBasicTest, GetNonExisting)
{
    ConcurrentMap<int, int> map;

    auto value = map.get(999);
    EXPECT_TRUE(value.isNone());
}

// NOTE: ConcurrentMap::get() returns Option<V> which requires V to be copyable.
// For move-only types, use contains() to check existence, then extract via
// custom methods if needed. This is a known limitation of the copy-based API.
TEST(ConcurrentMapBasicTest, CopyableValues)
{
    struct Value {
        int data;
        std::string label;
    };

    ConcurrentMap<int, Value> map;

    map.insert(1, Value{42, "test"});

    auto value = map.get(1);
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value().data, 42);
    EXPECT_EQ(value.value().label, "test");
}

TEST(ConcurrentMapBasicTest, StringKeys)
{
    ConcurrentMap<std::string, int> map;

    map.insert("apple", 1);
    map.insert("banana", 2);
    map.insert("cherry", 3);

    EXPECT_EQ(map.get("apple").value(), 1);
    EXPECT_EQ(map.get("banana").value(), 2);
    EXPECT_EQ(map.get("cherry").value(), 3);

    EXPECT_FALSE(map.contains("durian"));
}

// ============================================================================
// Modification Tests
// ============================================================================

TEST(ConcurrentMapModifyTest, ModifyIfExists)
{
    ConcurrentMap<std::string, int> map;

    map.insert("counter", 0);

    bool modified = map.modifyIf("counter", [](int& value) { value += 10; });

    EXPECT_TRUE(modified);
    EXPECT_EQ(map.get("counter").value(), 10);
}

TEST(ConcurrentMapModifyTest, ModifyIfNotExists)
{
    ConcurrentMap<int, int> map;

    bool modified = map.modifyIf(999, [](int& value) { value = 42; });

    EXPECT_FALSE(modified);
    EXPECT_FALSE(map.contains(999));
}

TEST(ConcurrentMapModifyTest, MultipleModifications)
{
    ConcurrentMap<std::string, int> map;

    map.insert("score", 100);

    map.modifyIf("score", [](int& v) { v += 10; });
    EXPECT_EQ(map.get("score").value(), 110);

    map.modifyIf("score", [](int& v) { v *= 2; });
    EXPECT_EQ(map.get("score").value(), 220);

    map.modifyIf("score", [](int& v) { v -= 20; });
    EXPECT_EQ(map.get("score").value(), 200);
}

TEST(ConcurrentMapModifyTest, ComplexValueModification)
{
    struct Data {
        int count = 0;
        std::string label;
    };

    ConcurrentMap<int, Data> map;
    map.insert(1, Data{10, "initial"});

    map.modifyIf(1, [](Data& data) {
        data.count += 5;
        data.label = "modified";
    });

    auto value = map.get(1);
    EXPECT_EQ(value.value().count, 15);
    EXPECT_EQ(value.value().label, "modified");
}

// ============================================================================
// Iteration Tests
// ============================================================================

TEST(ConcurrentMapIterationTest, Snapshot)
{
    ConcurrentMap<int, std::string> map;

    map.insert(1, "one");
    map.insert(2, "two");
    map.insert(3, "three");

    auto snapshot = map.snapshot();

    EXPECT_EQ(snapshot.size(), 3u);

    // Verify all entries present
    std::vector<int> keys;
    for (const auto& [key, value] : snapshot) {
        keys.push_back(key);
    }

    std::sort(keys.begin(), keys.end());
    EXPECT_EQ(keys, std::vector<int>({1, 2, 3}));
}

TEST(ConcurrentMapIterationTest, ForEach)
{
    ConcurrentMap<int, int> map;

    for (int i = 0; i < 10; ++i) {
        map.insert(i, i * 10);
    }

    int count = 0;
    int sum = 0;

    map.forEach([&](int /*key*/, int value) {
        ++count;
        sum += value;
    });

    EXPECT_EQ(count, 10);
    EXPECT_EQ(sum, 450);  // 0+10+20+...+90
}

TEST(ConcurrentMapIterationTest, EmptySnapshot)
{
    ConcurrentMap<int, int> map;

    auto snapshot = map.snapshot();
    EXPECT_TRUE(snapshot.empty());
}

TEST(ConcurrentMapIterationTest, SnapshotConsistency)
{
    ConcurrentMap<int, int> map;

    for (int i = 0; i < 100; ++i) {
        map.insert(i, i);
    }

    auto snapshot = map.snapshot();
    EXPECT_EQ(snapshot.size(), 100u);

    // Verify all values correct
    for (const auto& [key, value] : snapshot) {
        EXPECT_EQ(key, value);
    }
}

// ============================================================================
// Concurrent Access Tests
// ============================================================================

TEST(ConcurrentMapConcurrencyTest, ConcurrentInserts)
{
    ConcurrentMap<int, int> map;

    constexpr int kThreads = 4;
    constexpr int kItemsPerThread = 1000;

    std::vector<std::thread> threads;

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < kItemsPerThread; ++i) {
                int key = t * kItemsPerThread + i;
                map.insert(key, key * 2);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Verify all inserted
    EXPECT_EQ(map.size(), static_cast<size_t>(kThreads * kItemsPerThread));

    // Spot check some values
    EXPECT_EQ(map.get(0).value(), 0);
    EXPECT_EQ(map.get(1000).value(), 2000);
    EXPECT_EQ(map.get(2500).value(), 5000);
}

TEST(ConcurrentMapConcurrencyTest, ConcurrentReads)
{
    ConcurrentMap<int, std::string> map;

    // Prepopulate
    for (int i = 0; i < 100; ++i) {
        map.insert(i, "value_" + std::to_string(i));
    }

    constexpr int kReaders = 8;
    constexpr int kReadsPerThread = 1000;

    std::atomic<int> successful_reads{0};
    std::vector<std::thread> readers;

    for (int r = 0; r < kReaders; ++r) {
        readers.emplace_back([&]() {
            for (int i = 0; i < kReadsPerThread; ++i) {
                int key = i % 100;
                auto value = map.get(key);
                if (value.isSome()) {
                    ++successful_reads;
                }
            }
        });
    }

    for (auto& reader : readers) {
        reader.join();
    }

    EXPECT_EQ(successful_reads, kReaders * kReadsPerThread);
}

TEST(ConcurrentMapConcurrencyTest, MixedWorkload)
{
    ConcurrentMap<int, int> map;

    constexpr int kWriters = 2;
    constexpr int kReaders = 4;
    constexpr int kOpsPerThread = 500;

    std::vector<std::thread> threads;

    // Writers
    for (int w = 0; w < kWriters; ++w) {
        threads.emplace_back([&, w]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                int key = w * kOpsPerThread + i;
                map.insert(key, key);
            }
        });
    }

    // Readers
    for (int r = 0; r < kReaders; ++r) {
        threads.emplace_back([&]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                int key = i % (kWriters * kOpsPerThread);
                map.get(key);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // All writes should succeed
    EXPECT_EQ(map.size(), static_cast<size_t>(kWriters * kOpsPerThread));
}

TEST(ConcurrentMapConcurrencyTest, ConcurrentModifications)
{
    ConcurrentMap<int, int> map;

    constexpr int kKeys = 10;
    constexpr int kThreads = 8;
    constexpr int kIncrementsPerThread = 1000;

    // Initialize counters
    for (int i = 0; i < kKeys; ++i) {
        map.insert(i, 0);
    }

    std::vector<std::thread> threads;

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < kIncrementsPerThread; ++i) {
                int key = i % kKeys;
                map.modifyIf(key, [](int& counter) { counter++; });
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Verify total increments
    int total = 0;
    for (int i = 0; i < kKeys; ++i) {
        auto value = map.get(i);
        total += value.value();
    }

    EXPECT_EQ(total, kThreads * kIncrementsPerThread);
}

TEST(ConcurrentMapConcurrencyTest, HighContention)
{
    ConcurrentMap<int, int> map;

    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 1000;
    constexpr int kHotKeys = 4;  // Few keys, high contention

    std::vector<std::thread> threads;

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                int key = i % kHotKeys;

                if (i % 2 == 0) {
                    map.insertOrAssign(key, i);
                } else {
                    map.get(key);
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Should complete without deadlock
    EXPECT_TRUE(true);
}

TEST(ConcurrentMapConcurrencyTest, ConcurrentErases)
{
    ConcurrentMap<int, int> map;

    constexpr int kItems = 1000;

    // Prepopulate
    for (int i = 0; i < kItems; ++i) {
        map.insert(i, i);
    }

    EXPECT_EQ(map.size(), static_cast<size_t>(kItems));

    constexpr int kThreads = 4;
    std::vector<std::thread> threads;

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = t; i < kItems; i += kThreads) {
                map.erase(i);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_TRUE(map.empty());
}

// ============================================================================
// Scalability Tests
// ============================================================================

TEST(ConcurrentMapScalabilityTest, ShardDistribution)
{
    ConcurrentMap<int, int, 16> map;

    // Insert many items
    constexpr int kItems = 10000;
    for (int i = 0; i < kItems; ++i) {
        map.insert(i, i);
    }

    EXPECT_EQ(map.size(), static_cast<size_t>(kItems));

    // Distribution should be relatively even
    // (This is probabilistic, but with 10000 items and 16 shards,
    //  we expect ~625 items per shard on average)
}

TEST(ConcurrentMapScalabilityTest, DifferentShardCounts)
{
    // 4 shards
    {
        ConcurrentMap<int, int, 4> map;
        EXPECT_EQ(map.numShards(), 4u);

        for (int i = 0; i < 100; ++i) {
            map.insert(i, i);
        }

        EXPECT_EQ(map.size(), 100u);
    }

    // 32 shards
    {
        ConcurrentMap<int, int, 32> map;
        EXPECT_EQ(map.numShards(), 32u);

        for (int i = 0; i < 100; ++i) {
            map.insert(i, i);
        }

        EXPECT_EQ(map.size(), 100u);
    }
}

// ============================================================================
// Edge Case Tests
// ============================================================================

TEST(ConcurrentMapEdgeCaseTest, LargeMap)
{
    ConcurrentMap<int, int> map;

    constexpr int kItems = 100000;

    for (int i = 0; i < kItems; ++i) {
        map.insert(i, i * 2);
    }

    EXPECT_EQ(map.size(), static_cast<size_t>(kItems));

    // Spot check
    EXPECT_EQ(map.get(0).value(), 0);
    EXPECT_EQ(map.get(50000).value(), 100000);
    EXPECT_EQ(map.get(99999).value(), 199998);
}

TEST(ConcurrentMapEdgeCaseTest, ComplexTypes)
{
    struct ComplexValue {
        int id;
        std::string name;
        std::vector<int> data;

        bool operator==(const ComplexValue& other) const
        {
            return id == other.id && name == other.name && data == other.data;
        }
    };

    ConcurrentMap<int, ComplexValue> map;

    ComplexValue v1{1, "test", {1, 2, 3}};
    map.insert(1, v1);

    auto retrieved = map.get(1);
    ASSERT_TRUE(retrieved.isSome());
    EXPECT_EQ(retrieved.value(), v1);
}

TEST(ConcurrentMapEdgeCaseTest, ClearMap)
{
    ConcurrentMap<int, int> map;

    for (int i = 0; i < 100; ++i) {
        map.insert(i, i);
    }

    EXPECT_EQ(map.size(), 100u);

    map.clear();

    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.size(), 0u);

    // Verify items removed
    for (int i = 0; i < 100; ++i) {
        EXPECT_FALSE(map.contains(i));
    }
}

TEST(ConcurrentMapEdgeCaseTest, InsertAfterErase)
{
    ConcurrentMap<int, std::string> map;

    map.insert(42, "first");
    EXPECT_EQ(map.get(42).value(), "first");

    map.erase(42);
    EXPECT_FALSE(map.contains(42));

    map.insert(42, "second");
    EXPECT_EQ(map.get(42).value(), "second");
}

TEST(ConcurrentMapEdgeCaseTest, RepeatedInsertOrAssign)
{
    ConcurrentMap<int, int> map;

    for (int i = 0; i < 1000; ++i) {
        map.insertOrAssign(1, i);
    }

    EXPECT_EQ(map.size(), 1u);
    EXPECT_EQ(map.get(1).value(), 999);
}

// ============================================================================
// Performance Smoke Tests
// ============================================================================

TEST(ConcurrentMapPerformanceTest, ThroughputSmoke)
{
    ConcurrentMap<int, int> map;

    constexpr int kOps = 10000;

    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < kOps; ++i) {
        map.insert(i, i);
    }

    for (int i = 0; i < kOps; ++i) {
        map.get(i);
    }

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    // Should complete in reasonable time (< 100ms for 20K ops)
    EXPECT_LT(duration.count(), 100000);
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
