#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "trlc/threadsafe/core/error/option.hpp"

using namespace trlc::threadsafe::core;

// Test fixture
class OptionTest : public ::testing::Test
{
  protected:
    void SetUp() override {}

    void TearDown() override {}
};

// ============================================================================
// Construction Tests
// ============================================================================

TEST(OptionTest, DefaultConstructorCreatesNone)
{
    Option<int> opt;
    EXPECT_TRUE(opt.isNone());
    EXPECT_FALSE(opt.isSome());
    EXPECT_FALSE(static_cast<bool>(opt));
}

TEST(OptionTest, ValueConstructorCreatesSome)
{
    Option<int> opt(42);
    EXPECT_TRUE(opt.isSome());
    EXPECT_FALSE(opt.isNone());
    EXPECT_TRUE(static_cast<bool>(opt));
    EXPECT_EQ(opt.value(), 42);
}

TEST(OptionTest, SomeFactoryCreatesSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), 42);
}

TEST(OptionTest, NoneFactoryCreatesNone)
{
    auto opt = Option<int>::none();
    EXPECT_TRUE(opt.isNone());
    EXPECT_FALSE(opt.isSome());
}

TEST(OptionTest, SomeFactoryWithString)
{
    auto opt = Option<std::string>::some("hello");
    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), "hello");
}

// ============================================================================
// State Inspection Tests
// ============================================================================

TEST(OptionTest, IsSomeReturnsTrueForSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_TRUE(opt.isSome());
}

TEST(OptionTest, IsSomeReturnsFalseForNone)
{
    auto opt = Option<int>::none();
    EXPECT_FALSE(opt.isSome());
}

TEST(OptionTest, IsNoneReturnsTrueForNone)
{
    auto opt = Option<int>::none();
    EXPECT_TRUE(opt.isNone());
}

TEST(OptionTest, IsNoneReturnsFalseForSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_FALSE(opt.isNone());
}

TEST(OptionTest, BoolConversionTrueForSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_TRUE(static_cast<bool>(opt));

    if (opt) {
        SUCCEED();
    } else {
        FAIL() << "Option should be true";
    }
}

TEST(OptionTest, BoolConversionFalseForNone)
{
    auto opt = Option<int>::none();
    EXPECT_FALSE(static_cast<bool>(opt));

    if (!opt) {
        SUCCEED();
    } else {
        FAIL() << "Option should be false";
    }
}

// ============================================================================
// Value Access Tests
// ============================================================================

TEST(OptionTest, ValueAccessOnSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_EQ(opt.value(), 42);
}

TEST(OptionTest, ValueAccessThrowsOnNone)
{
    auto opt = Option<int>::none();
    EXPECT_THROW(opt.value(), std::runtime_error);
}

TEST(OptionTest, ValueAccessWithMutableReference)
{
    auto opt = Option<int>::some(42);
    opt.value() = 100;
    EXPECT_EQ(opt.value(), 100);
}

TEST(OptionTest, ValueAccessWithConstReference)
{
    const auto opt = Option<int>::some(42);
    EXPECT_EQ(opt.value(), 42);
}

TEST(OptionTest, ValueAccessWithRvalueReference)
{
    auto opt = Option<std::string>::some("hello");
    std::string moved = std::move(opt).value();
    EXPECT_EQ(moved, "hello");
}

TEST(OptionTest, ValueOrReturnsValueForSome)
{
    auto opt = Option<int>::some(42);
    EXPECT_EQ(opt.valueOr(0), 42);
}

TEST(OptionTest, ValueOrReturnsDefaultForNone)
{
    auto opt = Option<int>::none();
    EXPECT_EQ(opt.valueOr(0), 0);
}

TEST(OptionTest, ValueOrWithConstReference)
{
    const auto opt = Option<int>::some(42);
    EXPECT_EQ(opt.valueOr(0), 42);
}

TEST(OptionTest, ValueOrWithRvalue)
{
    auto opt = Option<std::string>::some("hello");
    std::string result = std::move(opt).valueOr("default");
    EXPECT_EQ(result, "hello");
}

// ============================================================================
// Monadic Operations - andThen Tests
// ============================================================================

TEST(OptionTest, AndThenOnSome)
{
    auto opt = Option<int>::some(5);
    auto result = opt.andThen([](int x) { return Option<int>::some(x * 2); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 10);
}

TEST(OptionTest, AndThenOnNone)
{
    auto opt = Option<int>::none();
    auto result = opt.andThen([](int x) { return Option<int>::some(x * 2); });

    EXPECT_TRUE(result.isNone());
}

TEST(OptionTest, AndThenReturnsNone)
{
    auto opt = Option<int>::some(5);
    auto result =
        opt.andThen([](int x) { return x > 10 ? Option<int>::some(x) : Option<int>::none(); });

    EXPECT_TRUE(result.isNone());
}

TEST(OptionTest, AndThenChaining)
{
    auto opt = Option<int>::some(5);
    auto result = opt.andThen([](int x) { return Option<int>::some(x * 2); }).andThen([](int x) {
        return Option<int>::some(x + 3);
    });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 13);  // (5 * 2) + 3
}

TEST(OptionTest, AndThenWithDifferentType)
{
    auto opt = Option<int>::some(42);
    auto result = opt.andThen([](int x) { return Option<std::string>::some(std::to_string(x)); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), "42");
}

// ============================================================================
// Monadic Operations - orElse Tests
// ============================================================================

TEST(OptionTest, OrElseOnSome)
{
    auto opt = Option<int>::some(42);
    auto result = opt.orElse([]() { return Option<int>::some(0); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 42);
}

TEST(OptionTest, OrElseOnNone)
{
    auto opt = Option<int>::none();
    auto result = opt.orElse([]() { return Option<int>::some(100); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 100);
}

TEST(OptionTest, OrElseChaining)
{
    auto opt = Option<int>::none();
    auto result = opt.orElse([]() { return Option<int>::none(); }).orElse([]() {
        return Option<int>::some(42);
    });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 42);
}

// ============================================================================
// Monadic Operations - map Tests
// ============================================================================

TEST(OptionTest, MapOnSome)
{
    auto opt = Option<int>::some(5);
    auto result = opt.map([](int x) { return x * 2; });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 10);
}

TEST(OptionTest, MapOnNone)
{
    auto opt = Option<int>::none();
    auto result = opt.map([](int x) { return x * 2; });

    EXPECT_TRUE(result.isNone());
}

TEST(OptionTest, MapChangesType)
{
    auto opt = Option<int>::some(42);
    auto result = opt.map([](int x) { return std::to_string(x); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), "42");
}

TEST(OptionTest, MapChaining)
{
    auto opt = Option<int>::some(5);
    auto result =
        opt.map([](int x) { return x * 2; }).map([](int x) { return x + 3; }).map([](int x) {
            return x * 10;
        });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 130);  // ((5 * 2) + 3) * 10
}

TEST(OptionTest, MapWithMutableReference)
{
    auto opt = Option<int>::some(5);
    auto result = opt.map([](int& x) {
        x = x * 2;
        return x;
    });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 10);
}

// ============================================================================
// Monadic Operations - filter Tests
// ============================================================================

TEST(OptionTest, FilterKeepsSome)
{
    auto opt = Option<int>::some(5);
    auto result = opt.filter([](int x) { return x > 3; });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 5);
}

TEST(OptionTest, FilterRemovesSome)
{
    auto opt = Option<int>::some(5);
    auto result = opt.filter([](int x) { return x > 10; });

    EXPECT_TRUE(result.isNone());
}

TEST(OptionTest, FilterOnNone)
{
    auto opt = Option<int>::none();
    auto result = opt.filter([](int x) { return x > 0; });

    EXPECT_TRUE(result.isNone());
}

TEST(OptionTest, FilterChaining)
{
    auto opt = Option<int>::some(15);
    auto result = opt.filter([](int x) { return x > 10; })
                      .filter([](int x) { return x < 20; })
                      .filter([](int x) { return x % 5 == 0; });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 15);
}

// ============================================================================
// Monadic Operations - match Tests
// ============================================================================

TEST(OptionTest, MatchOnSome)
{
    auto opt = Option<int>::some(42);
    auto result = opt.match([](int x) { return x * 2; }, []() { return 0; });

    EXPECT_EQ(result, 84);
}

TEST(OptionTest, MatchOnNone)
{
    auto opt = Option<int>::none();
    auto result = opt.match([](int x) { return x * 2; }, []() { return 0; });

    EXPECT_EQ(result, 0);
}

TEST(OptionTest, MatchWithDifferentReturnTypes)
{
    auto opt = Option<int>::some(42);
    auto result =
        opt.match([](int x) { return std::to_string(x); }, []() { return std::string("none"); });

    EXPECT_EQ(result, "42");
}

TEST(OptionTest, MatchWithSideEffects)
{
    auto opt = Option<int>::some(42);
    int side_effect = 0;

    opt.match(
        [&](int x) {
            side_effect = x;
            return 0;
        },
        [&]() {
            side_effect = -1;
            return 0;
        });

    EXPECT_EQ(side_effect, 42);
}

// ============================================================================
// Composition Tests
// ============================================================================

TEST(OptionTest, MapThenAndThen)
{
    auto opt = Option<int>::some(5);
    auto result = opt.map([](int x) { return x * 2; }).andThen([](int x) {
        return x > 8 ? Option<int>::some(x) : Option<int>::none();
    });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 10);
}

TEST(OptionTest, FilterThenMap)
{
    auto opt = Option<int>::some(15);
    auto result = opt.filter([](int x) { return x > 10; }).map([](int x) { return x * 2; });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 30);
}

TEST(OptionTest, ComplexChain)
{
    auto opt = Option<int>::some(5);
    auto result = opt.map([](int x) { return x * 2; })      // 10
                      .filter([](int x) { return x > 8; })  // passes
                      .andThen([](int x) {
                          return Option<int>::some(x + 5);  // 15
                      })
                      .map([](int x) { return x / 3; })       // 5
                      .filter([](int x) { return x < 10; });  // passes

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 5);
}

// ============================================================================
// Move-Only Type Tests
// ============================================================================

TEST(OptionTest, MoveOnlyTypeConstruction)
{
    auto ptr = std::make_unique<int>(42);
    auto opt = Option<std::unique_ptr<int>>::some(std::move(ptr));

    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(*opt.value(), 42);
}

TEST(OptionTest, MoveOnlyTypeMap)
{
    auto opt = Option<std::unique_ptr<int>>::some(std::make_unique<int>(42));
    auto result = std::move(opt).map([](std::unique_ptr<int>&& ptr) { return *ptr * 2; });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 84);
}

TEST(OptionTest, MoveOnlyTypeAndThen)
{
    auto opt = Option<std::unique_ptr<int>>::some(std::make_unique<int>(42));
    auto result = std::move(opt).andThen(
        [](std::unique_ptr<int>&& ptr) { return Option<int>::some(*ptr * 2); });

    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 84);
}

// ============================================================================
// std::optional Conversion Tests
// ============================================================================

TEST(OptionTest, FromOptionalWithValue)
{
    std::optional<int> std_opt = 42;
    auto opt = Option<int>::fromOptional(std_opt);

    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), 42);
}

TEST(OptionTest, FromOptionalEmpty)
{
    std::optional<int> std_opt;
    auto opt = Option<int>::fromOptional(std_opt);

    EXPECT_TRUE(opt.isNone());
}

TEST(OptionTest, FromOptionalRvalue)
{
    std::optional<std::string> std_opt = "hello";
    auto opt = Option<std::string>::fromOptional(std::move(std_opt));

    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), "hello");
}

TEST(OptionTest, ToOptionalFromSome)
{
    auto opt = Option<int>::some(42);
    auto std_opt = opt.toOptional();

    EXPECT_TRUE(std_opt.has_value());
    EXPECT_EQ(*std_opt, 42);
}

TEST(OptionTest, ToOptionalFromNone)
{
    auto opt = Option<int>::none();
    auto std_opt = opt.toOptional();

    EXPECT_FALSE(std_opt.has_value());
}

TEST(OptionTest, ToOptionalRvalue)
{
    auto opt = Option<std::string>::some("hello");
    auto std_opt = std::move(opt).toOptional();

    EXPECT_TRUE(std_opt.has_value());
    EXPECT_EQ(*std_opt, "hello");
}

// ============================================================================
// Copy and Move Semantics Tests
// ============================================================================

TEST(OptionTest, CopyConstructorSome)
{
    auto opt1 = Option<int>::some(42);
    auto opt2 = opt1;

    EXPECT_TRUE(opt1.isSome());
    EXPECT_TRUE(opt2.isSome());
    EXPECT_EQ(opt1.value(), 42);
    EXPECT_EQ(opt2.value(), 42);
}

TEST(OptionTest, CopyConstructorNone)
{
    auto opt1 = Option<int>::none();
    auto opt2 = opt1;

    EXPECT_TRUE(opt1.isNone());
    EXPECT_TRUE(opt2.isNone());
}

TEST(OptionTest, MoveConstructorSome)
{
    auto opt1 = Option<std::string>::some("hello");
    auto opt2 = std::move(opt1);

    EXPECT_TRUE(opt2.isSome());
    EXPECT_EQ(opt2.value(), "hello");
}

TEST(OptionTest, MoveConstructorNone)
{
    auto opt1 = Option<int>::none();
    auto opt2 = std::move(opt1);

    EXPECT_TRUE(opt2.isNone());
}

TEST(OptionTest, CopyAssignmentSome)
{
    auto opt1 = Option<int>::some(42);
    auto opt2 = Option<int>::none();
    opt2 = opt1;

    EXPECT_TRUE(opt1.isSome());
    EXPECT_TRUE(opt2.isSome());
    EXPECT_EQ(opt1.value(), 42);
    EXPECT_EQ(opt2.value(), 42);
}

TEST(OptionTest, MoveAssignmentSome)
{
    auto opt1 = Option<std::string>::some("hello");
    auto opt2 = Option<std::string>::none();
    opt2 = std::move(opt1);

    EXPECT_TRUE(opt2.isSome());
    EXPECT_EQ(opt2.value(), "hello");
}

// ============================================================================
// Usage Pattern Tests
// ============================================================================

TEST(OptionTest, UsedAsReturnValue)
{
    auto find_value = [](bool should_find) -> Option<int> {
        if (should_find) {
            return Option<int>::some(42);
        }
        return Option<int>::none();
    };

    auto result1 = find_value(true);
    EXPECT_TRUE(result1.isSome());
    EXPECT_EQ(result1.value(), 42);

    auto result2 = find_value(false);
    EXPECT_TRUE(result2.isNone());
}

TEST(OptionTest, UsedInConditionals)
{
    auto opt = Option<int>::some(42);

    if (opt.isSome()) {
        EXPECT_EQ(opt.value(), 42);
    } else {
        FAIL() << "Should have value";
    }
}

TEST(OptionTest, UsedInBoolContext)
{
    auto some_opt = Option<int>::some(42);
    auto none_opt = Option<int>::none();

    if (some_opt) {
        SUCCEED();
    } else {
        FAIL() << "Should be true";
    }

    if (!none_opt) {
        SUCCEED();
    } else {
        FAIL() << "Should be false";
    }
}

// ============================================================================
// Edge Case Tests
// ============================================================================

TEST(OptionTest, EmptyStringValue)
{
    auto opt = Option<std::string>::some("");
    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), "");
}

TEST(OptionTest, ZeroValue)
{
    auto opt = Option<int>::some(0);
    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), 0);
}

TEST(OptionTest, MultipleOperationsOnSameOption)
{
    auto opt = Option<int>::some(42);

    EXPECT_TRUE(opt.isSome());
    EXPECT_EQ(opt.value(), 42);
    EXPECT_TRUE(opt.isSome());  // Still Some after value() call
    EXPECT_EQ(opt.valueOr(0), 42);
}

TEST(OptionTest, LongChainWithNoneInMiddle)
{
    auto opt = Option<int>::some(5);
    auto result = opt.map([](int x) { return x * 2; })
                      .andThen([](int) { return Option<int>::none(); })  // Returns None here
                      .map([](int x) { return x + 100; })                // Should not execute
                      .filter([](int x) { return x > 0; });              // Should not execute

    EXPECT_TRUE(result.isNone());
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
