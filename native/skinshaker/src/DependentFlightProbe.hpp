#pragma once

#include <ironfixer/NativeFlightRegistry.hpp>
#include <ironfixer/ResourceFlight.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <variant>

#include <spdlog/logger.h>

namespace SkinShaker {

// [Temporary] Value-only observations; no SDK references leave the registered backing.
enum class DependentPhase : std::uint8_t { Provider, Copy, Package, Unfenced };
enum class DependentFailure : std::uint8_t {
    DefinitionUnavailable,
    SourceBusy,
    LayoutInvalid,
    LoaderUnavailable,
    ResultsInvalid,
    NativeException,
    ObservationTimeout
};

struct DependentObservation {
    // All phase and signal-pointer accesses occur on Running. The job closure only stores
    // through its own shared reference to the atomic completion signal.
    DependentPhase phase = DependentPhase::Provider;
    std::shared_ptr<std::atomic_bool> signal;

    [[nodiscard]] bool FenceObserved() const noexcept
    {
        return signal && signal->load(std::memory_order_acquire);
    }
};

struct DependentSnapshot {
    std::uint32_t rawBytes = 0;
    std::uint32_t packageBytes = 0;
    std::uint32_t roots = 0;
    std::uint32_t chunks = 0;
    std::uint32_t imports = 0;
    std::uint32_t version = 0;
    std::int16_t rootIndex = -1;
    std::uint32_t results = 0;
    std::uint32_t components = 0;
    std::uint32_t meshes = 0;
    std::uint32_t tableObjects = 0;
    std::uint32_t heldImports = 0;
    std::uint64_t firstMeshHash = 0;
    std::uint64_t firstMeshAppearanceHash = 0;
    std::uint64_t firstMeshMask = 0;
    std::uint32_t nativeThread = 0;
};

using DependentRead =
    std::variant<DependentSnapshot, DependentFailure, IronFixer::ResourceReadError>;
using DependentResult = IronFixer::NativeResult<DependentRead>;
using DependentRequest =
    std::function<bool(const IronFixer::LifecycleToken&, std::function<void(DependentResult)>)>;

/** [Temporary] [VerifiedEngineContext] Pin callback code before admitting any SDK jobs.
 * Does not establish hot-unload support; the diagnostic module stays mapped until process exit.
 */
[[nodiscard]] bool PinDependentProbeModule();

/** [Temporary] [WorkerThread] Build a single registry request for one exact Grad definition.
 * Copies only values/observation capabilities; the worker never owns an SDK handle.
 */
[[nodiscard]] DependentRequest
MakeDependentProbeRequest(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
                          IronFixer::PostNativeTask native,
                          const std::shared_ptr<spdlog::logger>& logger, const std::string& path,
                          const std::string& label, bool extract,
                          const std::shared_ptr<DependentObservation>& observation);

[[nodiscard]] const char* DescribeDependentFailure(DependentFailure failure) noexcept;

} // namespace SkinShaker
