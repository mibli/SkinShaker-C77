#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>

#include <memory>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/** [Temporary] Read-only notification correlation over the existing native and worker boundaries.
 */
class EngineNotificationProbe {
  public:
    EngineNotificationProbe();
    ~EngineNotificationProbe();

    /** [PluginLoad] Register the value-only REDscript ingress, pinned for this diagnostic. */
    static bool Register();

    /** [VerifiedEngineContext] Start draining notifications, including pre-Running callbacks. */
    void Start(IronFixer::PostNativeTask native, std::shared_ptr<spdlog::logger> logger);

    /** [VerifiedEngineContext] Drain a bounded event burst and schedule relevant observations. */
    void Update(ExecutionHost& host);

    /** [LifecycleOwner] Close ingress and cancel outstanding observations without waiting. */
    void Close() noexcept;

  private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace SkinShaker
