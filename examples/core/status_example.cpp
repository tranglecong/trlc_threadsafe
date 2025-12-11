/**
 * @file status_example.cpp
 * @brief Status - gRPC-style status codes for consistent error reporting
 *
 * Key Features:
 * - Standard status codes (OK, INVALID_ARGUMENT, NOT_FOUND, etc.)
 * - Named factory methods for ergonomic error creation
 * - Works seamlessly with Result<T, Status>
 * - String conversion with toString()
 */

#include <trlc/threadsafe/core/error/result.hpp>
#include <trlc/threadsafe/core/error/status.hpp>

#include <iostream>
#include <string>

using namespace trlc::threadsafe;

// Example: Input validation
Status validateInput(int value)
{
    if (value < 0) {
        return Status::invalidArgument("Value must be non-negative");
    }
    if (value > 100) {
        return Status::outOfRange("Value exceeds maximum (100)");
    }
    return Status::ok();
}

int main()
{
    std::cout << "Status Usage Examples\n";
    std::cout << "=====================\n\n";

    // 1. Common status codes
    std::cout << "1. Common status codes:\n";
    std::cout << "   " << Status::ok().toString() << "\n";
    std::cout << "   " << Status::invalidArgument("Bad input").toString() << "\n";
    std::cout << "   " << Status::notFound("Resource not found").toString() << "\n";
    std::cout << "   " << Status::resourceExhausted("Queue full").toString() << "\n";
    std::cout << "   " << Status::unavailable("Service down").toString() << "\n\n";

    // 2. Using Status as return value
    std::cout << "2. Function return values:\n";
    auto s1 = validateInput(50);
    std::cout << "   validateInput(50): " << (s1.isOk() ? "✓ OK" : "✗ " + s1.toString()) << "\n";

    auto s2 = validateInput(-5);
    std::cout << "   validateInput(-5): " << (s2.isOk() ? "✓ OK" : "✗ " + s2.toString()) << "\n";

    auto s3 = validateInput(150);
    std::cout << "   validateInput(150): " << (s3.isOk() ? "✓ OK" : "✗ " + s3.toString()) << "\n\n";

    // 3. Status comparison
    std::cout << "3. Status code comparison:\n";
    if (s2 == StatusCode::invalid_argument) {
        std::cout << "   Status is INVALID_ARGUMENT\n";
    }
    if (s3 == StatusCode::out_of_range) {
        std::cout << "   Status is OUT_OF_RANGE\n\n";
    }

    // 4. Using with Result<T, Status>
    std::cout << "4. Integration with Result<T, Status>:\n";

    auto divide = [](int a, int b) -> Result<int, Status> {
        if (b == 0) {
            return Result<int, Status>::err(Status::invalidArgument("Division by zero"));
        }
        return Result<int, Status>::ok(a / b);
    };

    auto r1 = divide(10, 2);
    std::cout << "   divide(10, 2): ";
    r1.match([](int v) { std::cout << "Result = " << v << "\n"; },
             [](const Status& s) { std::cout << s.toString() << "\n"; });

    auto r2 = divide(10, 0);
    std::cout << "   divide(10, 0): ";
    r2.match([](int v) { std::cout << "Result = " << v << "\n"; },
             [](const Status& s) { std::cout << s.toString() << "\n"; });

    std::cout << "\n✓ Status provides standard error codes across your application!\n";

    return 0;
}
