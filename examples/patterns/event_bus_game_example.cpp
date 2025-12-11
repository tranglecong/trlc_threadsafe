// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file event_bus_game_example.cpp
 * @brief Game event system using EventBus
 */

#include <trlc/threadsafe/patterns/event_bus.hpp>

#include <iostream>
#include <map>

using namespace trlc::threadsafe::patterns;

// ============================================================================
// Event Types
// ============================================================================

struct PlayerMoved {
    int player_id;
    int x, y;
};

struct EnemySpawned {
    int enemy_id;
    int x, y;
    int health;
};

struct ScoreUpdated {
    int player_id;
    int points;
    int total_score;
};

struct PlayerDied {
    int player_id;
};

// ============================================================================
// Game Subsystems
// ============================================================================

class Renderer
{
  public:
    void onPlayerMoved(const PlayerMoved& event)
    {
        std::cout << "[Renderer] Draw player " << event.player_id << " at (" << event.x << ", "
                  << event.y << ")\n";
    }

    void onEnemySpawned(const EnemySpawned& event)
    {
        std::cout << "[Renderer] Draw enemy " << event.enemy_id << " at (" << event.x << ", "
                  << event.y << ")\n";
    }
};

class PhysicsEngine
{
  public:
    void onPlayerMoved(const PlayerMoved& event)
    {
        std::cout << "[Physics] Check collisions for player " << event.player_id << "\n";
    }

    void onEnemySpawned(const EnemySpawned& event)
    {
        std::cout << "[Physics] Register enemy " << event.enemy_id << " collision shape\n";
    }
};

class AudioEngine
{
  public:
    void onPlayerMoved(const PlayerMoved& event)
    {
        if (event.x % 5 == 0) {  // Footstep every 5 units
            std::cout << "[Audio] Play footstep sound\n";
        }
    }

    void onEnemySpawned(const EnemySpawned& /*event*/)
    {
        std::cout << "[Audio] Play enemy spawn sound\n";
    }

    void onPlayerDied(const PlayerDied& event)
    {
        std::cout << "[Audio] 🔊 Play death sound for player " << event.player_id << "\n";
    }
};

class ScoreBoard
{
  public:
    void onScoreUpdated(const ScoreUpdated& event)
    {
        player_scores_[event.player_id] = event.total_score;
        std::cout << "[ScoreBoard] Player " << event.player_id << " scored " << event.points
                  << " points! "
                  << "(Total: " << event.total_score << ")\n";
    }

    void printLeaderboard()
    {
        std::cout << "\n=== Leaderboard ===\n";
        for (const auto& [player_id, score] : player_scores_) {
            std::cout << "  Player " << player_id << ": " << score << " points\n";
        }
    }

  private:
    std::map<int, int> player_scores_;
};

class NetworkReplicator
{
  public:
    void onPlayerMoved(const PlayerMoved& event)
    {
        std::cout << "[Network] Replicate: PlayerMoved " << event.player_id << "\n";
    }

    void onScoreUpdated(const ScoreUpdated& event)
    {
        std::cout << "[Network] Replicate: ScoreUpdated " << event.player_id << "\n";
    }
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== EventBus Game Example ===\n\n";

    // Create game event bus
    auto game_bus = makeEventBus<PlayerMoved, EnemySpawned, ScoreUpdated, PlayerDied>();

    // Create game subsystems
    Renderer renderer;
    PhysicsEngine physics;
    AudioEngine audio;
    ScoreBoard scoreboard;
    NetworkReplicator network;

    // Subscribe subsystems to events
    auto h1 = game_bus->subscribe<PlayerMoved>([&](const auto& e) { renderer.onPlayerMoved(e); });
    auto h2 = game_bus->subscribe<PlayerMoved>([&](const auto& e) { physics.onPlayerMoved(e); });
    auto h3 = game_bus->subscribe<PlayerMoved>([&](const auto& e) { audio.onPlayerMoved(e); });
    auto h4 = game_bus->subscribe<PlayerMoved>([&](const auto& e) { network.onPlayerMoved(e); });

    auto h5 = game_bus->subscribe<EnemySpawned>([&](const auto& e) { renderer.onEnemySpawned(e); });
    auto h6 = game_bus->subscribe<EnemySpawned>([&](const auto& e) { physics.onEnemySpawned(e); });
    auto h7 = game_bus->subscribe<EnemySpawned>([&](const auto& e) { audio.onEnemySpawned(e); });

    auto h8 =
        game_bus->subscribe<ScoreUpdated>([&](const auto& e) { scoreboard.onScoreUpdated(e); });
    auto h9 = game_bus->subscribe<ScoreUpdated>([&](const auto& e) { network.onScoreUpdated(e); });

    auto h10 = game_bus->subscribe<PlayerDied>([&](const auto& e) { audio.onPlayerDied(e); });

    std::cout << "Game subsystems initialized\n";
    std::cout << "  PlayerMoved: " << game_bus->subscriberCount<PlayerMoved>() << " subscribers\n";
    std::cout << "  EnemySpawned: " << game_bus->subscriberCount<EnemySpawned>()
              << " subscribers\n";
    std::cout << "  ScoreUpdated: " << game_bus->subscriberCount<ScoreUpdated>()
              << " subscribers\n";
    std::cout << "  PlayerDied: " << game_bus->subscriberCount<PlayerDied>() << " subscribers\n\n";

    // Simulate gameplay
    std::cout << "=== Starting Gameplay ===\n\n";

    game_bus->publish(PlayerMoved{1, 0, 0});
    std::cout << "\n";

    game_bus->publish(EnemySpawned{101, 10, 5, 100});
    std::cout << "\n";

    game_bus->publish(PlayerMoved{1, 5, 2});
    std::cout << "\n";

    game_bus->publish(ScoreUpdated{1, 10, 10});
    std::cout << "\n";

    game_bus->publish(PlayerMoved{2, 3, 7});
    std::cout << "\n";

    game_bus->publish(EnemySpawned{102, 8, 9, 150});
    std::cout << "\n";

    game_bus->publish(ScoreUpdated{1, 25, 35});
    std::cout << "\n";

    game_bus->publish(ScoreUpdated{2, 15, 15});
    std::cout << "\n";

    game_bus->publish(PlayerMoved{1, 10, 4});
    std::cout << "\n";

    game_bus->publish(PlayerDied{2});
    std::cout << "\n";

    // Print final scoreboard
    scoreboard.printLeaderboard();

    return 0;
}
