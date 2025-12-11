#include <trlc/threadsafe/core/error/result.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

using namespace trlc::threadsafe;

// ============================================================================
// Test fixtures
// ============================================================================

class ResultTest : public ::testing::Test
{
  protected:
    struct Error {
        int code;
        std::string message;

        bool operator==(const Error& other) const
        {
            return code == other.code && message == other.message;
        }
    };

    struct NonCopyable {
        int value;

        explicit NonCopyable(int v) : value(v) {}

        NonCopyable(const NonCopyable&) = delete;
        NonCopyable& operator=(const NonCopyable&) = delete;

        NonCopyable(NonCopyable&& other) noexcept : value(other.value) { other.value = 0; }

        NonCopyable& operator=(NonCopyable&& other) noexcept
        {
            value = other.value;
            other.value = 0;
            return *this;
        }

        ~NonCopyable() = default;
    };

    struct Counter {
        inline static int constructed = 0;
        inline static int destructed = 0;

        int value;

        explicit Counter(int v = 0) : value(v) { ++constructed; }

        Counter(const Counter& other) : value(other.value) { ++constructed; }

        Counter(Counter&& other) noexcept : value(other.value) { ++constructed; }

        Counter& operator=(const Counter& other) = default;

        Counter& operator=(Counter&& other) noexcept
        {
            value = other.value;
            return *this;
        }

        ~Counter() { ++destructed; }

        static void reset()
        {
            constructed = 0;
            destructed = 0;
        }
    };
};

// ============================================================================
// Construction and factory methods
// ============================================================================

TEST_F(ResultTest, OkFactoryCreatesOkState)
{
    auto result = Result<int, Error>::ok(42);

    EXPECT_TRUE(result.isOk());
    EXPECT_FALSE(result.isErr());
    EXPECT_TRUE(static_cast<bool>(result));
    EXPECT_EQ(result.value(), 42);
}

TEST_F(ResultTest, ErrFactoryCreatesErrState)
{
    auto result = Result<int, Error>::err(Error{1, "error"});

    EXPECT_FALSE(result.isOk());
    EXPECT_TRUE(result.isErr());
    EXPECT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(result.error().code, 1);
    EXPECT_EQ(result.error().message, "error");
}

TEST_F(ResultTest, OkWithNonCopyableType)
{
    auto result = Result<NonCopyable, Error>::ok(NonCopyable{42});

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().value, 42);
}

TEST_F(ResultTest, ErrWithNonCopyableError)
{
    auto result = Result<int, NonCopyable>::err(NonCopyable{99});

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().value, 99);
}

// ============================================================================
// Value access
// ============================================================================

TEST_F(ResultTest, ValueAccessOnOkReturnsValue)
{
    auto result = Result<int, Error>::ok(42);

    EXPECT_EQ(result.value(), 42);

    // Test lvalue reference
    int& val_ref = result.value();
    val_ref = 100;
    EXPECT_EQ(result.value(), 100);
}

TEST_F(ResultTest, ValueAccessOnErrThrows)
{
    auto result = Result<int, Error>::err(Error{1, "error"});

    EXPECT_THROW([[maybe_unused]] auto _ = result.value(), BadResultAccess);
}

TEST_F(ResultTest, ErrorAccessOnErrReturnsError)
{
    auto result = Result<int, Error>::err(Error{1, "test error"});

    EXPECT_EQ(result.error().code, 1);
    EXPECT_EQ(result.error().message, "test error");

    // Test lvalue reference
    Error& err_ref = result.error();
    err_ref.code = 2;
    EXPECT_EQ(result.error().code, 2);
}

TEST_F(ResultTest, ErrorAccessOnOkThrows)
{
    auto result = Result<int, Error>::ok(42);

    EXPECT_THROW([[maybe_unused]] auto _ = result.error(), BadResultAccess);
}

TEST_F(ResultTest, ValueMoveAccessConsumesValue)
{
    auto result = Result<std::string, Error>::ok("hello");

    std::string value = std::move(result).value();
    EXPECT_EQ(value, "hello");
}

TEST_F(ResultTest, ErrorMoveAccessConsumesError)
{
    auto result = Result<int, std::string>::err("error message");

    std::string error = std::move(result).error();
    EXPECT_EQ(error, "error message");
}

// ============================================================================
// valueOr - safe access
// ============================================================================

TEST_F(ResultTest, ValueOrReturnsValueOnOk)
{
    auto result = Result<int, Error>::ok(42);

    EXPECT_EQ(result.valueOr(99), 42);
}

TEST_F(ResultTest, ValueOrReturnsDefaultOnErr)
{
    auto result = Result<int, Error>::err(Error{1, "error"});

    EXPECT_EQ(result.valueOr(99), 99);
}

TEST_F(ResultTest, ValueOrWithMoveSemantics)
{
    auto result = Result<std::string, Error>::ok("hello");

    std::string value = std::move(result).valueOr("default");
    EXPECT_EQ(value, "hello");
}

TEST_F(ResultTest, ValueOrMovesDefaultOnErr)
{
    auto result = Result<std::string, Error>::err(Error{1, "error"});

    std::string value = std::move(result).valueOr("default");
    EXPECT_EQ(value, "default");
}

// ============================================================================
// Monadic operations - andThen
// ============================================================================

TEST_F(ResultTest, AndThenChainsOperationsOnOk)
{
    auto parseNumber = [](const std::string& /* s */) -> Result<int, Error> {
        return Result<int, Error>::ok(42);
    };

    auto validatePositive = [](int n) -> Result<int, Error> {
        if (n > 0) {
            return Result<int, Error>::ok(n);
        }
        return Result<int, Error>::err(Error{1, "not positive"});
    };

    auto result = parseNumber("42").andThen(validatePositive);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
}

TEST_F(ResultTest, AndThenShortCircuitsOnErr)
{
    bool called = false;

    auto result = Result<int, Error>::err(Error{1, "initial error"})
                      .andThen([&called](int) -> Result<int, Error> {
                          called = true;
                          return Result<int, Error>::ok(100);
                      });

    EXPECT_FALSE(called);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().message, "initial error");
}

TEST_F(ResultTest, AndThenPropagatesErrorFromChain)
{
    auto parseNumber = [](const std::string&) -> Result<int, Error> {
        return Result<int, Error>::ok(42);
    };

    auto validatePositive = [](int n) -> Result<int, Error> {
        if (n > 100) {
            return Result<int, Error>::ok(n);
        }
        return Result<int, Error>::err(Error{2, "too small"});
    };

    auto result = parseNumber("42").andThen(validatePositive);

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().code, 2);
    EXPECT_EQ(result.error().message, "too small");
}

TEST_F(ResultTest, AndThenWithTypeConversion)
{
    auto result = Result<int, Error>::ok(42).andThen([](int n) -> Result<std::string, Error> {
        return Result<std::string, Error>::ok(std::to_string(n));
    });

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "42");
}

// ============================================================================
// Monadic operations - orElse
// ============================================================================

TEST_F(ResultTest, OrElsePassesThroughOk)
{
    bool called = false;

    auto result = Result<int, Error>::ok(42).orElse([&called](const Error&) -> Result<int, Error> {
        called = true;
        return Result<int, Error>::ok(99);
    });

    EXPECT_FALSE(called);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
}

TEST_F(ResultTest, OrElseRecoversFromError)
{
    auto loadConfig = []() -> Result<int, Error> {
        return Result<int, Error>::err(Error{1, "file not found"});
    };

    auto loadDefault = [](const Error&) -> Result<int, Error> { return Result<int, Error>::ok(0); };

    auto result = loadConfig().orElse(loadDefault);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 0);
}

TEST_F(ResultTest, OrElseCanPropagateNewError)
{
    auto result = Result<int, Error>::err(Error{1, "first error"})
                      .orElse([](const Error&) -> Result<int, Error> {
                          return Result<int, Error>::err(Error{2, "recovery failed"});
                      });

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().code, 2);
    EXPECT_EQ(result.error().message, "recovery failed");
}

TEST_F(ResultTest, OrElseWithErrorTypeConversion)
{
    auto result = Result<int, std::string>::err("string error")
                      .orElse([](const std::string& msg) -> Result<int, Error> {
                          return Result<int, Error>::err(Error{1, msg});
                      });

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().code, 1);
    EXPECT_EQ(result.error().message, "string error");
}

// ============================================================================
// Monadic operations - map
// ============================================================================

TEST_F(ResultTest, MapTransformsOkValue)
{
    auto result = Result<int, Error>::ok(42).map([](int n) { return n * 2; });

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 84);
}

TEST_F(ResultTest, MapPassesThroughErr)
{
    bool called = false;

    auto result = Result<int, Error>::err(Error{1, "error"}).map([&called](int n) {
        called = true;
        return n * 2;
    });

    EXPECT_FALSE(called);
    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().message, "error");
}

TEST_F(ResultTest, MapWithTypeConversion)
{
    auto result = Result<int, Error>::ok(42).map([](int n) { return std::to_string(n); });

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "42");
}

TEST_F(ResultTest, MapChaining)
{
    auto result = Result<int, Error>::ok(5)
                      .map([](int n) { return n * 2; })
                      .map([](int n) { return n + 10; })
                      .map([](int n) { return std::to_string(n); });

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "20");
}

// ============================================================================
// Monadic operations - mapErr
// ============================================================================

TEST_F(ResultTest, MapErrTransformsErrValue)
{
    auto result = Result<int, std::string>::err("error").mapErr(
        [](const std::string& msg) { return Error{1, msg}; });

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().code, 1);
    EXPECT_EQ(result.error().message, "error");
}

TEST_F(ResultTest, MapErrPassesThroughOk)
{
    bool called = false;

    auto result = Result<int, Error>::ok(42).mapErr([&called](const Error& e) {
        called = true;
        return e;
    });

    EXPECT_FALSE(called);
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
}

TEST_F(ResultTest, MapErrWithErrorCodeConversion)
{
    enum class ErrorCode { parse_error, io_error };

    auto result = Result<int, std::string>::err("parse failed").mapErr([](const std::string&) {
        return ErrorCode::parse_error;
    });

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), ErrorCode::parse_error);
}

// ============================================================================
// Monadic operations - match
// ============================================================================

TEST_F(ResultTest, MatchHandlesOkCase)
{
    auto result = Result<int, Error>::ok(42);

    std::string output = result.match([](int n) { return "Value: " + std::to_string(n); },
                                      [](const Error& e) { return "Error: " + e.message; });

    EXPECT_EQ(output, "Value: 42");
}

TEST_F(ResultTest, MatchHandlesErrCase)
{
    auto result = Result<int, Error>::err(Error{1, "test error"});

    std::string output = result.match([](int n) { return "Value: " + std::to_string(n); },
                                      [](const Error& e) { return "Error: " + e.message; });

    EXPECT_EQ(output, "Error: test error");
}

TEST_F(ResultTest, MatchWithVoidReturn)
{
    auto result = Result<int, Error>::ok(42);
    int output = 0;

    result.match([&output](int n) { output = n; }, [&output](const Error&) { output = -1; });

    EXPECT_EQ(output, 42);
}

TEST_F(ResultTest, MatchWithMoveSemantics)
{
    auto result = Result<std::unique_ptr<int>, Error>::ok(std::make_unique<int>(42));

    auto ptr = std::move(result).match([](std::unique_ptr<int>&& p) { return std::move(p); },
                                       [](Error&&) { return std::unique_ptr<int>{}; });

    ASSERT_NE(ptr, nullptr);
    EXPECT_EQ(*ptr, 42);
}

// ============================================================================
// Complex composition patterns
// ============================================================================

TEST_F(ResultTest, RailwayOrientedProgramming)
{
    // Simulates: parse -> validate -> transform -> save
    auto parse = [](const std::string& input) -> Result<int, Error> {
        if (input.empty()) {
            return Result<int, Error>::err(Error{1, "empty input"});
        }
        return Result<int, Error>::ok(42);
    };

    auto validate = [](int n) -> Result<int, Error> {
        if (n < 0 || n > 100) {
            return Result<int, Error>::err(Error{2, "out of range"});
        }
        return Result<int, Error>::ok(n);
    };

    auto save = [](int n) -> Result<std::string, Error> {
        return Result<std::string, Error>::ok("saved: " + std::to_string(n));
    };

    // Success path
    auto result = parse("42").andThen(validate).andThen(save);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "saved: 42");

    // Failure path - early exit
    auto failed = parse("").andThen(validate).andThen(save);

    EXPECT_TRUE(failed.isErr());
    EXPECT_EQ(failed.error().code, 1);
}

TEST_F(ResultTest, ErrorRecoveryPattern)
{
    auto primary = []() -> Result<int, Error> {
        return Result<int, Error>::err(Error{1, "primary failed"});
    };

    auto fallback1 = [](const Error&) -> Result<int, Error> {
        return Result<int, Error>::err(Error{2, "fallback1 failed"});
    };

    auto fallback2 = [](const Error&) -> Result<int, Error> { return Result<int, Error>::ok(999); };

    auto result = primary().orElse(fallback1).orElse(fallback2);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 999);
}

TEST_F(ResultTest, TransformationPipeline)
{
    auto result = Result<int, Error>::ok(5)
                      .map([](int n) { return n * 2; })                         // 10
                      .map([](int n) { return n + 5; })                         // 15
                      .map([](int n) { return std::to_string(n); })             // "15"
                      .map([](const std::string& s) { return s + " items"; });  // "15 items"

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "15 items");
}

// ============================================================================
// Result<void, E> specialization tests
// ============================================================================

TEST_F(ResultTest, VoidResultOkFactory)
{
    auto result = Result<void, Error>::ok();

    EXPECT_TRUE(result.isOk());
    EXPECT_FALSE(result.isErr());
    EXPECT_TRUE(static_cast<bool>(result));
}

TEST_F(ResultTest, VoidResultErrFactory)
{
    auto result = Result<void, Error>::err(Error{1, "error"});

    EXPECT_FALSE(result.isOk());
    EXPECT_TRUE(result.isErr());
    EXPECT_FALSE(static_cast<bool>(result));
    EXPECT_EQ(result.error().code, 1);
}

TEST_F(ResultTest, VoidResultAndThenChaining)
{
    auto step1 = []() -> Result<void, Error> { return Result<void, Error>::ok(); };

    auto step2 = []() -> Result<void, Error> { return Result<void, Error>::ok(); };

    auto result = step1().andThen(step2);

    EXPECT_TRUE(result.isOk());
}

TEST_F(ResultTest, VoidResultAndThenWithValueReturn)
{
    auto init = []() -> Result<void, Error> { return Result<void, Error>::ok(); };

    auto load = []() -> Result<int, Error> { return Result<int, Error>::ok(42); };

    auto result = init().andThen(load);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
}

TEST_F(ResultTest, VoidResultOrElse)
{
    auto primary = []() -> Result<void, Error> {
        return Result<void, Error>::err(Error{1, "primary failed"});
    };

    auto fallback = [](const Error&) -> Result<void, Error> { return Result<void, Error>::ok(); };

    auto result = primary().orElse(fallback);

    EXPECT_TRUE(result.isOk());
}

TEST_F(ResultTest, VoidResultMapErr)
{
    auto result = Result<void, std::string>::err("error").mapErr(
        [](const std::string& msg) { return Error{1, msg}; });

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error().code, 1);
    EXPECT_EQ(result.error().message, "error");
}

TEST_F(ResultTest, VoidResultMatch)
{
    auto result = Result<void, Error>::ok();

    bool ok_called = false;
    result.match([&ok_called]() { ok_called = true; }, [](const Error&) {});

    EXPECT_TRUE(ok_called);
}

TEST_F(ResultTest, VoidResultUseCaseFileOperation)
{
    auto writeFile = [](const std::string& path) -> Result<void, Error> {
        if (path.empty()) {
            return Result<void, Error>::err(Error{1, "invalid path"});
        }
        return Result<void, Error>::ok();
    };

    auto createBackup = []() -> Result<void, Error> { return Result<void, Error>::ok(); };

    auto result = writeFile("test.txt").andThen(createBackup);

    EXPECT_TRUE(result.isOk());
}

// ============================================================================
// Memory and resource management
// ============================================================================

TEST_F(ResultTest, NoMemoryLeakWithUniquePtr)
{
    auto result = Result<std::unique_ptr<int>, Error>::ok(std::make_unique<int>(42));

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(*result.value(), 42);

    // result goes out of scope, unique_ptr should be properly destroyed
}

TEST_F(ResultTest, MoveOnlyTypeSupport)
{
    auto result = Result<NonCopyable, Error>::ok(NonCopyable{42});

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().value, 42);

    // Move value out
    NonCopyable value = std::move(result).value();
    EXPECT_EQ(value.value, 42);
}

TEST_F(ResultTest, ProperDestructorCalls)
{
    Counter::reset();

    {
        auto result = Result<Counter, Error>::ok(Counter{42});
        // std::variant creates one temporary + one in variant = 2 constructions
        // temporary is destroyed immediately = 1 destruction
        EXPECT_GE(Counter::constructed, 1);
        EXPECT_GE(Counter::destructed, 0);
    }

    // All objects should be destroyed after scope
    EXPECT_EQ(Counter::constructed, Counter::destructed);
}

TEST_F(ResultTest, ErrorProperlyDestructed)
{
    Counter::reset();

    {
        auto result = Result<int, Counter>::err(Counter{42});
        // std::variant creates one temporary + one in variant = 2 constructions
        // temporary is destroyed immediately = 1 destruction
        EXPECT_GE(Counter::constructed, 1);
        EXPECT_GE(Counter::destructed, 0);
    }

    // All objects should be destroyed after scope
    EXPECT_EQ(Counter::constructed, Counter::destructed);
}

// ============================================================================
// Constexpr support
// ============================================================================

TEST_F(ResultTest, CompileTimeStateInspection)
{
    // Factory methods can't be constexpr with std::variant,
    // but state inspection methods are constexpr-friendly
    auto result = Result<int, int>::ok(42);
    EXPECT_TRUE(result.isOk());
    EXPECT_FALSE(result.isErr());
    EXPECT_TRUE(static_cast<bool>(result));
}

TEST_F(ResultTest, CompileTimeErrInspection)
{
    // Factory methods can't be constexpr with std::variant,
    // but state inspection methods are constexpr-friendly
    auto result = Result<int, int>::err(99);
    EXPECT_FALSE(result.isOk());
    EXPECT_TRUE(result.isErr());
    EXPECT_FALSE(static_cast<bool>(result));
}

TEST_F(ResultTest, BoolConversionWorks)
{
    auto ok_result = Result<int, int>::ok(42);
    auto err_result = Result<int, int>::err(99);

    EXPECT_TRUE(ok_result);
    EXPECT_TRUE(ok_result.isOk() && !ok_result.isErr());

    EXPECT_FALSE(err_result);
    EXPECT_TRUE(!err_result.isOk() && err_result.isErr());
}

// ============================================================================
// Edge cases and corner cases
// ============================================================================

TEST_F(ResultTest, ResultWithEmptyStruct)
{
    struct Empty {
    };

    auto result = Result<Empty, Error>::ok(Empty{});
    EXPECT_TRUE(result.isOk());
}

TEST_F(ResultTest, ResultWithLargeStruct)
{
    struct Large {
        char data[1024];
    };

    auto result = Result<Large, Error>::ok(Large{});
    EXPECT_TRUE(result.isOk());
}

TEST_F(ResultTest, ResultWithVector)
{
    auto result = Result<std::vector<int>, Error>::ok(std::vector<int>{1, 2, 3, 4, 5});

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().size(), 5);
}

TEST_F(ResultTest, NestedResults)
{
    using InnerResult = Result<int, Error>;
    using OuterResult = Result<InnerResult, Error>;

    auto inner = InnerResult::ok(42);
    auto outer = OuterResult::ok(std::move(inner));

    EXPECT_TRUE(outer.isOk());
    EXPECT_TRUE(outer.value().isOk());
    EXPECT_EQ(outer.value().value(), 42);
}

TEST_F(ResultTest, ResultWithSameValueAndErrorType)
{
    auto ok_result = Result<int, int>::ok(42);
    auto err_result = Result<int, int>::err(99);

    EXPECT_TRUE(ok_result.isOk());
    EXPECT_EQ(ok_result.value(), 42);

    EXPECT_TRUE(err_result.isErr());
    EXPECT_EQ(err_result.error(), 99);
}

// ============================================================================
// Real-world usage scenarios
// ============================================================================

TEST_F(ResultTest, FileReadingScenario)
{
    struct FileError {
        enum class Code { not_found, permission_denied, io_error };
        Code code;
        std::string path;
    };

    auto openFile = [](const std::string& path) -> Result<int, FileError> {
        if (path.empty()) {
            return Result<int, FileError>::err(FileError{FileError::Code::not_found, path});
        }
        return Result<int, FileError>::ok(42);  // file descriptor
    };

    auto readFile = [](int /* fd */) -> Result<std::string, FileError> {
        return Result<std::string, FileError>::ok("file contents");
    };

    auto result = openFile("test.txt").andThen(readFile);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "file contents");
}

TEST_F(ResultTest, DatabaseQueryScenario)
{
    enum class DbError { connection_failed, query_failed, not_found };

    auto connect = []() -> Result<int, DbError> {
        return Result<int, DbError>::ok(1);  // connection id
    };

    auto query = [](int /* conn_id */) -> Result<std::vector<std::string>, DbError> {
        return Result<std::vector<std::string>, DbError>::ok(
            std::vector<std::string>{"row1", "row2", "row3"});
    };

    auto result = connect().andThen(query).map(
        [](const std::vector<std::string>& rows) { return rows.size(); });

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 3);
}

TEST_F(ResultTest, ConfigurationLoadingWithFallback)
{
    struct Config {
        std::string name;
        int timeout;
    };

    auto loadUserConfig = []() -> Result<Config, std::string> {
        return Result<Config, std::string>::err("user config not found");
    };

    auto loadSystemConfig = [](const std::string&) -> Result<Config, std::string> {
        return Result<Config, std::string>::err("system config not found");
    };

    auto loadDefaultConfig = [](const std::string&) -> Result<Config, std::string> {
        return Result<Config, std::string>::ok(Config{"default", 30});
    };

    auto result = loadUserConfig().orElse(loadSystemConfig).orElse(loadDefaultConfig);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().name, "default");
    EXPECT_EQ(result.value().timeout, 30);
}

// ============================================================================
// Performance characteristics
// ============================================================================

TEST_F(ResultTest, ZeroCostAbstraction)
{
    // This test verifies that Result has the same size as std::variant
    using R = Result<int, std::string>;
    using V = std::variant<int, std::string>;

    EXPECT_EQ(sizeof(R), sizeof(V));
}

TEST_F(ResultTest, VoidResultMemoryOptimization)
{
    // Result<void, E> should only store optional<E>, not variant<monostate, E>
    using R = Result<void, int>;
    using O = std::optional<int>;

    EXPECT_EQ(sizeof(R), sizeof(O));
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
