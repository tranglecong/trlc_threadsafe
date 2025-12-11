#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "trlc/threadsafe/sync/rw_guarded.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// Test fixture for common setup
class RwGuardedTest : public ::testing::Test
{
  protected:
    struct Cache {
        std::unordered_map<std::string, int> data;
        int read_count = 0;
        int write_count = 0;
    };
};

// ============================================================================
// Basic Operations
// ============================================================================

TEST_F(RwGuardedTest, DefaultConstruction)
{
    RwGuarded<int> guarded;

    int value = guarded.withRead([](const auto& val) { return val; });

    EXPECT_EQ(value, 0);
}

TEST_F(RwGuardedTest, ConstructionWithValue)
{
    RwGuarded<int> guarded(42);

    int value = guarded.withRead([](const auto& val) { return val; });

    EXPECT_EQ(value, 42);
}

TEST_F(RwGuardedTest, ConstructionWithMultipleArgs)
{
    RwGuarded<std::pair<int, std::string>> guarded(42, "hello");

    auto [num, str] = guarded.withRead([](const auto& pair) { return pair; });

    EXPECT_EQ(num, 42);
    EXPECT_EQ(str, "hello");
}

// ============================================================================
// Lambda-Scoped Access (withRead/withWrite)
// ============================================================================

TEST_F(RwGuardedTest, WithReadAccess)
{
    RwGuarded<Cache> cache;

    cache.withWrite([](auto& c) { c.data["key"] = 100; });

    int value = cache.withRead([](const auto& c) { return c.data.at("key"); });

    EXPECT_EQ(value, 100);
}

TEST_F(RwGuardedTest, WithWriteAccess)
{
    RwGuarded<Cache> cache;

    cache.withWrite([](auto& c) {
        c.data["key1"] = 10;
        c.data["key2"] = 20;
        c.write_count++;
    });

    size_t size = cache.withRead([](const auto& c) { return c.data.size(); });

    EXPECT_EQ(size, 2);
}

TEST_F(RwGuardedTest, WithReadReturnValue)
{
    RwGuarded<std::vector<int>> vec(std::vector<int>{1, 2, 3, 4, 5});

    size_t size = vec.withRead([](const auto& v) { return v.size(); });

    int first = vec.withRead([](const auto& v) { return v.front(); });

    EXPECT_EQ(size, 5);
    EXPECT_EQ(first, 1);
}

TEST_F(RwGuardedTest, WithWriteReturnValue)
{
    RwGuarded<std::vector<int>> vec;

    size_t new_size = vec.withWrite([](auto& v) {
        v.push_back(1);
        v.push_back(2);
        return v.size();
    });

    EXPECT_EQ(new_size, 2);
}

// ============================================================================
// Manual Locking (lockRead/lockWrite)
// ============================================================================

TEST_F(RwGuardedTest, ManualReadLock)
{
    RwGuarded<Cache> cache;

    cache.withWrite([](auto& c) { c.data["test"] = 42; });

    {
        auto read_guard = cache.lockRead();
        EXPECT_EQ(read_guard->data.at("test"), 42);
    }  // Read lock released
}

TEST_F(RwGuardedTest, ManualWriteLock)
{
    RwGuarded<Cache> cache;

    {
        auto write_guard = cache.lockWrite();
        write_guard->data["key"] = 100;
        write_guard->write_count++;
    }  // Write lock released

    int value = cache.withRead([](const auto& c) { return c.data.at("key"); });

    EXPECT_EQ(value, 100);
}

TEST_F(RwGuardedTest, ReadGuardArrowOperator)
{
    RwGuarded<Cache> cache;

    cache.withWrite([](auto& c) { c.data["test"] = 42; });

    auto read_guard = cache.lockRead();
    EXPECT_EQ(read_guard->data.size(), 1);
}

TEST_F(RwGuardedTest, WriteGuardArrowOperator)
{
    RwGuarded<Cache> cache;

    auto write_guard = cache.lockWrite();
    write_guard->data["key"] = 100;

    EXPECT_EQ(write_guard->data.at("key"), 100);
}

TEST_F(RwGuardedTest, ReadGuardDereference)
{
    RwGuarded<int> guarded(42);

    auto read_guard = guarded.lockRead();
    EXPECT_EQ(*read_guard, 42);
}

TEST_F(RwGuardedTest, WriteGuardDereference)
{
    RwGuarded<int> guarded(42);

    auto write_guard = guarded.lockWrite();
    *write_guard = 100;

    EXPECT_EQ(*write_guard, 100);
}

// ============================================================================
// Guard Move Semantics
// ============================================================================

TEST_F(RwGuardedTest, ReadGuardMoveConstructor)
{
    RwGuarded<int> guarded(42);

    auto guard1 = guarded.lockRead();
    auto guard2 = std::move(guard1);

    EXPECT_EQ(*guard2, 42);
}

TEST_F(RwGuardedTest, WriteGuardMoveConstructor)
{
    RwGuarded<int> guarded(42);

    auto guard1 = guarded.lockWrite();
    *guard1 = 100;

    auto guard2 = std::move(guard1);
    EXPECT_EQ(*guard2, 100);

    *guard2 = 200;
    EXPECT_EQ(*guard2, 200);
}

TEST_F(RwGuardedTest, WriteGuardMoveAssignment)
{
    RwGuarded<int> guarded(42);

    auto guard1 = guarded.lockWrite();
    *guard1 = 100;

    RwGuarded<int> other(0);
    auto guard2 = other.lockWrite();

    guard2 = std::move(guard1);
    EXPECT_EQ(*guard2, 100);
}

// ============================================================================
// Reader-Writer Semantics
// ============================================================================

TEST_F(RwGuardedTest, MultipleReadersNoBlocking)
{
    RwGuarded<int> guarded(42);
    std::atomic<int> concurrent_readers{0};
    std::atomic<int> max_concurrent{0};

    constexpr int kReaders = 10;
    std::vector<std::thread> readers;

    for (int i = 0; i < kReaders; ++i) {
        readers.emplace_back([&] {
            auto read_guard = guarded.lockRead();

            int current = ++concurrent_readers;
            int expected = max_concurrent.load();
            while (current > expected && !max_concurrent.compare_exchange_weak(expected, current)) {
                expected = max_concurrent.load();
            }

            std::this_thread::sleep_for(10ms);

            --concurrent_readers;
        });
    }

    for (auto& t : readers) {
        t.join();
    }

    // Should have had multiple concurrent readers
    EXPECT_GT(max_concurrent.load(), 1);
}

TEST_F(RwGuardedTest, WriterBlocksReaders)
{
    RwGuarded<int> guarded(0);
    std::atomic<bool> writer_active{false};
    std::atomic<int> reader_count_while_writing{0};

    std::thread writer([&] {
        auto write_guard = guarded.lockWrite();
        writer_active = true;
        std::this_thread::sleep_for(50ms);
        writer_active = false;
    });

    std::this_thread::sleep_for(10ms);

    std::vector<std::thread> readers;
    for (int i = 0; i < 5; ++i) {
        readers.emplace_back([&] {
            auto read_guard = guarded.lockRead();
            if (writer_active) {
                ++reader_count_while_writing;
            }
        });
    }

    writer.join();
    for (auto& t : readers) {
        t.join();
    }

    // No readers should have been active while writer held the lock
    EXPECT_EQ(reader_count_while_writing.load(), 0);
}

TEST_F(RwGuardedTest, WritersExcludeEachOther)
{
    RwGuarded<int> guarded(0);
    std::atomic<int> concurrent_writers{0};

    constexpr int kWriters = 5;
    std::vector<std::thread> writers;

    for (int i = 0; i < kWriters; ++i) {
        writers.emplace_back([&] {
            auto write_guard = guarded.lockWrite();

            int current = ++concurrent_writers;
            EXPECT_EQ(current, 1);  // Should never have >1 writer

            std::this_thread::sleep_for(5ms);

            --concurrent_writers;
        });
    }

    for (auto& t : writers) {
        t.join();
    }
}

// ============================================================================
// Concurrent Access Patterns
// ============================================================================

TEST_F(RwGuardedTest, ReadHeavyWorkload)
{
    RwGuarded<std::unordered_map<int, int>> map;

    // Initialize with some data
    map.withWrite([](auto& m) {
        for (int i = 0; i < 100; ++i) {
            m[i] = i * 2;
        }
    });

    std::atomic<int> read_count{0};
    std::atomic<int> write_count{0};

    constexpr int kThreads = 16;
    constexpr int kOpsPerThread = 1000;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                if (j % 20 == 0) {
                    // 5% writes
                    map.withWrite([&, i, j](auto& m) {
                        m[i * 1000 + j] = j;
                        ++write_count;
                    });
                } else {
                    // 95% reads
                    map.withRead([&](const auto& m) {
                        auto it = m.find(i % 100);
                        if (it != m.end()) {
                            [[maybe_unused]] int val = it->second;
                        }
                        ++read_count;
                    });
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_GT(read_count.load(), write_count.load() * 10);
}

TEST_F(RwGuardedTest, ConcurrentReadsAndWrites)
{
    RwGuarded<std::vector<int>> vec;

    constexpr int kReaders = 8;
    constexpr int kWriters = 2;
    constexpr int kOpsPerThread = 500;

    std::atomic<size_t> total_reads{0};
    std::atomic<size_t> total_writes{0};

    std::vector<std::thread> threads;

    // Writers
    for (int i = 0; i < kWriters; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                vec.withWrite([&, i, j](auto& v) {
                    v.push_back(i * 1000 + j);
                    ++total_writes;
                });
            }
        });
    }

    // Readers
    for (int i = 0; i < kReaders; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                vec.withRead([&](const auto& v) {
                    [[maybe_unused]] size_t size = v.size();
                    ++total_reads;
                });
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    size_t final_size = vec.withRead([](const auto& v) { return v.size(); });

    EXPECT_EQ(final_size, kWriters * kOpsPerThread);
    EXPECT_EQ(total_writes.load(), kWriters * kOpsPerThread);
    EXPECT_EQ(total_reads.load(), kReaders * kOpsPerThread);
}

// ============================================================================
// Cache Use Case
// ============================================================================

TEST_F(RwGuardedTest, CacheReadWritePattern)
{
    RwGuarded<Cache> cache;

    // Populate cache
    cache.withWrite([](auto& c) {
        for (int i = 0; i < 10; ++i) {
            c.data[std::to_string(i)] = i * 10;
        }
    });

    std::atomic<int> cache_hits{0};
    std::atomic<int> cache_misses{0};

    constexpr int kThreads = 8;
    constexpr int kLookupsPerThread = 1000;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kLookupsPerThread; ++j) {
                std::string key = std::to_string(j % 15);

                // Try read first
                bool found =
                    cache.withRead([&](const auto& c) { return c.data.find(key) != c.data.end(); });

                if (found) {
                    ++cache_hits;
                } else {
                    // Cache miss - write new entry
                    cache.withWrite([&](auto& c) {
                        if (c.data.find(key) == c.data.end()) {
                            c.data[key] = j;
                        }
                    });
                    ++cache_misses;
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    size_t final_cache_size = cache.withRead([](const auto& c) { return c.data.size(); });

    EXPECT_EQ(final_cache_size, 15);
    EXPECT_GT(cache_hits.load(), cache_misses.load());
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST_F(RwGuardedTest, StressTestHighContention)
{
    RwGuarded<int> counter(0);

    constexpr int kReaders = 16;
    constexpr int kWriters = 4;
    constexpr int kOpsPerThread = 1000;

    std::vector<std::thread> threads;

    // Readers
    for (int i = 0; i < kReaders; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                counter.withRead([](const auto& val) { [[maybe_unused]] int tmp = val; });
            }
        });
    }

    // Writers
    for (int i = 0; i < kWriters; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                counter.withWrite([](auto& val) { ++val; });
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int final_value = counter.withRead([](const auto& val) { return val; });

    EXPECT_EQ(final_value, kWriters * kOpsPerThread);
}

// ============================================================================
// Complex Types
// ============================================================================

TEST_F(RwGuardedTest, ComplexTypeReadWrite)
{
    struct Config {
        std::string name;
        std::unordered_map<std::string, std::string> settings;
        std::vector<int> ports;

        int totalPorts() const { return static_cast<int>(ports.size()); }
    };

    RwGuarded<Config> config(Config{"app", {}, {}});

    // Write initial config
    config.withWrite([](auto& cfg) {
        cfg.settings["host"] = "localhost";
        cfg.settings["timeout"] = "30";
        cfg.ports = {8080, 8081, 8082};
    });

    // Multiple readers
    std::vector<std::thread> readers;
    for (int i = 0; i < 5; ++i) {
        readers.emplace_back([&] {
            std::string host =
                config.withRead([](const auto& cfg) { return cfg.settings.at("host"); });
            EXPECT_EQ(host, "localhost");

            int port_count = config.withRead([](const auto& cfg) { return cfg.totalPorts(); });
            EXPECT_EQ(port_count, 3);
        });
    }

    for (auto& t : readers) {
        t.join();
    }
}

// ============================================================================
// Main
// ============================================================================

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
