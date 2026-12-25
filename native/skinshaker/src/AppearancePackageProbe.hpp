#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/OperationHandle.hpp>

#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] [VerifiedEngineContext] One-shot adapter smoke test for two exact named
 * definitions of one dynamically discovered provider and a missing-definition control.
 */
class AppearancePackageProbe {
  public:
    /** Start one worker pipeline. Pin callback code before admitting dependent jobs. */
    void Start(ExecutionHost& host, const IronFixer::PostNativeTask& native,
               const IronFixer::NativeFlightRegistry::RequestFactory& factory,
               const std::shared_ptr<spdlog::logger>& logger);

    /** Invalidate the operation without waiting or touching native backing. */
    void Close() noexcept;

  private:
    std::optional<IronFixer::OperationHandle> operation;
};

} // namespace SkinShaker
