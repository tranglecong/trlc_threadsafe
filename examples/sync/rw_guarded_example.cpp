#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "trlc/threadsafe/sync/rw_guarded.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Configuration Cache (Read-Heavy Workload)
// ============================================================================

void example_config_cache()
{
    std::cout << "\n=== Example 1: Configuration Cache ===" << std::endl;

    struct Config {
        std::unordered_map<std::string, std::string> settings;
        int read_count = 0;
        int write_count = 0;
    };

    RwGuarded<Config> config;

    std::atomic<int> total_reads{0};
    std::atomic<int> total_writes{0};

    // Initialize with some default settings
    config.withWrite([](auto& cfg) {
        cfg.settings["host"] = "localhost";
        cfg.settings["port"] = "8080";
        cfg.settings["timeout"] = "30";
        cfg.settings["max_connections"] = "100";
        std::cout << "Initialized config with " << cfg.settings.size() << " settings\n";
    });

    // Many readers
    constexpr int kReaders = 10;
    std::vector<std::thread> readers;

    for (int i = 0; i < kReaders; ++i) {
        readers.emplace_back([&, i] {
            for (int j = 0; j < 100; ++j) {
                // Read config
                std::string host = config.withRead([&](const auto& cfg) {
                    // Track reads
                    return cfg.settings.at("host");
                });

                ++total_reads;

                if (j % 25 == 0) {
                    std::cout << "Reader " << i << " read host: " << host << std::endl;
                }

                std::this_thread::sleep_for(1ms);
            }
        });
    }

    // Few writers (configuration updates are rare)
    constexpr int kWriters = 2;
    std::vector<std::thread> writers;

    for (int i = 0; i < kWriters; ++i) {
        writers.emplace_back([&, i] {
            for (int j = 0; j < 5; ++j) {
                // Update config
                config.withWrite([&, i, j](auto& cfg) {
                    cfg.settings["dynamic_" + std::to_string(i)] = std::to_string(j);
                    std::cout << "Writer " << i << " updated config (iteration " << j << ")\n";
                });

                ++total_writes;
                std::this_thread::sleep_for(50ms);
            }
        });
    }

    for (auto& t : readers) {
        t.join();
    }
    for (auto& t : writers) {
        t.join();
    }

    size_t final_size = config.withRead([](const auto& cfg) { return cfg.settings.size(); });

    std::cout << "\nStatistics:\n";
    std::cout << "  Total reads:  " << total_reads.load() << std::endl;
    std::cout << "  Total writes: " << total_writes.load() << std::endl;
    std::cout << "  Read/Write ratio: " << (double)total_reads / total_writes << ":1\n";
    std::cout << "  Final config size: " << final_size << " settings" << std::endl;
}

// ============================================================================
// Example 2: Concurrent Data Structure (Manual Guards)
// ============================================================================

void example_concurrent_map()
{
    std::cout << "\n=== Example 2: Concurrent Map with Manual Guards ===" << std::endl;

    RwGuarded<std::unordered_map<int, std::string>> map;

    std::atomic<int> successful_reads{0};
    std::atomic<int> failed_reads{0};
    std::atomic<int> inserts{0};

    // Populate with initial data
    {
        auto write_guard = map.lockWrite();
        for (int i = 0; i < 10; ++i) {
            write_guard->insert({i, "value_" + std::to_string(i)});
        }
        std::cout << "Initialized map with " << write_guard->size() << " entries\n";
    }

    // Reader threads
    constexpr int kReaders = 8;
    std::vector<std::thread> readers;

    for (int i = 0; i < kReaders; ++i) {
        readers.emplace_back([&, i] {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> dis(0, 19);

            for (int j = 0; j < 100; ++j) {
                int key = dis(gen);

                auto read_guard = map.lockRead();
                auto it = read_guard->find(key);

                if (it != read_guard->end()) {
                    ++successful_reads;
                    if (j % 20 == 0) {
                        std::cout << "Reader " << i << " found key " << key << " -> " << it->second
                                  << std::endl;
                    }
                } else {
                    ++failed_reads;
                }

                std::this_thread::sleep_for(2ms);
            }
        });
    }

    // Writer threads
    constexpr int kWriters = 2;
    std::vector<std::thread> writers;

    for (int i = 0; i < kWriters; ++i) {
        writers.emplace_back([&, i] {
            for (int j = 0; j < 20; ++j) {
                int key = 10 + i * 100 + j;

                auto write_guard = map.lockWrite();
                write_guard->insert({key, "writer_" + std::to_string(i) + "_" + std::to_string(j)});
                ++inserts;

                if (j % 5 == 0) {
                    std::cout << "Writer " << i << " inserted key " << key
                              << " (map size: " << write_guard->size() << ")\n";
                }

                std::this_thread::sleep_for(10ms);
            }
        });
    }

    for (auto& t : readers) {
        t.join();
    }
    for (auto& t : writers) {
        t.join();
    }

    size_t final_size = map.withRead([](const auto& m) { return m.size(); });

    std::cout << "\nStatistics:\n";
    std::cout << "  Successful reads: " << successful_reads.load() << std::endl;
    std::cout << "  Failed reads:     " << failed_reads.load() << std::endl;
    std::cout << "  Inserts:          " << inserts.load() << std::endl;
    std::cout << "  Final map size:   " << final_size << std::endl;
}

// ============================================================================
// Example 3: Performance Comparison (Read vs Write Heavy)
// ============================================================================

void example_performance_comparison()
{
    std::cout << "\n=== Example 3: Performance Comparison ===" << std::endl;

    struct Data {
        std::vector<int> values;
        int checksum = 0;

        void recalculateChecksum()
        {
            checksum = 0;
            for (int v : values) {
                checksum += v;
            }
        }
    };

    // Test 1: Read-heavy workload
    {
        std::cout << "\nTest 1: Read-Heavy Workload (95% reads, 5% writes)\n";
        RwGuarded<Data> data;

        data.withWrite([](auto& d) {
            for (int i = 0; i < 100; ++i) {
                d.values.push_back(i);
            }
            d.recalculateChecksum();
        });

        auto start = std::chrono::steady_clock::now();

        constexpr int kThreads = 8;
        constexpr int kOpsPerThread = 1000;
        std::vector<std::thread> threads;

        for (int i = 0; i < kThreads; ++i) {
            threads.emplace_back([&, i] {
                for (int j = 0; j < kOpsPerThread; ++j) {
                    if (j % 20 == 0) {
                        // 5% writes
                        data.withWrite([i](auto& d) {
                            d.values.push_back(i);
                            d.recalculateChecksum();
                        });
                    } else {
                        // 95% reads
                        data.withRead([](const auto& d) { [[maybe_unused]] int cs = d.checksum; });
                    }
                }
            });
        }

        for (auto& t : threads) {
            t.join();
        }

        auto elapsed = std::chrono::steady_clock::now() - start;
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();

        std::cout << "  Duration: " << ms << " ms\n";
        std::cout << "  Throughput: " << (kThreads * kOpsPerThread * 1000 / ms) << " ops/sec\n";
    }

    // Test 2: Write-heavy workload
    {
        std::cout << "\nTest 2: Write-Heavy Workload (50% reads, 50% writes)\n";
        RwGuarded<Data> data;

        data.withWrite([](auto& d) {
            for (int i = 0; i < 100; ++i) {
                d.values.push_back(i);
            }
            d.recalculateChecksum();
        });

        auto start = std::chrono::steady_clock::now();

        constexpr int kThreads = 8;
        constexpr int kOpsPerThread = 1000;
        std::vector<std::thread> threads;

        for (int i = 0; i < kThreads; ++i) {
            threads.emplace_back([&, i] {
                for (int j = 0; j < kOpsPerThread; ++j) {
                    if (j % 2 == 0) {
                        // 50% writes
                        data.withWrite([i](auto& d) {
                            d.values.push_back(i);
                            d.recalculateChecksum();
                        });
                    } else {
                        // 50% reads
                        data.withRead([](const auto& d) { [[maybe_unused]] int cs = d.checksum; });
                    }
                }
            });
        }

        for (auto& t : threads) {
            t.join();
        }

        auto elapsed = std::chrono::steady_clock::now() - start;
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();

        std::cout << "  Duration: " << ms << " ms\n";
        std::cout << "  Throughput: " << (kThreads * kOpsPerThread * 1000 / ms) << " ops/sec\n";
    }

    std::cout << "\nConclusion: RwGuarded excels at read-heavy workloads with concurrent readers\n";
}

// ============================================================================
// Example 4: Database Cache with Read-Write Pattern
// ============================================================================

void example_database_cache()
{
    std::cout << "\n=== Example 4: Database Cache ===" << std::endl;

    struct DatabaseCache {
        std::unordered_map<int, std::string> cache;
        std::atomic<int> cache_hits{0};
        std::atomic<int> cache_misses{0};

        // Simulate database fetch
        static std::string fetchFromDB(int key)
        {
            std::this_thread::sleep_for(5ms);  // Simulate DB latency
            return "db_value_" + std::to_string(key);
        }
    };

    RwGuarded<DatabaseCache> db_cache;

    constexpr int kThreads = 10;
    constexpr int kLookupsPerThread = 50;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> dis(1, 20);  // Limited key space for cache hits

            for (int j = 0; j < kLookupsPerThread; ++j) {
                int key = dis(gen);
                std::string value;

                // Try to read from cache first
                bool found = db_cache.withRead([&](const auto& cache) {
                    auto it = cache.cache.find(key);
                    if (it != cache.cache.end()) {
                        value = it->second;
                        return true;
                    }
                    return false;
                });

                if (found) {
                    // Cache hit (atomics are always mutable)
                    db_cache.withRead([](const auto& cache) {
                        const_cast<std::atomic<int>&>(cache.cache_hits).fetch_add(1);
                    });

                    if (j % 10 == 0) {
                        std::cout << "Thread " << i << " cache HIT for key " << key << std::endl;
                    }
                } else {
                    // Cache miss - fetch from DB and update cache
                    value = DatabaseCache::fetchFromDB(key);

                    db_cache.withWrite([&](auto& cache) {
                        cache.cache[key] = value;
                        cache.cache_misses.fetch_add(1);
                    });

                    std::cout << "Thread " << i << " cache MISS for key " << key
                              << " (fetched from DB)\n";
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    auto [hits, misses, cache_size] = db_cache.withRead([](const auto& cache) {
        return std::make_tuple(cache.cache_hits.load(), cache.cache_misses.load(),
                               cache.cache.size());
    });

    std::cout << "\nCache Statistics:\n";
    std::cout << "  Cache hits:   " << hits << std::endl;
    std::cout << "  Cache misses: " << misses << std::endl;
    std::cout << "  Hit rate:     " << std::fixed << std::setprecision(1)
              << (100.0 * hits / (hits + misses)) << "%\n";
    std::cout << "  Cache size:   " << cache_size << " entries" << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "RwGuarded<T> Examples\n";
    std::cout << "=====================" << std::endl;

    example_config_cache();
    example_concurrent_map();
    example_performance_comparison();
    example_database_cache();

    std::cout << "\nAll examples completed successfully!" << std::endl;
    return 0;
}
