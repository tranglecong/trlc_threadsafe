// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

#include <trlc/threadsafe/containers/concurrent_map.hpp>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::containers;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Cache Pattern
// ============================================================================

void example_cache_pattern()
{
    std::cout << "=== Example 1: Cache Pattern ===" << std::endl;

    ConcurrentMap<std::string, int> cache;

    // Simulate cache operations
    std::cout << "Populating cache..." << std::endl;

    cache.insert("user:1", 100);
    cache.insert("user:2", 200);
    cache.insert("user:3", 300);

    std::cout << "Cache size: " << cache.size() << std::endl;

    // Lookup (cache hit)
    if (auto value = cache.get("user:2")) {
        std::cout << "Cache hit: user:2 = " << value.value() << std::endl;
    }

    // Lookup (cache miss)
    if (auto value = cache.get("user:99"); value.isNone()) {
        std::cout << "Cache miss: user:99" << std::endl;
    }

    // Update cached value
    cache.insertOrAssign("user:1", 150);
    std::cout << "Updated user:1 to " << cache.get("user:1").value() << std::endl;

    // Evict from cache
    cache.erase("user:3");
    std::cout << "Evicted user:3, new size: " << cache.size() << std::endl;

    std::cout << std::endl;
}

// ============================================================================
// Example 2: Session Store with TTL Updates
// ============================================================================

void example_session_store()
{
    std::cout << "=== Example 2: Session Store with TTL ===" << std::endl;

    struct Session {
        std::string user_id;
        int64_t last_access_ms;
        int access_count;
    };

    ConcurrentMap<std::string, Session> sessions;

    // Create sessions
    auto now = std::chrono::system_clock::now().time_since_epoch().count();

    sessions.insert("session_abc", Session{"user1", now, 1});
    sessions.insert("session_xyz", Session{"user2", now, 1});

    std::cout << "Created " << sessions.size() << " sessions" << std::endl;

    // Simulate session access (update timestamp + increment counter)
    std::cout << "Accessing session_abc..." << std::endl;

    bool updated = sessions.modifyIf("session_abc", [&](Session& session) {
        session.last_access_ms = std::chrono::system_clock::now().time_since_epoch().count();
        session.access_count++;
    });

    if (updated) {
        auto session = sessions.get("session_abc");
        std::cout << "Session updated: " << session.value().user_id << " (accessed "
                  << session.value().access_count << " times)" << std::endl;
    }

    // Expire old session
    sessions.erase("session_xyz");
    std::cout << "Expired session_xyz, remaining: " << sessions.size() << std::endl;

    std::cout << std::endl;
}

// ============================================================================
// Example 3: Metrics Aggregation
// ============================================================================

void example_metrics_aggregation()
{
    std::cout << "=== Example 3: Metrics Aggregation ===" << std::endl;

    ConcurrentMap<std::string, int64_t> metrics;

    // Initialize metrics
    metrics.insert("requests", 0);
    metrics.insert("errors", 0);
    metrics.insert("cache_hits", 0);

    std::cout << "Metrics initialized" << std::endl;

    // Simulate concurrent metric updates
    constexpr int kThreads = 4;
    constexpr int kIncrementsPerThread = 1000;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&]() {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> dist(0, 99);

            for (int i = 0; i < kIncrementsPerThread; ++i) {
                int roll = dist(gen);

                // Increment requests
                metrics.modifyIf("requests", [](int64_t& val) { val++; });

                // Occasionally increment errors
                if (roll < 5) {  // 5% error rate
                    metrics.modifyIf("errors", [](int64_t& val) { val++; });
                }

                // Frequently increment cache_hits
                if (roll < 80) {  // 80% cache hit rate
                    metrics.modifyIf("cache_hits", [](int64_t& val) { val++; });
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Read final metrics
    std::cout << "\nFinal Metrics:" << std::endl;
    std::cout << "  Requests:   " << metrics.get("requests").value() << std::endl;
    std::cout << "  Errors:     " << metrics.get("errors").value() << std::endl;
    std::cout << "  Cache Hits: " << metrics.get("cache_hits").value() << std::endl;

    auto requests = metrics.get("requests").value();
    auto errors = metrics.get("errors").value();
    auto hits = metrics.get("cache_hits").value();

    std::cout << "  Error Rate: "
              << (100.0 * static_cast<double>(errors) / static_cast<double>(requests)) << "%"
              << std::endl;
    std::cout << "  Hit Rate:   "
              << (100.0 * static_cast<double>(hits) / static_cast<double>(requests)) << "%"
              << std::endl;

    std::cout << std::endl;
}

// ============================================================================
// Example 4: Snapshot and Iteration
// ============================================================================

void example_snapshot_iteration()
{
    std::cout << "=== Example 4: Snapshot and Iteration ===" << std::endl;

    ConcurrentMap<std::string, int> scores;

    // Add player scores
    scores.insert("Alice", 1250);
    scores.insert("Bob", 980);
    scores.insert("Charlie", 1450);
    scores.insert("David", 1100);
    scores.insert("Eve", 1380);

    std::cout << "Player scores entered" << std::endl;

    // Use forEach to print all scores
    std::cout << "\nAll Scores (forEach):" << std::endl;
    scores.forEach([](const std::string& name, int score) {
        std::cout << "  " << name << ": " << score << std::endl;
    });

    // Take snapshot and convert to sortable vector
    auto snapshot = scores.snapshot();
    std::vector<std::pair<std::string, int>> sortable;
    sortable.reserve(snapshot.size());
    for (const auto& [key, value] : snapshot) {
        sortable.emplace_back(key, value);
    }
    std::sort(sortable.begin(), sortable.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });

    std::cout << "\nLeaderboard (sorted snapshot):" << std::endl;
    int rank = 1;
    for (const auto& [name, score] : sortable) {
        std::cout << "  " << rank++ << ". " << name << ": " << score << std::endl;
    }

    std::cout << std::endl;
}

// ============================================================================
// Example 5: High Throughput Test
// ============================================================================

void example_high_throughput()
{
    std::cout << "=== Example 5: High Throughput Test ===" << std::endl;

    ConcurrentMap<int, int> map;

    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 10000;
    constexpr int kTotalOps = kThreads * kOpsPerThread;

    std::cout << "Running " << kThreads << " threads, " << kOpsPerThread << " ops each..."
              << std::endl;

    auto start = std::chrono::steady_clock::now();

    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                int key = t * kOpsPerThread + i;

                // 50% inserts, 50% reads
                if (i % 2 == 0) {
                    map.insert(key, key * 2);
                } else {
                    map.get(key - 1);
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    double ops_per_sec = (kTotalOps * 1000000.0) / static_cast<double>(duration.count());
    double latency_ns = (static_cast<double>(duration.count()) * 1000.0) / kTotalOps;

    std::cout << "\nResults:" << std::endl;
    std::cout << "  Total operations: " << kTotalOps << std::endl;
    std::cout << "  Duration: " << duration.count() << " μs" << std::endl;
    std::cout << "  Throughput: " << static_cast<int>(ops_per_sec) << " ops/s" << std::endl;
    std::cout << "  Avg latency: " << static_cast<int>(latency_ns) << " ns" << std::endl;
    std::cout << "  Final size: " << map.size() << std::endl;

    std::cout << std::endl;
}

// ============================================================================
// Example 6: Shard Distribution Visualization
// ============================================================================

void example_shard_distribution()
{
    std::cout << "=== Example 6: Shard Distribution ===" << std::endl;

    ConcurrentMap<int, int, 16> map;

    constexpr int kItems = 1000;

    std::cout << "Inserting " << kItems << " items into 16 shards..." << std::endl;

    for (int i = 0; i < kItems; ++i) {
        map.insert(i, i);
    }

    std::cout << "Total size: " << map.size() << std::endl;

    // Note: We can't directly observe shard distribution without exposing internals,
    // but we can verify the total count and note that hash distribution should be
    // relatively uniform

    std::cout << "Items distributed across " << ConcurrentMap<int, int, 16>::numShards()
              << " shards" << std::endl;
    std::cout << "Expected avg per shard: ~" << (kItems / ConcurrentMap<int, int, 16>::numShards())
              << " items" << std::endl;

    // Demonstrate that keys hash to consistent shards
    std::cout << "\nKey consistency check:" << std::endl;
    for (int i = 0; i < 5; ++i) {
        if (map.contains(i)) {
            std::cout << "  Key " << i << " exists (hashes to same shard consistently)"
                      << std::endl;
        }
    }

    std::cout << std::endl;
}

// ============================================================================
// Example 7: Dynamic Configuration Management
// ============================================================================

void example_dynamic_config()
{
    std::cout << "=== Example 7: Dynamic Configuration ===" << std::endl;

    struct ConfigValue {
        std::string value;
        int version;
        int64_t timestamp;
    };

    ConcurrentMap<std::string, ConfigValue> config;

    // Initial configuration
    auto now = std::chrono::system_clock::now().time_since_epoch().count();

    config.insert("max_connections", ConfigValue{"100", 1, now});
    config.insert("timeout_ms", ConfigValue{"5000", 1, now});
    config.insert("log_level", ConfigValue{"INFO", 1, now});

    std::cout << "Initial config loaded (" << config.size() << " entries)" << std::endl;

    // Simulate config updates
    std::this_thread::sleep_for(10ms);
    now = std::chrono::system_clock::now().time_since_epoch().count();

    config.modifyIf("max_connections", [now](ConfigValue& cfg) {
        cfg.value = "200";
        cfg.version++;
        cfg.timestamp = now;
    });

    std::cout << "\nConfig updated:" << std::endl;
    if (auto cfg = config.get("max_connections")) {
        std::cout << "  max_connections = " << cfg.value().value << " (v" << cfg.value().version
                  << ")" << std::endl;
    }

    // Read configuration
    std::cout << "\nCurrent configuration:" << std::endl;
    config.forEach([](const std::string& key, const ConfigValue& value) {
        std::cout << "  " << key << " = " << value.value << " (v" << value.version << ")"
                  << std::endl;
    });

    std::cout << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << R"(
╔══════════════════════════════════════════════════════════════╗
║         ConcurrentMap Examples - TRLC ThreadSafe             ║
╚══════════════════════════════════════════════════════════════╝
)" << std::endl;

    example_cache_pattern();
    example_session_store();
    example_metrics_aggregation();
    example_snapshot_iteration();
    example_high_throughput();
    example_shard_distribution();
    example_dynamic_config();

    std::cout << R"(
╔══════════════════════════════════════════════════════════════╗
║                    Examples Complete                         ║
╚══════════════════════════════════════════════════════════════╝
)" << std::endl;

    return 0;
}
