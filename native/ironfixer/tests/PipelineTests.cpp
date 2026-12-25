#include <ironfixer/Pipeline.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace IronFixer {
namespace {

struct Recipe {
    int initial;
};

struct Payload {
    std::vector<int> values;
};

enum class Failure : std::uint8_t { NotFound };
using Result = std::vector<int>;
using TestPipeline = Pipeline<Recipe, Payload, Result, Failure>;
using Context = TestPipeline::Context;
using Step = StageResult<Failure>;

Result Finalize(Payload&& payload)
{
    return std::move(payload.values);
}

// GoogleTest assertions do not establish optional-value validity for clang-tidy.
template <class Value> Value& Checked(std::optional<Value>& value)
{
    if (!value) {
        throw std::logic_error("Expected an engaged test value");
    }
    return *value;
}

class PipelineTest : public testing::Test {
  protected:
    ExecutionQueue worker;
    ExecutionQueue engine;
    std::optional<TestPipeline::Outcome> outcome;
    int completions = 0;

    auto Start(const TestPipeline& pipeline, int initial = 1)
    {
        return pipeline.Start(Recipe{initial}, Payload{}, worker.GetPoster(), [this](auto result) {
            ++completions;
            outcome.emplace(std::move(result));
        });
    }

    void DrainWorker()
    {
        while (worker.RunOne()) {
        }
    }
};

TEST_F(PipelineTest, ProgressesInOrderAndFinalizesOnWorker)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                               context.GetPayload().values.push_back(context.GetRecipe().initial);
                               return Advance{};
                           },
                           [](Context& context) -> Step {
                               context.GetPayload().values.push_back(2);
                               return Advance{};
                           }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    EXPECT_TRUE(Checked(handle).IsActive());
    EXPECT_FALSE(outcome);
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{1, 2}));
    EXPECT_FALSE(Checked(handle).IsActive());
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, TerminalOutcomeInvalidatesRetainedLifecycleToken)
{
    LifecycleToken token;
    TestPipeline pipeline({[&token](Context& context) -> Step {
                              token = context.GetToken();
                              EXPECT_FALSE(token.stop_requested());
                              return Advance{};
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_TRUE(std::holds_alternative<Result>(Checked(outcome)));
    EXPECT_TRUE(token.stop_requested());
    EXPECT_FALSE(Checked(handle).IsActive());
}

TEST_F(PipelineTest, AlreadyStoppedScopeCancelsBeforeFirstStage)
{
    TestPipeline pipeline({[](Context&) -> Step {
                              ADD_FAILURE() << "Stage advanced in a stopped scope";
                              return Advance{};
                          }},
                          Finalize);
    std::stop_source scope;
    (void)scope.request_stop();
    auto handle = pipeline.Start(
        {1}, {}, worker.GetPoster(),
        [this](auto result) {
            ++completions;
            outcome.emplace(std::move(result));
        },
        scope.get_token());
    ASSERT_TRUE(handle);
    EXPECT_FALSE(outcome);
    DrainWorker();
    EXPECT_TRUE(std::holds_alternative<Cancelled<Payload>>(Checked(outcome)));
    EXPECT_EQ(completions, 1);
    EXPECT_FALSE(Checked(handle).IsActive());
}

TEST_F(PipelineTest, FailurePreservesPartialPayloadAndStopsLaterStages)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                               context.GetPayload().values.push_back(1);
                               return Advance{};
                           },
                           [](Context& context) -> Step {
                               context.GetPayload().values.push_back(2);
                               return StageFailure<Failure>{Failure::NotFound};
                           },
                           [](Context&) -> Step {
                               ADD_FAILURE() << "Stage after failure ran";
                               return Advance{};
                           }},
                          [](Payload&&) -> Result {
                              ADD_FAILURE() << "Success finalizer ran";
                              return {};
                          });
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    const auto& failure = std::get<TestPipeline::Failed>(Checked(outcome));
    EXPECT_EQ(failure.stageIndex, 1U);
    EXPECT_EQ(std::get<Failure>(failure.reason), Failure::NotFound);
    EXPECT_EQ(failure.partial.values, (Result{1, 2}));
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, SuspendsAndResumesSameStageMoreThanOnce)
{
    auto postEngine = engine.GetPoster();
    TestPipeline pipeline(
        {[postEngine](Context& context) -> Step {
             return context.Await<int>(
                 [postEngine](const LifecycleToken&, const auto& complete) {
                     return postEngine([complete] { complete(5); });
                 },
                 [postEngine](Context& resumed, int value) -> Step {
                     resumed.GetPayload().values.push_back(value);
                     return resumed.Await<int>(
                         [postEngine](const LifecycleToken&, const auto& complete) {
                             return postEngine([complete] { complete(6); });
                         },
                         [](Context& again, int next) -> Step {
                             again.GetPayload().values.push_back(next);
                             return Advance{};
                         });
                 });
         },
         [](Context& context) -> Step {
             context.GetPayload().values.push_back(7);
             return Advance{};
         }},
        Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    EXPECT_FALSE(outcome);
    ASSERT_TRUE(engine.RunOne());
    EXPECT_FALSE(outcome);
    DrainWorker();
    EXPECT_FALSE(outcome);
    ASSERT_TRUE(engine.RunOne());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{5, 6, 7}));
}

TEST_F(PipelineTest, InlineAndDuplicateNotificationsOnlyResumeOnce)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                              return context.Await<int>(
                                  [](const LifecycleToken&, const auto& complete) {
                                      complete(3);
                                      complete(99);
                                      return true;
                                  },
                                  [](Context& resumed, int value) -> Step {
                                      resumed.GetPayload().values.push_back(value);
                                      return Advance{};
                                  });
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    ASSERT_TRUE(worker.RunOne());
    EXPECT_FALSE(outcome); // Even a synchronous notification posts a fresh worker continuation.
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{3}));
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, CancellationWhileSuspendedPreservesPartialValuesAndDoesNotWaitForEngine)
{
    auto postEngine = engine.GetPoster();
    auto nativeBacking = std::make_shared<int>(17);
    std::weak_ptr<int> backing = nativeBacking;
    TestPipeline pipeline(
        {[postEngine, nativeBacking](Context& context) -> Step {
            context.GetPayload().values.push_back(4);
            return context.Await<int>(
                [postEngine, nativeBacking](const LifecycleToken&, const auto& complete) {
                    return postEngine([nativeBacking, complete] { complete(*nativeBacking); });
                },
                [](Context&, int) -> Step {
                    ADD_FAILURE() << "Cancelled continuation ran";
                    return Advance{};
                });
        }},
        Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    // The test simulates independent native work with a plain value lease, not SDK objects.
    nativeBacking.reset();
    pipeline = TestPipeline({}, Finalize);
    Checked(handle).Cancel();
    EXPECT_FALSE(Checked(handle).IsActive());
    handle.reset();
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Cancelled<Payload>>(Checked(outcome)).partial.values, (Result{4}));
    EXPECT_FALSE(backing.expired());
    ASSERT_TRUE(engine.RunOne());
    EXPECT_TRUE(backing.expired());
    DrainWorker();
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, DestroyedAndReplacedHandlesCancelTheirOwnInvocation)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                              context.GetPayload().values.push_back(context.GetRecipe().initial);
                              return Advance{};
                          }},
                          Finalize);
    auto first = Start(pipeline, 1);
    auto second = Start(pipeline, 2);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    Checked(first) = std::move(Checked(second));
    EXPECT_FALSE(Checked(second).IsActive());
    second.reset();
    DrainWorker();
    EXPECT_EQ(completions, 2);
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{2}));
    auto third = Start(pipeline, 3);
    ASSERT_TRUE(third.has_value());
    third.reset();
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_TRUE(std::holds_alternative<Cancelled<Payload>>(Checked(outcome)));
    EXPECT_EQ(completions, 3);
}

TEST_F(PipelineTest, CancellationAfterNotificationBeforeResumptionDiscardsContinuation)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                              return context.Await<int>(
                                  [](const LifecycleToken&, const auto& complete) {
                                      complete(3);
                                      return true;
                                  },
                                  [](Context&, int) -> Step {
                                      ADD_FAILURE() << "Cancelled continuation ran";
                                      return Advance{};
                                  });
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    ASSERT_TRUE(worker.RunOne());
    Checked(handle).Cancel();
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_TRUE(std::holds_alternative<Cancelled<Payload>>(Checked(outcome)));
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, ConcurrentNotificationsOnlyDeliverOneOwnedValue)
{
    std::function<void(int)> complete;
    TestPipeline pipeline({[&complete](Context& context) -> Step {
                              return context.Await<int>(
                                  [&complete](const LifecycleToken&, auto callback) {
                                      complete = std::move(callback);
                                      return true;
                                  },
                                  [](Context& resumed, int value) -> Step {
                                      resumed.GetPayload().values.push_back(value);
                                      return Advance{};
                                  });
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    ASSERT_TRUE(complete);
    std::jthread first([complete] { complete(5); });
    std::jthread second([complete] { complete(6); });
    first.join();
    second.join();
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    const auto& values = std::get<Result>(Checked(outcome));
    ASSERT_EQ(values.size(), 1U);
    EXPECT_TRUE(values.front() == 5 || values.front() == 6);
    EXPECT_EQ(completions, 1);
}

TEST(PipelineExecutionTest, CrossContextValueRequestResumesOnDedicatedWorker)
{
    ExecutionQueue workerQueue;
    ExecutionQueue engineQueue;
    std::promise<void> dispatched;
    auto ready = dispatched.get_future();
    std::promise<TestPipeline::Outcome> completed;
    auto result = completed.get_future();
    const auto engineThread = std::this_thread::get_id();
    std::jthread worker([&](const std::stop_token& stop) { workerQueue.Run(stop); });
    const auto workerThread = worker.get_id();
    auto postEngine = engineQueue.GetPoster();

    TestPipeline pipeline(
        {[&dispatched, postEngine, engineThread, workerThread](Context& context) -> Step {
            EXPECT_EQ(std::this_thread::get_id(), workerThread);
            return context.Await<int>(
                [&dispatched, postEngine, engineThread](const LifecycleToken& token,
                                                        const auto& complete) {
                    const auto accepted = postEngine([token, complete, engineThread] {
                        EXPECT_EQ(std::this_thread::get_id(), engineThread);
                        EXPECT_FALSE(token.stop_requested());
                        complete(8);
                    });
                    dispatched.set_value();
                    return accepted;
                },
                [workerThread](Context& resumed, int value) -> Step {
                    EXPECT_EQ(std::this_thread::get_id(), workerThread);
                    resumed.GetPayload().values.push_back(value);
                    return Advance{};
                });
        }},
        Finalize);
    auto handle = pipeline.Start({1}, {}, workerQueue.GetPoster(), [&](auto outcome) {
        EXPECT_EQ(std::this_thread::get_id(), workerThread);
        completed.set_value(std::move(outcome));
    });
    ASSERT_TRUE(handle.has_value());
    ASSERT_EQ(ready.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    ASSERT_TRUE(engineQueue.RunOne());
    ASSERT_EQ(result.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_EQ(std::get<Result>(result.get()), (Result{8}));
    EXPECT_FALSE(Checked(handle).IsActive());
    workerQueue.Close();
    worker.join();
}

TEST_F(PipelineTest, ClosedWorkerRejectsStartWithoutInlineCompletion)
{
    TestPipeline pipeline({}, Finalize);
    worker.Close();
    EXPECT_FALSE(Start(pipeline));
    EXPECT_FALSE(outcome);
    EXPECT_EQ(completions, 0);
}

TEST_F(PipelineTest, FailedContinuationReturnsItsPartialPayload)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                              context.GetPayload().values.push_back(1);
                              return context.Await<int>(
                                  [](const LifecycleToken&, const auto& complete) {
                                      complete(2);
                                      return true;
                                  },
                                  [](Context& resumed, int value) -> Step {
                                      resumed.GetPayload().values.push_back(value);
                                      return StageFailure<Failure>{Failure::NotFound};
                                  });
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    const auto& failure = std::get<TestPipeline::Failed>(Checked(outcome));
    EXPECT_EQ(failure.stageIndex, 0U);
    EXPECT_EQ(std::get<Failure>(failure.reason), Failure::NotFound);
    EXPECT_EQ(failure.partial.values, (Result{1, 2}));
    EXPECT_EQ(completions, 1);
}

TEST_F(PipelineTest, RejectedRequestIsTypedFailure)
{
    TestPipeline pipeline({[](Context& context) -> Step {
                              return context.Await<int>(
                                  [](const LifecycleToken&, const auto&) { return false; },
                                  [](Context&, int) -> Step { return Advance{}; });
                          }},
                          Finalize);
    auto handle = Start(pipeline);
    ASSERT_TRUE(handle.has_value());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<PipelineError>(std::get<TestPipeline::Failed>(Checked(outcome)).reason),
              PipelineError::RequestRejected);
}

TEST_F(PipelineTest, IndependentInvocationsCanInterleaveWithSuspendedWork)
{
    std::function<void(int)> complete;
    TestPipeline pipeline({[&complete](Context& context) -> Step {
                              if (context.GetRecipe().initial == 1) {
                                  return context.Await<int>(
                                      [&complete](const LifecycleToken&, auto callback) {
                                          complete = std::move(callback);
                                          return true;
                                      },
                                      [](Context& resumed, int value) -> Step {
                                          resumed.GetPayload().values.push_back(value);
                                          return Advance{};
                                      });
                              }

                              context.GetPayload().values.push_back(context.GetRecipe().initial);
                              return Advance{};
                          }},
                          Finalize);
    auto first = Start(pipeline, 1);
    auto second = Start(pipeline, 2);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    DrainWorker();
    ASSERT_TRUE(outcome.has_value());
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{2}));
    EXPECT_TRUE(Checked(first).IsActive());
    ASSERT_TRUE(complete);
    complete(10);
    DrainWorker();
    EXPECT_EQ(std::get<Result>(Checked(outcome)), (Result{10}));
    EXPECT_EQ(completions, 2);
}

} // namespace
} // namespace IronFixer
