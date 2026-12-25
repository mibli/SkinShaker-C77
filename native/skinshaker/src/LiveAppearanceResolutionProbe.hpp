#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>

#include <chrono>
#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] Read-only live resolution controls.
 * Submit one pipeline at a time; inspect owned observations and associations on the worker.
 */
class LiveAppearanceResolutionProbe {
  public:
    /** Start the bounded observation window. */
    void Start(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
               const IronFixer::PostNativeTask& native,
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
