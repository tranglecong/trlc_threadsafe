#pragma once

#include <trlc/threadsafe/config.hpp>

#include <string>
#include <string_view>
#include <utility>

namespace trlc::threadsafe
{

/**
 * @brief Status codes following Google/gRPC conventions
 *
 * These codes provide a standard vocabulary for representing operation outcomes
 * across the entire library. They enable consistent error handling and logging.
 *
 * Error codes are organized into categories:
 * - Success: ok (0)
 * - Client errors: invalid_argument, failed_precondition, out_of_range, unauthenticated
 * - Server errors: unavailable, internal, unimplemented, data_loss
 * - Resource errors: resource_exhausted, deadline_exceeded
 * - State errors: cancelled, aborted
 * - Permission errors: permission_denied, unauthenticated
 * - Existence errors: not_found, already_exists
 * - Unknown: unknown
 */
enum class StatusCode {
    ok = 0,                   // Success (no error)
    cancelled = 1,            // Operation was cancelled (typically by caller)
    unknown = 2,              // Unknown error
    invalid_argument = 3,     // Client specified invalid argument
    deadline_exceeded = 4,    // Deadline expired before operation completed
    not_found = 5,            // Requested entity not found
    already_exists = 6,       // Entity already exists
    permission_denied = 7,    // Caller lacks permission
    resource_exhausted = 8,   // Resource exhausted (e.g., queue full)
    failed_precondition = 9,  // Operation rejected (system not in required state)
    aborted = 10,             // Operation aborted (typically due to concurrency issue)
    out_of_range = 11,        // Operation attempted past valid range
    unimplemented = 12,       // Operation not implemented or supported
    internal = 13,            // Internal invariant violated
    unavailable = 14,         // Service unavailable (temporary condition)
    data_loss = 15,           // Unrecoverable data loss or corruption
    unauthenticated = 16      // Request lacks valid authentication credentials
};

/**
 * @brief Status represents the outcome of an operation
 *
 * Status is used for operations where only success/failure matters, without
 * carrying a value. It's similar to Result<void, E> but uses standardized
 * error codes for consistency across the library.
 *
 * Design principles:
 * - Lightweight: OK status has no message (zero allocation)
 * - Explicit: Named factory methods for each error code
 * - Interoperable: Works seamlessly with Result<T, E>
 * - Standard: Follows Google/gRPC conventions
 *
 * Thread Safety: Status is immutable after construction. Safe for concurrent reads.
 * Exception Safety: Strong guarantee - all operations are noexcept or provide strong guarantee.
 *
 * @code
 * Status validateInput(int value) {
 *     if (value < 0) {
 *         return Status::invalidArgument("Value must be non-negative");
 *     }
 *     if (value > 100) {
 *         return Status::outOfRange("Value exceeds maximum");
 *     }
 *     return Status::ok();
 * }
 *
 * Status status = validateInput(42);
 * if (status.isOk()) {
 *     // proceed
 * } else {
 *     std::cerr << "Error: " << status.message() << std::endl;
 * }
 * @endcode
 */
class Status
{
  public:
    // ============================================================================
    // Constructors
    // ============================================================================

    /**
     * @brief Default constructor - creates OK status
     */
    Status() noexcept : _code(StatusCode::ok) {}

    /**
     * @brief Construct status with code and optional message
     * @param code The status code
     * @param message Optional error message (empty for OK recommended)
     */
    explicit Status(StatusCode code, std::string message = "")
        : _code(code), _message(std::move(message))
    {
    }

    // Default copy/move constructors
    Status(const Status&) = default;
    Status(Status&&) noexcept = default;
    Status& operator=(const Status&) = default;
    Status& operator=(Status&&) noexcept = default;

    // Default destructor
    ~Status() = default;

    // ============================================================================
    // Factory methods - ergonomic named constructors
    // ============================================================================

    /**
     * @brief Create OK status (success)
     */
    TRLC_NODISCARD static Status ok() noexcept { return Status(); }

    /**
     * @brief Create CANCELLED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status cancelled(std::string_view msg = "")
    {
        return Status(StatusCode::cancelled, std::string(msg));
    }

    /**
     * @brief Create UNKNOWN status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status unknown(std::string_view msg = "")
    {
        return Status(StatusCode::unknown, std::string(msg));
    }

    /**
     * @brief Create INVALID_ARGUMENT status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status invalidArgument(std::string_view msg = "")
    {
        return Status(StatusCode::invalid_argument, std::string(msg));
    }

    /**
     * @brief Create DEADLINE_EXCEEDED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status deadlineExceeded(std::string_view msg = "")
    {
        return Status(StatusCode::deadline_exceeded, std::string(msg));
    }

    /**
     * @brief Create NOT_FOUND status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status notFound(std::string_view msg = "")
    {
        return Status(StatusCode::not_found, std::string(msg));
    }

    /**
     * @brief Create ALREADY_EXISTS status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status alreadyExists(std::string_view msg = "")
    {
        return Status(StatusCode::already_exists, std::string(msg));
    }

    /**
     * @brief Create PERMISSION_DENIED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status permissionDenied(std::string_view msg = "")
    {
        return Status(StatusCode::permission_denied, std::string(msg));
    }

    /**
     * @brief Create RESOURCE_EXHAUSTED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status resourceExhausted(std::string_view msg = "")
    {
        return Status(StatusCode::resource_exhausted, std::string(msg));
    }

    /**
     * @brief Create FAILED_PRECONDITION status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status failedPrecondition(std::string_view msg = "")
    {
        return Status(StatusCode::failed_precondition, std::string(msg));
    }

    /**
     * @brief Create ABORTED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status aborted(std::string_view msg = "")
    {
        return Status(StatusCode::aborted, std::string(msg));
    }

    /**
     * @brief Create OUT_OF_RANGE status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status outOfRange(std::string_view msg = "")
    {
        return Status(StatusCode::out_of_range, std::string(msg));
    }

    /**
     * @brief Create UNIMPLEMENTED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status unimplemented(std::string_view msg = "")
    {
        return Status(StatusCode::unimplemented, std::string(msg));
    }

    /**
     * @brief Create INTERNAL status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status internal(std::string_view msg = "")
    {
        return Status(StatusCode::internal, std::string(msg));
    }

    /**
     * @brief Create UNAVAILABLE status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status unavailable(std::string_view msg = "")
    {
        return Status(StatusCode::unavailable, std::string(msg));
    }

    /**
     * @brief Create DATA_LOSS status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status dataLoss(std::string_view msg = "")
    {
        return Status(StatusCode::data_loss, std::string(msg));
    }

    /**
     * @brief Create UNAUTHENTICATED status
     * @param msg Optional error message
     */
    TRLC_NODISCARD static Status unauthenticated(std::string_view msg = "")
    {
        return Status(StatusCode::unauthenticated, std::string(msg));
    }

    // ============================================================================
    // State inspection
    // ============================================================================

    /**
     * @brief Check if status is OK (success)
     * @return true if status code is OK
     */
    TRLC_NODISCARD bool isOk() const noexcept { return _code == StatusCode::ok; }

    /**
     * @brief Conversion to bool (true if OK)
     * @return true if status is OK
     */
    TRLC_NODISCARD explicit operator bool() const noexcept { return isOk(); }

    /**
     * @brief Get status code
     * @return The status code
     */
    TRLC_NODISCARD StatusCode code() const noexcept { return _code; }

    /**
     * @brief Get error message
     * @return The error message (may be empty)
     */
    TRLC_NODISCARD const std::string& message() const noexcept { return _message; }

    // ============================================================================
    // Comparison operators
    // ============================================================================

    /**
     * @brief Compare two Status objects
     * @param other Status to compare with
     * @return true if both have same code and message
     */
    TRLC_NODISCARD bool operator==(const Status& other) const noexcept
    {
        return _code == other._code && _message == other._message;
    }

    /**
     * @brief Compare two Status objects for inequality
     * @param other Status to compare with
     * @return true if code or message differs
     */
    TRLC_NODISCARD bool operator!=(const Status& other) const noexcept { return !(*this == other); }

    /**
     * @brief Compare Status with StatusCode
     * @param code StatusCode to compare with
     * @return true if status has this code
     */
    TRLC_NODISCARD bool operator==(StatusCode code) const noexcept { return _code == code; }

    /**
     * @brief Compare Status with StatusCode for inequality
     * @param code StatusCode to compare with
     * @return true if status has different code
     */
    TRLC_NODISCARD bool operator!=(StatusCode code) const noexcept { return _code != code; }

    // ============================================================================
    // String conversion
    // ============================================================================

    /**
     * @brief Convert to human-readable string
     * @return String representation of status
     */
    TRLC_NODISCARD std::string toString() const;

  private:
    StatusCode _code;      // Status code
    std::string _message;  // Error message (empty for OK to avoid allocation)
};

// ============================================================================
// Free functions for string conversion
// ============================================================================

/**
 * @brief Convert StatusCode to string name
 * @param code The status code
 * @return String name of the code (e.g., "OK", "INVALID_ARGUMENT")
 */
TRLC_NODISCARD inline const char* statusCodeToString(StatusCode code) noexcept
{
    switch (code) {
        case StatusCode::ok:
            return "OK";
        case StatusCode::cancelled:
            return "CANCELLED";
        case StatusCode::unknown:
            return "UNKNOWN";
        case StatusCode::invalid_argument:
            return "INVALID_ARGUMENT";
        case StatusCode::deadline_exceeded:
            return "DEADLINE_EXCEEDED";
        case StatusCode::not_found:
            return "NOT_FOUND";
        case StatusCode::already_exists:
            return "ALREADY_EXISTS";
        case StatusCode::permission_denied:
            return "PERMISSION_DENIED";
        case StatusCode::resource_exhausted:
            return "RESOURCE_EXHAUSTED";
        case StatusCode::failed_precondition:
            return "FAILED_PRECONDITION";
        case StatusCode::aborted:
            return "ABORTED";
        case StatusCode::out_of_range:
            return "OUT_OF_RANGE";
        case StatusCode::unimplemented:
            return "UNIMPLEMENTED";
        case StatusCode::internal:
            return "INTERNAL";
        case StatusCode::unavailable:
            return "UNAVAILABLE";
        case StatusCode::data_loss:
            return "DATA_LOSS";
        case StatusCode::unauthenticated:
            return "UNAUTHENTICATED";
    }
    return "UNKNOWN";
}

inline std::string Status::toString() const
{
    std::string result = statusCodeToString(_code);
    if (!_message.empty()) {
        result += ": ";
        result += _message;
    }
    return result;
}

}  // namespace trlc::threadsafe