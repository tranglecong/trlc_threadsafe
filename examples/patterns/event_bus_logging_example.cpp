// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

/**
 * @file event_bus_logging_example.cpp
 * @brief Simple logging system using EventBus with multiple handlers
 */

#include <trlc/threadsafe/patterns/event_bus.hpp>

#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

using namespace trlc::threadsafe::patterns;

// ============================================================================
// Event Types
// ============================================================================

enum class LogLevel { Debug, Info, Warning, Error };

struct LogEvent {
    LogLevel level;
    std::string message;
    std::chrono::system_clock::time_point timestamp;
};

// ============================================================================
// Log Handlers
// ============================================================================

class ConsoleLogger
{
  public:
    void operator()(const LogEvent& event)
    {
        const char* level_str = levelToString(event.level);
        std::cout << "[" << level_str << "] " << event.message << "\n";
    }

  private:
    static const char* levelToString(LogLevel level)
    {
        switch (level) {
            case LogLevel::Debug:
                return "DEBUG";
            case LogLevel::Info:
                return "INFO";
            case LogLevel::Warning:
                return "WARN";
            case LogLevel::Error:
                return "ERROR";
            default:
                return "UNKNOWN";
        }
    }
};

class FileLogger
{
  public:
    explicit FileLogger(const std::string& filename) : file_(filename, std::ios::app) {}

    void operator()(const LogEvent& event)
    {
        if (file_.is_open()) {
            const char* level_str = levelToString(event.level);
            file_ << "[" << level_str << "] " << event.message << "\n";
            file_.flush();
        }
    }

  private:
    std::ofstream file_;

    static const char* levelToString(LogLevel level)
    {
        switch (level) {
            case LogLevel::Debug:
                return "DEBUG";
            case LogLevel::Info:
                return "INFO";
            case LogLevel::Warning:
                return "WARN";
            case LogLevel::Error:
                return "ERROR";
            default:
                return "UNKNOWN";
        }
    }
};

class ErrorCounter
{
  public:
    void operator()(const LogEvent& event)
    {
        if (event.level == LogLevel::Error) {
            ++error_count_;
            std::cout << "*** ERROR COUNT: " << error_count_ << " ***\n";
        }
    }

    int errorCount() const { return error_count_; }

  private:
    int error_count_ = 0;
};

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=== EventBus Logging Example ===\n\n";

    // Create event bus for log events
    auto log_bus = makeEventBus<LogEvent>();

    // Subscribe console logger
    auto console_handle = log_bus->subscribe<LogEvent>(ConsoleLogger{});
    std::cout << "Console logger subscribed\n";

    // Subscribe file logger
    FileLogger file_logger("/tmp/app.log");
    auto file_handle = log_bus->subscribe<LogEvent>([&](const LogEvent& e) { file_logger(e); });
    std::cout << "File logger subscribed\n";

    // Subscribe error counter
    ErrorCounter counter;
    auto counter_handle = log_bus->subscribe<LogEvent>([&](const LogEvent& e) { counter(e); });
    std::cout << "Error counter subscribed\n\n";

    // Publish various log events
    log_bus->publish(
        LogEvent{LogLevel::Info, "Application started", std::chrono::system_clock::now()});

    log_bus->publish(
        LogEvent{LogLevel::Debug, "Initializing subsystems", std::chrono::system_clock::now()});

    log_bus->publish(LogEvent{LogLevel::Warning, "Configuration file not found, using defaults",
                              std::chrono::system_clock::now()});

    log_bus->publish(LogEvent{LogLevel::Error, "Failed to connect to database",
                              std::chrono::system_clock::now()});

    log_bus->publish(
        LogEvent{LogLevel::Info, "Retrying connection...", std::chrono::system_clock::now()});

    log_bus->publish(
        LogEvent{LogLevel::Error, "Connection retry failed", std::chrono::system_clock::now()});

    log_bus->publish(
        LogEvent{LogLevel::Info, "Application shutting down", std::chrono::system_clock::now()});

    std::cout << "\n=== Summary ===\n";
    std::cout << "Total subscribers: " << log_bus->subscriberCount<LogEvent>() << "\n";
    std::cout << "Total errors: " << counter.errorCount() << "\n";
    std::cout << "Logs written to: /tmp/app.log\n";

    return 0;
}
