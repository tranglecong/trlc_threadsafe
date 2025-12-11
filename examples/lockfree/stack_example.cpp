// TRLC-ThreadSafe v2.0 - Lock-Free Stack Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "trlc/threadsafe/lockfree/stack.hpp"

using namespace trlc::threadsafe::lockfree;
using namespace trlc::threadsafe::core;

// =============================================================================
// Example 1: Basic Stack Operations
// =============================================================================

void example_basic_operations()
{
    std::cout << "\n=== Example 1: Basic Stack Operations ===\n";

    Stack<int> stack;

    // Push elements
    std::cout << "Pushing: 10, 20, 30\n";
    stack.push(10);
    stack.push(20);
    stack.push(30);

    // Pop elements (LIFO order)
    std::cout << "Popping: ";
    while (auto value = stack.pop()) {
        std::cout << value.value() << " ";
    }
    std::cout << "\n";

    // Try popping from empty stack
    auto empty_pop = stack.pop();
    std::cout << "Pop from empty stack: " << (empty_pop.isNone() ? "None" : "Some") << "\n";
}

// =============================================================================
// Example 2: Concurrent Push/Pop
// =============================================================================

void example_concurrent_access()
{
    std::cout << "\n=== Example 2: Concurrent Push/Pop ===\n";

    Stack<int> stack;
    constexpr int num_pushers = 3;
    constexpr int num_poppers = 2;
    constexpr int items_per_pusher = 100;

    std::atomic<int> total_popped{0};
    std::vector<std::thread> threads;

    // Start pusher threads
    auto push_start = std::chrono::high_resolution_clock::now();
    for (int t = 0; t < num_pushers; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < items_per_pusher; ++i) {
                stack.push(t * items_per_pusher + i);
            }
            std::cout << "Pusher " << t << " finished\n";
        });
    }

    // Start popper threads
    for (int t = 0; t < num_poppers; ++t) {
        threads.emplace_back([&, t] {
            int local_count = 0;
            while (total_popped.load(std::memory_order_relaxed) < num_pushers * items_per_pusher) {
                if (auto value = stack.pop()) {
                    local_count++;
                    total_popped.fetch_add(1, std::memory_order_relaxed);
                }
            }
            std::cout << "Popper " << t << " popped " << local_count << " items\n";
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto push_end = std::chrono::high_resolution_clock::now();
    auto duration =
        std::chrono::duration_cast<std::chrono::milliseconds>(push_end - push_start).count();

    std::cout << "Total pushed: " << num_pushers * items_per_pusher << "\n";
    std::cout << "Total popped: " << total_popped.load() << "\n";
    std::cout << "Duration: " << duration << " ms\n";
}

// =============================================================================
// Example 3: LIFO Ordering Verification
// =============================================================================

void example_lifo_ordering()
{
    std::cout << "\n=== Example 3: LIFO Ordering Verification ===\n";

    Stack<std::string> stack;

    // Push sequence
    std::vector<std::string> items = {"First", "Second", "Third", "Fourth", "Fifth"};
    std::cout << "Pushing: ";
    for (const auto& item : items) {
        std::cout << item << " ";
        stack.push(item);
    }
    std::cout << "\n";

    // Pop sequence (reverse order)
    std::cout << "Popping: ";
    std::vector<std::string> popped;
    while (auto value = stack.pop()) {
        popped.push_back(value.value());
        std::cout << value.value() << " ";
    }
    std::cout << "\n";

    // Verify LIFO
    std::cout << "LIFO verified: "
              << (std::equal(items.rbegin(), items.rend(), popped.begin()) ? "YES" : "NO") << "\n";
}

// =============================================================================
// Example 4: Undo/Redo System
// =============================================================================

struct Command {
    std::string action;
    int value;

    void execute() const { std::cout << "  Execute: " << action << " (" << value << ")\n"; }

    void undo() const { std::cout << "  Undo: " << action << " (" << value << ")\n"; }
};

class UndoRedoSystem
{
  public:
    void execute(Command cmd)
    {
        cmd.execute();
        undo_stack_.push(std::move(cmd));

        // Clear redo stack on new command
        while (redo_stack_.pop().isSome()) {}
    }

    void undo()
    {
        if (auto cmd = undo_stack_.pop()) {
            cmd.value().undo();
            redo_stack_.push(std::move(cmd.value()));
        } else {
            std::cout << "  Nothing to undo\n";
        }
    }

    void redo()
    {
        if (auto cmd = redo_stack_.pop()) {
            cmd.value().execute();
            undo_stack_.push(std::move(cmd.value()));
        } else {
            std::cout << "  Nothing to redo\n";
        }
    }

  private:
    Stack<Command> undo_stack_;
    Stack<Command> redo_stack_;
};

void example_undo_redo()
{
    std::cout << "\n=== Example 4: Undo/Redo System ===\n";

    UndoRedoSystem system;

    std::cout << "1. Execute commands:\n";
    system.execute(Command{"Insert", 1});
    system.execute(Command{"Delete", 2});
    system.execute(Command{"Modify", 3});

    std::cout << "\n2. Undo twice:\n";
    system.undo();
    system.undo();

    std::cout << "\n3. Redo once:\n";
    system.redo();

    std::cout << "\n4. Execute new command (clears redo):\n";
    system.execute(Command{"Insert", 4});

    std::cout << "\n5. Try to redo (should fail):\n";
    system.redo();
}

// =============================================================================
// Example 5: Performance Measurement
// =============================================================================

void example_performance()
{
    std::cout << "\n=== Example 5: Performance Measurement ===\n";

    Stack<int> stack;
    constexpr int warmup = 10000;
    constexpr int iterations = 100000;

    // Warmup
    for (int i = 0; i < warmup; ++i) {
        stack.push(i);
        stack.pop();
    }

    // Measure push performance
    auto push_start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        stack.push(i);
    }
    auto push_end = std::chrono::high_resolution_clock::now();

    // Measure pop performance
    auto pop_start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        stack.pop();
    }
    auto pop_end = std::chrono::high_resolution_clock::now();

    // Calculate metrics
    auto push_duration =
        std::chrono::duration_cast<std::chrono::nanoseconds>(push_end - push_start).count();
    auto pop_duration =
        std::chrono::duration_cast<std::chrono::nanoseconds>(pop_end - pop_start).count();

    double push_latency = static_cast<double>(push_duration) / iterations;
    double pop_latency = static_cast<double>(pop_duration) / iterations;
    double push_throughput = (iterations * 1e9) / push_duration;
    double pop_throughput = (iterations * 1e9) / pop_duration;

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Push latency:     " << push_latency << " ns\n";
    std::cout << "Pop latency:      " << pop_latency << " ns\n";
    std::cout << "Push throughput:  " << (push_throughput / 1e6) << " M ops/s\n";
    std::cout << "Pop throughput:   " << (pop_throughput / 1e6) << " M ops/s\n";

    // Concurrent performance
    constexpr int num_threads = 4;
    constexpr int duration_ms = 1000;

    std::atomic<bool> running{true};
    std::atomic<size_t> total_ops{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&] {
            size_t local_ops = 0;
            while (running.load(std::memory_order_relaxed)) {
                stack.push(42);
                if (stack.pop().isSome()) {
                    local_ops += 2;
                }
            }
            total_ops.fetch_add(local_ops, std::memory_order_relaxed);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    running.store(false, std::memory_order_relaxed);

    for (auto& thread : threads) {
        thread.join();
    }

    double concurrent_throughput = (total_ops.load() * 1000.0) / duration_ms;
    std::cout << "Concurrent (" << num_threads << " threads): " << (concurrent_throughput / 1e6)
              << " M ops/s\n";
}

// =============================================================================
// Example 6: Expression Evaluation
// =============================================================================

class ExpressionEvaluator
{
  public:
    int evaluate(const std::string& postfix)
    {
        Stack<int> operands;

        std::cout << "Evaluating: " << postfix << "\n";
        std::cout << "Steps:\n";

        for (char c : postfix) {
            if (std::isspace(c))
                continue;

            if (std::isdigit(c)) {
                int value = c - '0';
                operands.push(value);
                std::cout << "  Push " << value << "\n";
            } else if (c == '+' || c == '-' || c == '*' || c == '/') {
                auto b = operands.pop();
                auto a = operands.pop();

                if (!a || !b) {
                    throw std::runtime_error("Invalid expression");
                }

                int result = 0;
                switch (c) {
                    case '+':
                        result = a.value() + b.value();
                        break;
                    case '-':
                        result = a.value() - b.value();
                        break;
                    case '*':
                        result = a.value() * b.value();
                        break;
                    case '/':
                        result = a.value() / b.value();
                        break;
                }

                std::cout << "  " << a.value() << " " << c << " " << b.value() << " = " << result
                          << "\n";
                operands.push(result);
            }
        }

        auto result = operands.pop();
        if (!result || !operands.empty()) {
            throw std::runtime_error("Invalid expression");
        }

        return result.value();
    }
};

void example_expression_evaluation()
{
    std::cout << "\n=== Example 6: Expression Evaluation ===\n";

    ExpressionEvaluator evaluator;

    // Postfix notation (Reverse Polish Notation)
    std::vector<std::string> expressions = {
        "34+",      // 3 + 4 = 7
        "52*",      // 5 * 2 = 10
        "34+2*",    // (3 + 4) * 2 = 14
        "53+82-*",  // (5 + 3) * (8 - 2) = 48
    };

    for (const auto& expr : expressions) {
        try {
            int result = evaluator.evaluate(expr);
            std::cout << "Result: " << result << "\n\n";
        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << "\n\n";
        }
    }
}

// =============================================================================
// Main
// =============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe Lock-Free Stack Examples\n";
    std::cout << "=========================================\n";

    try {
        example_basic_operations();
        example_concurrent_access();
        example_lifo_ordering();
        example_undo_redo();
        example_performance();
        example_expression_evaluation();

        std::cout << "\n=== All Examples Completed Successfully ===\n";
    } catch (const std::exception& e) {
        std::cerr << "\n*** Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
