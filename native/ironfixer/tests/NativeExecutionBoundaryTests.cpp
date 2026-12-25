#include <ironfixer/NativeExecutionBoundary.hpp>

#include <gtest/gtest.h>

#include <stdexcept>
#include <thread>
#include <vector>

namespace IronFixer {
namespace {

TEST(NativeExecutionBoundaryTest, RequiresActivationAndRejectsAnExpiredPoster)
{
    PostNativeTask post;

    {
        NativeExecutionBoundary boundary;
        post = boundary.GetPoster();
        EXPECT_FALSE(post([](NativeAccess) { ADD_FAILURE(); }));
        EXPECT_EQ(boundary.Pump(1).status, NativePumpStatus::Inactive);
        ASSERT_TRUE(boundary.Activate());
        EXPECT_FALSE(boundary.Activate());
        boundary.Close();
        EXPECT_FALSE(boundary.Activate());
        EXPECT_FALSE(post([](NativeAccess) { ADD_FAILURE(); }));
    }

    EXPECT_FALSE(post([](NativeAccess) { ADD_FAILURE(); }));
}

TEST(NativeExecutionBoundaryTest, OnlyBoundThreadPumpsWithinBudget)
{
    const auto contextThread = std::this_thread::get_id();
    std::vector<int> values;
    NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    const auto post = boundary.GetPoster();

    std::jthread submitter([&] {
        ASSERT_TRUE(post([&](NativeAccess access) {
            EXPECT_EQ(access, NativeAccess::Available);
            EXPECT_EQ(std::this_thread::get_id(), contextThread);
            values.push_back(1);
        }));
        ASSERT_TRUE(post([&](NativeAccess access) {
            EXPECT_EQ(access, NativeAccess::Available);
            values.push_back(2);
        }));
        EXPECT_EQ(boundary.Pump(2).status, NativePumpStatus::WrongThread);
    });
    submitter.join();

    EXPECT_TRUE(values.empty());
    EXPECT_EQ(boundary.Pump(0).processed, 0U);
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_EQ(values, (std::vector<int>{1}));
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_EQ(values, (std::vector<int>{1, 2}));
    EXPECT_EQ(boundary.Pump(1).processed, 0U);
}

TEST(NativeExecutionBoundaryTest, CloseNotifiesQueuedAndRejectedRequestsWithoutNativeWork)
{
    std::vector<NativeResult<int>> results;
    NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    const auto post = boundary.GetPoster();
    auto work = [](const LifecycleToken&) {
        ADD_FAILURE() << "Unavailable context executed native work";
        return 0;
    };
    auto complete = [&](auto value) { results.push_back(std::move(value)); };

    ASSERT_TRUE(MakeNativeRequest(post, work)({}, complete));
    EXPECT_TRUE(results.empty());
    boundary.Close();
    ASSERT_EQ(results.size(), 1U);
    EXPECT_EQ(std::get<NativeRequestError>(results.front()),
              NativeRequestError::ContextUnavailable);
    ASSERT_TRUE(MakeNativeRequest(post, work)({}, complete));
    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(std::get<NativeRequestError>(results.back()), NativeRequestError::ContextUnavailable);
    boundary.Close();
    EXPECT_EQ(results.size(), 2U);
}

TEST(NativeExecutionBoundaryTest, CancellationBeforePumpSkipsNativeWork)
{
    NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    std::stop_source scope;
    auto request = MakeNativeRequest(boundary.GetPoster(), [](const LifecycleToken&) {
        ADD_FAILURE() << "Cancelled native work ran";
        return 0;
    });
    ASSERT_TRUE(request(scope.get_token(), [](auto) { ADD_FAILURE(); }));
    (void)scope.request_stop();
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
}

TEST(NativeExecutionBoundaryTest, NativeCppExceptionIsATypedResultAndNextRequestRuns)
{
    std::vector<NativeResult<int>> results;
    NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    const auto post = boundary.GetPoster();
    auto complete = [&](auto value) { results.push_back(std::move(value)); };

    ASSERT_TRUE(MakeNativeRequest(post, [](const LifecycleToken&) -> int {
        throw std::runtime_error("fake native read failure");
    })({}, complete));
    ASSERT_TRUE(MakeNativeRequest(post, [](const LifecycleToken&) { return 7; })({}, complete));
    EXPECT_EQ(boundary.Pump(2).processed, 2U);
    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(std::get<NativeRequestError>(results.front()),
              NativeRequestError::UnexpectedException);
    EXPECT_EQ(std::get<int>(results.back()), 7);
}

} // namespace
} // namespace IronFixer
