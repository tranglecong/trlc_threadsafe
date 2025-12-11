// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file example_actor_pingpong.cpp
 * @brief Example 1: Ping-pong actors demonstrating message passing
 */

#include <trlc/threadsafe/patterns/actor.hpp>

#include <chrono>
#include <iostream>
#include <thread>

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

// ============================================================================
// Ping/Pong Actors
// ============================================================================

struct PingMessage {
    int count;
};

struct PongMessage {
    int count;
};

class PongActor : public Actor
{
  public:
    void onMessage(Message msg) override
    {
        if (auto* ping = msg.as<PingMessage>()) {
            std::cout << "[Pong] Received ping #" << ping->count << "\n";

            // Send pong back to sender
            if (sender().isValid()) {
                sender().send(Message(PongMessage{ping->count}));
            }
        }
    }
};

class PingActor : public Actor
{
  public:
    explicit PingActor(int max_rounds) : _max_rounds(max_rounds), _rounds(0) {}

    void onStart() override
    {
        std::cout << "[Ping] Starting ping-pong game for " << _max_rounds << " rounds\n";
    }

    void onMessage(Message msg) override
    {
        if (auto* pong = msg.as<PongMessage>()) {
            std::cout << "[Ping] Received pong #" << pong->count << "\n";
            _rounds++;

            if (_rounds < _max_rounds) {
                // Send next ping
                std::this_thread::sleep_for(200ms);  // Visualize rounds
                _pong_ref.send(Message(PingMessage{_rounds}));
            } else {
                std::cout << "[Ping] Game complete!\n";
            }
        } else if (auto* ref = msg.as<ActorRef>()) {
            // Store pong actor reference
            _pong_ref = *ref;
            std::cout << "[Ping] Pong actor registered, starting game...\n";

            // Start the game
            _pong_ref.send(Message(PingMessage{0}));
        }
    }

  private:
    int _max_rounds;
    int _rounds;
    ActorRef _pong_ref;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== Actor System Example: Ping-Pong ===\n\n";

    ActorSystem system(2);

    // Spawn actors
    auto pong = system.spawn<PongActor>();
    auto ping = system.spawn<PingActor>(5);

    // Wire them together (send pong ref to ping)
    ping.send(Message(pong));

    // Let the game play out
    std::this_thread::sleep_for(3s);

    std::cout << "\n=== Shutting down system ===\n";
    system.shutdown();

    return 0;
}
