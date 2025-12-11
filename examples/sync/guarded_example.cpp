#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <queue>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/guarded.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Bank Account (Classic Synchronization)
// ============================================================================

void example_bank_account()
{
    std::cout << "\n=== Example 1: Bank Account ===" << std::endl;

    struct BankAccount {
        std::string owner;
        double balance = 0.0;

        void deposit(double amount) { balance += amount; }

        bool withdraw(double amount)
        {
            if (balance >= amount) {
                balance -= amount;
                return true;
            }
            return false;
        }
    };

    Guarded<BankAccount> account(BankAccount{"Alice", 1000.0});

    // Multiple threads performing transactions
    std::vector<std::thread> threads;

    // Depositors
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < 5; ++j) {
                account.with([i](auto& acc) {
                    acc.deposit(10.0);
                    std::cout << "Thread " << i << " deposited $10 (balance: $" << std::fixed
                              << std::setprecision(2) << acc.balance << ")\n";
                });
                std::this_thread::sleep_for(10ms);
            }
        });
    }

    // Withdrawers
    for (int i = 0; i < 2; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < 5; ++j) {
                bool success = account.with([i](auto& acc) {
                    bool ok = acc.withdraw(25.0);
                    if (ok) {
                        std::cout << "Thread " << (i + 3) << " withdrew $25 (balance: $"
                                  << std::fixed << std::setprecision(2) << acc.balance << ")\n";
                    }
                    return ok;
                });

                if (!success) {
                    std::cout << "Thread " << (i + 3)
                              << " withdrawal failed (insufficient funds)\n";
                }

                std::this_thread::sleep_for(15ms);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    double final_balance = account.with([](const auto& acc) { return acc.balance; });

    std::cout << "\nFinal balance: $" << std::fixed << std::setprecision(2) << final_balance
              << std::endl;
}

// ============================================================================
// Example 2: Producer-Consumer with Manual Locking
// ============================================================================

void example_producer_consumer()
{
    std::cout << "\n=== Example 2: Producer-Consumer ===" << std::endl;

    struct WorkQueue {
        std::queue<int> queue;
        size_t max_size = 10;

        bool tryPush(int item)
        {
            if (queue.size() < max_size) {
                queue.push(item);
                return true;
            }
            return false;
        }

        bool tryPop(int& item)
        {
            if (!queue.empty()) {
                item = queue.front();
                queue.pop();
                return true;
            }
            return false;
        }
    };

    Guarded<WorkQueue> work_queue;
    std::atomic<bool> done{false};

    // Producers
    constexpr int kProducers = 3;
    std::vector<std::thread> producers;
    for (int i = 0; i < kProducers; ++i) {
        producers.emplace_back([&, i] {
            for (int j = 0; j < 10; ++j) {
                int item = i * 100 + j;

                // Use manual locking to retry until successful
                bool pushed = false;
                while (!pushed && !done) {
                    auto guard = work_queue.lock();
                    pushed = guard->tryPush(item);

                    if (pushed) {
                        std::cout << "Producer " << i << " produced: " << item
                                  << " (queue size: " << guard->queue.size() << ")\n";
                    }
                }

                std::this_thread::sleep_for(5ms);
            }
        });
    }

    // Consumers
    constexpr int kConsumers = 2;
    std::vector<std::thread> consumers;
    std::atomic<int> consumed_count{0};

    for (int i = 0; i < kConsumers; ++i) {
        consumers.emplace_back([&, i] {
            while (!done || work_queue.with([](const auto& wq) { return !wq.queue.empty(); })) {
                int item;
                bool popped = work_queue.with([&](auto& wq) { return wq.tryPop(item); });

                if (popped) {
                    std::cout << "Consumer " << i << " consumed: " << item << std::endl;
                    ++consumed_count;
                }

                std::this_thread::sleep_for(8ms);
            }
        });
    }

    // Wait for producers to finish
    for (auto& t : producers) {
        t.join();
    }

    done = true;

    // Wait for consumers to drain the queue
    for (auto& t : consumers) {
        t.join();
    }

    std::cout << "\nTotal items consumed: " << consumed_count.load() << std::endl;
}

// ============================================================================
// Example 3: tryLock with Fallback Strategy
// ============================================================================

void example_trylock_fallback()
{
    std::cout << "\n=== Example 3: tryLock with Fallback ===" << std::endl;

    struct Resource {
        std::string name;
        int access_count = 0;

        void use()
        {
            ++access_count;
            std::this_thread::sleep_for(10ms);  // Simulate work
        }
    };

    Guarded<Resource> primary_resource(Resource{"Primary", 0});
    Guarded<Resource> backup_resource(Resource{"Backup", 0});

    std::atomic<int> primary_uses{0};
    std::atomic<int> backup_uses{0};
    std::atomic<int> failures{0};

    constexpr int kThreads = 8;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < 10; ++j) {
                // Try primary resource first
                auto maybe_primary = primary_resource.tryLock();

                if (maybe_primary.isSome()) {
                    // Got primary resource
                    std::cout << "Thread " << i << " using PRIMARY resource\n";
                    maybe_primary.value()->use();
                    ++primary_uses;
                } else {
                    // Primary busy, try backup
                    auto maybe_backup = backup_resource.tryLock();

                    if (maybe_backup.isSome()) {
                        std::cout << "Thread " << i << " using BACKUP resource\n";
                        maybe_backup.value()->use();
                        ++backup_uses;
                    } else {
                        // Both busy, give up (or could retry)
                        std::cout << "Thread " << i << " both resources busy - skipping\n";
                        ++failures;
                    }
                }

                std::this_thread::sleep_for(2ms);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "\nResource usage statistics:\n";
    std::cout << "  Primary uses: " << primary_uses.load() << std::endl;
    std::cout << "  Backup uses:  " << backup_uses.load() << std::endl;
    std::cout << "  Failures:     " << failures.load() << std::endl;

    int primary_count = primary_resource.with([](const auto& r) { return r.access_count; });
    int backup_count = backup_resource.with([](const auto& r) { return r.access_count; });

    std::cout << "\nVerification:\n";
    std::cout << "  Primary resource access count: " << primary_count << std::endl;
    std::cout << "  Backup resource access count:  " << backup_count << std::endl;
}

// ============================================================================
// Example 4: Timed Lock with std::timed_mutex
// ============================================================================

void example_timed_lock()
{
    std::cout << "\n=== Example 4: Timed Lock ===" << std::endl;

    Guarded<int, std::timed_mutex> counter(0);

    std::atomic<int> timeouts{0};
    std::atomic<int> successes{0};

    // One thread holds the lock for a long time
    std::thread long_holder([&] {
        auto guard = counter.lock();
        std::cout << "Long holder acquired lock\n";
        std::this_thread::sleep_for(100ms);
        std::cout << "Long holder releasing lock\n";
    });

    std::this_thread::sleep_for(10ms);

    // Other threads try to acquire with timeout
    constexpr int kThreads = 5;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            auto start = std::chrono::steady_clock::now();
            auto maybe_guard = counter.tryLockFor(30ms);
            auto elapsed = std::chrono::steady_clock::now() - start;

            if (maybe_guard.isSome()) {
                ++successes;
                (*maybe_guard.value())++;
                std::cout << "Thread " << i << " acquired lock after "
                          << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
                          << "ms\n";
            } else {
                ++timeouts;
                std::cout << "Thread " << i << " timed out after "
                          << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
                          << "ms\n";
            }
        });
    }

    long_holder.join();
    for (auto& t : threads) {
        t.join();
    }

    int final_value = counter.with([](const auto& val) { return val; });

    std::cout << "\nResults:\n";
    std::cout << "  Successful locks: " << successes.load() << std::endl;
    std::cout << "  Timeouts:         " << timeouts.load() << std::endl;
    std::cout << "  Final counter:    " << final_value << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "Guarded<T> Examples\n";
    std::cout << "===================" << std::endl;

    example_bank_account();
    example_producer_consumer();
    example_trylock_fallback();
    example_timed_lock();

    std::cout << "\nAll examples completed successfully!" << std::endl;
    return 0;
}
