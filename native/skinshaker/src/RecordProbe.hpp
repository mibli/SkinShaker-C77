#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>

#include <memory>
#include <optional>

#include <spdlog/logger.h>

namespace SkinShaker {

class ExecutionHost;

/**
 * [Temporary] [MainThread] Runs the record-view experiment on the known Grad records once.
 * Reports the typed outcomes using the existing async diagnostics logger.
 */
void RunRecordViewProbe(spdlog::logger& logger);

/** [Temporary] [LifecycleThread] Submit one read-only native/worker round trip for validation. */
[[nodiscard]] std::optional<IronFixer::OperationHandle>
StartNativeBoundaryProbe(ExecutionHost& host, IronFixer::PostNativeTask native,
                         std::shared_ptr<spdlog::logger> logger);

} // namespace SkinShaker
