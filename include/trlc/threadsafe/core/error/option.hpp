#pragma once

#include <optional>
#include <stdexcept>
#include <type_traits>

#include "trlc/threadsafe/config.hpp"

namespace trlc::threadsafe::core
{

/**
 * @brief Option<T> - Optional value without error context
 *
 * Option<T> represents either Some(T) or None. Unlike Result<T, E>,
 * it doesn't carry error information.
 *
 * Design:
 * - Wraps std::optional<T> for storage
 * - Factory methods: some(), none()
 * - State inspection: isSome(), isNone(), operator bool()
 * - Value access: value(), valueOr() with ref-qualifiers
 * - Monadic operations: andThen, orElse, map, filter, match
 * - Member variables use prefix underscore: _data
 *
 * Example:
 * @code
 * Option<int> some_value = Option<int>::some(42);
 * Option<int> no_value = Option<int>::none();
 *
 * if (some_value.isSome()) {
 *     std::cout << some_value.value() << "\n";
 * }
 *
 * int val = no_value.valueOr(0);  // Returns 0
 *
 * auto doubled = some_value.map([](int x) { return x * 2; });
 * @endcode
 *
 * @tparam T The type of the optional value
 */
template<typename T>
class Option
{
  public:
    /**
     * @brief Default constructor - creates None
     */
    Option() noexcept = default;

    /**
     * @brief Constructor from value - creates Some(value)
     * @param value The value to wrap
     */
    explicit Option(T value) : _data(std::move(value)) {}

    /**
     * @brief Factory method to create Some(value)
     * @param value The value to wrap
     * @return Option containing the value
     */
    static Option some(T value) { return Option(std::move(value)); }

    /**
     * @brief Factory method to create None
     * @return Empty Option
     */
    static Option none() noexcept { return Option(); }

    // State inspection

    /**
     * @brief Check if Option contains a value
     * @return true if Some, false if None
     */
    TRLC_NODISCARD bool isSome() const noexcept { return _data.has_value(); }

    /**
     * @brief Check if Option is empty
     * @return true if None, false if Some
     */
    TRLC_NODISCARD bool isNone() const noexcept { return !_data.has_value(); }

    /**
     * @brief Conversion to bool - true if Some
     * @return true if Some, false if None
     */
    explicit operator bool() const noexcept { return _data.has_value(); }

    // Value access

    /**
     * @brief Get reference to contained value (lvalue)
     * @return Reference to value
     * @throws std::runtime_error if None
     */
    T& value() &
    {
        if (!_data.has_value()) {
            throw std::runtime_error("Option::value() called on None");
        }
        return *_data;
    }

    /**
     * @brief Get const reference to contained value (const lvalue)
     * @return Const reference to value
     * @throws std::runtime_error if None
     */
    const T& value() const&
    {
        if (!_data.has_value()) {
            throw std::runtime_error("Option::value() called on None");
        }
        return *_data;
    }

    /**
     * @brief Get rvalue reference to contained value (rvalue)
     * @return Rvalue reference to value
     * @throws std::runtime_error if None
     */
    T&& value() &&
    {
        if (!_data.has_value()) {
            throw std::runtime_error("Option::value() called on None");
        }
        return std::move(*_data);
    }

    /**
     * @brief Get value or default (const lvalue)
     * @param default_value Value to return if None
     * @return Contained value or default
     */
    T valueOr(T default_value) const& { return _data.value_or(default_value); }

    /**
     * @brief Get value or default (rvalue)
     * @param default_value Value to return if None
     * @return Contained value or default
     */
    T valueOr(T default_value) &&
    {
        return _data.has_value() ? std::move(*_data) : std::move(default_value);
    }

    // Monadic operations

    /**
     * @brief Chains operations - applies function if Some, propagates None
     *
     * Railway-oriented programming: If Some, calls func with value;
     * if None, returns None without calling func.
     *
     * @tparam F Function type: T -> Option<U>
     * @param func Function to apply to contained value
     * @return Result of func if Some, None if None
     *
     * Example:
     * @code
     * Option<int> opt = Option<int>::some(5);
     * auto result = opt.andThen([](int x) {
     *     return x > 0 ? Option<int>::some(x * 2) : Option<int>::none();
     * });
     * @endcode
     */
    template<typename F>
    auto andThen(F&& func) & -> decltype(std::forward<F>(func)(std::declval<T&>()))
    {
        using ReturnType = decltype(std::forward<F>(func)(std::declval<T&>()));

        if (_data.has_value()) {
            return std::forward<F>(func)(*_data);
        }
        return ReturnType::none();
    }

    template<typename F>
    auto andThen(F&& func) const& -> decltype(std::forward<F>(func)(std::declval<const T&>()))
    {
        using ReturnType = decltype(std::forward<F>(func)(std::declval<const T&>()));

        if (_data.has_value()) {
            return std::forward<F>(func)(*_data);
        }
        return ReturnType::none();
    }

    template<typename F>
    auto andThen(F&& func) && -> decltype(std::forward<F>(func)(std::declval<T&&>()))
    {
        using ReturnType = decltype(std::forward<F>(func)(std::declval<T&&>()));

        if (_data.has_value()) {
            return std::forward<F>(func)(std::move(*_data));
        }
        return ReturnType::none();
    }

    /**
     * @brief Provides alternative - returns this if Some, otherwise calls func
     *
     * @tparam F Function type: () -> Option<T>
     * @param func Function to call if None
     * @return This Option if Some, result of func if None
     *
     * Example:
     * @code
     * Option<int> opt = Option<int>::none();
     * auto result = opt.orElse([]() { return Option<int>::some(42); });
     * @endcode
     */
    template<typename F>
    Option orElse(F&& func) const&
    {
        if (_data.has_value()) {
            return *this;
        }
        return std::forward<F>(func)();
    }

    template<typename F>
    Option orElse(F&& func) &&
    {
        if (_data.has_value()) {
            return std::move(*this);
        }
        return std::forward<F>(func)();
    }

    /**
     * @brief Maps contained value - applies function if Some, propagates None
     *
     * Transforms Option<T> to Option<U> by applying func to T.
     *
     * @tparam F Function type: T -> U
     * @param func Function to apply to contained value
     * @return Option<U> containing func(value) if Some, None if None
     *
     * Example:
     * @code
     * Option<int> opt = Option<int>::some(5);
     * auto doubled = opt.map([](int x) { return x * 2; });  // Some(10)
     * @endcode
     */
    template<typename F>
    auto map(F&& func) & -> Option<std::invoke_result_t<F, T&>>
    {
        using U = std::invoke_result_t<F, T&>;

        if (_data.has_value()) {
            return Option<U>::some(std::forward<F>(func)(*_data));
        }
        return Option<U>::none();
    }

    template<typename F>
    auto map(F&& func) const& -> Option<std::invoke_result_t<F, const T&>>
    {
        using U = std::invoke_result_t<F, const T&>;

        if (_data.has_value()) {
            return Option<U>::some(std::forward<F>(func)(*_data));
        }
        return Option<U>::none();
    }

    template<typename F>
    auto map(F&& func) && -> Option<std::invoke_result_t<F, T&&>>
    {
        using U = std::invoke_result_t<F, T&&>;

        if (_data.has_value()) {
            return Option<U>::some(std::forward<F>(func)(std::move(*_data)));
        }
        return Option<U>::none();
    }

    /**
     * @brief Filters value - returns Some if predicate true, None otherwise
     *
     * @tparam F Function type: T -> bool
     * @param predicate Predicate to test value
     * @return This Option if Some and predicate true, None otherwise
     *
     * Example:
     * @code
     * Option<int> opt = Option<int>::some(5);
     * auto filtered = opt.filter([](int x) { return x > 3; });  // Some(5)
     * auto rejected = opt.filter([](int x) { return x > 10; }); // None
     * @endcode
     */
    template<typename F>
    Option filter(F&& predicate) const&
    {
        if (_data.has_value() && std::forward<F>(predicate)(*_data)) {
            return *this;
        }
        return Option::none();
    }

    template<typename F>
    Option filter(F&& predicate) &&
    {
        if (_data.has_value() && std::forward<F>(predicate)(*_data)) {
            return std::move(*this);
        }
        return Option::none();
    }

    /**
     * @brief Pattern matching - executes one of two functions based on state
     *
     * @tparam OnSome Function type: T -> R
     * @tparam OnNone Function type: () -> R
     * @param on_some Function to call if Some
     * @param on_none Function to call if None
     * @return Result of calling the appropriate function
     *
     * Example:
     * @code
     * Option<int> opt = Option<int>::some(5);
     * auto result = opt.match(
     *     [](int x) { return x * 2; },
     *     []() { return 0; }
     * );
     * @endcode
     */
    template<typename OnSome, typename OnNone>
    auto match(OnSome&& on_some, OnNone&& on_none) & -> decltype(auto)
    {
        if (_data.has_value()) {
            return std::forward<OnSome>(on_some)(*_data);
        }
        return std::forward<OnNone>(on_none)();
    }

    template<typename OnSome, typename OnNone>
    auto match(OnSome&& on_some, OnNone&& on_none) const& -> decltype(auto)
    {
        if (_data.has_value()) {
            return std::forward<OnSome>(on_some)(*_data);
        }
        return std::forward<OnNone>(on_none)();
    }

    template<typename OnSome, typename OnNone>
    auto match(OnSome&& on_some, OnNone&& on_none) && -> decltype(auto)
    {
        if (_data.has_value()) {
            return std::forward<OnSome>(on_some)(std::move(*_data));
        }
        return std::forward<OnNone>(on_none)();
    }

    // Conversion from std::optional

    /**
     * @brief Create Option from std::optional
     * @param opt std::optional to convert
     * @return Option containing opt's value if present, None otherwise
     */
    static Option fromOptional(const std::optional<T>& opt)
    {
        if (opt.has_value()) {
            return Option::some(*opt);
        }
        return Option::none();
    }

    static Option fromOptional(std::optional<T>&& opt)
    {
        if (opt.has_value()) {
            return Option::some(std::move(*opt));
        }
        return Option::none();
    }

    /**
     * @brief Convert to std::optional
     * @return std::optional containing this Option's value
     */
    std::optional<T> toOptional() const& { return _data; }

    std::optional<T> toOptional() && { return std::move(_data); }

  private:
    std::optional<T> _data;  ///< Internal storage using std::optional
};

}  // namespace trlc::threadsafe::core