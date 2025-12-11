/**
 * @file result_railway.cpp
 * @brief Railway-oriented programming with Result<T, E>
 * 
 * Demonstrates error handling pipeline using monadic operations:
 * - andThen() for chaining operations that may fail
 * - map() for transforming success values
 * - orElse() for error recovery
 * - match() for pattern matching
 */

#include <trlc/threadsafe/core/error/result.hpp>
#include <iostream>
#include <string>

using trlc::threadsafe::Result;

// Error types
enum class Error {
    InvalidInput,
    OutOfRange,
    ParseError,
    NetworkError
};

const char* errorToString(Error e) {
    switch (e) {
        case Error::InvalidInput: return "Invalid input";
        case Error::OutOfRange: return "Out of range";
        case Error::ParseError: return "Parse error";
        case Error::NetworkError: return "Network error";
    }
    return "Unknown";
}

// Simple validation functions
Result<int, Error> parseInput(const std::string& input) {
    if (input.empty()) {
        return Result<int, Error>::err(Error::InvalidInput);
    }
    try {
        return Result<int, Error>::ok(std::stoi(input));
    } catch (...) {
        return Result<int, Error>::err(Error::ParseError);
    }
}

Result<int, Error> validateRange(int value) {
    if (value < 1 || value > 100) {
        return Result<int, Error>::err(Error::OutOfRange);
    }
    return Result<int, Error>::ok(value);
}

Result<int, Error> fetchFromCache(int /*id*/) {
    // Simulate cache miss
    return Result<int, Error>::err(Error::NetworkError);
}

Result<int, Error> fetchFromDatabase(Error) {
    // Fallback: load from database
    return Result<int, Error>::ok(42);
}

int main() {
    std::cout << "=== Result Railway-Oriented Programming ===\n\n";

    // Example 1: Success path - chain operations
    std::cout << "1. Success Path (chaining with andThen/map):\n";
    auto result1 = parseInput("50")
        .andThen(validateRange)
        .map([](int x) { return x * 2; });
    
    if (result1.isOk()) {
        std::cout << "   Result: " << result1.value() << "\n\n";
    }

    // Example 2: Error path - validation fails
    std::cout << "2. Error Path (validation fails):\n";
    auto result2 = parseInput("150")
        .andThen(validateRange)
        .map([](int x) { return x * 2; });
    
    if (result2.isErr()) {
        std::cout << "   Error: " << errorToString(result2.error()) << "\n\n";
    }

    // Example 3: Error recovery with orElse
    std::cout << "3. Error Recovery (orElse fallback):\n";
    auto result3 = fetchFromCache(123)
        .orElse(fetchFromDatabase);  // Try database on cache miss
    
    if (result3.isOk()) {
        std::cout << "   Recovered value: " << result3.value() << "\n\n";
    }

    // Example 4: Pattern matching with match()
    std::cout << "4. Pattern Matching (match):\n";
    auto processResult = [](const std::string& input) {
        return parseInput(input)
            .andThen(validateRange)
            .match(
                [](int value) { 
                    return "Success: value = " + std::to_string(value);
                },
                [](Error e) { 
                    return "Failed: " + std::string(errorToString(e));
                }
            );
    };
    
    std::cout << "   Input '25': " << processResult("25") << "\n";
    std::cout << "   Input '200': " << processResult("200") << "\n";
    std::cout << "   Input 'abc': " << processResult("abc") << "\n\n";

    // Example 5: Complex pipeline
    std::cout << "5. Complex Pipeline:\n";
    auto pipeline = [](const std::string& input) {
        return parseInput(input)
            .andThen(validateRange)
            .map([](int x) { return x * 2; })
            .andThen([](int x) -> Result<std::string, Error> {
                return Result<std::string, Error>::ok("Processed: " + std::to_string(x));
            });
    };
    
    auto result5 = pipeline("75");
    if (result5.isOk()) {
        std::cout << "   " << result5.value() << "\n";
    }

    std::cout << "\n=== Key Takeaways ===\n";
    std::cout << "- andThen(): Chain operations that return Result\n";
    std::cout << "- map(): Transform success values\n";
    std::cout << "- orElse(): Provide fallback on error\n";
    std::cout << "- match(): Pattern matching for exhaustive handling\n";
    std::cout << "- No exceptions: All errors explicit in type system\n";

    return 0;
}
