#pragma once

#include <cstdint>

namespace IronFixer {

/** Identifies the implemented stage of the native appearance library. */
enum class BuildStage : std::uint8_t {
    Scaffold,
};

/**
 * [ThreadSafe] Returns the library's build stage.
 * Does not initialize or access REDengine, allocate resources, or log.
 */
[[nodiscard]] BuildStage GetBuildStage() noexcept;

} // namespace IronFixer
