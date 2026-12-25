#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>

#include <chrono>
#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] Owner-scoped composition controls.
 * Submit one native read at a time; compare installed-item values on the worker.
 */
class InstalledCompositionProbe {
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
};

} // namespace SkinShaker
