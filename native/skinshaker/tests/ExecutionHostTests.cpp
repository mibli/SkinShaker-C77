#include "ExecutionHost.hpp"

#include <ironfixer/NativeExecutionBoundary.hpp>
#include <ironfixer/NativeFlightRegistry.hpp>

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

TEST(ExecutionHostTest, TypedNativeRequestCrossesVerifiedContextAndResumesWorker)
{
    std::promise<void> dispatched;
    auto ready = dispatched.get_future();
    std::promise<Pipeline::Outcome> completed;
    auto outcome = completed.get_future();
    std::thread::id workerThread;
    IronFixer::NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    ExecutionHost host;
    const auto engineThread = std::this_thread::get_id();
    const auto post = boundary.GetPoster();

    // Signal only after a real boundary request has been accepted.
    IronFixer::PostNativeTask observedPost = [post, &dispatched](IronFixer::NativeTask task) {
        const auto accepted = post(std::move(task));
        dispatched.set_value();
        return accepted;
    };
    Pipeline pipeline(
        {[&workerThread, engineThread, observedPost](Context& context) -> Step {
            workerThread = std::this_thread::get_id();
            EXPECT_NE(workerThread, engineThread);
            return context.Await<IronFixer::NativeResult<int>>(
                IronFixer::MakeNativeRequest(
                    observedPost,
                    [recipe = context.GetRecipe(), engineThread](const IronFixer::LifecycleToken&) {
                        EXPECT_EQ(std::this_thread::get_id(), engineThread);
                        return recipe.value + 1;
                    }),
                [&workerThread](Context& resumed, IronFixer::NativeResult<int> result) -> Step {
                    EXPECT_EQ(std::this_thread::get_id(), workerThread);
                    resumed.GetPayload().value = std::get<int>(result);
                    return IronFixer::Advance{};
                });
        }},
        Finalize);
    auto operation = host.Submit(pipeline, Recipe{41}, {}, [&](auto result) {
        EXPECT_EQ(std::this_thread::get_id(), workerThread);
        completed.set_value(std::move(result));
    });
    ASSERT_TRUE(operation);
    ASSERT_EQ(ready.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(outcome.wait_for(std::chrono::seconds(0)), std::future_status::timeout);
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    ASSERT_EQ(outcome.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(std::get<int>(outcome.get()), 42);
    host.RequestShutdown();
    boundary.Close();
    host.Join();
}

TEST(ExecutionHostTest, ShutdownWithQueuedNativeRequestNeedsNoEnginePump)
{
    std::promise<void> dispatched;
    auto ready = dispatched.get_future();
    std::promise<Pipeline::Outcome> completed;
    auto outcome = completed.get_future();
    IronFixer::NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    ExecutionHost host;
    const auto post = boundary.GetPoster();
    IronFixer::PostNativeTask observedPost = [post, &dispatched](IronFixer::NativeTask task) {
        const auto accepted = post(std::move(task));
        dispatched.set_value();
        return accepted;
    };

    Pipeline pipeline({[observedPost](Context& context) -> Step {
                          context.GetPayload().value = context.GetRecipe().value;
                          return context.Await<IronFixer::NativeResult<int>>(
                              IronFixer::MakeNativeRequest(
                                  observedPost,
                                  [](const IronFixer::LifecycleToken&) {
                                      ADD_FAILURE() << "Queued native work ran during shutdown";
                                      return 0;
                                  }),
                              [](Context&, IronFixer::NativeResult<int>) -> Step {
                                  ADD_FAILURE() << "Cancelled operation resumed";
                                  return IronFixer::Advance{};
                              });
                      }},
                      Finalize);
    auto operation = host.Submit(pipeline, Recipe{42}, {},
                                 [&](auto result) { completed.set_value(std::move(result)); });
    ASSERT_TRUE(operation);
    ASSERT_EQ(ready.wait_for(timeout), std::future_status::ready);
    host.RequestShutdown();
    boundary.Close();
    ASSERT_EQ(outcome.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(std::get<Cancelled>(outcome.get()).partial.value, 42);
    host.Join();
}

struct FlightEvidence {
    bool fenceComplete = false;
    bool retired = false;
    bool maySubmit = true;
};

struct TestFlightBacking {
    std::shared_ptr<FlightEvidence> evidence;

    ~TestFlightBacking()
    {
        if (evidence) {
            EXPECT_TRUE(evidence->fenceComplete);
            evidence->retired = true;
        }
    }
};

TEST(ExecutionHostTest, WorkerCancellationAndJoinDoNotRetireOutstandingNativeBacking)
{
    std::promise<void> dispatched;
    auto ready = dispatched.get_future();
    std::promise<Pipeline::Outcome> completed;
    auto outcome = completed.get_future();
    const auto evidence = std::make_shared<FlightEvidence>();
    IronFixer::NativeExecutionBoundary boundary;
    IronFixer::NativeFlightRegistry registry;
    ASSERT_TRUE(boundary.Activate());
    ASSERT_TRUE(registry.Activate());
    ExecutionHost host;
    const auto factory = registry.GetRequestFactory();
    const auto post = boundary.GetPoster();
    IronFixer::PostNativeTask observedPost = [post, &dispatched](IronFixer::NativeTask task) {
        const auto accepted = post(std::move(task));
        dispatched.set_value();
        return accepted;
    };

    Pipeline pipeline({[factory, observedPost, evidence](Context& context) -> Step {
                          context.GetPayload().value = context.GetRecipe().value;
                          return context.Await<IronFixer::NativeResult<int>>(
                              factory.MakeFlightRequest<TestFlightBacking>(
                                  observedPost,
                                  [evidence](TestFlightBacking& backing,
                                             const IronFixer::LifecycleToken&) noexcept {
                                      backing.evidence = evidence;
                                  },
                                  [](TestFlightBacking& backing, const IronFixer::LifecycleToken&,
                                     bool maySubmit) noexcept {
                                      backing.evidence->maySubmit = maySubmit;
                                      return backing.evidence->fenceComplete;
                                  },
                                  [](TestFlightBacking&) {
                                      ADD_FAILURE() << "Cancelled flight collected a result";
                                      return 0;
                                  }),
                              [](Context&, IronFixer::NativeResult<int>) -> Step {
                                  ADD_FAILURE() << "Cancelled flight resumed the operation";
                                  return IronFixer::Advance{};
                              });
                      }},
                      Finalize);

    auto operation = host.Submit(pipeline, Recipe{42}, {},
                                 [&](auto result) { completed.set_value(std::move(result)); });
    ASSERT_TRUE(operation);
    ASSERT_EQ(ready.wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_FALSE(registry.IsDrained());
    EXPECT_EQ(registry.Poll(1).pending, 1U);

    host.RequestShutdown();
    registry.CloseAdmission();
    boundary.Close();
    const auto status = outcome.wait_for(timeout);
    EXPECT_EQ(status, std::future_status::ready);

    if (status == std::future_status::ready) {
        EXPECT_EQ(std::get<Cancelled>(outcome.get()).partial.value, 42);
    }

    host.Join();
    EXPECT_EQ(registry.Poll(1).pending, 1U);
    EXPECT_FALSE(evidence->maySubmit);
    EXPECT_FALSE(evidence->retired);

    // The verified context is still being manually pumped even after the value worker joined.
    // The real game shutdown/hot-unload fence is not established by this test.
    evidence->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_TRUE(evidence->retired);
    EXPECT_TRUE(registry.IsDrained());
}

} // namespace
} // namespace SkinShaker
