// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file example_actor_supervision.cpp
 * @brief Example 5: Supervisor pattern with error handling
 */

#include <trlc/threadsafe/patterns/actor.hpp>

#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

// ============================================================================
// Messages
// ============================================================================

struct DoWork {
    int task_id;
};
struct WorkComplete {
    int task_id;
    bool success;
};
struct RestartWorker {
    int worker_id;
};

// ============================================================================
// Worker Actor (may fail randomly)
// ============================================================================

class FlakyWorkerActor : public Actor
{
  public:
    explicit FlakyWorkerActor(int id, double failure_rate = 0.2)
        : _id(id), _failure_rate(failure_rate), _tasks_completed(0)
    {
        _gen.seed(std::random_device{}());
    }

    void onStart() override { std::cout << "[Worker-" << _id << "] Started\n"; }

    void onStop() override
    {
        std::cout << "[Worker-" << _id << "] Stopped (completed " << _tasks_completed
                  << " tasks)\n";
    }

    void onMessage(Message msg) override
    {
        if (auto* work = msg.as<DoWork>()) {
            std::cout << "[Worker-" << _id << "] Processing task #" << work->task_id << "\n";

            // Simulate work
            std::this_thread::sleep_for(100ms);

            // Random failure
            std::uniform_real_distribution<> dis(0.0, 1.0);
            bool failed = dis(_gen) < _failure_rate;

            if (failed) {
                std::cout << "[Worker-" << _id << "] FAILED task #" << work->task_id << "\n";
                if (sender().isValid()) {
                    sender().send(Message(WorkComplete{work->task_id, false}));
                }
            } else {
                std::cout << "[Worker-" << _id << "] Completed task #" << work->task_id << "\n";
                _tasks_completed++;
                if (sender().isValid()) {
                    sender().send(Message(WorkComplete{work->task_id, true}));
                }
            }
        }
    }

  private:
    int _id;
    double _failure_rate;
    int _tasks_completed;
    std::mt19937 _gen;
};

// ============================================================================
// Supervisor Actor
// ============================================================================

class SupervisorActor : public Actor
{
  public:
    explicit SupervisorActor(int num_workers)
        : _num_workers(num_workers), _next_task_id(0), _failures(0), _successes(0)
    {
    }

    void onStart() override
    {
        std::cout << "[Supervisor] Starting with " << _num_workers << " workers\n";
    }

    void onMessage(Message msg) override
    {
        if (auto* workers = msg.as<std::vector<ActorRef>>()) {
            _workers = *workers;
            std::cout << "[Supervisor] Workers registered, distributing work...\n";
            distributeWork();

        } else if (auto* result = msg.as<WorkComplete>()) {
            if (result->success) {
                _successes++;
                std::cout << "[Supervisor] Task #" << result->task_id
                          << " succeeded (total: " << _successes << ")\n";
            } else {
                _failures++;
                std::cout << "[Supervisor] Task #" << result->task_id
                          << " FAILED (total: " << _failures << "), retrying...\n";

                // Retry failed task
                retryTask(result->task_id);
            }
        }
    }

  private:
    void distributeWork()
    {
        for (int i = 0; i < 10; ++i) {
            int worker_idx = i % _workers.size();
            _workers[worker_idx].send(Message(DoWork{_next_task_id++}));
        }
    }

    void retryTask(int task_id)
    {
        // Simple round-robin retry
        int worker_idx = task_id % _workers.size();
        _workers[worker_idx].send(Message(DoWork{task_id}));
    }

    int _num_workers;
    int _next_task_id;
    int _failures;
    int _successes;
    std::vector<ActorRef> _workers;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== Actor System Example: Supervision (Error Handling) ===\n\n";

    constexpr int NUM_WORKERS = 3;

    ActorSystem system(8);

    // Spawn supervisor
    auto supervisor = system.spawn<SupervisorActor>(NUM_WORKERS);

    // Spawn flaky workers (20% failure rate)
    std::vector<ActorRef> workers;
    for (int i = 0; i < NUM_WORKERS; ++i) {
        workers.push_back(system.spawn<FlakyWorkerActor>(i, 0.3));
    }

    // Register workers with supervisor
    std::this_thread::sleep_for(100ms);
    supervisor.send(Message(workers));

    // Let work complete (with retries)
    std::this_thread::sleep_for(5s);

    std::cout << "\n=== Shutting down system ===\n";
    system.shutdown();

    return 0;
}
