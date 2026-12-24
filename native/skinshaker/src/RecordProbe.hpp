#pragma once

#include <spdlog/logger.h>

namespace SkinShaker {

/**
 * [Temporary] [MainThread] Runs the record-view experiment on the known Grad records once.
 * Reports the typed outcomes using the existing async diagnostics logger.
 */
void RunRecordViewProbe(spdlog::logger& logger);

} // namespace SkinShaker
