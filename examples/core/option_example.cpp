/**
 * @file option_example.cpp
 * @brief Option<T> - Optional values with monadic operations
 *
 * Key Features:
 * - Explicit presence/absence with some()/none()
 * - Transform with map(), chain with andThen()
 * - Filter values, provide fallbacks with orElse()
 * - Pattern matching with match()
 * - std::optional interoperability
 */

#include <trlc/threadsafe/core/error/option.hpp>

#include <iostream>
#include <string>
#include <vector>

using namespace trlc::threadsafe::core;

// Example: Find value in vector
Option<int> findValue(const std::vector<int>& vec, int target)
{
    for (const auto& val : vec) {
        if (val == target) {
            return Option<int>::some(val);
        }
    }
    return Option<int>::none();
}

int main()
{
    std::cout << "Option<T> Usage Examples\n";
    std::cout << "========================\n\n";

    // 1. Basic construction and state
    std::cout << "1. Construction:\n";
    auto some_value = Option<int>::some(42);
    auto no_value = Option<int>::none();

    std::cout << "   some_value.isSome(): " << (some_value.isSome() ? "true" : "false") << "\n";
    std::cout << "   no_value.isNone(): " << (no_value.isNone() ? "true" : "false") << "\n\n";

    // 2. Safe value access
    std::cout << "2. Safe access with valueOr():\n";
    std::cout << "   some_value.valueOr(0) = " << some_value.valueOr(0) << "\n";
    std::cout << "   no_value.valueOr(0) = " << no_value.valueOr(0) << "\n\n";

    // 3. Transform values with map()
    std::cout << "3. Transform with map():\n";
    auto doubled = Option<int>::some(21).map([](int x) { return x * 2; }).map([](int x) {
        return std::to_string(x);
    });

    std::cout << "   Result: " << doubled.valueOr("none") << "\n\n";

    // 4. Chain operations with andThen()
    std::cout << "4. Chain with andThen():\n";

    auto safeDivide = [](int a, int b) -> Option<int> {
        return b != 0 ? Option<int>::some(a / b) : Option<int>::none();
    };

    auto r1 = safeDivide(10, 2).andThen(
        [](int x) { return x > 0 ? Option<int>::some(x * 10) : Option<int>::none(); });

    std::cout << "   safeDivide(10, 2) -> " << r1.valueOr(-1) << "\n";

    auto r2 = safeDivide(10, 0).andThen([](int x) { return Option<int>::some(x * 10); });

    std::cout << "   safeDivide(10, 0) -> " << (r2.isNone() ? "None" : "Some") << "\n\n";

    // 5. Filter values
    std::cout << "5. Filter values:\n";
    std::vector<int> numbers = {5, 15, 25, 35};

    for (int n : numbers) {
        auto filtered = Option<int>::some(n).filter([](int x) { return x > 20; });
        std::cout << "   " << n << " > 20: " << (filtered.isSome() ? "pass" : "filtered out")
                  << "\n";
    }

    // 6. Fallback with orElse()
    std::cout << "\n6. Fallback with orElse():\n";
    auto primary = Option<std::string>::none();
    auto fallback = primary.orElse([]() { return Option<std::string>::some("default"); });

    std::cout << "   Result: " << fallback.value() << "\n\n";

    // 7. Pattern matching
    std::cout << "7. Pattern matching:\n";

    auto search = [](const std::vector<int>& vec, int target) { return findValue(vec, target); };

    std::vector<int> data = {10, 20, 30, 40};

    search(data, 30).match([](int v) { std::cout << "   Found: " << v << "\n"; },
                           []() { std::cout << "   Not found\n"; });

    search(data, 99).match([](int v) { std::cout << "   Found: " << v << "\n"; },
                           []() { std::cout << "   Not found\n"; });

    // 8. std::optional interop
    std::cout << "\n8. std::optional conversion:\n";
    std::optional<int> std_opt = 100;
    auto from_std = Option<int>::fromOptional(std_opt);
    std::cout << "   From std::optional: " << (from_std.isSome() ? "Some" : "None") << "\n";

    auto to_std = Option<int>::some(200).toOptional();
    std::cout << "   To std::optional: " << (to_std.has_value() ? "has_value" : "empty") << "\n";

    std::cout << "\n✓ Option<T> provides null-safe optional value handling!\n";

    return 0;
}
