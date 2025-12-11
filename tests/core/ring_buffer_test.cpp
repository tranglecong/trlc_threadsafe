#include <trlc/threadsafe/core/memory/ring_buffer.hpp>

#include <gtest/gtest.h>

#include <cstdint>

using namespace trlc::threadsafe::core;

// ============================================================================
// Type Tests
// ============================================================================

TEST(RingBuffer, PowerOfTwoAssertion)
{
    // These should compile
    [[maybe_unused]] RingBuffer<int, 1> buf1;
    [[maybe_unused]] RingBuffer<int, 2> buf2;
    [[maybe_unused]] RingBuffer<int, 4> buf4;
    [[maybe_unused]] RingBuffer<int, 8> buf8;
    [[maybe_unused]] RingBuffer<int, 16> buf16;
    [[maybe_unused]] RingBuffer<int, 32> buf32;
    [[maybe_unused]] RingBuffer<int, 64> buf64;
    [[maybe_unused]] RingBuffer<int, 128> buf128;
    [[maybe_unused]] RingBuffer<int, 256> buf256;
    [[maybe_unused]] RingBuffer<int, 512> buf512;
    [[maybe_unused]] RingBuffer<int, 1024> buf1024;

    // Non-power-of-2 should fail to compile (tested manually)
    // RingBuffer<int, 3> buf3;   // ❌ Compile error
    // RingBuffer<int, 5> buf5;   // ❌ Compile error
    // RingBuffer<int, 100> buf100; // ❌ Compile error

    SUCCEED();
}

// ============================================================================
// Capacity Tests
// ============================================================================

TEST(RingBuffer, Capacity)
{
    EXPECT_EQ((RingBuffer<int, 8>::capacity()), 8u);
    EXPECT_EQ((RingBuffer<int, 16>::capacity()), 16u);
    EXPECT_EQ((RingBuffer<int, 64>::capacity()), 64u);
    EXPECT_EQ((RingBuffer<int, 256>::capacity()), 256u);
    EXPECT_EQ((RingBuffer<int, 1024>::capacity()), 1024u);
}

TEST(RingBuffer, Mask)
{
    EXPECT_EQ((RingBuffer<int, 8>::mask()), 7u);      // 8 - 1 = 7
    EXPECT_EQ((RingBuffer<int, 16>::mask()), 15u);    // 16 - 1 = 15
    EXPECT_EQ((RingBuffer<int, 64>::mask()), 63u);    // 64 - 1 = 63
    EXPECT_EQ((RingBuffer<int, 256>::mask()), 255u);  // 256 - 1 = 255
}

// ============================================================================
// Wrap Tests
// ============================================================================

TEST(RingBuffer, WrapBasic)
{
    using Buf = RingBuffer<int, 8>;

    // In-range indices should remain unchanged
    EXPECT_EQ(Buf::wrap(0), 0u);
    EXPECT_EQ(Buf::wrap(1), 1u);
    EXPECT_EQ(Buf::wrap(7), 7u);

    // Out-of-range indices should wrap
    EXPECT_EQ(Buf::wrap(8), 0u);
    EXPECT_EQ(Buf::wrap(9), 1u);
    EXPECT_EQ(Buf::wrap(15), 7u);
    EXPECT_EQ(Buf::wrap(16), 0u);
}

TEST(RingBuffer, WrapLargeIndices)
{
    using Buf = RingBuffer<int, 16>;

    EXPECT_EQ(Buf::wrap(100), 4u);   // 100 % 16 = 4
    EXPECT_EQ(Buf::wrap(255), 15u);  // 255 % 16 = 15
    EXPECT_EQ(Buf::wrap(256), 0u);   // 256 % 16 = 0
    EXPECT_EQ(Buf::wrap(1000), 8u);  // 1000 % 16 = 8
}

TEST(RingBuffer, WrapConsistency)
{
    using Buf = RingBuffer<int, 32>;

    // Verify wrap() matches manual modulo
    for (size_t i = 0; i < 1000; ++i) {
        EXPECT_EQ(Buf::wrap(i), i % 32);
    }
}

// ============================================================================
// Element Access Tests
// ============================================================================

TEST(RingBuffer, SubscriptOperator)
{
    RingBuffer<int, 8> buf;

    // Write values
    for (size_t i = 0; i < 8; ++i) {
        buf[i] = static_cast<int>(i * 10);
    }

    // Read back values
    for (size_t i = 0; i < 8; ++i) {
        EXPECT_EQ(buf[i], static_cast<int>(i * 10));
    }
}

TEST(RingBuffer, SubscriptWrapping)
{
    RingBuffer<int, 8> buf;

    // Initialize
    for (size_t i = 0; i < 8; ++i) {
        buf[i] = static_cast<int>(i);
    }

    // Access with wrapped indices
    EXPECT_EQ(buf[8], buf[0]);   // 8 wraps to 0
    EXPECT_EQ(buf[9], buf[1]);   // 9 wraps to 1
    EXPECT_EQ(buf[15], buf[7]);  // 15 wraps to 7
    EXPECT_EQ(buf[16], buf[0]);  // 16 wraps to 0
}

TEST(RingBuffer, ConstSubscriptOperator)
{
    RingBuffer<int, 4> buf;

    buf[0] = 10;
    buf[1] = 20;
    buf[2] = 30;
    buf[3] = 40;

    const auto& const_buf = buf;
    EXPECT_EQ(const_buf[0], 10);
    EXPECT_EQ(const_buf[1], 20);
    EXPECT_EQ(const_buf[2], 30);
    EXPECT_EQ(const_buf[3], 40);
}

TEST(RingBuffer, DataPointer)
{
    RingBuffer<int, 4> buf;

    buf[0] = 1;
    buf[1] = 2;
    buf[2] = 3;
    buf[3] = 4;

    int* ptr = buf.data();
    EXPECT_EQ(ptr[0], 1);
    EXPECT_EQ(ptr[1], 2);
    EXPECT_EQ(ptr[2], 3);
    EXPECT_EQ(ptr[3], 4);
}

TEST(RingBuffer, ConstDataPointer)
{
    RingBuffer<int, 4> buf;

    buf[0] = 1;
    buf[1] = 2;

    const auto& const_buf = buf;
    const int* ptr = const_buf.data();
    EXPECT_EQ(ptr[0], 1);
    EXPECT_EQ(ptr[1], 2);
}

// ============================================================================
// Boundary Condition Tests
// ============================================================================

TEST(RingBuffer, BoundaryZeroIndex)
{
    RingBuffer<int, 8> buf;

    buf[0] = 42;
    EXPECT_EQ(buf[0], 42);
    EXPECT_EQ(buf[8], 42);   // Wraps to 0
    EXPECT_EQ(buf[16], 42);  // Wraps to 0
}

TEST(RingBuffer, BoundaryMaxIndex)
{
    RingBuffer<int, 8> buf;

    buf[7] = 99;
    EXPECT_EQ(buf[7], 99);
    EXPECT_EQ(buf[15], 99);  // Wraps to 7
    EXPECT_EQ(buf[23], 99);  // Wraps to 7
}

TEST(RingBuffer, BoundaryCapacityIndex)
{
    RingBuffer<int, 8> buf;

    buf[0] = 1;
    buf[8] = 2;  // Wraps to 0, overwrites previous value

    EXPECT_EQ(buf[0], 2);
    EXPECT_EQ(buf[8], 2);
}

// ============================================================================
// Alignment Tests
// ============================================================================

TEST(RingBuffer, CacheLineAlignment)
{
    RingBuffer<int, 8> buf;

    auto addr = reinterpret_cast<uintptr_t>(&buf);
    EXPECT_EQ(addr % CACHE_LINE_SIZE, 0u) << "RingBuffer should be cache-line aligned";
}

TEST(RingBuffer, StorageAlignment)
{
    RingBuffer<int, 8> buf;

    auto storage_addr = reinterpret_cast<uintptr_t>(buf.data());
    EXPECT_EQ(storage_addr % CACHE_LINE_SIZE, 0u) << "Storage array should be cache-line aligned";
}

// ============================================================================
// Size Tests
// ============================================================================

TEST(RingBuffer, SizeOfBuffer)
{
    // Size should be at least N * sizeof(T), aligned to cache line
    EXPECT_GE(sizeof(RingBuffer<int, 8>), 8 * sizeof(int));
    EXPECT_GE(sizeof(RingBuffer<int, 16>), 16 * sizeof(int));

    // Size should be multiple of cache line size (due to alignment)
    EXPECT_EQ(sizeof(RingBuffer<int, 8>) % CACHE_LINE_SIZE, 0u);
}

// ============================================================================
// Complex Type Tests
// ============================================================================

TEST(RingBuffer, NonTrivialType)
{
    struct TestStruct {
        int value;
        std::string name;

        TestStruct() : value(0), name() {}

        explicit TestStruct(int v, std::string n) : value(v), name(std::move(n)) {}
    };

    RingBuffer<TestStruct, 4> buf;

    buf[0] = TestStruct(1, "one");
    buf[1] = TestStruct(2, "two");

    EXPECT_EQ(buf[0].value, 1);
    EXPECT_EQ(buf[0].name, "one");
    EXPECT_EQ(buf[1].value, 2);
    EXPECT_EQ(buf[1].name, "two");
}

TEST(RingBuffer, PointerType)
{
    RingBuffer<int*, 8> buf;

    int values[] = {10, 20, 30};
    buf[0] = &values[0];
    buf[1] = &values[1];
    buf[2] = &values[2];

    EXPECT_EQ(*buf[0], 10);
    EXPECT_EQ(*buf[1], 20);
    EXPECT_EQ(*buf[2], 30);
}

// ============================================================================
// Usage Pattern Tests (SPSC Queue Preview)
// ============================================================================

TEST(RingBuffer, SPSCPattern)
{
    RingBuffer<int, 8> buf;
    size_t head = 0;
    size_t tail = 0;

    // Push pattern
    auto push = [&](int value) -> bool {
        size_t next_head = buf.wrap(head + 1);
        if (next_head == tail)
            return false;  // Full

        buf[head] = value;
        head = next_head;
        return true;
    };

    // Pop pattern
    auto pop = [&]() -> int {
        if (head == tail)
            return -1;  // Empty

        int value = buf[tail];
        tail = buf.wrap(tail + 1);
        return value;
    };

    // Test push/pop sequence
    EXPECT_TRUE(push(1));
    EXPECT_TRUE(push(2));
    EXPECT_TRUE(push(3));

    EXPECT_EQ(pop(), 1);
    EXPECT_EQ(pop(), 2);
    EXPECT_EQ(pop(), 3);
    EXPECT_EQ(pop(), -1);  // Empty
}

TEST(RingBuffer, WrapAroundPattern)
{
    RingBuffer<int, 4> buf;
    size_t head = 0;
    size_t tail = 0;

    auto push = [&](int value) -> bool {
        size_t next_head = buf.wrap(head + 1);
        if (next_head == tail)
            return false;
        buf[head] = value;
        head = next_head;
        return true;
    };

    auto pop = [&]() -> int {
        if (head == tail)
            return -1;
        int value = buf[tail];
        tail = buf.wrap(tail + 1);
        return value;
    };

    // Fill buffer
    EXPECT_TRUE(push(1));
    EXPECT_TRUE(push(2));
    EXPECT_TRUE(push(3));
    EXPECT_FALSE(push(4));  // Full (capacity - 1)

    // Pop one, push one (wrap around)
    EXPECT_EQ(pop(), 1);
    EXPECT_TRUE(push(4));

    // Pop all
    EXPECT_EQ(pop(), 2);
    EXPECT_EQ(pop(), 3);
    EXPECT_EQ(pop(), 4);
    EXPECT_EQ(pop(), -1);  // Empty
}

// ============================================================================
// Performance Characteristics Tests
// ============================================================================

TEST(RingBuffer, WrapPerformance)
{
    using Buf = RingBuffer<int, 1024>;

    // Wrap should be constant time regardless of index
    constexpr size_t iterations = 1000000;

    volatile size_t result = 0;
    for (size_t i = 0; i < iterations; ++i) {
        result = Buf::wrap(i);
    }

    // This test just ensures wrap() is callable and doesn't crash
    // Real performance testing would use Google Benchmark
    EXPECT_EQ(result, Buf::wrap(iterations - 1));
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}