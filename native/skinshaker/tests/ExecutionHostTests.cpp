#include "ExecutionHost.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <optional>
#include <thread>
#include <utility>

namespace SkinShaker {
namespace {

struct Recipe {
    int value;
};

struct Payload {
    int value = 0;
};

enum class Failure : std::uint8_t { NotFound };
using Pipeline = IronFixer::Pipeline<Recipe, Payload, int, Failure>;
using Context = Pipeline::Context;
using Step = IronFixer::StageResult<Failure>;
using Cancelled = IronFixer::Cancelled<Payload>;
using Notify = std::function<void(int)>;

constexpr auto timeout = std::chrono::seconds(5);

int Finalize(Payload&& payload)
{
    return payload.value;
}

Pipeline MakeSuspendedPipeline(std::promise<Notify>& dispatched)
{
    return Pipeline({[&dispatched](Context& context) -> Step {
                        context.GetPayload().value = context.GetRecipe().value;
                        return context.Await<int>(
                            [&dispatched](const IronFixer::LifecycleToken&, Notify complete) {
                                dispatched.set_value(std::move(complete));
                                return true;
                            },
                            [](Context& resumed, int value) -> Step {
                                resumed.GetPayload().value += value;
                                return IronFixer::Advance{};
                            });
                    }},
                    Finalize);
}

TEST(ExecutionHostTest, SubmitsAndDeliversOnDedicatedWorker)
{
    std::promise<Pipeline::Outcome> completed;
    auto outcome = completed.get_future();
    const auto caller = std::this_thread::get_id();
    std::thread::id stageThread;
    ExecutionHost host;

    Pipeline pipeline({[&stageThread, caller](Context& context) -> Step {
                          stageThread = std::this_thread::get_id();
                          EXPECT_NE(stageThread, caller);
                          context.GetPayload().value = context.GetRecipe().value;
                          return IronFixer::Advance{};
                      }},
                      Finalize);
    auto operation = host.Submit(pipeline, Recipe{42}, {}, [&](auto result) {
        EXPECT_EQ(std::this_thread::get_id(), stageThread);
        completed.set_value(std::move(result));
    });

    ASSERT_TRUE(operation);
    ASSERT_EQ(outcome.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(std::get<int>(outcome.get()), 42);
    host.Join();
}

TEST(ExecutionHostTest, IndividualCancellationDoesNotCancelOtherOperations)
{
    std::promise<Notify> dispatchedFirst;
    std::promise<Notify> dispatchedSecond;
    auto firstReady = dispatchedFirst.get_future();
    auto secondReady = dispatchedSecond.get_future();
    std::promise<Pipeline::Outcome> completedFirst;
    std::promise<Pipeline::Outcome> completedSecond;
    auto firstResult = completedFirst.get_future();
    auto secondResult = completedSecond.get_future();
    ExecutionHost host;

    auto first = host.Submit(MakeSuspendedPipeline(dispatchedFirst), Recipe{5}, {},
                             [&](auto result) { completedFirst.set_value(std::move(result)); });
    auto second = host.Submit(MakeSuspendedPipeline(dispatchedSecond), Recipe{8}, {},
                              [&](auto result) { completedSecond.set_value(std::move(result)); });
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    ASSERT_EQ(firstReady.wait_for(timeout), std::future_status::ready);
    ASSERT_EQ(secondReady.wait_for(timeout), std::future_status::ready);
    first.reset(); // Consumer RAII cancellation does not stop the host scope.

    ASSERT_EQ(firstResult.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(std::get<Cancelled>(firstResult.get()).partial.value, 5);
    firstReady.get()(100); // Late notification is ignored.
    secondReady.get()(3);
    ASSERT_EQ(secondResult.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(std::get<int>(secondResult.get()), 11);
    host.Join();
}

TEST(ExecutionHostTest, ShutdownCancelsSuspendedOperationsBeforeQueueCloses)
{
    std::promise<Notify> dispatchedFirst;
    std::promise<Notify> dispatchedSecond;
    auto firstReady = dispatchedFirst.get_future();
    auto secondReady = dispatchedSecond.get_future();
    std::promise<Pipeline::Outcome> completedFirst;
    std::promise<Pipeline::Outcome> completedSecond;
    auto firstResult = completedFirst.get_future();
    auto secondResult = completedSecond.get_future();
    std::atomic_int completions{0};
    std::optional<IronFixer::OperationHandle> first;
    std::optional<IronFixer::OperationHandle> second;
    Notify notifyFirst;
    Notify notifySecond;

    {
        ExecutionHost host;
        const auto firstPipeline = MakeSuspendedPipeline(dispatchedFirst);
        const auto secondPipeline = MakeSuspendedPipeline(dispatchedSecond);
        first = host.Submit(firstPipeline, Recipe{5}, {}, [&](auto result) {
            ++completions;
            completedFirst.set_value(std::move(result));
        });
        second = host.Submit(secondPipeline, Recipe{8}, {}, [&](auto result) {
            ++completions;
            completedSecond.set_value(std::move(result));
        });
        ASSERT_TRUE(first);
        ASSERT_TRUE(second);
        ASSERT_EQ(firstReady.wait_for(timeout), std::future_status::ready);
        ASSERT_EQ(secondReady.wait_for(timeout), std::future_status::ready);
        notifyFirst = firstReady.get();
        notifySecond = secondReady.get();

        host.RequestShutdown();
        EXPECT_FALSE(host.Submit(firstPipeline, Recipe{9}, {}, [](auto) { ADD_FAILURE(); }));
        ASSERT_EQ(firstResult.wait_for(timeout), std::future_status::ready);
        ASSERT_EQ(secondResult.wait_for(timeout), std::future_status::ready);
        EXPECT_EQ(std::get<Cancelled>(firstResult.get()).partial.value, 5);
        EXPECT_EQ(std::get<Cancelled>(secondResult.get()).partial.value, 8);
        host.Join();
        host.Join(); // Idempotent.
    }

    // Both consumer handles and fake-provider callbacks may outlive the host object.
    // This does not simulate unloading a DLL with outstanding native callbacks.
    if (!first || !second) {
        FAIL() << "Expected retained consumer handles";
    }
    EXPECT_FALSE(first->IsActive());
    EXPECT_FALSE(second->IsActive());
    notifyFirst(1);
    notifySecond(2);
    EXPECT_EQ(completions.load(), 2);
}

TEST(ExecutionHostTest, RejectedSubmissionDoesNotPreventIdleShutdown)
{
    ExecutionHost host;
    const Pipeline incomplete({}, {});
    EXPECT_FALSE(host.Submit(incomplete, Recipe{0}, {}, [](auto) { ADD_FAILURE(); }));
    host.RequestShutdown();
    host.Join();
}

} // namespace
} // namespace SkinShaker
