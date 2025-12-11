/**
 * @file result_example.cpp
 * @brief Result<T, E> - Type-safe error handling without exceptions
 *
 * Key Features:
 * - Railway-oriented programming with andThen() chaining
 * - Transform values with map(), errors with mapErr()
 * - Error recovery with orElse()
 * - Pattern matching with match()
 * - Result<void, E> for operations without return values
 */

#include <trlc/threadsafe/core/error/result.hpp>

#include <iostream>
#include <string>

using namespace trlc::threadsafe;

// Simple error type
struct Error {
    std::string msg;
};

// Example: Parse and validate integer
Result<int, Error> parseAndValidate(const std::string& input)
{
    if (input.empty()) {
        return Result<int, Error>::err(Error{"Empty input"});
    }

    try {
        int value = std::stoi(input);
        if (value < 1 || value > 100) {
            return Result<int, Error>::err(Error{"Out of range (1-100)"});
        }
        return Result<int, Error>::ok(value);
    } catch (...) {
        return Result<int, Error>::err(Error{"Invalid number"});
    }
}

int main()
{
    std::cout << "Result<T, E> Usage Examples\n";
    std::cout << "===========================\n\n";

    // 1. Basic usage: ok() and err()
    std::cout << "1. Basic construction:\n";
    auto success = Result<int, Error>::ok(42);
    auto failure = Result<int, Error>::err(Error{"Something went wrong"});

    std::cout << "   Success: " << (success.isOk() ? "OK" : "Error") << "\n";
    std::cout << "   Failure: " << (failure.isOk() ? "OK" : "Error") << "\n\n";

    // 2. Safe value access with valueOr()
    std::cout << "2. Safe access:\n";
    std::cout << "   success.valueOr(0) = " << success.valueOr(0) << "\n";
    std::cout << "   failure.valueOr(0) = " << failure.valueOr(0) << "\n\n";

    // 3. Railway-oriented programming: chain operations
    std::cout << "3. Railway-oriented programming (andThen):\n";

    auto pipeline = [](const std::string& input) {
        return parseAndValidate(input)
            .andThen([](int n) -> Result<int, Error> {
                // Additional validation
                if (n % 2 != 0) {
                    return Result<int, Error>::err(Error{"Must be even"});
                }
                return Result<int, Error>::ok(n);
            })
            .map([](int n) { return n * 2; });  // Transform on success
    };

    auto r1 = pipeline("42");
    std::cout << "   Input '42': ";
    r1.match([](int v) { std::cout << "Success = " << v << "\n"; },
             [](const Error& e) { std::cout << "Error: " << e.msg << "\n"; });

    auto r2 = pipeline("43");
    std::cout << "   Input '43': ";
    r2.match([](int v) { std::cout << "Success = " << v << "\n"; },
             [](const Error& e) { std::cout << "Error: " << e.msg << "\n"; });

    auto r3 = pipeline("abc");
    std::cout << "   Input 'abc': ";
    r3.match([](int v) { std::cout << "Success = " << v << "\n"; },
             [](const Error& e) { std::cout << "Error: " << e.msg << "\n"; });

    // 4. Error recovery with orElse()
    std::cout << "\n4. Error recovery (orElse):\n";
    auto recovered = parseAndValidate("invalid").orElse([](const Error&) {
        std::cout << "   Recovering from error...\n";
        return Result<int, Error>::ok(10);  // Fallback value
    });
    std::cout << "   Result: " << recovered.value() << "\n\n";

    // 5. Transform errors with mapErr()
    std::cout << "5. Transform errors (mapErr):\n";
    enum class ErrorCode { parse_error, validation_error };

    auto typed_error =
        parseAndValidate("xyz").mapErr([](const Error&) { return ErrorCode::parse_error; });

    typed_error.match([](int v) { std::cout << "   Value: " << v << "\n"; },
                      [](ErrorCode code) {
                          std::cout << "   Error code: "
                                    << (code == ErrorCode::parse_error ? "PARSE" : "VALIDATION")
                                    << "\n\n";
                      });

    // 6. Result<void, E> for operations without return value
    std::cout << "6. Result<void, E> for side effects:\n";

    auto writeConfig = [](int value) -> Result<void, Error> {
        if (value < 0) {
            return Result<void, Error>::err(Error{"Invalid config value"});
        }
        std::cout << "   Config written: " << value << "\n";
        return Result<void, Error>::ok();
    };

    parseAndValidate("50")
        .andThen([&writeConfig](int v) { return writeConfig(v); })
        .match([]() { std::cout << "   Operation completed successfully\n"; },
               [](const Error& e) { std::cout << "   Operation failed: " << e.msg << "\n"; });

    std::cout << "\n✓ Result<T, E> enables type-safe, composable error handling!\n";

    return 0;
}
