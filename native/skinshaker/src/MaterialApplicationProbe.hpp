#pragma once

#include <ironfixer/ComponentApplication.hpp>
#include <ironfixer/NativeFlightRegistry.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <stop_token>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] Donor-first guarded material application, lifecycle observation and restoration.
 * Worker resolves and compares owned snapshots. The verified Running update owns all
 * native writes and the value-only restoration baseline, independently of worker delivery.
 */
class MaterialApplicationProbe {
  public:
    /** [VerifiedEngineContext] Start the diagnostic observation window. */
    void Start(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
               const IronFixer::PostNativeTask& native,
               const std::shared_ptr<spdlog::logger>& logger);

    /** [VerifiedEngineContext] Advance captures, material writes and restoration. Never waits. */
    void Update(ExecutionHost& host);

    /** [LifecycleOwner] Cancel observations and admission; no unverified teardown-time writes. */
    void Close() noexcept;

  private:
    struct State;
    enum class WritePhase : std::uint8_t { CheckApplied, Monitor, Restore, CheckRestored };

    void BeginBatch();
    void AdvanceBatch();
    void AdvanceMonitor();
    void Finish(bool timedOut);

    std::shared_ptr<State> state;
    std::optional<IronFixer::OperationHandle> operation;
    std::stop_source lifetime;
    std::optional<IronFixer::ComponentBatch> active;
    WritePhase writePhase = WritePhase::CheckApplied;
    std::chrono::steady_clock::time_point deadline{};
    std::chrono::steady_clock::time_point nextPoll{};
    std::chrono::steady_clock::time_point nextAction{};
};

} // namespace SkinShaker
