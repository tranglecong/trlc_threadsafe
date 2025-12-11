// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file example_actor_worker_pool.cpp
 * @brief Example 2: Worker pool pattern with task distribution
 */

#include <trlc/threadsafe/patterns/actor.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <random>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

// ============================================================================
// Messages
// ============================================================================

struct Task {
    int id;
    int workload_ms;
};

struct TaskResult {
    int task_id;
    int worker_id;
};

// ============================================================================
// Worker Actor
// ============================================================================

class WorkerActor : public Actor
{
  public:
    explicit WorkerActor(int id) : _id(id) {}

    void onStart() override { std::cout << "[Worker-" << _id << "] Ready for work\n"; }

    void onMessage(Message msg) override
    {
        if (auto* task = msg.as<Task>()) {
            std::cout << "[Worker-" << _id << "] Processing task #" << task->id
                      << " (work: " << task->workload_ms << "ms)\n";

            // Simulate work
            std::this_thread::sleep_for(std::chrono::milliseconds(task->workload_ms));

            // Send result back to sender
            if (sender().isValid()) {
                sender().send(Message(TaskResult{task->id, _id}));
            }

            std::cout << "[Worker-" << _id << "] Completed task #" << task->id << "\n";
        }
    }

  private:
    int _id;
};

// ============================================================================
// Coordinator Actor
// ============================================================================

class CoordinatorActor : public Actor
{
  public:
    explicit CoordinatorActor(int num_workers, int num_tasks)
        : _num_workers(num_workers), _num_tasks(num_tasks), _completed(0)
    {
    }

    void onStart() override
    {
        std::cout << "[Coordinator] Starting with " << _num_workers << " workers\n";
    }

    void onMessage(Message msg) override
    {
        if (auto* workers = msg.as<std::vector<ActorRef>>()) {
            // Store worker references
            _workers = *workers;
            std::cout << "[Coordinator] Workers registered, distributing tasks...\n";

            // Distribute tasks
            distributeTasks();

        } else if (auto* result = msg.as<TaskResult>()) {
            _completed++;
            std::cout << "[Coordinator] Task #" << result->task_id << " completed by Worker-"
                      << result->worker_id << " (" << _completed << "/" << _num_tasks << ")\n";

            if (_completed == _num_tasks) {
                std::cout << "[Coordinator] All tasks complete!\n";
            }
        }
    }

  private:
    void distributeTasks()
    {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> work_dist(50, 200);

        for (int i = 0; i < _num_tasks; ++i) {
            // Round-robin distribution
            int worker_idx = i % _workers.size();
            int workload = work_dist(gen);

            _workers[worker_idx].send(Message(Task{i, workload}));
        }
    }

    int _num_workers;
    int _num_tasks;
    int _completed;
    std::vector<ActorRef> _workers;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== Actor System Example: Worker Pool ===\n\n";

    constexpr int NUM_WORKERS = 4;
    constexpr int NUM_TASKS = 20;

    ActorSystem system(8);

    // Spawn coordinator
    auto coordinator = system.spawn<CoordinatorActor>(NUM_WORKERS, NUM_TASKS);

    // Spawn workers
    std::vector<ActorRef> workers;
    for (int i = 0; i < NUM_WORKERS; ++i) {
        workers.push_back(system.spawn<WorkerActor>(i));
    }

    // Send workers to coordinator
    coordinator.send(Message(workers));

    // Let workers process tasks
    std::this_thread::sleep_for(8s);

    std::cout << "\n=== Shutting down system ===\n";
    system.shutdown();

    return 0;
}
