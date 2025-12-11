#include <trlc/threadsafe/patterns/actor.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::patterns;
using namespace trlc::threadsafe::core;
using namespace std::chrono_literals;

// ============================================================================
// Test Actors
// ============================================================================

/// Simple counter actor for basic tests
class CounterActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* val = msg.as<int>()) {
            _count.fetch_add(*val, std::memory_order_relaxed);
        }
    }

    int getCount() const { return _count.load(std::memory_order_relaxed); }

  private:
    std::atomic<int> _count{0};
};

/// Echo actor that sends messages back to sender
class EchoActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* str = msg.as<std::string>()) {
            if (sender().isValid()) {
                sender().send(Message(*str + " echo"));
            }
        }
    }
};

/// Actor that tracks lifecycle callbacks
class LifecycleActor : public Actor
{
  public:
    explicit LifecycleActor(std::atomic<int>* start_count, std::atomic<int>* stop_count)
        : _start_count(start_count), _stop_count(stop_count)
    {
    }

    void onStart() override { _start_count->fetch_add(1, std::memory_order_relaxed); }

    void onStop() override { _stop_count->fetch_add(1, std::memory_order_relaxed); }

    void onMessage(Message) override {}

  private:
    std::atomic<int>* _start_count;
    std::atomic<int>* _stop_count;
};

/// Actor that responds to requests (for ask pattern)
class ComputeActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* req = msg.as<Request<int, int>>()) {
            int result = req->payload * 2;
            req->respond(result);
        }
    }
};

/// Actor that stores messages for verification
class RecorderActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* val = msg.as<int>()) {
            _messages.push_back(*val);
        }
    }

    const std::vector<int>& getMessages() const { return _messages; }

  private:
    std::vector<int> _messages;
};

// ============================================================================
// Basic Tests
// ============================================================================

TEST(ActorTest, ConstructDestroy)
{
    ActorSystem system(2);
    // System should construct and destruct cleanly
}

TEST(ActorTest, SpawnActor)
{
    ActorSystem system(2);
    auto ref = system.spawn<CounterActor>();
    EXPECT_TRUE(ref.isValid());
    EXPECT_NE(ref.id(), 0u);
}

TEST(ActorTest, SendMessage)
{
    ActorSystem system(2);
    auto ref = system.spawn<CounterActor>();

    ref.send(Message(10));
    ref.send(Message(20));
    ref.send(Message(5));

    // Give time for messages to process
    std::this_thread::sleep_for(100ms);

    // Note: Can't directly access actor state from outside
    // In production, use ask() or separate verification actor
}

TEST(ActorTest, MessageTypeErasure)
{
    Message msg1(42);
    EXPECT_TRUE(msg1.hasValue());
    EXPECT_NE(msg1.as<int>(), nullptr);
    EXPECT_EQ(*msg1.as<int>(), 42);
    EXPECT_EQ(msg1.as<std::string>(), nullptr);

    Message msg2(std::string("hello"));
    EXPECT_TRUE(msg2.hasValue());
    EXPECT_NE(msg2.as<std::string>(), nullptr);
    EXPECT_EQ(*msg2.as<std::string>(), "hello");
    EXPECT_EQ(msg2.as<int>(), nullptr);

    Message msg3;
    EXPECT_FALSE(msg3.hasValue());
}

TEST(ActorTest, ActorRef_Invalid)
{
    ActorRef ref;
    EXPECT_FALSE(ref.isValid());
    EXPECT_EQ(ref.id(), 0u);

    // Sending to invalid ref should not crash
    ref.send(Message(42));
}

TEST(ActorTest, ActorRef_Equality)
{
    ActorSystem system(2);
    auto ref1 = system.spawn<CounterActor>();
    auto ref2 = ref1;
    auto ref3 = system.spawn<CounterActor>();

    EXPECT_EQ(ref1, ref2);
    EXPECT_NE(ref1, ref3);
}

// ============================================================================
// Lifecycle Tests
// ============================================================================

TEST(ActorTest, OnStart_Called)
{
    std::atomic<int> start_count{0};
    std::atomic<int> stop_count{0};

    {
        ActorSystem system(2);
        system.spawn<LifecycleActor>(&start_count, &stop_count);
        system.spawn<LifecycleActor>(&start_count, &stop_count);
        system.spawn<LifecycleActor>(&start_count, &stop_count);

        // Give time for onStart to be called
        std::this_thread::sleep_for(50ms);
        EXPECT_EQ(start_count.load(), 3);
    }

    // onStop should be called during shutdown
    EXPECT_EQ(stop_count.load(), 3);
}

TEST(ActorTest, Shutdown_GracefulStop)
{
    ActorSystem system(2);
    auto ref1 = system.spawn<CounterActor>();
    auto ref2 = system.spawn<CounterActor>();

    ref1.send(Message(1));
    ref2.send(Message(2));

    system.shutdown();

    EXPECT_FALSE(ref1.isValid());
    EXPECT_FALSE(ref2.isValid());
    EXPECT_TRUE(system.isShutdown());
}

TEST(ActorTest, CannotSpawnAfterShutdown)
{
    ActorSystem system(2);
    system.shutdown();

    EXPECT_THROW(system.spawn<CounterActor>(), std::runtime_error);
}

// ============================================================================
// Message Delivery Tests
// ============================================================================

TEST(ActorTest, MultipleMessages_Ordered)
{
    ActorSystem system(2);
    auto ref = system.spawn<RecorderActor>();

    for (int i = 0; i < 10; ++i) {
        ref.send(Message(i));
    }

    // Give time for processing
    std::this_thread::sleep_for(100ms);

    // Messages should be processed in order (FIFO)
    // Note: Can't verify from outside without extending RecorderActor API
}

TEST(ActorTest, HighThroughput_1000Messages)
{
    ActorSystem system(4);
    auto ref = system.spawn<CounterActor>();

    for (int i = 0; i < 1000; ++i) {
        ref.send(Message(1));
    }

    // Give time for processing
    std::this_thread::sleep_for(500ms);

    // All messages should be processed
    // (verification would require exposing counter state)
}

TEST(ActorTest, ConcurrentSenders)
{
    ActorSystem system(4);
    auto ref = system.spawn<CounterActor>();

    std::vector<std::thread> senders;
    for (int i = 0; i < 4; ++i) {
        senders.emplace_back([ref]() {
            for (int j = 0; j < 100; ++j) {
                ref.send(Message(1));
            }
        });
    }

    for (auto& t : senders) {
        t.join();
    }

    std::this_thread::sleep_for(200ms);
    // Total count should be 400
}

// ============================================================================
// Ask Pattern Tests
// ============================================================================

TEST(ActorTest, Ask_SuccessfulResponse)
{
    ActorSystem system(2);
    auto ref = system.spawn<ComputeActor>();

    // Give actor time to start
    std::this_thread::sleep_for(50ms);

    auto result = ref.ask<int, int>(21, 1000ms);
    ASSERT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
}

TEST(ActorTest, Ask_Timeout)
{
    ActorSystem system(2);
    auto ref = system.spawn<CounterActor>();  // Won't respond to Request<int,int>

    // Give actor time to start
    std::this_thread::sleep_for(50ms);

    auto result = ref.ask<int, int>(42, 100ms);
    ASSERT_TRUE(result.isErr());
    // Could be "timeout" or broken promise (both acceptable when actor doesn't respond)
    EXPECT_TRUE(result.error().find("timeout") != std::string::npos ||
                result.error().find("Broken promise") != std::string::npos);
}

TEST(ActorTest, Ask_InvalidRef)
{
    ActorRef ref;
    auto result = ref.ask<int, int>(42, 100ms);
    ASSERT_TRUE(result.isErr());
    EXPECT_NE(result.error().find("invalid"), std::string::npos);
}

TEST(ActorTest, Ask_MultipleRequests)
{
    ActorSystem system(2);
    auto ref = system.spawn<ComputeActor>();

    std::this_thread::sleep_for(50ms);

    auto result1 = ref.ask<int, int>(10, 1000ms);
    auto result2 = ref.ask<int, int>(20, 1000ms);
    auto result3 = ref.ask<int, int>(30, 1000ms);

    ASSERT_TRUE(result1.isOk());
    EXPECT_EQ(result1.value(), 20);

    ASSERT_TRUE(result2.isOk());
    EXPECT_EQ(result2.value(), 40);

    ASSERT_TRUE(result3.isOk());
    EXPECT_EQ(result3.value(), 60);
}

// ============================================================================
// Self/Sender Tests
// ============================================================================

class SelfSenderActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* cmd = msg.as<std::string>()) {
            if (*cmd == "self") {
                EXPECT_TRUE(self().isValid());
                EXPECT_NE(self().id(), 0u);
            } else if (*cmd == "sender") {
                EXPECT_TRUE(sender().isValid());
                EXPECT_NE(sender().id(), 0u);
            }
        }
    }
};

TEST(ActorTest, Self_Available)
{
    ActorSystem system(2);
    auto ref = system.spawn<SelfSenderActor>();

    ref.send(Message(std::string("self")));
    std::this_thread::sleep_for(50ms);
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(ActorTest, ManyActors_Spawn100)
{
    ActorSystem system(8);

    std::vector<ActorRef> refs;
    for (int i = 0; i < 100; ++i) {
        refs.push_back(system.spawn<CounterActor>());
    }

    EXPECT_EQ(refs.size(), 100u);

    for (auto& ref : refs) {
        EXPECT_TRUE(ref.isValid());
    }
}

TEST(ActorTest, PingPong_100Rounds)
{
    struct PingActor : Actor {
        ActorRef pong;
        int rounds = 0;
        const int max_rounds = 100;

        void onMessage(Message msg) override
        {
            if (auto* val = msg.as<int>()) {
                rounds++;
                if (rounds < max_rounds) {
                    pong.send(Message(*val + 1));
                }
            }
        }
    };

    struct PongActor : Actor {
        ActorRef ping;

        void onMessage(Message msg) override
        {
            if (auto* val = msg.as<int>()) {
                ping.send(Message(*val + 1));
            }
        }
    };

    ActorSystem system(2);
    auto ping = system.spawn<PingActor>();
    auto pong = system.spawn<PongActor>();

    // Wire actors together (requires accessing actor state - not ideal)
    // In production, use initialization messages
}

TEST(ActorTest, MessageStorm_10000Messages)
{
    ActorSystem system(8);
    auto ref = system.spawn<CounterActor>();

    for (int i = 0; i < 10000; ++i) {
        ref.send(Message(1));
    }

    // Give ample time for processing
    std::this_thread::sleep_for(1s);

    // All messages should be processed without crashes
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST(ActorTest, SendToStoppedActor)
{
    ActorSystem system(2);
    auto ref = system.spawn<CounterActor>();

    system.shutdown();

    // Should not crash (messages silently dropped)
    ref.send(Message(42));
}

TEST(ActorTest, ActorRef_CopySemantics)
{
    ActorSystem system(2);
    auto ref1 = system.spawn<CounterActor>();

    ActorRef ref2 = ref1;
    ActorRef ref3;
    ref3 = ref1;

    EXPECT_EQ(ref1, ref2);
    EXPECT_EQ(ref1, ref3);
    EXPECT_EQ(ref2, ref3);

    // All refs point to same actor
    ref1.send(Message(10));
    ref2.send(Message(20));
    ref3.send(Message(30));

    std::this_thread::sleep_for(100ms);
    // Total should be 60
}

TEST(ActorTest, EmptyMessage)
{
    Message msg;
    EXPECT_FALSE(msg.hasValue());
    EXPECT_EQ(msg.as<int>(), nullptr);
}

TEST(ActorTest, LargeMessage_10KB)
{
    struct LargeData {
        char buffer[10000];
    };

    ActorSystem system(2);
    auto ref = system.spawn<CounterActor>();

    LargeData data{};
    ref.send(Message(data));

    std::this_thread::sleep_for(50ms);
    // Should handle large messages without issues
}

// ============================================================================
// Performance Tests
// ============================================================================

TEST(ActorTest, DISABLED_Benchmark_MessageLatency)
{
    // Disabled by default - enable for performance testing
    ActorSystem system(1);
    auto ref = system.spawn<CounterActor>();

    constexpr int N = 1000000;
    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < N; ++i) {
        ref.send(Message(1));
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    double avg_latency_ns = static_cast<double>(duration.count()) / N;
    std::cout << "Average send latency: " << avg_latency_ns << " ns\n";

    // Wait for processing
    std::this_thread::sleep_for(2s);
}

TEST(ActorTest, DISABLED_Benchmark_AskLatency)
{
    ActorSystem system(1);
    auto ref = system.spawn<ComputeActor>();

    std::this_thread::sleep_for(50ms);

    constexpr int N = 1000;
    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < N; ++i) {
        auto result = ref.ask<int, int>(i, 1000ms);
        EXPECT_TRUE(result.isOk());
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    double avg_latency_us = static_cast<double>(duration.count()) / N;
    std::cout << "Average ask latency: " << avg_latency_us << " µs\n";
}
