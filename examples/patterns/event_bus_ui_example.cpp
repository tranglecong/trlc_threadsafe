// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file event_bus_ui_example.cpp
 * @brief UI event coordination using EventBus with multiple event types
 */

#include <trlc/threadsafe/patterns/event_bus.hpp>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

using namespace trlc::threadsafe::patterns;

// ============================================================================
// Event Types
// ============================================================================

struct UserLoggedIn {
    int user_id;
    std::string username;
};

struct DataUpdated {
    std::string key;
    int value;
};

struct NotificationRequested {
    std::string message;
    bool is_urgent;
};

// ============================================================================
// UI Components
// ============================================================================

class StatusBar
{
  public:
    void onUserLoggedIn(const UserLoggedIn& event)
    {
        std::cout << "[StatusBar] User logged in: " << event.username << " (ID: " << event.user_id
                  << ")\n";
    }

    void onDataUpdated(const DataUpdated& event)
    {
        std::cout << "[StatusBar] Data synced: " << event.key << " = " << event.value << "\n";
    }
};

class NotificationPanel
{
  public:
    void onNotificationRequested(const NotificationRequested& event)
    {
        if (event.is_urgent) {
            std::cout << "[NotificationPanel] 🔴 URGENT: " << event.message << "\n";
        } else {
            std::cout << "[NotificationPanel] 🔵 " << event.message << "\n";
        }
    }
};

class Analytics
{
  public:
    void onUserLoggedIn(const UserLoggedIn& /*event*/)
    {
        ++login_count_;
        std::cout << "[Analytics] Login event tracked (total: " << login_count_ << ")\n";
    }

    void onDataUpdated(const DataUpdated& /*event*/)
    {
        ++data_update_count_;
        std::cout << "[Analytics] Data update tracked (total: " << data_update_count_ << ")\n";
    }

    void printStats()
    {
        std::cout << "\n[Analytics] Statistics:\n";
        std::cout << "  Total logins: " << login_count_ << "\n";
        std::cout << "  Total data updates: " << data_update_count_ << "\n";
    }

  private:
    int login_count_ = 0;
    int data_update_count_ = 0;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== EventBus UI Coordination Example ===\n\n";

    // Create event bus supporting multiple event types
    auto ui_bus = makeEventBus<UserLoggedIn, DataUpdated, NotificationRequested>();

    // Create UI components
    StatusBar status_bar;
    NotificationPanel notification_panel;
    Analytics analytics;

    // Subscribe components to relevant events
    auto h1 = ui_bus->subscribe<UserLoggedIn>([&](const auto& e) { status_bar.onUserLoggedIn(e); });

    auto h2 = ui_bus->subscribe<DataUpdated>([&](const auto& e) { status_bar.onDataUpdated(e); });

    auto h3 = ui_bus->subscribe<NotificationRequested>(
        [&](const auto& e) { notification_panel.onNotificationRequested(e); });

    auto h4 = ui_bus->subscribe<UserLoggedIn>([&](const auto& e) { analytics.onUserLoggedIn(e); });

    auto h5 = ui_bus->subscribe<DataUpdated>([&](const auto& e) { analytics.onDataUpdated(e); });

    std::cout << "Components subscribed:\n";
    std::cout << "  UserLoggedIn: " << ui_bus->subscriberCount<UserLoggedIn>() << " subscribers\n";
    std::cout << "  DataUpdated: " << ui_bus->subscriberCount<DataUpdated>() << " subscribers\n";
    std::cout << "  NotificationRequested: " << ui_bus->subscriberCount<NotificationRequested>()
              << " subscribers\n\n";

    // Simulate user interactions
    std::cout << "=== Simulating User Interactions ===\n\n";

    ui_bus->publish(UserLoggedIn{1001, "alice"});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(NotificationRequested{"Welcome to the application!", false});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(DataUpdated{"temperature", 72});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(DataUpdated{"pressure", 1013});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(UserLoggedIn{1002, "bob"});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(NotificationRequested{"System update available", true});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ui_bus->publish(DataUpdated{"humidity", 65});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Print analytics
    analytics.printStats();

    return 0;
}
