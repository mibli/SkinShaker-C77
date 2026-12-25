#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>

#include <chrono>
#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] Bounded read-only world/preview slot sampling.
 * Submit one short native value read at a time; compare summaries on the worker.
 */
class LiveAssemblyProbe {
  public:
    /** Start the observation window without requesting any resources. */
    void Start(const IronFixer::PostNativeTask& native,
               const std::shared_ptr<spdlog::logger>& logger);

    /** Throttle and submit observations on the lifecycle owner. */
    void Update(ExecutionHost& host);

    /** Invalidate the current observation without waiting for a worker or native callback. */
    void Close() noexcept;

  private:
    struct State;
    std::shared_ptr<State> state;
    std::optional<IronFixer::OperationHandle> operation;
    std::chrono::steady_clock::time_point deadline{};
    std::chrono::steady_clock::time_point nextPoll{};
    std::size_t nextContext = 0;
};

} // namespace SkinShaker
