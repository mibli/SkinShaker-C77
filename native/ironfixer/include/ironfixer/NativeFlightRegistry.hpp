#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>

#include <cstddef>
#include <exception>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>

namespace IronFixer {

struct NativeRetirementProgress {
    NativePumpStatus status;
    std::size_t polled;
    std::size_t retired;
    std::size_t pending;
};

/**
 * Owns in-flight native backing exclusively on one verified execution context.
 * The owner must serialize activation, polling, closing and destruction. The registry cannot
 * be destroyed until drained; cancellation and admission closure are not completion fences.
 */
class NativeFlightRegistry {
    struct State;

  public:
    NativeFlightRegistry();
    ~NativeFlightRegistry();

    NativeFlightRegistry(const NativeFlightRegistry&) = delete;
    NativeFlightRegistry& operator=(const NativeFlightRegistry&) = delete;

    /** [VerifiedEngineContext] Bind once to the current thread. */
    [[nodiscard]] bool Activate() noexcept;

    /**
     * [SerializedContextOwner] Stop new flights and dependent submissions; existing flights
     * must still be polled on the activated thread until their real dependencies finish.
     */
    void CloseAdmission() noexcept;

    /** [VerifiedEngineContext] Fairly poll at most budget flights, even if obsolete or closed. */
    [[nodiscard]] NativeRetirementProgress Poll(std::size_t budget);

    /** [SerializedContextOwner] Whether all admitted backing has actually retired. */
    [[nodiscard]] bool IsDrained() const noexcept;

    /** Copyable weak submission capability; holds no backing alive on the worker. */
    class RequestFactory {
      public:
        /**
         * [WorkerThread] Create a value-only one-shot Await request using the native poster.
         * Backing is default constructed and registered on the verified context before submit.
         * Its destructor must release native resources in reverse dependency order.
         *
         * submit(Backing&, token) noexcept: record submission outcomes in Backing; do not throw
         * or lose ownership after starting a job. Backing construction must not submit jobs.
         * poll(Backing&, token, maySubmit) noexcept -> bool: true ONLY after every dependent native
         * operation has reached its verified completion boundary, including failed submissions.
         * Poll must keep checking on cancellation/close, without new native jobs when !maySubmit
         * or token.stop_requested(). No blocking wait or speculative timeout may establish
         * readiness. capture(Backing&) -> Value: copy owned values after that fence, while backing
         * is alive. Capture is skipped for obsolete/closed flights. Backing retires before value
         * delivery. Completion must not throw. Callables must be copyable value-only
         * descriptors, not owners of native handles.
         */
        template <class Backing, class Submit, class PollFlight, class Capture>
        auto MakeFlightRequest(PostNativeTask post, Submit submit, PollFlight poll,
                               Capture capture) const
        {
            using Value = std::invoke_result_t<Capture&, Backing&>;
            using Result = NativeResult<Value>;
            using Completion = std::function<void(Result)>;
            using Model = FlightModel<Backing, Value, PollFlight, Capture>;
            static_assert(std::is_default_constructible_v<Backing>);
            static_assert(std::is_nothrow_destructible_v<Backing>);
            static_assert(
                std::is_nothrow_invocable_r_v<void, Submit&, Backing&, const LifecycleToken&>);
            static_assert(std::is_nothrow_invocable_r_v<bool, PollFlight&, Backing&,
                                                        const LifecycleToken&, bool>);
            static_assert(!std::is_pointer_v<Value> && !std::is_reference_v<Value> &&
                          !std::is_void_v<Value>);

            // This worker request may allocate/throw before native admission; the pipeline
            // translates worker-stage exceptions. Clang-tidy 19 misclassifies its callable.
            // NOLINTNEXTLINE(bugprone-exception-escape)
            return [weak = owner, post = std::move(post), submit = std::move(submit),
                    poll = std::move(poll), capture = std::move(capture)](
                       const LifecycleToken& token, Completion completion) mutable {
                if (!completion) {
                    return false;
                }

                if (token.stop_requested()) {
                    return true;
                }

                const auto notify = std::make_shared<Completion>(std::move(completion));
                // Clang-tidy 19 reports escape through this dependent lambda even with
                // its catch-all. The explicit fail-fast path preserves the admission invariant.
                // NOLINTNEXTLINE(bugprone-exception-escape)
                auto task = [weak, token, submit = std::move(submit), poll = std::move(poll),
                             capture = std::move(capture),
                             notify](NativeAccess access) mutable noexcept {
                    try {
                        if (token.stop_requested()) {
                            return;
                        }

                        const auto owner = weak.lock();

                        if (access != NativeAccess::Available || !owner || !owner->CanAdmit()) {
                            (*notify)(Result(std::in_place_index<1>,
                                             NativeRequestError::ContextUnavailable));
                            return;
                        }

                        // All allocations and registration precede the native submission.
                        Model* flight = nullptr;

                        try {
                            auto owned = std::make_unique<Model>(token, std::move(poll),
                                                                 std::move(capture), notify);
                            flight = owned.get();
                            owner->flights.push_back(std::move(owned));
                        } catch (...) {
                            (*notify)(Result(std::in_place_index<1>,
                                             NativeRequestError::UnexpectedException));
                            return;
                        }

                        if (token.stop_requested()) {
                            // No native submission was made, so this backing is safe to release.
                            owner->flights.pop_back();
                            return;
                        }

                        std::invoke(submit, flight->GetBacking(), token);
                    } catch (...) {
                        // Only the completion contract or another invariant can fail here:
                        // admission allocation is already translated and submit is noexcept.
                        // Never unwind/guess retirement after an ambiguous native side effect.
                        std::terminate();
                    }
                };

                if ((!post || !post(std::move(task))) && !token.stop_requested()) {
                    (*notify)(
                        Result(std::in_place_index<1>, NativeRequestError::ContextUnavailable));
                }

                return true;
            };
        }

      private:
        friend class NativeFlightRegistry;

        explicit RequestFactory(std::weak_ptr<State> owner) : owner(std::move(owner))
        {
        }

        std::weak_ptr<State> owner;
    };

    /** [LifecycleThread] Create a weak, copyable request factory for worker stages. */
    [[nodiscard]] RequestFactory GetRequestFactory() const noexcept
    {
        return RequestFactory(state);
    }

  private:
    // Private type erasure allows exclusively owned, even non-movable, native backing in C++20.
    struct Flight {
        virtual ~Flight() = default;
        virtual bool TryRetire(bool admissionOpen) = 0;
        virtual void Publish() = 0;
    };

    template <class Backing, class Value, class PollFlight, class Capture>
    struct FlightModel final : Flight {
        using Result = NativeResult<Value>;
        using Completion = std::function<void(Result)>;

        FlightModel(LifecycleToken token, PollFlight poll, Capture capture,
                    std::shared_ptr<Completion> notify)
            : token(std::move(token)), poll(std::move(poll)), capture(std::move(capture)),
              notify(std::move(notify))
        {
        }

        Backing& GetBacking() noexcept
        {
            if (!backing) {
                std::terminate();
            }

            return *backing;
        }

        bool TryRetire(bool admissionOpen) override
        {
            auto& current = GetBacking();

            if (!std::invoke(poll, current, std::as_const(token),
                             admissionOpen && !token.stop_requested())) {
                return false;
            }

            if (token.stop_requested()) {
                backing.reset();
                return true;
            }

            try {
                if (!admissionOpen) {
                    result.emplace(std::in_place_index<1>, NativeRequestError::ContextUnavailable);
                } else {
                    result.emplace(std::in_place_index<0>, std::invoke(capture, current));
                }
            } catch (...) {
                result.emplace(std::in_place_index<1>, NativeRequestError::UnexpectedException);
            }

            backing.reset();
            return true;
        }

        void Publish() override
        {
            if (!token.stop_requested() && result) {
                (*notify)(std::move(*result));
            }
        }

        LifecycleToken token;
        PollFlight poll;
        Capture capture;
        std::shared_ptr<Completion> notify;
        std::optional<Backing> backing{std::in_place};
        std::optional<Result> result;
    };

    struct State {
        [[nodiscard]] bool CanAdmit() const noexcept;

        std::list<std::unique_ptr<Flight>> flights;
        std::thread::id contextThread;
        bool activated = false;
        bool closed = false;
    };

    std::shared_ptr<State> state;
};

} // namespace IronFixer
