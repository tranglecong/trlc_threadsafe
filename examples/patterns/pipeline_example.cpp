// TRLC-ThreadSafe v2.0 - Pipeline Pattern Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "trlc/threadsafe/patterns/pipeline.hpp"

using namespace trlc::threadsafe::patterns;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Simple Data Transformation Pipeline
// ============================================================================

void exampleSimpleTransformation()
{
    std::cout << "\n=== Example 1: Simple Data Transformation ===" << std::endl;

    Pipeline<int, std::string> pipeline;

    // Stage 1: Multiply by 2
    pipeline.addStage<int, int>([](int x) {
        std::cout << "  Stage 1: " << x << " -> " << (x * 2) << std::endl;
        return x * 2;
    });

    // Stage 2: Add 10
    pipeline.addStage<int, int>([](int x) {
        std::cout << "  Stage 2: " << x << " -> " << (x + 10) << std::endl;
        return x + 10;
    });

    // Stage 3: Convert to string
    pipeline.addStage<int, std::string>([](int x) {
        std::string result = std::to_string(x);
        std::cout << "  Stage 3: " << x << " -> \"" << result << "\"" << std::endl;
        return result;
    });

    pipeline.start();

    std::cout << "Processing: 5" << std::endl;
    pipeline.submit(5);

    auto result = pipeline.receive();
    if (result.isOk()) {
        std::cout << "Final result: \"" << result.value() << "\"" << std::endl;
        std::cout << "Expected: \"20\" (5 * 2 + 10)" << std::endl;
    }

    pipeline.stop();
}

// ============================================================================
// Example 2: Image Processing Pipeline
// ============================================================================

struct Image {
    std::string filename;
    int width{0};
    int height{0};
    std::string format;

    std::string toString() const
    {
        std::ostringstream oss;
        oss << filename << " [" << width << "x" << height << ", " << format << "]";
        return oss.str();
    }
};

void exampleImageProcessing()
{
    std::cout << "\n=== Example 2: Image Processing Pipeline ===" << std::endl;

    Pipeline<std::string, Image> pipeline;

    // Stage 1: Load image (simulate file I/O)
    pipeline.addStage<std::string, Image>([](const std::string& path) {
        std::cout << "  [Load] Reading: " << path << std::endl;
        std::this_thread::sleep_for(50ms);

        Image img;
        img.filename = path;
        img.width = 1920;
        img.height = 1080;
        img.format = "RAW";
        return img;
    });

    // Stage 2: Resize (parallel processing)
    pipeline.addStage<Image, Image>(
        [](Image img) {
            std::cout << "  [Resize] Processing: " << img.toString() << std::endl;
            std::this_thread::sleep_for(80ms);

            img.width = 800;
            img.height = 600;
            return img;
        },
        Pipeline<std::string, Image>::StageConfig{2, 32});  // 2 workers for parallel resize

    // Stage 3: Apply filter
    pipeline.addStage<Image, Image>([](Image img) {
        std::cout << "  [Filter] Applying effects to: " << img.toString() << std::endl;
        std::this_thread::sleep_for(60ms);

        img.format = "FILTERED";
        return img;
    });

    // Stage 4: Compress
    pipeline.addStage<Image, Image>([](Image img) {
        std::cout << "  [Compress] Compressing: " << img.toString() << std::endl;
        std::this_thread::sleep_for(40ms);

        img.format = "JPEG";
        return img;
    });

    pipeline.start();

    std::vector<std::string> images = {"photo1.raw", "photo2.raw", "photo3.raw"};

    std::cout << "Submitting " << images.size() << " images for processing..." << std::endl;

    for (const auto& img : images) {
        pipeline.submit(img);
    }

    std::cout << "\nReceiving processed images..." << std::endl;
    for (size_t i = 0; i < images.size(); ++i) {
        auto result = pipeline.receive();
        if (result.isOk()) {
            std::cout << "  Completed: " << result.value().toString() << std::endl;
        }
    }

    pipeline.stop();
}

// ============================================================================
// Example 3: Log Processing Pipeline
// ============================================================================

struct LogEntry {
    std::string timestamp;
    std::string level;
    std::string message;
    bool is_error{false};

    std::string toString() const { return "[" + timestamp + "] " + level + ": " + message; }
};

void exampleLogProcessing()
{
    std::cout << "\n=== Example 3: Log Processing Pipeline ===" << std::endl;

    Pipeline<std::string, LogEntry> pipeline;

    // Stage 1: Parse log line
    pipeline.addStage<std::string, LogEntry>(
        [](const std::string& line) {
            LogEntry entry;

            // Simple parsing (in reality, use regex or parser)
            if (line.find("ERROR") != std::string::npos) {
                entry.level = "ERROR";
                entry.is_error = true;
            } else if (line.find("WARN") != std::string::npos) {
                entry.level = "WARN";
            } else {
                entry.level = "INFO";
            }

            entry.timestamp = "2025-11-17T10:30:00";
            entry.message = line;

            return entry;
        },
        Pipeline<std::string, LogEntry>::StageConfig{2, 32});

    // Stage 2: Filter (only errors and warnings)
    pipeline.addStage<LogEntry, LogEntry>([](LogEntry entry) {
        // In a real pipeline, you might skip non-error entries
        // For demo, we process all
        if (entry.is_error) {
            entry.message = "[ALERT] " + entry.message;
        }
        return entry;
    });

    // Stage 3: Format for output
    pipeline.addStage<LogEntry, LogEntry>([](LogEntry entry) {
        // Add formatting, escaping, etc.
        return entry;
    });

    pipeline.start();

    std::vector<std::string> logs = {"User login successful", "ERROR: Database connection failed",
                                     "WARN: High memory usage detected",
                                     "Request processed in 150ms",
                                     "ERROR: Authentication token expired"};

    std::cout << "Processing " << logs.size() << " log entries..." << std::endl;

    for (const auto& log : logs) {
        pipeline.submit(log);
    }

    std::cout << "\nProcessed logs:" << std::endl;
    for (size_t i = 0; i < logs.size(); ++i) {
        auto result = pipeline.receive();
        if (result.isOk()) {
            const auto& entry = result.value();
            std::cout << "  " << entry.toString() << std::endl;
        }
    }

    pipeline.stop();
}

// ============================================================================
// Example 4: CSV Data Processing
// ============================================================================

struct CSVRow {
    std::vector<std::string> fields;
};

struct DataRecord {
    int id;
    std::string name;
    double value;
};

void exampleCSVProcessing()
{
    std::cout << "\n=== Example 4: CSV Data Processing ===" << std::endl;

    Pipeline<std::string, DataRecord> pipeline;

    // Stage 1: Parse CSV line
    pipeline.addStage<std::string, CSVRow>([](const std::string& line) {
        CSVRow row;
        std::istringstream ss(line);
        std::string field;

        while (std::getline(ss, field, ',')) {
            row.fields.push_back(field);
        }

        return row;
    });

    // Stage 2: Validate and convert to struct
    pipeline.addStage<CSVRow, DataRecord>([](CSVRow row) {
        DataRecord record;

        if (row.fields.size() >= 3) {
            record.id = std::stoi(row.fields[0]);
            record.name = row.fields[1];
            record.value = std::stod(row.fields[2]);
        }

        return record;
    });

    // Stage 3: Transform data (e.g., apply business logic)
    pipeline.addStage<DataRecord, DataRecord>(
        [](DataRecord record) {
            // Apply 10% markup
            record.value *= 1.10;
            return record;
        },
        Pipeline<std::string, DataRecord>::StageConfig{2, 32});

    pipeline.start();

    std::vector<std::string> csv_lines = {"1,Product A,100.50", "2,Product B,250.75",
                                          "3,Product C,89.99", "4,Product D,450.00"};

    std::cout << "Processing " << csv_lines.size() << " CSV rows..." << std::endl;

    for (const auto& line : csv_lines) {
        pipeline.submit(line);
    }

    std::cout << "\nProcessed records:" << std::endl;
    for (size_t i = 0; i < csv_lines.size(); ++i) {
        auto result = pipeline.receive();
        if (result.isOk()) {
            const auto& rec = result.value();
            std::cout << "  ID: " << rec.id << ", Name: " << rec.name << ", Value: $" << rec.value
                      << std::endl;
        }
    }

    pipeline.stop();
}

// ============================================================================
// Example 5: Backpressure Demonstration
// ============================================================================

void exampleBackpressure()
{
    std::cout << "\n=== Example 5: Backpressure Demonstration ===" << std::endl;

    Pipeline<int, int> pipeline;

    std::atomic<int> stage1_count{0};
    std::atomic<int> stage2_count{0};

    // Fast producer stage
    pipeline.addStage<int, int>(
        [&](int x) {
            int count = stage1_count.fetch_add(1) + 1;
            std::cout << "  [Stage 1] Processed item " << x << " (total: " << count << ")"
                      << std::endl;
            std::this_thread::sleep_for(10ms);
            return x;
        },
        Pipeline<int, int>::StageConfig{1, 4});

    // Slow consumer stage
    pipeline.addStage<int, int>([&](int x) {
        std::this_thread::sleep_for(100ms);  // Simulate slow processing
        int count = stage2_count.fetch_add(1) + 1;
        std::cout << "  [Stage 2] Completed item " << x << " (total: " << count << ")" << std::endl;
        return x;
    });

    pipeline.start();

    std::cout << "Submitting 10 items quickly..." << std::endl;
    std::cout << "(Stage 1 buffer size: 4, Stage 2 is slow)" << std::endl;
    std::cout << "Backpressure will limit Stage 1 processing rate\n" << std::endl;

    for (int i = 1; i <= 10; ++i) {
        pipeline.submit(i);
    }

    std::cout << "\nWaiting for pipeline to drain..." << std::endl;

    // Receive all results
    for (int i = 0; i < 10; ++i) {
        pipeline.receive();
    }

    pipeline.stop();

    std::cout << "\nBackpressure prevented Stage 1 from running ahead too far." << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe Pipeline Pattern Examples" << std::endl;
    std::cout << "==========================================" << std::endl;

    try {
        exampleSimpleTransformation();
        std::this_thread::sleep_for(200ms);

        exampleImageProcessing();
        std::this_thread::sleep_for(200ms);

        exampleLogProcessing();
        std::this_thread::sleep_for(200ms);

        exampleCSVProcessing();
        std::this_thread::sleep_for(200ms);

        exampleBackpressure();

        std::cout << "\n===========================================\n";
        std::cout << "All examples completed successfully!" << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
