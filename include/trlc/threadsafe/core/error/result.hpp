#pragma once

#include <trlc/threadsafe/config.hpp>

#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace trlc::threadsafe
{

// Forward declarations
template<typename T, typename E>
class Result;

namespace detail
{

// Helper to detect if a type is Result
template<typename T>
struct is_result : std::false_type {
};

template<typename T, typename E>
struct is_result<Result<T, E>> : std::true_type {
};

template<typename T>
inline constexpr bool is_result_v = is_result<T>::value;

// Helper for invoke result type
template<typename F, typename... Args>
using invoke_result_t = std::invoke_result_t<F, Args...>;

}  // namespace detail

/**
 * @brief Exception thrown when accessing value/error in wrong state
 */
class BadResultAccess : public std::logic_error
{
  public:
    explicit BadResultAccess(const char* what) : std::logic_error(what) {}
};

/**
 * @brief Result<T, E> - Represents either success with value T or failure with error E
 *
 * Result is a type that represents either success (Ok) or failure (Err). It is similar
 * to Rust's Result type and C++23's std::expected.
 *
 * Design principles:
 * - Zero-overhead: No heap allocation, no virtual functions
 * - Explicit error handling: Forces checking before accessing value
 * - Composable: Monadic operations for chaining
 * - Type-safe: Compiler-enforced error checking
 *
 * Thread Safety: Result itself is not thread-safe. Concurrent access requires external
 * synchronization. Exception Safety: Strong guarantee - operations either succeed or leave state
 * unchanged.
 *
 * @tparam T Type of success value
 * @tparam E Type of error value
 *
 * Example:
 * @code
 * Result<int, std::string> divide(int a, int b) {
 *     if (b == 0) {
 *         return Result<int, std::string>::err("Division by zero");
 *     }
 *     return Result<int, std::string>::ok(a / b);
 * }
 *
 * auto result = divide(10, 2);
 * if (result.isOk()) {
 *     std::cout << "Result: " << result.value() << std::endl;
 * } else {
 *     std::cout << "Error: " << result.error() << std::endl;
 * }
 * @endcode
 */
template<typename T, typename E>
class Result
{
    static_assert(!std::is_reference_v<T>, "Result<T, E>: T cannot be a reference type");
    static_assert(!std::is_reference_v<E>, "Result<T, E>: E cannot be a reference type");
    static_assert(!std::is_void_v<E>,
                  "Result<T, E>: E cannot be void (use Result<T, void> specialization)");

  public:
    using value_type = T;
    using error_type = E;

    // ============================================================================
    // Constructors (private - use factory methods)
    // ============================================================================

  private:
    struct OkTag {
    };

    struct ErrTag {
    };

    template<typename U>
    explicit Result(OkTag /*unused*/, U&& value)
        : _data(std::in_place_index<0>, std::forward<U>(value))
    {
    }

    template<typename U>
    explicit Result(ErrTag /*unused*/, U&& error)
        : _data(std::in_place_index<1>, std::forward<U>(error))
    {
    }

  public:
    // ============================================================================
    // Factory methods
    // ============================================================================

    /**
     * @brief Create a Result in Ok state with given value
     * @param value The success value
     * @return Result<T, E> in Ok state
     */
    template<typename U = T>
    TRLC_NODISCARD static Result ok(U&& value)
    {
        return Result(OkTag{}, std::forward<U>(value));
    }

    /**
     * @brief Create a Result in Err state with given error
     * @param error The error value
     * @return Result<T, E> in Err state
     */
    template<typename U = E>
    TRLC_NODISCARD static Result err(U&& error)
    {
        return Result(ErrTag{}, std::forward<U>(error));
    }

    // ============================================================================
    // State inspection
    // ============================================================================

    /**
     * @brief Check if Result is in Ok state
     * @return true if Ok, false if Err
     */
    TRLC_NODISCARD constexpr bool isOk() const noexcept { return _data.index() == 0; }

    /**
     * @brief Check if Result is in Err state
     * @return true if Err, false if Ok
     */
    TRLC_NODISCARD constexpr bool isErr() const noexcept { return _data.index() == 1; }

    /**
     * @brief Conversion to bool (true if Ok)
     * @return true if Ok, false if Err
     */
    TRLC_NODISCARD explicit constexpr operator bool() const noexcept { return isOk(); }

    // ============================================================================
    // Value access - throws if wrong state
    // ============================================================================

    /**
     * @brief Access the success value (lvalue reference)
     * @return Reference to the value
     * @throws BadResultAccess if Result is in Err state
     */
    TRLC_NODISCARD T& value() &
    {
        if (TRLC_UNLIKELY(isErr())) {
            throw BadResultAccess("Result::value() called on Err");
        }
        return std::get<0>(_data);
    }

    /**
     * @brief Access the success value (const lvalue reference)
     * @return Const reference to the value
     * @throws BadResultAccess if Result is in Err state
     */
    TRLC_NODISCARD const T& value() const&
    {
        if (TRLC_UNLIKELY(isErr())) {
            throw BadResultAccess("Result::value() called on Err");
        }
        return std::get<0>(_data);
    }

    /**
     * @brief Access the success value (rvalue reference - moves value out)
     * @return Rvalue reference to the value
     * @throws BadResultAccess if Result is in Err state
     */
    TRLC_NODISCARD T&& value() &&
    {
        if (TRLC_UNLIKELY(isErr())) {
            throw BadResultAccess("Result::value() called on Err");
        }
        return std::move(std::get<0>(_data));
    }

    /**
     * @brief Access the error value (lvalue reference)
     * @return Reference to the error
     * @throws BadResultAccess if Result is in Ok state
     */
    TRLC_NODISCARD E& error() &
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result::error() called on Ok");
        }
        return std::get<1>(_data);
    }

    /**
     * @brief Access the error value (const lvalue reference)
     * @return Const reference to the error
     * @throws BadResultAccess if Result is in Ok state
     */
    TRLC_NODISCARD const E& error() const&
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result::error() called on Ok");
        }
        return std::get<1>(_data);
    }

    /**
     * @brief Access the error value (rvalue reference - moves error out)
     * @return Rvalue reference to the error
     * @throws BadResultAccess if Result is in Ok state
     */
    TRLC_NODISCARD E&& error() &&
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result::error() called on Ok");
        }
        return std::move(std::get<1>(_data));
    }

    // ============================================================================
    // Safe value access
    // ============================================================================

    /**
     * @brief Get value or return default if Err (lvalue)
     * @param default_value Value to return if Err
     * @return Value if Ok, default_value if Err
     */
    template<typename U>
    TRLC_NODISCARD T valueOr(U&& default_value) const&
    {
        return isOk() ? std::get<0>(_data) : static_cast<T>(std::forward<U>(default_value));
    }

    /**
     * @brief Get value or return default if Err (rvalue - moves value out)
     * @param default_value Value to return if Err
     * @return Value if Ok, default_value if Err
     */
    template<typename U>
    TRLC_NODISCARD T valueOr(U&& default_value) &&
    {
        return isOk() ? std::move(std::get<0>(_data))
                      : static_cast<T>(std::forward<U>(default_value));
    }

    // ============================================================================
    // Monadic operations
    // ============================================================================

    /**
     * @brief Chain operation that may fail (sequential composition)
     *
     * If Result is Ok, applies function to value and returns its result.
     * If Result is Err, short-circuits and returns Err.
     *
     * @tparam F Function type: T -> Result<U, E>
     * @param func Function to apply to value
     * @return Result<U, E> from function or propagated error
     *
     * Example:
     * @code
     * Result<int, Err> parseNumber(const std::string& s);
     * Result<int, Err> validatePositive(int n);
     *
     * auto result = parseNumber("42")
     *     .andThen(validatePositive);  // Chains operations
     * @endcode
     */
    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) & -> detail::invoke_result_t<F, T&>
    {
        using ResultType = detail::invoke_result_t<F, T&>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func), std::get<0>(_data));
        }
        return ResultType::err(std::get<1>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) const& -> detail::invoke_result_t<F, const T&>
    {
        using ResultType = detail::invoke_result_t<F, const T&>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func), std::get<0>(_data));
        }
        return ResultType::err(std::get<1>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) && -> detail::invoke_result_t<F, T&&>
    {
        using ResultType = detail::invoke_result_t<F, T&&>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func), std::move(std::get<0>(_data)));
        }
        return ResultType::err(std::move(std::get<1>(_data)));
    }

    /**
     * @brief Recover from error with fallback function
     *
     * If Result is Err, applies function to error and returns its result.
     * If Result is Ok, passes through unchanged.
     *
     * @tparam F Function type: E -> Result<T, E2>
     * @param func Function to recover from error
     * @return Result<T, E2> from function or propagated Ok value
     *
     * Example:
     * @code
     * auto result = loadConfig("config.json")
     *     .orElse([](Error) { return loadDefaultConfig(); });
     * @endcode
     */
    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) & -> detail::invoke_result_t<F, E&>
    {
        using ResultType = detail::invoke_result_t<F, E&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<T, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), std::get<1>(_data));
        }
        return ResultType::ok(std::get<0>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) const& -> detail::invoke_result_t<F, const E&>
    {
        using ResultType = detail::invoke_result_t<F, const E&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<T, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), std::get<1>(_data));
        }
        return ResultType::ok(std::get<0>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) && -> detail::invoke_result_t<F, E&&>
    {
        using ResultType = detail::invoke_result_t<F, E&&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<T, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), std::move(std::get<1>(_data)));
        }
        return ResultType::ok(std::move(std::get<0>(_data)));
    }

    /**
     * @brief Transform success value
     *
     * If Result is Ok, applies function to value and wraps result in Ok.
     * If Result is Err, passes through error unchanged.
     *
     * @tparam F Function type: T -> U
     * @param func Function to transform value
     * @return Result<U, E> with transformed value or original error
     *
     * Example:
     * @code
     * auto result = getValue()
     *     .map([](int n) { return std::to_string(n); });
     * // Result<int, E> -> Result<std::string, E>
     * @endcode
     */
    template<typename F>
    TRLC_NODISCARD auto map(F&& func) & -> Result<detail::invoke_result_t<F, T&>, E>
    {
        using U = detail::invoke_result_t<F, T&>;

        if (isOk()) {
            return Result<U, E>::ok(std::invoke(std::forward<F>(func), std::get<0>(_data)));
        }
        return Result<U, E>::err(std::get<1>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto map(F&& func) const& -> Result<detail::invoke_result_t<F, const T&>, E>
    {
        using U = detail::invoke_result_t<F, const T&>;

        if (isOk()) {
            return Result<U, E>::ok(std::invoke(std::forward<F>(func), std::get<0>(_data)));
        }
        return Result<U, E>::err(std::get<1>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto map(F&& func) && -> Result<detail::invoke_result_t<F, T&&>, E>
    {
        using U = detail::invoke_result_t<F, T&&>;

        if (isOk()) {
            return Result<U, E>::ok(
                std::invoke(std::forward<F>(func), std::move(std::get<0>(_data))));
        }
        return Result<U, E>::err(std::move(std::get<1>(_data)));
    }

    /**
     * @brief Transform error value
     *
     * If Result is Err, applies function to error and wraps result in Err.
     * If Result is Ok, passes through value unchanged.
     *
     * @tparam F Function type: E -> E2
     * @param func Function to transform error
     * @return Result<T, E2> with original value or transformed error
     *
     * Example:
     * @code
     * auto result = parseNumber("abc")
     *     .mapErr([](const std::string& msg) { return ErrorCode::parse_error; });
     * // Result<int, std::string> -> Result<int, ErrorCode>
     * @endcode
     */
    template<typename F>
    TRLC_NODISCARD auto mapErr(F&& func) & -> Result<T, detail::invoke_result_t<F, E&>>
    {
        using E2 = detail::invoke_result_t<F, E&>;

        if (isErr()) {
            return Result<T, E2>::err(std::invoke(std::forward<F>(func), std::get<1>(_data)));
        }
        return Result<T, E2>::ok(std::get<0>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto mapErr(F&& func) const& -> Result<T, detail::invoke_result_t<F, const E&>>
    {
        using E2 = detail::invoke_result_t<F, const E&>;

        if (isErr()) {
            return Result<T, E2>::err(std::invoke(std::forward<F>(func), std::get<1>(_data)));
        }
        return Result<T, E2>::ok(std::get<0>(_data));
    }

    template<typename F>
    TRLC_NODISCARD auto mapErr(F&& func) && -> Result<T, detail::invoke_result_t<F, E&&>>
    {
        using E2 = detail::invoke_result_t<F, E&&>;

        if (isErr()) {
            return Result<T, E2>::err(
                std::invoke(std::forward<F>(func), std::move(std::get<1>(_data))));
        }
        return Result<T, E2>::ok(std::move(std::get<0>(_data)));
    }

    /**
     * @brief Pattern matching - handle both Ok and Err cases
     *
     * Applies the appropriate function based on Result state.
     * Both functions must return the same type.
     *
     * @tparam OnOk Function type: T -> R
     * @tparam OnErr Function type: E -> R
     * @param on_ok Function to handle Ok case
     * @param on_err Function to handle Err case
     * @return Result of applying the appropriate function
     *
     * Example:
     * @code
     * std::string msg = divide(10, 2).match(
     *     [](int result) { return "Result: " + std::to_string(result); },
     *     [](Error err) { return "Error: " + err.message(); }
     * );
     * @endcode
     */
    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto
    match(OnOk&& on_ok, OnErr&& on_err) & -> std::common_type_t<detail::invoke_result_t<OnOk, T&>,
                                                                detail::invoke_result_t<OnErr, E&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok), std::get<0>(_data));
        }
        return std::invoke(std::forward<OnErr>(on_err), std::get<1>(_data));
    }

    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto match(OnOk&& on_ok, OnErr&& on_err) const& -> std::common_type_t<
        detail::invoke_result_t<OnOk, const T&>, detail::invoke_result_t<OnErr, const E&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok), std::get<0>(_data));
        }
        return std::invoke(std::forward<OnErr>(on_err), std::get<1>(_data));
    }

    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto match(OnOk&& on_ok, OnErr&& on_err) && -> std::common_type_t<
        detail::invoke_result_t<OnOk, T&&>, detail::invoke_result_t<OnErr, E&&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok), std::move(std::get<0>(_data)));
        }
        return std::invoke(std::forward<OnErr>(on_err), std::move(std::get<1>(_data)));
    }

  private:
    std::variant<T, E> _data;
};

// ============================================================================
// Result<void, E> specialization - optimized for operations without return value
// ============================================================================

/**
 * @brief Specialization for Result<void, E> - represents success without value
 *
 * This specialization is optimized to store only the error when present,
 * reducing memory overhead compared to std::variant<monostate, E>.
 *
 * Example:
 * @code
 * Result<void, Error> writeFile(const std::string& path, const Data& data) {
 *     if (!canWrite(path)) {
 *         return Result<void, Error>::err(Error::permission_denied);
 *     }
 *     // Write file...
 *     return Result<void, Error>::ok();
 * }
 * @endcode
 */
template<typename E>
class Result<void, E>
{
    static_assert(!std::is_reference_v<E>, "Result<void, E>: E cannot be a reference type");
    static_assert(!std::is_void_v<E>, "Result<void, E>: E cannot be void");

  public:
    using value_type = void;
    using error_type = E;

  private:
    struct OkTag {
    };

    struct ErrTag {
    };

    explicit Result(OkTag /*unused*/) : _error(std::nullopt) {}

    template<typename U>
    explicit Result(ErrTag /*unused*/, U&& error) : _error(std::forward<U>(error))
    {
    }

  public:
    // ============================================================================
    // Factory methods
    // ============================================================================

    TRLC_NODISCARD static Result ok() noexcept { return Result(OkTag{}); }

    template<typename U = E>
    TRLC_NODISCARD static Result err(U&& error)
    {
        return Result(ErrTag{}, std::forward<U>(error));
    }

    // ============================================================================
    // State inspection
    // ============================================================================

    TRLC_NODISCARD constexpr bool isOk() const noexcept { return !_error.has_value(); }

    TRLC_NODISCARD constexpr bool isErr() const noexcept { return _error.has_value(); }

    TRLC_NODISCARD explicit constexpr operator bool() const noexcept { return isOk(); }

    // ============================================================================
    // Error access
    // ============================================================================

    TRLC_NODISCARD E& error() &
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result<void, E>::error() called on Ok");
        }
        return *_error;
    }

    TRLC_NODISCARD const E& error() const&
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result<void, E>::error() called on Ok");
        }
        return *_error;
    }

    TRLC_NODISCARD E&& error() &&
    {
        if (TRLC_UNLIKELY(isOk())) {
            throw BadResultAccess("Result<void, E>::error() called on Ok");
        }
        return std::move(*_error);
    }

    // ============================================================================
    // Monadic operations
    // ============================================================================

    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) & -> detail::invoke_result_t<F>
    {
        using ResultType = detail::invoke_result_t<F>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func));
        }
        return ResultType::err(*_error);
    }

    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) const& -> detail::invoke_result_t<F>
    {
        using ResultType = detail::invoke_result_t<F>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func));
        }
        return ResultType::err(*_error);
    }

    template<typename F>
    TRLC_NODISCARD auto andThen(F&& func) && -> detail::invoke_result_t<F>
    {
        using ResultType = detail::invoke_result_t<F>;
        static_assert(detail::is_result_v<ResultType>,
                      "andThen: function must return Result<U, E>");

        if (isOk()) {
            return std::invoke(std::forward<F>(func));
        }
        return ResultType::err(std::move(*_error));
    }

    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) & -> detail::invoke_result_t<F, E&>
    {
        using ResultType = detail::invoke_result_t<F, E&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<void, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), *_error);
        }
        return ResultType::ok();
    }

    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) const& -> detail::invoke_result_t<F, const E&>
    {
        using ResultType = detail::invoke_result_t<F, const E&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<void, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), *_error);
        }
        return ResultType::ok();
    }

    template<typename F>
    TRLC_NODISCARD auto orElse(F&& func) && -> detail::invoke_result_t<F, E&&>
    {
        using ResultType = detail::invoke_result_t<F, E&&>;
        static_assert(detail::is_result_v<ResultType>,
                      "orElse: function must return Result<void, E2>");

        if (isErr()) {
            return std::invoke(std::forward<F>(func), std::move(*_error));
        }
        return ResultType::ok();
    }

    template<typename F>
    TRLC_NODISCARD auto mapErr(F&& func) & -> Result<void, detail::invoke_result_t<F, E&>>
    {
        using E2 = detail::invoke_result_t<F, E&>;

        if (isErr()) {
            return Result<void, E2>::err(std::invoke(std::forward<F>(func), *_error));
        }
        return Result<void, E2>::ok();
    }

    template<typename F>
    TRLC_NODISCARD auto
    mapErr(F&& func) const& -> Result<void, detail::invoke_result_t<F, const E&>>
    {
        using E2 = detail::invoke_result_t<F, const E&>;

        if (isErr()) {
            return Result<void, E2>::err(std::invoke(std::forward<F>(func), *_error));
        }
        return Result<void, E2>::ok();
    }

    template<typename F>
    TRLC_NODISCARD auto mapErr(F&& func) && -> Result<void, detail::invoke_result_t<F, E&&>>
    {
        using E2 = detail::invoke_result_t<F, E&&>;

        if (isErr()) {
            return Result<void, E2>::err(std::invoke(std::forward<F>(func), std::move(*_error)));
        }
        return Result<void, E2>::ok();
    }

    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto
    match(OnOk&& on_ok, OnErr&& on_err) & -> std::common_type_t<detail::invoke_result_t<OnOk>,
                                                                detail::invoke_result_t<OnErr, E&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok));
        }
        return std::invoke(std::forward<OnErr>(on_err), *_error);
    }

    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto match(OnOk&& on_ok, OnErr&& on_err) const& -> std::common_type_t<
        detail::invoke_result_t<OnOk>, detail::invoke_result_t<OnErr, const E&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok));
        }
        return std::invoke(std::forward<OnErr>(on_err), *_error);
    }

    template<typename OnOk, typename OnErr>
    TRLC_NODISCARD auto match(OnOk&& on_ok, OnErr&& on_err) && -> std::common_type_t<
        detail::invoke_result_t<OnOk>, detail::invoke_result_t<OnErr, E&&>>
    {
        if (isOk()) {
            return std::invoke(std::forward<OnOk>(on_ok));
        }
        return std::invoke(std::forward<OnErr>(on_err), std::move(*_error));
    }

  private:
    std::optional<E> _error;  // Only stores error when present (memory optimization)
};

}  // namespace trlc::threadsafe