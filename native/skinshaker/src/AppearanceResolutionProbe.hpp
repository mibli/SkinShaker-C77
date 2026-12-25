#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/OperationHandle.hpp>

#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] Sequential smoke test of one reusable authored
 * resolution pipeline. The worker publishes the next value recipe; lifecycle thread submits it.
 */
class AppearanceResolutionProbe {
  public:
    /** Pin dependent-job callback code and submit the first operation. */
    void Start(ExecutionHost& host, const IronFixer::PostNativeTask& native,
               const IronFixer::NativeFlightRegistry::RequestFactory& factory,
               const std::shared_ptr<spdlog::logger>& logger);

    /** Consume a completed worker handoff and submit the next diagnostic if present. */
    void Update(ExecutionHost& host);

    /** Invalidate the operation without waiting or touching native backing. */
    void Close() noexcept;

  private:
    struct State;
    void SubmitNext(ExecutionHost& host);

    std::shared_ptr<State> state;
    std::optional<IronFixer::OperationHandle> operation;
};

} // namespace SkinShaker
