// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

#include <trlc/threadsafe/core/memory/ring_buffer.hpp>

#include <bitset>
#include <chrono>
#include <iostream>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Example 1: Basic Usage
// ============================================================================

void basic_usage()
{
    std::cout << "=== Basic Ring Buffer Usage ===\n";

    RingBuffer<int, 8> buffer;

    // Write values
    for (size_t i = 0; i < 8; ++i) {
        buffer[i] = static_cast<int>(i * 10);
    }

    // Read values
    std::cout << "Buffer contents: ";
    for (size_t i = 0; i < 8; ++i) {
        std::cout << buffer[i] << " ";
    }
    std::cout << "\n";

    // Demonstrate wrapping
    std::cout << "buffer[0] = " << buffer[0] << "\n";
    std::cout << "buffer[8] = " << buffer[8] << " (wraps to index 0)\n";
    std::cout << "buffer[15] = " << buffer[15] << " (wraps to index 7)\n";

    std::cout << "\n";
}

// ============================================================================
// Example 2: Index Wrapping
// ============================================================================

void index_wrapping()
{
    std::cout << "=== Index Wrapping ===\n";

    using Buf = RingBuffer<int, 16>;

    std::cout << "Capacity: " << Buf::capacity() << "\n";
    std::cout << "Mask: " << Buf::mask() << " (binary: 0b" << std::bitset<5>(Buf::mask())
              << ")\n\n";

    // Demonstrate fast wrapping
    std::vector<size_t> indices = {0, 15, 16, 17, 31, 32, 100, 255};

    std::cout << "Index wrapping examples:\n";
    for (size_t idx : indices) {
        size_t wrapped = Buf::wrap(idx);
        std::cout << "  wrap(" << idx << ") = " << wrapped << " (" << idx
                  << " % 16 = " << (idx % 16) << ")\n";
    }

    std::cout << "\n";
}

// ============================================================================
// Example 3: SPSC Queue Pattern
// ============================================================================

void spsc_queue_pattern()
{
    std::cout << "=== SPSC Queue Pattern ===\n";

    RingBuffer<int, 8> buffer;
    size_t head = 0;  // Producer writes here
    size_t tail = 0;  // Consumer reads here

    // Push operation
    auto push = [&](int value) -> bool {
        size_t next_head = buffer.wrap(head + 1);
        if (next_head == tail) {
            std::cout << "  Queue FULL, cannot push " << value << "\n";
            return false;
        }

        buffer[head] = value;
        head = next_head;
        std::cout << "  Pushed " << value << " (head=" << head << ")\n";
        return true;
    };

    // Pop operation
    auto pop = [&]() -> int {
        if (head == tail) {
            std::cout << "  Queue EMPTY\n";
            return -1;
        }

        int value = buffer[tail];
        tail = buffer.wrap(tail + 1);
        std::cout << "  Popped " << value << " (tail=" << tail << ")\n";
        return value;
    };

    // Demonstrate push/pop
    std::cout << "Push sequence:\n";
    push(10);
    push(20);
    push(30);

    std::cout << "\nPop sequence:\n";
    pop();
    pop();

    std::cout << "\nPush more (wraparound):\n";
    push(40);
    push(50);
    push(60);

    std::cout << "\nPop remaining:\n";
    while (pop() != -1) {}

    std::cout << "\n";
}

// ============================================================================
// Example 4: Circular Buffer Wraparound
// ============================================================================

void circular_wraparound()
{
    std::cout << "=== Circular Buffer Wraparound ===\n";

    RingBuffer<char, 4> buffer;

    // Initialize with characters
    buffer[0] = 'A';
    buffer[1] = 'B';
    buffer[2] = 'C';
    buffer[3] = 'D';

    std::cout << "Initial buffer: ";
    for (size_t i = 0; i < 4; ++i) {
        std::cout << buffer[i] << " ";
    }
    std::cout << "\n";

    // Demonstrate wraparound access
    std::cout << "\nWraparound access:\n";
    for (size_t i = 0; i < 12; ++i) {
        std::cout << "  buffer[" << i << "] = " << buffer[i] << " (wraps to index " << (i % 4)
                  << ")\n";
    }

    std::cout << "\n";
}

// ============================================================================
// Example 5: Performance Comparison
// ============================================================================

void performance_comparison()
{
    std::cout << "=== Performance: AND vs Modulo ===\n";

    constexpr size_t N = 1024;
    constexpr size_t iterations = 10000000;

    // Method 1: Bitwise AND (power-of-2)
    auto start1 = std::chrono::high_resolution_clock::now();
    volatile size_t result1 = 0;
    for (size_t i = 0; i < iterations; ++i) {
        result1 = i & (N - 1);
    }
    auto end1 = std::chrono::high_resolution_clock::now();
    auto duration1 = std::chrono::duration_cast<std::chrono::microseconds>(end1 - start1).count();

    // Method 2: Modulo (any N)
    auto start2 = std::chrono::high_resolution_clock::now();
    volatile size_t result2 = 0;
    for (size_t i = 0; i < iterations; ++i) {
        result2 = i % N;
    }
    auto end2 = std::chrono::high_resolution_clock::now();
    auto duration2 = std::chrono::duration_cast<std::chrono::microseconds>(end2 - start2).count();

    std::cout << "Iterations: " << iterations << "\n";
    std::cout << "Bitwise AND (i & " << (N - 1) << "): " << duration1 << " μs\n";
    std::cout << "Modulo (i % " << N << "): " << duration2 << " μs\n";
    std::cout << "Speedup: " << (static_cast<double>(duration2) / duration1) << "x faster\n";

    // Prevent optimization
    std::cout << "(Result check: " << result1 << ", " << result2 << ")\n";

    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "RingBuffer Examples\n";
    std::cout << "===================\n\n";

    basic_usage();
    index_wrapping();
    spsc_queue_pattern();
    circular_wraparound();
    performance_comparison();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
