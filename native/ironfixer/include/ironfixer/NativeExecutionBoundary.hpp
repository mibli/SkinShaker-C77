#pragma once

#include <ironfixer/ExecutionQueue.hpp>
#include <ironfixer/OperationHandle.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

namespace IronFixer {

enum class NativeAccess : std::uint8_t { Available, Unavailable };
enum class NativeRequestError : std::uint8_t { ContextUnavailable, UnexpectedException };
enum class NativePumpStatus : std::uint8_t { Inactive, WrongThread, Active };

struct NativePumpResult {
    NativePumpStatus status;
    std::size_t processed;
};

/** A value-only task; Unavailable must not execute native work. Tasks must not throw. */
using NativeTask = std::function<void(NativeAccess)>;
using PostNativeTask = std::function<bool(NativeTask)>;

template <class Value> using NativeResult = std::variant<Value, NativeRequestError>;

/**
 * Adapt a synchronous native value read/action to StageContext::Await.
 * Work(token) is invoked only on an authorized context with a currently valid token.
 * Work must be copyable; its captures/results must own plain values, not engine references or
 * native flights.
 * The request is single-use; context rejection and C++ exceptions are typed completion values.
 * Cancellation can discard queued work, not interrupt a native call already in progress.
 */
template <class Work> auto MakeNativeRequest(PostNativeTask post, Work work)
{
    using Value = std::invoke_result_t<Work&, const LifecycleToken&>;
    using Result = NativeResult<Value>;
    using Completion = std::function<void(Result)>;
    static_assert(!std::is_reference_v<Value> && !std::is_pointer_v<Value> &&
                  !std::is_void_v<Value>);

    return [post = std::move(post), work = std::move(work)](const LifecycleToken& token,
                                                            Completion completion) mutable {
        if (!completion) {
            return false;
        }

        if (token.stop_requested()) {
            return true;
        }

        // Both the queued task and the rejection path can notify; share one owned callback.
        const auto notify = std::make_shared<Completion>(std::move(completion));
        auto task = [token, work = std::move(work), notify](NativeAccess access) mutable {
            if (token.stop_requested()) {
                return;
            }

            if (access != NativeAccess::Available) {
                (*notify)(Result(std::in_place_index<1>, NativeRequestError::ContextUnavailable));
                return;
            }

            auto invoke = [&]() -> Result {
                try {
                    return Result(std::in_place_index<0>, std::invoke(work, token));
                } catch (...) {
                    return Result(std::in_place_index<1>, NativeRequestError::UnexpectedException);
                }
            };

            (*notify)(invoke());
        };

        if ((!post || !post(std::move(task))) && !token.stop_requested()) {
            // Await's completion always posts a separate worker continuation, even on rejection.
            (*notify)(Result(std::in_place_index<1>, NativeRequestError::ContextUnavailable));
        }

        return true;
    };
}

/**
 * One host-owned, manually pumped native context. No knowledge of game states or SDK objects.
 * Activate/Pump/Close are serialized by the context owner. Close does not wait for an executing
 * native call or establish a callback/unload fence; the owner must establish those externally.
 */
class NativeExecutionBoundary {
  public:
    NativeExecutionBoundary();
    ~NativeExecutionBoundary();

    NativeExecutionBoundary(const NativeExecutionBoundary&) = delete;
    NativeExecutionBoundary& operator=(const NativeExecutionBoundary&) = delete;

    /** [VerifiedEngineContext] Bind once to the current thread. Cannot reopen after Close. */
    [[nodiscard]] bool Activate() noexcept;

    /** [ThreadSafe] Submit value tasks without executing inline; reject before activation/after
     * close. */
    [[nodiscard]] PostNativeTask GetPoster() const;

    /** [VerifiedEngineContext] Execute at most budget queued tasks on the bound thread, no waiting.
     */
    [[nodiscard]] NativePumpResult Pump(std::size_t budget);

    /** [SerializedContextOwner] Reject admission and notify pending value tasks without native
     * work. */
    void Close() noexcept;

  private:
    struct State;
    std::shared_ptr<State> state;
};

} // namespace IronFixer
