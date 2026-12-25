#pragma once

#include <ironfixer/Pipeline.hpp>

#include <atomic>
#include <cstddef>
#include <optional>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>

namespace SkinShaker {

/**
 * Hosts one domain worker and a plugin-wide cancellation scope.
 * The lifecycle owner serializes submission and shutdown; callbacks run on the worker.
 * This is a value-operation host, not a native flight or DLL-unload fence.
 */
class ExecutionHost {
  public:
    /** [LifecycleThread] Starts the dedicated worker. */
    ExecutionHost();

    ExecutionHost(const ExecutionHost&) = delete;
    ExecutionHost& operator=(const ExecutionHost&) = delete;

    /** [LifecycleThread] Requests shutdown and joins before destroying the queue. */
    ~ExecutionHost();

    /**
     * [LifecycleThread] Submits a typed pipeline; the caller owns its returned cancellation handle.
     * Returns empty when stopped or rejected. Completion runs on the worker and must not throw
     * or wait for engine progress. Consumer relevance and delivery remain SkinShaker policy.
     */
    template <class Recipe, class Payload, class Result, class Failure>
    [[nodiscard]] std::optional<IronFixer::OperationHandle>
    Submit(const IronFixer::Pipeline<Recipe, Payload, Result, Failure>& pipeline,
           std::type_identity_t<Recipe> recipe, std::type_identity_t<Payload> payload,
           typename IronFixer::Pipeline<Recipe, Payload, Result, Failure>::Completion completion)
    {
        if (shutdown.stop_requested() || !completion) {
            return std::nullopt;
        }

        ++outstanding;

        try {
            auto handle = pipeline.Start(
                std::move(recipe), std::move(payload), workerQueue.GetPoster(),
                [this, completion = std::move(completion)](auto outcome) {
                    completion(std::move(outcome));
                    ReleaseWork();
                },
                shutdown.get_token());

            if (handle) {
                return handle;
            }
        } catch (...) {
            ReleaseWork();
            throw;
        }

        ReleaseWork();
        return std::nullopt;
    }

    /** [LifecycleThread] Reject new recipes and cancel accepted operations without joining. */
    void RequestShutdown() noexcept;

    /**
     * [LifecycleThread] Request shutdown and join after all accepted outcomes are delivered.
     * Only safe when stages and completions can finish without engine progress.
     * Native callbacks and native jobs require their own verified retirement fence first.
     */
    void Join();

  private:
    /** [ThreadSafe] Release an operation or the admission hold; the last release closes the queue.
     */
    void ReleaseWork() noexcept;

    IronFixer::ExecutionQueue workerQueue;
    std::stop_source shutdown;
    // One admission hold keeps the queue open even when there are no active operations.
    // Shutdown releases it once, after requesting cancellation from the parent scope.
    std::atomic_size_t outstanding{1};
    std::jthread worker;
};

} // namespace SkinShaker
