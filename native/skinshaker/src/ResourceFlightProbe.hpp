#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>

#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] One-shot discovery, cancellation, successful read and
 * missing-resource controls. */
class ResourceFlightProbe {
  public:
    ResourceFlightProbe();
    ~ResourceFlightProbe();

    /** Start the bounded probe on Running entry. */
    void Start(ExecutionHost& host, IronFixer::PostNativeTask native,
               IronFixer::NativeFlightRegistry::RequestFactory factory,
               std::shared_ptr<spdlog::logger> logger);

    /** Observe native admission after pumping, cancel the selected case, then retire flights. */
    void Update(IronFixer::NativeFlightRegistry& registry);

    /** Invalidate the current operation without waiting or touching native backing. */
    void Close() noexcept;

  private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace SkinShaker
