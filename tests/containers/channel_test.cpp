#include <trlc/threadsafe/containers/channel.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <vector>

using namespace trlc::threadsafe;
using namespace trlc::threadsafe::containers;
using namespace std::chrono_literals;

// ============================================================================
// Unbuffered Channel Tests
// ============================================================================

TEST(UnbufferedChannelTest, BasicSendRecv)
{
    Channel<int, Unbuffered> chan;

    std::thread sender([&] {
        auto result = chan.send(42);
        EXPECT_TRUE(result.isOk());
    });

    std::thread receiver([&] {
        auto result = chan.recv();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), 42);
    });

    sender.join();
    receiver.join();
}

TEST(UnbufferedChannelTest, RendezvousTiming)
{
    Channel<int, Unbuffered> chan;
    std::atomic<int> stage{0};

    std::thread sender([&] {
        std::this_thread::sleep_for(100ms);
        stage = 1;                    // Sender ready
        auto result = chan.send(42);  // Should block until receiver ready
        EXPECT_EQ(stage.load(), 2);   // Receiver was ready
        EXPECT_TRUE(result.isOk());
    });

    std::thread receiver([&] {
        std::this_thread::sleep_for(200ms);
        stage = 2;                  // Receiver ready
        auto result = chan.recv();  // Should complete immediately
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), 42);
    });

    sender.join();
    receiver.join();
}

TEST(UnbufferedChannelTest, TrySendWouldBlock)
{
    Channel<int, Unbuffered> chan;

    auto result = chan.trySend(42);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::wouldBlock);
}

TEST(UnbufferedChannelTest, TryRecvWouldBlock)
{
    Channel<int, Unbuffered> chan;

    auto result = chan.tryRecv();
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::wouldBlock);
}

TEST(UnbufferedChannelTest, SendTimeout)
{
    Channel<int, Unbuffered> chan;

    auto result = chan.sendFor(42, 100ms);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(UnbufferedChannelTest, RecvTimeout)
{
    Channel<int, Unbuffered> chan;

    auto result = chan.recvFor(100ms);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(UnbufferedChannelTest, CloseChannel)
{
    Channel<int, Unbuffered> chan;

    EXPECT_FALSE(chan.isClosed());
    chan.close();
    EXPECT_TRUE(chan.isClosed());

    // Send after close returns channelClosed
    auto send_result = chan.send(42);
    EXPECT_TRUE(send_result.isErr());
    EXPECT_EQ(send_result.error(), ChannelStatus::channelClosed);

    // Recv after close returns channelClosed
    auto recv_result = chan.recv();
    EXPECT_TRUE(recv_result.isErr());
    EXPECT_EQ(recv_result.error(), ChannelStatus::channelClosed);
}

TEST(UnbufferedChannelTest, CloseWakesWaitingSender)
{
    Channel<int, Unbuffered> chan;
    std::atomic<bool> sender_done{false};

    std::thread sender([&] {
        auto result = chan.send(42);
        EXPECT_TRUE(result.isErr());
        EXPECT_EQ(result.error(), ChannelStatus::channelClosed);
        sender_done = true;
    });

    std::this_thread::sleep_for(100ms);
    EXPECT_FALSE(sender_done.load());

    chan.close();
    sender.join();
    EXPECT_TRUE(sender_done.load());
}

TEST(UnbufferedChannelTest, MultipleRendezvous)
{
    Channel<int, Unbuffered> chan;
    constexpr int num_messages = 10;

    std::thread sender([&] {
        for (int i = 0; i < num_messages; ++i) {
            auto result = chan.send(i);
            EXPECT_TRUE(result.isOk());
        }
    });

    std::thread receiver([&] {
        for (int i = 0; i < num_messages; ++i) {
            auto result = chan.recv();
            EXPECT_TRUE(result.isOk());
            EXPECT_EQ(result.value(), i);
        }
    });

    sender.join();
    receiver.join();
}

// ============================================================================
// Bounded Channel Tests
// ============================================================================

TEST(BoundedChannelTest, BasicSendRecv)
{
    Channel<int, Bounded<8>> chan;

    auto send_result = chan.send(42);
    EXPECT_TRUE(send_result.isOk());

    auto recv_result = chan.recv();
    EXPECT_TRUE(recv_result.isOk());
    EXPECT_EQ(recv_result.value(), 42);
}

TEST(BoundedChannelTest, FillBuffer)
{
    Channel<int, Bounded<8>> chan;

    // Fill buffer
    for (int i = 0; i < 8; ++i) {
        auto result = chan.send(i);
        EXPECT_TRUE(result.isOk());
    }

    // Buffer should be full
    auto result = chan.trySend(999);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::wouldBlock);
}

TEST(BoundedChannelTest, DrainBuffer)
{
    Channel<int, Bounded<8>> chan;

    // Fill buffer
    for (int i = 0; i < 8; ++i) {
        chan.send(i);
    }

    // Drain buffer
    for (int i = 0; i < 8; ++i) {
        auto result = chan.recv();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    // Buffer should be empty
    auto result = chan.tryRecv();
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::wouldBlock);
}

TEST(BoundedChannelTest, BlockingBehavior)
{
    Channel<int, Bounded<4>> chan;
    std::atomic<bool> sender_blocked{false};

    // Fill buffer
    for (int i = 0; i < 4; ++i) {
        chan.send(i);
    }

    // Start sender that will block
    std::thread sender([&] {
        sender_blocked = true;
        auto result = chan.send(999);  // Should block
        EXPECT_TRUE(result.isOk());
    });

    std::this_thread::sleep_for(100ms);
    EXPECT_TRUE(sender_blocked.load());

    // Receive one item to unblock sender
    auto result = chan.recv();
    EXPECT_TRUE(result.isOk());

    sender.join();
}

TEST(BoundedChannelTest, CloseWithBufferedData)
{
    Channel<int, Bounded<8>> chan;

    // Send some data
    for (int i = 0; i < 5; ++i) {
        chan.send(i);
    }

    chan.close();

    // Should be able to drain buffered data
    for (int i = 0; i < 5; ++i) {
        auto result = chan.recv();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    // After draining, recv returns channelClosed
    auto result = chan.recv();
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::channelClosed);
}

TEST(BoundedChannelTest, ProducerConsumer)
{
    Channel<int, Bounded<16>> chan;
    constexpr int num_messages = 100;

    std::thread producer([&] {
        for (int i = 0; i < num_messages; ++i) {
            auto result = chan.send(i);
            EXPECT_TRUE(result.isOk());
        }
        chan.close();
    });

    std::thread consumer([&] {
        int count = 0;
        while (true) {
            auto result = chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            EXPECT_TRUE(result.isOk());
            EXPECT_EQ(result.value(), count);
            ++count;
        }
        EXPECT_EQ(count, num_messages);
    });

    producer.join();
    consumer.join();
}

TEST(BoundedChannelTest, SendForTimeout)
{
    Channel<int, Bounded<4>> chan;

    // Fill buffer
    for (int i = 0; i < 4; ++i) {
        chan.send(i);
    }

    // Send with timeout should fail
    auto result = chan.sendFor(999, 100ms);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(BoundedChannelTest, RecvForTimeout)
{
    Channel<int, Bounded<8>> chan;

    auto result = chan.recvFor(100ms);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(BoundedChannelTest, MultiProducerMultiConsumer)
{
    Channel<int, Bounded<32>> chan;
    constexpr int num_producers = 4;
    constexpr int num_consumers = 4;
    constexpr int messages_per_producer = 25;
    std::atomic<int> total_received{0};

    std::vector<std::thread> producers;
    for (int p = 0; p < num_producers; ++p) {
        producers.emplace_back([&, p] {
            for (int i = 0; i < messages_per_producer; ++i) {
                while (chan.send(p * 1000 + i).isErr()) {
                    std::this_thread::yield();
                }
            }
        });
    }

    std::vector<std::thread> consumers;
    for (int c = 0; c < num_consumers; ++c) {
        consumers.emplace_back([&] {
            while (total_received.load() < num_producers * messages_per_producer) {
                auto result = chan.tryRecv();
                if (result.isOk()) {
                    ++total_received;
                }
            }
        });
    }

    for (auto& t : producers)
        t.join();
    for (auto& t : consumers)
        t.join();

    EXPECT_EQ(total_received.load(), num_producers * messages_per_producer);
}

// ============================================================================
// Unbounded Channel Tests
// ============================================================================

TEST(UnboundedChannelTest, BasicSendRecv)
{
    Channel<int, Unbounded> chan;

    auto send_result = chan.send(42);
    EXPECT_TRUE(send_result.isOk());

    auto recv_result = chan.recv();
    EXPECT_TRUE(recv_result.isOk());
    EXPECT_EQ(recv_result.value(), 42);
}

TEST(UnboundedChannelTest, SendNeverBlocks)
{
    Channel<int, Unbounded> chan;

    // Send many messages without receiving
    for (int i = 0; i < 1000; ++i) {
        auto result = chan.send(i);
        EXPECT_TRUE(result.isOk());
    }

    EXPECT_FALSE(chan.empty());
}

TEST(UnboundedChannelTest, TrySendAlwaysSucceeds)
{
    Channel<int, Unbounded> chan;

    for (int i = 0; i < 100; ++i) {
        auto result = chan.trySend(i);
        EXPECT_TRUE(result.isOk());
    }
}

TEST(UnboundedChannelTest, RecvBlocksWhenEmpty)
{
    Channel<int, Unbounded> chan;
    std::atomic<bool> recv_done{false};

    std::thread receiver([&] {
        auto result = chan.recv();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), 42);
        recv_done = true;
    });

    std::this_thread::sleep_for(100ms);
    EXPECT_FALSE(recv_done.load());

    chan.send(42);
    receiver.join();
    EXPECT_TRUE(recv_done.load());
}

TEST(UnboundedChannelTest, CloseWithBufferedData)
{
    Channel<int, Unbounded> chan;

    // Send many messages
    for (int i = 0; i < 100; ++i) {
        chan.send(i);
    }

    chan.close();

    // Should be able to drain all buffered data
    for (int i = 0; i < 100; ++i) {
        auto result = chan.recv();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    // After draining, recv returns channelClosed
    auto result = chan.recv();
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::channelClosed);
}

TEST(UnboundedChannelTest, HighThroughput)
{
    Channel<int, Unbounded> chan;
    constexpr int num_messages = 10000;

    std::thread producer([&] {
        for (int i = 0; i < num_messages; ++i) {
            auto result = chan.send(i);
            EXPECT_TRUE(result.isOk());
        }
        chan.close();
    });

    std::thread consumer([&] {
        int count = 0;
        while (true) {
            auto result = chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            EXPECT_TRUE(result.isOk());
            ++count;
        }
        EXPECT_EQ(count, num_messages);
    });

    producer.join();
    consumer.join();
}

TEST(UnboundedChannelTest, RecvForTimeout)
{
    Channel<int, Unbounded> chan;

    auto result = chan.recvFor(100ms);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(UnboundedChannelTest, BurstySend)
{
    Channel<int, Unbounded> chan;

    // Burst send
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        chan.send(i);
    }
    auto duration = std::chrono::steady_clock::now() - start;

    // Should be very fast since it never blocks
    EXPECT_LT(duration, 100ms);

    // Verify all messages received
    for (int i = 0; i < 1000; ++i) {
        auto result = chan.tryRecv();
        EXPECT_TRUE(result.isOk());
    }
}

// ============================================================================
// Move Semantics Tests
// ============================================================================

// Note: Result<T, E> doesn't currently support move-only types properly
// This test is disabled until Result is fixed
// TEST(ChannelTest, MoveOnlyType) {
//     Channel<std::unique_ptr<int>, Bounded<8>> chan;
//
//     auto ptr = std::make_unique<int>(42);
//     auto send_result = chan.send(std::move(ptr));
//     EXPECT_TRUE(send_result.isOk());
//
//     auto recv_result = chan.recv();
//     EXPECT_TRUE(recv_result.isOk());
//     EXPECT_EQ(*recv_result.value(), 42);
// }

TEST(ChannelTest, LargeObject)
{
    struct LargeObject {
        std::array<uint64_t, 128> data;

        LargeObject() { data.fill(0); }

        explicit LargeObject(uint64_t val) { data.fill(val); }
    };

    Channel<LargeObject, Bounded<4>> chan;

    auto send_result = chan.send(LargeObject{42});
    EXPECT_TRUE(send_result.isOk());

    auto recv_result = chan.recv();
    EXPECT_TRUE(recv_result.isOk());
    EXPECT_EQ(recv_result.value().data[0], 42);
}

// ============================================================================
// select() Tests
// ============================================================================

TEST(SelectTest, SingleChannelReady)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;

    chan1.send(42);

    auto result = select(chan1, chan2);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 0);  // chan1 ready
}

TEST(SelectTest, SecondChannelReady)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;

    chan2.send(42);

    auto result = select(chan1, chan2);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 1);  // chan2 ready
}

TEST(SelectTest, AllChannelsClosed)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;

    chan1.close();
    chan2.close();

    auto result = select(chan1, chan2);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::channelClosed);
}

TEST(SelectTest, WaitForAny)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;
    Channel<int, Bounded<8>> chan3;

    std::thread sender([&] {
        std::this_thread::sleep_for(100ms);
        chan2.send(42);
    });

    auto result = select(chan1, chan2, chan3);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 1);  // chan2 became ready

    sender.join();
}

TEST(SelectTest, Timeout)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;

    auto result = selectFor(100ms, chan1, chan2);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ChannelStatus::timeout);
}

TEST(SelectTest, TimeoutWithReadyChannel)
{
    Channel<int, Bounded<8>> chan1;
    Channel<int, Bounded<8>> chan2;

    chan1.send(42);

    auto result = selectFor(100ms, chan1, chan2);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 0);  // chan1 ready
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST(ChannelTest, DoubleClose)
{
    Channel<int, Bounded<8>> chan;

    chan.close();
    chan.close();  // Should be idempotent

    EXPECT_TRUE(chan.isClosed());
}

TEST(ChannelTest, Size)
{
    Channel<int, Bounded<8>> chan;

    EXPECT_EQ(chan.size(), 0);
    EXPECT_TRUE(chan.empty());

    chan.send(1);
    chan.send(2);
    chan.send(3);

    EXPECT_EQ(chan.size(), 3);
    EXPECT_FALSE(chan.empty());

    chan.recv();
    EXPECT_EQ(chan.size(), 2);
}

TEST(ChannelTest, UnbufferedSize)
{
    Channel<int, Unbuffered> chan;

    EXPECT_EQ(chan.size(), 0);
    EXPECT_TRUE(chan.empty());
}

// ============================================================================
// Performance Benchmarks (Timing Tests)
// ============================================================================

TEST(ChannelPerformanceTest, BoundedThroughput)
{
    Channel<int, Bounded<64>> chan;
    constexpr int num_messages = 100000;

    std::thread producer([&] {
        for (int i = 0; i < num_messages; ++i) {
            while (chan.send(i).isErr()) {
                std::this_thread::yield();
            }
        }
        chan.close();
    });

    auto start = std::chrono::steady_clock::now();

    std::thread consumer([&] {
        int count = 0;
        while (true) {
            auto result = chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                ++count;
            }
        }
        EXPECT_EQ(count, num_messages);
    });

    producer.join();
    consumer.join();

    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);

    double ops_per_sec = num_messages * 1000.0 / duration.count();
    std::cout << "Bounded Channel: " << ops_per_sec << " ops/sec\n";

    // Target: > 1M ops/sec (relaxed for test environment)
    EXPECT_GT(ops_per_sec, 100000);
}

TEST(ChannelPerformanceTest, UnboundedThroughput)
{
    Channel<int, Unbounded> chan;
    constexpr int num_messages = 100000;

    std::thread producer([&] {
        for (int i = 0; i < num_messages; ++i) {
            chan.send(i);
        }
        chan.close();
    });

    auto start = std::chrono::steady_clock::now();

    std::thread consumer([&] {
        int count = 0;
        while (true) {
            auto result = chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                ++count;
            }
        }
        EXPECT_EQ(count, num_messages);
    });

    producer.join();
    consumer.join();

    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);

    double ops_per_sec = num_messages * 1000.0 / duration.count();
    std::cout << "Unbounded Channel: " << ops_per_sec << " ops/sec\n";

    // Target: > 2M ops/sec (relaxed for test environment)
    EXPECT_GT(ops_per_sec, 200000);
}
