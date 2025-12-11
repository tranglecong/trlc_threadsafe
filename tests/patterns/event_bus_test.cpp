// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <trlc/threadsafe/patterns/event_bus.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::patterns;

// ============================================================================
// Test Event Types
// ============================================================================

struct UserLoggedIn {
    int user_id;
};

struct DataUpdated {
    std::string key;
    int value;
};

struct MessageSent {
    std::string message;
};

struct ScoreUpdated {
    int player_id;
    int score;
};

// ============================================================================
// Basic Operations Tests
// ============================================================================

TEST(EventBusTest, SingleEventPublish)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int received_id = 0;
    auto handle =
        bus->subscribe<UserLoggedIn>([&](const UserLoggedIn& e) { received_id = e.user_id; });

    bus->publish(UserLoggedIn{42});

    EXPECT_EQ(received_id, 42);
}

TEST(EventBusTest, SingleEventSubscribe)
{
    auto bus = makeEventBus<UserLoggedIn>();

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 0u);

    auto handle = bus->subscribe<UserLoggedIn>([](const UserLoggedIn&) {});

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 1u);
}

TEST(EventBusTest, Unsubscribe)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int call_count = 0;
    auto handle = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++call_count; });

    bus->publish(UserLoggedIn{1});
    EXPECT_EQ(call_count, 1);

    handle.cancel();

    bus->publish(UserLoggedIn{2});
    EXPECT_EQ(call_count, 1);  // Should not increment after cancel
}

TEST(EventBusTest, EmptyBus)
{
    auto bus = makeEventBus<UserLoggedIn>();

    // Publishing to empty bus should not crash
    EXPECT_NO_THROW(bus->publish(UserLoggedIn{42}));
}

TEST(EventBusTest, NoSubscribers)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated>();

    // Publishing when no subscribers exist
    EXPECT_NO_THROW(bus->publish(UserLoggedIn{1}));
    EXPECT_NO_THROW(bus->publish(DataUpdated{"key", 100}));
}

// ============================================================================
// Multi-Event Tests
// ============================================================================

TEST(EventBusTest, TwoEventTypes)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated>();

    int user_id = 0;
    std::string data_key;
    int data_value = 0;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn& e) { user_id = e.user_id; });

    auto h2 = bus->subscribe<DataUpdated>([&](const DataUpdated& e) {
        data_key = e.key;
        data_value = e.value;
    });

    bus->publish(UserLoggedIn{42});
    bus->publish(DataUpdated{"test", 100});

    EXPECT_EQ(user_id, 42);
    EXPECT_EQ(data_key, "test");
    EXPECT_EQ(data_value, 100);
}

TEST(EventBusTest, SubscribeToDifferentEvents)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated, MessageSent>();

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 0u);
    EXPECT_EQ(bus->subscriberCount<DataUpdated>(), 0u);
    EXPECT_EQ(bus->subscriberCount<MessageSent>(), 0u);

    auto h1 = bus->subscribe<UserLoggedIn>([](const UserLoggedIn&) {});
    auto h2 = bus->subscribe<DataUpdated>([](const DataUpdated&) {});

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 1u);
    EXPECT_EQ(bus->subscriberCount<DataUpdated>(), 1u);
    EXPECT_EQ(bus->subscriberCount<MessageSent>(), 0u);
}

TEST(EventBusTest, PublishMultipleEvents)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated>();

    std::vector<int> user_ids;
    std::vector<std::string> keys;

    auto h1 =
        bus->subscribe<UserLoggedIn>([&](const UserLoggedIn& e) { user_ids.push_back(e.user_id); });

    auto h2 = bus->subscribe<DataUpdated>([&](const DataUpdated& e) { keys.push_back(e.key); });

    bus->publish(UserLoggedIn{1});
    bus->publish(DataUpdated{"a", 10});
    bus->publish(UserLoggedIn{2});
    bus->publish(DataUpdated{"b", 20});

    EXPECT_EQ(user_ids.size(), 2u);
    EXPECT_EQ(user_ids[0], 1);
    EXPECT_EQ(user_ids[1], 2);

    EXPECT_EQ(keys.size(), 2u);
    EXPECT_EQ(keys[0], "a");
    EXPECT_EQ(keys[1], "b");
}

TEST(EventBusTest, TypeSafety)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated>();

    int user_count = 0;
    int data_count = 0;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++user_count; });

    auto h2 = bus->subscribe<DataUpdated>([&](const DataUpdated&) { ++data_count; });

    // UserLoggedIn events should only trigger UserLoggedIn handlers
    bus->publish(UserLoggedIn{1});
    EXPECT_EQ(user_count, 1);
    EXPECT_EQ(data_count, 0);

    // DataUpdated events should only trigger DataUpdated handlers
    bus->publish(DataUpdated{"key", 42});
    EXPECT_EQ(user_count, 1);
    EXPECT_EQ(data_count, 1);
}

// ============================================================================
// Multiple Subscribers Tests
// ============================================================================

TEST(EventBusTest, MultipleHandlersSameEvent)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count1 = 0, count2 = 0, count3 = 0;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count1; });
    auto h2 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count2; });
    auto h3 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count3; });

    bus->publish(UserLoggedIn{42});

    EXPECT_EQ(count1, 1);
    EXPECT_EQ(count2, 1);
    EXPECT_EQ(count3, 1);
}

TEST(EventBusTest, SubscriberOrder)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::vector<int> order;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { order.push_back(1); });
    auto h2 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { order.push_back(2); });
    auto h3 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { order.push_back(3); });

    bus->publish(UserLoggedIn{1});

    ASSERT_EQ(order.size(), 3u);
    EXPECT_EQ(order[0], 1);
    EXPECT_EQ(order[1], 2);
    EXPECT_EQ(order[2], 3);
}

TEST(EventBusTest, ConcurrentSubscriptions)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::atomic<int> count{0};
    std::mutex handles_mutex;
    std::vector<SubscriptionHandle> handles;

    // Subscribe from multiple threads
    std::vector<std::thread> threads;
    for (int i = 0; i < 10; ++i) {
        threads.emplace_back([&]() {
            auto h = bus->subscribe<UserLoggedIn>(
                [&](const UserLoggedIn&) { count.fetch_add(1, std::memory_order_relaxed); });
            // Store handle safely
            std::lock_guard<std::mutex> lock(handles_mutex);
            handles.push_back(std::move(h));
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Subscriber count should be 10
    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 10U);
}

// ============================================================================
// Concurrent Publishing Tests
// ============================================================================

TEST(EventBusTest, ConcurrentPublishers)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::atomic<int> total{0};
    auto h = bus->subscribe<UserLoggedIn>(
        [&](const UserLoggedIn& e) { total.fetch_add(e.user_id, std::memory_order_relaxed); });

    constexpr int num_threads = 8;
    constexpr int events_per_thread = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < events_per_thread; ++i) {
                bus->publish(UserLoggedIn{1});
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(total.load(), num_threads * events_per_thread);
}

TEST(EventBusTest, ThreadSafeSubscribers)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::atomic<int> count{0};

    // Subscribe from multiple threads concurrently
    std::vector<std::thread> subscribers;
    for (int i = 0; i < 4; ++i) {
        subscribers.emplace_back([&]() {
            auto h = bus->subscribe<UserLoggedIn>(
                [&](const UserLoggedIn&) { count.fetch_add(1, std::memory_order_relaxed); });

            // Keep handle alive during test
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        });
    }

    // Give subscribers time to register
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Publish from multiple threads concurrently
    std::vector<std::thread> publishers;
    for (int i = 0; i < 4; ++i) {
        publishers.emplace_back([&]() {
            for (int j = 0; j < 10; ++j) {
                bus->publish(UserLoggedIn{j});
            }
        });
    }

    for (auto& t : publishers) {
        t.join();
    }

    for (auto& t : subscribers) {
        t.join();
    }

    // Each of 4 publishers sends 10 events, each of 4 subscribers receives them
    EXPECT_EQ(count.load(), 4 * 10 * 4);
}

TEST(EventBusTest, ConcurrentSubscribeUnsubscribe)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::atomic<bool> running{true};
    std::atomic<int> event_count{0};

    // Thread that continuously subscribes and unsubscribes
    std::thread subscriber([&]() {
        while (running.load(std::memory_order_relaxed)) {
            auto h = bus->subscribe<UserLoggedIn>(
                [&](const UserLoggedIn&) { event_count.fetch_add(1, std::memory_order_relaxed); });
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });

    // Thread that continuously publishes
    std::thread publisher([&]() {
        for (int i = 0; i < 100; ++i) {
            bus->publish(UserLoggedIn{i});
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });

    publisher.join();
    running.store(false, std::memory_order_relaxed);
    subscriber.join();

    // Just verify no crashes occurred
    EXPECT_GE(event_count.load(), 0);
}

TEST(EventBusTest, HighThroughput)
{
    auto bus = makeEventBus<UserLoggedIn>();

    std::atomic<int> count{0};
    auto h = bus->subscribe<UserLoggedIn>(
        [&](const UserLoggedIn&) { count.fetch_add(1, std::memory_order_relaxed); });

    constexpr int num_events = 10000;

    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < num_events; ++i) {
        bus->publish(UserLoggedIn{i});
    }

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    EXPECT_EQ(count.load(), num_events);

    // Should complete in reasonable time (< 1 second for 10K events)
    EXPECT_LT(duration.count(), 1000);
}

// ============================================================================
// Subscription Lifecycle Tests
// ============================================================================

TEST(EventBusTest, HandleValidity)
{
    auto bus = makeEventBus<UserLoggedIn>();

    SubscriptionHandle handle;
    EXPECT_FALSE(handle.isActive());

    handle = bus->subscribe<UserLoggedIn>([](const UserLoggedIn&) {});
    EXPECT_TRUE(handle.isActive());

    handle.cancel();
    EXPECT_FALSE(handle.isActive());
}

TEST(EventBusTest, AutoUnsubscribe)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count = 0;

    {
        auto handle = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count; });

        bus->publish(UserLoggedIn{1});
        EXPECT_EQ(count, 1);

    }  // handle destroyed here - auto unsubscribe

    bus->publish(UserLoggedIn{2});
    EXPECT_EQ(count, 1);  // Should not increment after handle destroyed
}

TEST(EventBusTest, DoubleCancel)
{
    auto bus = makeEventBus<UserLoggedIn>();

    auto handle = bus->subscribe<UserLoggedIn>([](const UserLoggedIn&) {});

    handle.cancel();
    EXPECT_FALSE(handle.isActive());

    // Second cancel should be safe (idempotent)
    EXPECT_NO_THROW(handle.cancel());
    EXPECT_FALSE(handle.isActive());
}

TEST(EventBusTest, SubscriptionAfterCancel)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count = 0;
    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count; });

    h1.cancel();

    // New subscription after canceling previous
    auto h2 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count; });

    bus->publish(UserLoggedIn{1});
    EXPECT_EQ(count, 1);  // Only h2 receives
}

TEST(EventBusTest, MoveHandle)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count = 0;
    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count; });

    EXPECT_TRUE(h1.isActive());

    // Move handle
    SubscriptionHandle h2 = std::move(h1);
    EXPECT_FALSE(h1.isActive());
    EXPECT_TRUE(h2.isActive());

    bus->publish(UserLoggedIn{1});
    EXPECT_EQ(count, 1);

    h2.cancel();
    bus->publish(UserLoggedIn{2});
    EXPECT_EQ(count, 1);  // No additional calls
}

// ============================================================================
// Edge Cases Tests
// ============================================================================

TEST(EventBusTest, PublishToInvalidHandle)
{
    auto bus = makeEventBus<UserLoggedIn>();

    SubscriptionHandle invalid_handle;
    EXPECT_FALSE(invalid_handle.isActive());

    // Canceling invalid handle should be safe
    EXPECT_NO_THROW(invalid_handle.cancel());
}

TEST(EventBusTest, LargeEventPayload)
{
    struct LargeEvent {
        std::vector<int> data;
    };

    auto bus = makeEventBus<LargeEvent>();

    std::vector<int> received_data;
    auto h = bus->subscribe<LargeEvent>([&](const LargeEvent& e) { received_data = e.data; });

    LargeEvent event;
    event.data.resize(10000, 42);

    bus->publish(event);

    EXPECT_EQ(received_data.size(), 10000u);
    EXPECT_EQ(received_data[0], 42);
}

TEST(EventBusTest, ManySubscribers100)
{
    auto bus = makeEventBus<UserLoggedIn>();

    constexpr int num_subscribers = 100;
    std::vector<SubscriptionHandle> handles;
    std::atomic<int> total{0};

    for (int i = 0; i < num_subscribers; ++i) {
        handles.push_back(bus->subscribe<UserLoggedIn>(
            [&](const UserLoggedIn&) { total.fetch_add(1, std::memory_order_relaxed); }));
    }

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), num_subscribers);

    bus->publish(UserLoggedIn{1});

    EXPECT_EQ(total.load(), num_subscribers);
}

TEST(EventBusTest, RapidSubscribeUnsubscribe)
{
    auto bus = makeEventBus<UserLoggedIn>();

    for (int i = 0; i < 1000; ++i) {
        auto h = bus->subscribe<UserLoggedIn>([](const UserLoggedIn&) {});
        // Handle immediately goes out of scope
    }

    // All handles should be unsubscribed
    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 0u);

    // Publishing should still work
    EXPECT_NO_THROW(bus->publish(UserLoggedIn{42}));
}

TEST(EventBusTest, ExceptionInHandler)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count1 = 0, count2 = 0;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) {
        ++count1;
        throw std::runtime_error("test exception");
    });

    auto h2 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++count2; });

    // Exception should be caught and not propagate
    EXPECT_NO_THROW(bus->publish(UserLoggedIn{1}));

    // Both handlers should have been called
    EXPECT_EQ(count1, 1);
    EXPECT_EQ(count2, 1);
}

TEST(EventBusTest, UnsubscribeFromHandler)
{
    auto bus = makeEventBus<UserLoggedIn>();

    int count = 0;
    SubscriptionHandle handle;

    handle = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) {
        ++count;
        // Unsubscribe from within handler
        handle.cancel();
    });

    bus->publish(UserLoggedIn{1});
    EXPECT_EQ(count, 1);

    bus->publish(UserLoggedIn{2});
    EXPECT_EQ(count, 1);  // Should not be called again
}

// ============================================================================
// Four Event Types Test
// ============================================================================

TEST(EventBusTest, FourEventTypes)
{
    auto bus = makeEventBus<UserLoggedIn, DataUpdated, MessageSent, ScoreUpdated>();

    int user_count = 0, data_count = 0, msg_count = 0, score_count = 0;

    auto h1 = bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) { ++user_count; });
    auto h2 = bus->subscribe<DataUpdated>([&](const DataUpdated&) { ++data_count; });
    auto h3 = bus->subscribe<MessageSent>([&](const MessageSent&) { ++msg_count; });
    auto h4 = bus->subscribe<ScoreUpdated>([&](const ScoreUpdated&) { ++score_count; });

    bus->publish(UserLoggedIn{1});
    bus->publish(DataUpdated{"key", 10});
    bus->publish(MessageSent{"hello"});
    bus->publish(ScoreUpdated{5, 100});

    EXPECT_EQ(user_count, 1);
    EXPECT_EQ(data_count, 1);
    EXPECT_EQ(msg_count, 1);
    EXPECT_EQ(score_count, 1);

    EXPECT_EQ(bus->subscriberCount<UserLoggedIn>(), 1u);
    EXPECT_EQ(bus->subscriberCount<DataUpdated>(), 1u);
    EXPECT_EQ(bus->subscriberCount<MessageSent>(), 1u);
    EXPECT_EQ(bus->subscriberCount<ScoreUpdated>(), 1u);
}

// ============================================================================
// Thread Pool Execution Policy Tests
// ============================================================================

TEST(EventBusTest, ThreadPoolExecution)
{
    auto pool = std::make_shared<trlc::threadsafe::exec::ThreadPool>(4);
    auto bus = makeThreadPoolEventBus<DataUpdated>(pool);

    std::atomic<int> count{0};
    std::atomic<int> sum{0};

    auto handle = bus->subscribe<DataUpdated>([&](const DataUpdated& e) {
        count.fetch_add(1, std::memory_order_relaxed);
        sum.fetch_add(e.value, std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));  // Simulate work
    });

    // Publish multiple events
    for (int i = 0; i < 10; ++i) {
        bus->publish(DataUpdated{"key", i});
    }

    // Wait for all handlers to complete
    pool->shutdown();

    EXPECT_EQ(count.load(), 10);
    EXPECT_EQ(sum.load(), 45);  // 0+1+2+...+9 = 45
}

TEST(EventBusTest, ThreadPoolConcurrentExecution)
{
    auto pool = std::make_shared<trlc::threadsafe::exec::ThreadPool>(8);
    auto bus = makeThreadPoolEventBus<MessageSent>(pool);

    std::atomic<int> concurrent_count{0};
    std::atomic<int> max_concurrent{0};

    auto handle = bus->subscribe<MessageSent>([&](const MessageSent&) {
        int current = concurrent_count.fetch_add(1, std::memory_order_relaxed) + 1;

        // Update max if necessary
        int expected_max = max_concurrent.load(std::memory_order_relaxed);
        while (current > expected_max && !max_concurrent.compare_exchange_weak(
                                             expected_max, current, std::memory_order_relaxed)) {
            // Retry
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        concurrent_count.fetch_sub(1, std::memory_order_relaxed);
    });

    // Publish many events quickly
    for (int i = 0; i < 20; ++i) {
        bus->publish(MessageSent{"msg"});
    }

    pool->shutdown();

    // Verify that multiple handlers ran concurrently
    EXPECT_GT(max_concurrent.load(), 1);
}

TEST(EventBusTest, InlineVsThreadPoolComparison)
{
    // Inline execution - handlers run on publishing thread
    auto inline_bus = makeInlineEventBus<UserLoggedIn>();

    std::thread::id publisher_id = std::this_thread::get_id();
    std::thread::id handler_id;

    auto h1 = inline_bus->subscribe<UserLoggedIn>(
        [&](const UserLoggedIn&) { handler_id = std::this_thread::get_id(); });

    inline_bus->publish(UserLoggedIn{1});
    EXPECT_EQ(handler_id, publisher_id);  // Same thread

    // Thread pool execution - handlers run on pool threads
    auto pool = std::make_shared<trlc::threadsafe::exec::ThreadPool>(2);
    auto pool_bus = makeThreadPoolEventBus<UserLoggedIn>(pool);

    std::atomic<bool> handler_called{false};
    std::thread::id pool_handler_id;

    auto h2 = pool_bus->subscribe<UserLoggedIn>([&](const UserLoggedIn&) {
        pool_handler_id = std::this_thread::get_id();
        handler_called.store(true, std::memory_order_release);
    });

    pool_bus->publish(UserLoggedIn{1});

    // Wait for async execution
    pool->shutdown();

    EXPECT_TRUE(handler_called.load());
    EXPECT_NE(pool_handler_id, publisher_id);  // Different thread
}
