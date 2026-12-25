#pragma once

#include <ironfixer/ExecutionQueue.hpp>
#include <ironfixer/OperationHandle.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace IronFixer {

struct Advance {};

struct Awaiting {};

template <class Failure> struct StageFailure {
    Failure reason;
};

/** Execution contract errors, separate from domain failures. */
enum class PipelineError : std::uint8_t {
    RequestRejected,
    InvalidStageResult,
    UnexpectedException,
};

template <class Failure>
using StageResult = std::variant<Advance, Awaiting, StageFailure<Failure>, PipelineError>;

/** Terminal failure preserves the accumulated value payload and failed stage index. */
template <class Payload, class Failure> struct OperationFailure {
    std::size_t stageIndex;
    std::variant<Failure, PipelineError> reason;
    Payload partial;
};

template <class Payload> struct Cancelled {
    Payload partial;
};

template <class Recipe, class Payload, class Failure> class StageContext;

template <class Recipe, class Payload, class Failure>
using Stage = std::function<StageResult<Failure>(StageContext<Recipe, Payload, Failure>&)>;

/** Worker-only view for one stage call. Never retain this context or its references across Await.
 */
template <class Recipe, class Payload, class Failure> class StageContext {
  public:
    using StageType = Stage<Recipe, Payload, Failure>;
    using ResumePoster = std::function<void(StageType)>;

    StageContext(const StageContext&) = delete;
    StageContext& operator=(const StageContext&) = delete;

    /** [WorkerThread] The immutable operation request. */
    [[nodiscard]] const Recipe& GetRecipe() const noexcept
    {
        return recipe;
    }

    /** [WorkerThread] Mutable, operation-local value data. */
    [[nodiscard]] Payload& GetPayload() noexcept
    {
        return payload;
    }

    /** [WorkerThread] Read-only token for cooperative cancellation at native boundaries. */
    [[nodiscard]] LifecycleToken GetToken() const noexcept
    {
        return token;
    }

    /**
     * [WorkerThread] Register one continuation before dispatching a typed value request.
     * Request(token, completion) must enqueue/submit without waiting and return acceptance.
     * completion(Value) is thread-safe, one-shot, and queues the continuation on the worker.
     * Resume receives a fresh context and the owned result; no engine object may cross here.
     */
    template <class Value, class Request, class Resume>
    [[nodiscard]] StageResult<Failure> Await(Request&& request, Resume&& resume)
    {
        if (token.stop_requested()) {
            return Advance{};
        }

        auto postResume = registerAwait();
        auto continuation = std::make_shared<std::decay_t<Resume>>(std::forward<Resume>(resume));
        auto posted = std::make_shared<std::atomic_bool>(false);
        std::function<void(Value)> completion = [postResume = std::move(postResume), continuation,
                                                 posted](Value value) {
            if (posted->exchange(true)) {
                return;
            }

            // Keep the callable copyable for C++20 std::function, even for move-only values.
            auto owned = std::make_shared<Value>(std::move(value));
            postResume([continuation, owned](StageContext& context) {
                return std::invoke(*continuation, context, std::move(*owned));
            });
        };

        if (token.stop_requested()) {
            return Awaiting{};
        }

        if (!std::invoke(std::forward<Request>(request), token, std::move(completion))) {
            return PipelineError::RequestRejected;
        }

        return Awaiting{};
    }

  private:
    template <class R, class P, class O, class F> friend class Pipeline;

    StageContext(const Recipe& recipe, Payload& payload, LifecycleToken token,
                 std::function<ResumePoster()> registerAwait)
        : recipe(recipe), payload(payload), token(std::move(token)),
          registerAwait(std::move(registerAwait))
    {
    }

    const Recipe& recipe;
    Payload& payload;
    LifecycleToken token;
    std::function<ResumePoster()> registerAwait;
};

/** Reusable, typed sequential pipeline. Each Start receives independent stage and payload state. */
template <class Recipe, class Payload, class Result, class Failure> class Pipeline {
  public:
    using Context = StageContext<Recipe, Payload, Failure>;
    using StageType = Stage<Recipe, Payload, Failure>;
    using Finalize = std::function<Result(Payload&&)>;
    using Failed = OperationFailure<Payload, Failure>;
    using Outcome = std::variant<Result, Failed, Cancelled<Payload>>;
    using Completion = std::function<void(Outcome)>;

    /** Stages and finalizer are copied for each operation. Stage callables must be copyable. */
    Pipeline(std::vector<StageType> stages, Finalize finalize)
        : stages(std::move(stages)), finalize(std::move(finalize))
    {
    }

    /**
     * [ConsumerThread] Queue an invocation on a single-consumer worker. No inline completion.
     * Empty return means submission rejected or a required callable is absent; otherwise the
     * worker publishes one terminal outcome.
     * The host must keep the worker accepting work until all accepted operations are terminal.
     * The recipe, payload and returned values must be safe to move/destroy outside engine affinity.
     * Completion must not throw and must manage its own consumer lifetime.
     * An optional scope token cancels this invocation without transferring handle ownership.
     */
    [[nodiscard]] std::optional<OperationHandle> Start(Recipe recipe, Payload payload,
                                                       PostTask worker, Completion completion,
                                                       LifecycleToken scope = {}) const
    {
        if (!worker || !completion || !finalize) {
            return std::nullopt;
        }

        auto operation =
            std::make_shared<Invocation>(std::move(recipe), std::move(payload), stages, finalize,
                                         std::move(worker), std::move(completion));
        OperationHandle handle(operation->control, [operation] {
            (void)operation->worker([operation] { operation->CancelIfRequested(); });
        });

        if (!operation->worker(
                [operation, scope = std::move(scope)] { operation->BindScope(scope); })) {
            operation->control->finished.store(true);
            return std::nullopt;
        }

        return handle;
    }

  private:
    struct Invocation : std::enable_shared_from_this<Invocation> {
        Invocation(Recipe recipe, Payload payload, std::vector<StageType> stages, Finalize finalize,
                   PostTask worker, Completion completion)
            : recipe(std::move(recipe)), payload(std::move(payload)), stages(std::move(stages)),
              finalize(std::move(finalize)), worker(std::move(worker)),
              completion(std::move(completion))
        {
        }

        std::optional<Recipe> recipe;
        std::optional<Payload> payload;
        std::vector<StageType> stages;
        Finalize finalize;
        PostTask worker;
        Completion completion;
        std::shared_ptr<Detail::OperationControl> control =
            std::make_shared<Detail::OperationControl>();
        std::size_t stageIndex = 0;
        std::size_t nextTicket = 0;
        std::optional<std::size_t> waiting;
        std::optional<std::stop_callback<std::function<void()>>> scopeCallback;

        void BindScope(const LifecycleToken& scope)
        {
            try {
                if (scope.stop_possible()) {
                    scopeCallback.emplace(scope, [weak = this->weak_from_this()] {
                        if (auto active = weak.lock()) {
                            active->control->RequestStop([&active] {
                                (void)active->worker([active] { active->CancelIfRequested(); });
                            });
                        }
                    });
                }
            } catch (...) {
                Fail(PipelineError::UnexpectedException);
                return;
            }

            Run();
        }

        typename Context::ResumePoster RegisterAwait()
        {
            if (waiting) {
                throw std::logic_error("Stage already suspended");
            }

            const auto ticket = ++nextTicket;
            waiting = ticket;
            return [weak = this->weak_from_this(), post = worker, ticket](StageType resume) {
                (void)post([weak, ticket, resume = std::move(resume)]() mutable {
                    if (auto active = weak.lock();
                        active && active->waiting == ticket && !active->control->finished.load()) {
                        active->waiting.reset();
                        active->Run(std::move(resume));
                    }
                });
            };
        }

        void Finish(Outcome outcome)
        {
            if (control->finished.exchange(true)) {
                return;
            }

            // The token grants permission to advance, not a native job cancellation fence.
            (void)control->stop.request_stop();
            scopeCallback.reset();
            waiting.reset();
            recipe.reset();
            payload.reset();
            stages.clear();
            finalize = {};
            auto callback = std::move(completion);
            callback(std::move(outcome));
        }

        template <class Value> static Value& ActiveValue(std::optional<Value>& value)
        {
            if (!value) {
                throw std::logic_error("Terminal invocation has no active data");
            }
            return *value;
        }

        void Fail(std::variant<Failure, PipelineError> reason)
        {
            Finish(Failed{stageIndex, std::move(reason), std::move(ActiveValue(payload))});
        }

        bool CancelIfRequested()
        {
            if (control->finished.load()) {
                return true;
            }

            if (control->stop.stop_requested()) {
                Finish(Cancelled<Payload>{std::move(ActiveValue(payload))});
                return true;
            }

            return false;
        }

        void Run(StageType resume = {})
        {
            if (CancelIfRequested()) {
                return;
            }

            while (stageIndex < stages.size()) {
                if (CancelIfRequested()) {
                    return;
                }

                Context context(ActiveValue(recipe), ActiveValue(payload),
                                control->stop.get_token(), [this] { return RegisterAwait(); });
                StageResult<Failure> result = PipelineError::UnexpectedException;

                try {
                    result = resume ? resume(context) : stages[stageIndex](context);
                } catch (...) {
                    Fail(PipelineError::UnexpectedException);
                    return;
                }

                resume = {};

                if (auto* failure = std::get_if<StageFailure<Failure>>(&result)) {
                    Fail(std::move(failure->reason));
                    return;
                }

                if (auto* error = std::get_if<PipelineError>(&result)) {
                    Fail(*error);
                    return;
                }

                if (std::holds_alternative<Awaiting>(result) != waiting.has_value()) {
                    Fail(PipelineError::InvalidStageResult);
                    return;
                }

                if (CancelIfRequested() || waiting) {
                    return;
                }

                ++stageIndex;
            }

            std::optional<Result> result;

            try {
                result.emplace(finalize(std::move(ActiveValue(payload))));
            } catch (...) {
                // A throwing finalizer may already have consumed payload fields.
                Fail(PipelineError::UnexpectedException);
                return;
            }

            Finish(std::move(result.value()));
        }
    };

    std::vector<StageType> stages;
    Finalize finalize;
};

} // namespace IronFixer
