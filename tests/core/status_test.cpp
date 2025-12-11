#include <trlc/threadsafe/core/error/status.hpp>

#include <gtest/gtest.h>

#include <string>

using namespace trlc::threadsafe;

// ============================================================================
// Construction tests
// ============================================================================

TEST(StatusTest, DefaultConstructorCreatesOkStatus)
{
    Status status;

    EXPECT_TRUE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::ok);
    EXPECT_TRUE(status.message().empty());
}

TEST(StatusTest, ConstructWithCodeOnly)
{
    Status status(StatusCode::invalid_argument);

    EXPECT_FALSE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::invalid_argument);
    EXPECT_TRUE(status.message().empty());
}

TEST(StatusTest, ConstructWithCodeAndMessage)
{
    Status status(StatusCode::not_found, std::string("Resource not found"));

    EXPECT_FALSE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::not_found);
    EXPECT_EQ(status.message(), "Resource not found");
}

// ============================================================================
// Factory method tests
// ============================================================================

TEST(StatusTest, OkFactoryCreatesOkStatus)
{
    Status status = Status::ok();

    EXPECT_TRUE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::ok);
    EXPECT_TRUE(static_cast<bool>(status));
}

TEST(StatusTest, CancelledFactory)
{
    Status status = Status::cancelled("Operation cancelled by user");

    EXPECT_FALSE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::cancelled);
    EXPECT_EQ(status.message(), "Operation cancelled by user");
}

TEST(StatusTest, UnknownFactory)
{
    Status status = Status::unknown("Unknown error occurred");

    EXPECT_EQ(status.code(), StatusCode::unknown);
    EXPECT_EQ(status.message(), "Unknown error occurred");
}

TEST(StatusTest, InvalidArgumentFactory)
{
    Status status = Status::invalidArgument("Value must be positive");

    EXPECT_EQ(status.code(), StatusCode::invalid_argument);
    EXPECT_EQ(status.message(), "Value must be positive");
}

TEST(StatusTest, DeadlineExceededFactory)
{
    Status status = Status::deadlineExceeded("Timeout after 5 seconds");

    EXPECT_EQ(status.code(), StatusCode::deadline_exceeded);
    EXPECT_EQ(status.message(), "Timeout after 5 seconds");
}

TEST(StatusTest, NotFoundFactory)
{
    Status status = Status::notFound("File not found");

    EXPECT_EQ(status.code(), StatusCode::not_found);
    EXPECT_EQ(status.message(), "File not found");
}

TEST(StatusTest, AlreadyExistsFactory)
{
    Status status = Status::alreadyExists("Resource already exists");

    EXPECT_EQ(status.code(), StatusCode::already_exists);
    EXPECT_EQ(status.message(), "Resource already exists");
}

TEST(StatusTest, PermissionDeniedFactory)
{
    Status status = Status::permissionDenied("Access denied");

    EXPECT_EQ(status.code(), StatusCode::permission_denied);
    EXPECT_EQ(status.message(), "Access denied");
}

TEST(StatusTest, ResourceExhaustedFactory)
{
    Status status = Status::resourceExhausted("Queue is full");

    EXPECT_EQ(status.code(), StatusCode::resource_exhausted);
    EXPECT_EQ(status.message(), "Queue is full");
}

TEST(StatusTest, FailedPreconditionFactory)
{
    Status status = Status::failedPrecondition("System not initialized");

    EXPECT_EQ(status.code(), StatusCode::failed_precondition);
    EXPECT_EQ(status.message(), "System not initialized");
}

TEST(StatusTest, AbortedFactory)
{
    Status status = Status::aborted("Transaction conflict");

    EXPECT_EQ(status.code(), StatusCode::aborted);
    EXPECT_EQ(status.message(), "Transaction conflict");
}

TEST(StatusTest, OutOfRangeFactory)
{
    Status status = Status::outOfRange("Index out of bounds");

    EXPECT_EQ(status.code(), StatusCode::out_of_range);
    EXPECT_EQ(status.message(), "Index out of bounds");
}

TEST(StatusTest, UnimplementedFactory)
{
    Status status = Status::unimplemented("Feature not supported");

    EXPECT_EQ(status.code(), StatusCode::unimplemented);
    EXPECT_EQ(status.message(), "Feature not supported");
}

TEST(StatusTest, InternalFactory)
{
    Status status = Status::internal("Internal invariant violated");

    EXPECT_EQ(status.code(), StatusCode::internal);
    EXPECT_EQ(status.message(), "Internal invariant violated");
}

TEST(StatusTest, UnavailableFactory)
{
    Status status = Status::unavailable("Service temporarily unavailable");

    EXPECT_EQ(status.code(), StatusCode::unavailable);
    EXPECT_EQ(status.message(), "Service temporarily unavailable");
}

TEST(StatusTest, DataLossFactory)
{
    Status status = Status::dataLoss("Data corruption detected");

    EXPECT_EQ(status.code(), StatusCode::data_loss);
    EXPECT_EQ(status.message(), "Data corruption detected");
}

TEST(StatusTest, UnauthenticatedFactory)
{
    Status status = Status::unauthenticated("Invalid credentials");

    EXPECT_EQ(status.code(), StatusCode::unauthenticated);
    EXPECT_EQ(status.message(), "Invalid credentials");
}

TEST(StatusTest, FactoryWithEmptyMessage)
{
    Status status = Status::resourceExhausted();

    EXPECT_EQ(status.code(), StatusCode::resource_exhausted);
    EXPECT_TRUE(status.message().empty());
}

// ============================================================================
// State inspection tests
// ============================================================================

TEST(StatusTest, IsOkReturnsTrueForOk)
{
    Status status = Status::ok();
    EXPECT_TRUE(status.isOk());
}

TEST(StatusTest, IsOkReturnsFalseForError)
{
    Status status = Status::invalidArgument("error");
    EXPECT_FALSE(status.isOk());
}

TEST(StatusTest, BoolConversionTrueForOk)
{
    Status status = Status::ok();
    EXPECT_TRUE(static_cast<bool>(status));
}

TEST(StatusTest, BoolConversionFalseForError)
{
    Status status = Status::internal("error");
    EXPECT_FALSE(static_cast<bool>(status));
}

TEST(StatusTest, CodeAccessor)
{
    Status status = Status::unavailable("Service down");
    EXPECT_EQ(status.code(), StatusCode::unavailable);
}

TEST(StatusTest, MessageAccessor)
{
    Status status = Status::notFound("Item not found");
    EXPECT_EQ(status.message(), "Item not found");
}

// ============================================================================
// Comparison tests
// ============================================================================

TEST(StatusTest, EqualityWithSameCodeAndMessage)
{
    Status s1 = Status::invalidArgument("Bad value");
    Status s2 = Status::invalidArgument("Bad value");

    EXPECT_EQ(s1, s2);
}

TEST(StatusTest, InequalityWithDifferentCode)
{
    Status s1 = Status::invalidArgument("Error");
    Status s2 = Status::notFound("Error");

    EXPECT_NE(s1, s2);
}

TEST(StatusTest, InequalityWithDifferentMessage)
{
    Status s1 = Status::invalidArgument("Error 1");
    Status s2 = Status::invalidArgument("Error 2");

    EXPECT_NE(s1, s2);
}

TEST(StatusTest, EqualityWithStatusCode)
{
    Status status = Status::resourceExhausted("Queue full");

    EXPECT_TRUE(status == StatusCode::resource_exhausted);
    EXPECT_FALSE(status == StatusCode::ok);
}

TEST(StatusTest, InequalityWithStatusCode)
{
    Status status = Status::aborted("Conflict");

    EXPECT_TRUE(status != StatusCode::ok);
    EXPECT_FALSE(status != StatusCode::aborted);
}

TEST(StatusTest, OkStatusesAreEqual)
{
    Status s1 = Status::ok();
    Status s2 = Status::ok();

    EXPECT_EQ(s1, s2);
    EXPECT_TRUE(s1 == StatusCode::ok);
    EXPECT_TRUE(s2 == StatusCode::ok);
}

// ============================================================================
// Copy and move semantics tests
// ============================================================================

TEST(StatusTest, CopyConstructor)
{
    Status original = Status::notFound("Original message");
    Status copy = original;

    EXPECT_EQ(copy.code(), original.code());
    EXPECT_EQ(copy.message(), original.message());
    EXPECT_EQ(copy, original);
}

TEST(StatusTest, CopyAssignment)
{
    Status original = Status::permissionDenied("Access denied");
    Status copy = Status::ok();

    copy = original;

    EXPECT_EQ(copy.code(), original.code());
    EXPECT_EQ(copy.message(), original.message());
}

TEST(StatusTest, MoveConstructor)
{
    Status original = Status::internal("Internal error");
    std::string original_msg = original.message();

    Status moved = std::move(original);

    EXPECT_EQ(moved.code(), StatusCode::internal);
    EXPECT_EQ(moved.message(), original_msg);
}

TEST(StatusTest, MoveAssignment)
{
    Status original = Status::unavailable("Service down");
    Status moved = Status::ok();

    moved = std::move(original);

    EXPECT_EQ(moved.code(), StatusCode::unavailable);
    EXPECT_EQ(moved.message(), "Service down");
}

// ============================================================================
// String conversion tests
// ============================================================================

TEST(StatusTest, StatusCodeToStringForOk)
{
    EXPECT_STREQ(statusCodeToString(StatusCode::ok), "OK");
}

TEST(StatusTest, StatusCodeToStringForErrors)
{
    EXPECT_STREQ(statusCodeToString(StatusCode::cancelled), "CANCELLED");
    EXPECT_STREQ(statusCodeToString(StatusCode::unknown), "UNKNOWN");
    EXPECT_STREQ(statusCodeToString(StatusCode::invalid_argument), "INVALID_ARGUMENT");
    EXPECT_STREQ(statusCodeToString(StatusCode::deadline_exceeded), "DEADLINE_EXCEEDED");
    EXPECT_STREQ(statusCodeToString(StatusCode::not_found), "NOT_FOUND");
    EXPECT_STREQ(statusCodeToString(StatusCode::already_exists), "ALREADY_EXISTS");
    EXPECT_STREQ(statusCodeToString(StatusCode::permission_denied), "PERMISSION_DENIED");
    EXPECT_STREQ(statusCodeToString(StatusCode::resource_exhausted), "RESOURCE_EXHAUSTED");
    EXPECT_STREQ(statusCodeToString(StatusCode::failed_precondition), "FAILED_PRECONDITION");
    EXPECT_STREQ(statusCodeToString(StatusCode::aborted), "ABORTED");
    EXPECT_STREQ(statusCodeToString(StatusCode::out_of_range), "OUT_OF_RANGE");
    EXPECT_STREQ(statusCodeToString(StatusCode::unimplemented), "UNIMPLEMENTED");
    EXPECT_STREQ(statusCodeToString(StatusCode::internal), "INTERNAL");
    EXPECT_STREQ(statusCodeToString(StatusCode::unavailable), "UNAVAILABLE");
    EXPECT_STREQ(statusCodeToString(StatusCode::data_loss), "DATA_LOSS");
    EXPECT_STREQ(statusCodeToString(StatusCode::unauthenticated), "UNAUTHENTICATED");
}

TEST(StatusTest, ToStringForOkStatus)
{
    Status status = Status::ok();
    EXPECT_EQ(status.toString(), "OK");
}

TEST(StatusTest, ToStringWithMessage)
{
    Status status = Status::invalidArgument("Invalid input value");
    EXPECT_EQ(status.toString(), "INVALID_ARGUMENT: Invalid input value");
}

TEST(StatusTest, ToStringWithoutMessage)
{
    Status status = Status::resourceExhausted();
    EXPECT_EQ(status.toString(), "RESOURCE_EXHAUSTED");
}

// ============================================================================
// Usage pattern tests
// ============================================================================

TEST(StatusTest, UsedAsReturnValue)
{
    auto validateAge = [](int age) -> Status {
        if (age < 0) {
            return Status::invalidArgument("Age cannot be negative");
        }
        if (age > 150) {
            return Status::outOfRange("Age exceeds maximum");
        }
        return Status::ok();
    };

    EXPECT_TRUE(validateAge(25).isOk());
    EXPECT_EQ(validateAge(-1).code(), StatusCode::invalid_argument);
    EXPECT_EQ(validateAge(200).code(), StatusCode::out_of_range);
}

TEST(StatusTest, UsedInConditionals)
{
    Status status = Status::notFound("Item not found");

    if (!status.isOk()) {
        EXPECT_EQ(status.code(), StatusCode::not_found);
    } else {
        FAIL() << "Should not reach here";
    }
}

TEST(StatusTest, UsedInBoolContext)
{
    Status ok_status = Status::ok();
    Status err_status = Status::internal("Error");

    if (ok_status) {
        SUCCEED();
    } else {
        FAIL() << "OK status should convert to true";
    }

    if (!err_status) {
        SUCCEED();
    } else {
        FAIL() << "Error status should convert to false";
    }
}

// ============================================================================
// Compile-time tests
// ============================================================================

TEST(StatusTest, DefaultStatusIsOk)
{
    Status status;
    EXPECT_TRUE(status.isOk());
    EXPECT_EQ(status.code(), StatusCode::ok);
}

TEST(StatusTest, OkFactoryIsOk)
{
    Status status = Status::ok();
    EXPECT_TRUE(status.isOk());
    EXPECT_TRUE(static_cast<bool>(status));
}

// ============================================================================
// Edge cases
// ============================================================================

TEST(StatusTest, LongErrorMessage)
{
    std::string long_msg(1000, 'x');
    Status status = Status::internal(long_msg);

    EXPECT_EQ(status.message(), long_msg);
    EXPECT_EQ(status.message().size(), 1000);
}

TEST(StatusTest, EmptyMessageDoesNotAppearInToString)
{
    Status status = Status::cancelled("");
    EXPECT_EQ(status.toString(), "CANCELLED");
}

TEST(StatusTest, MultipleOperationsOnSameStatus)
{
    Status status = Status::unavailable("Temporary failure");

    // Multiple reads should work
    EXPECT_EQ(status.code(), StatusCode::unavailable);
    EXPECT_EQ(status.code(), StatusCode::unavailable);
    EXPECT_EQ(status.message(), "Temporary failure");
    EXPECT_EQ(status.message(), "Temporary failure");
    EXPECT_FALSE(status.isOk());
    EXPECT_FALSE(status.isOk());
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
