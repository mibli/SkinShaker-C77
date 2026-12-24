#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include <spdlog/logger.h>

namespace spdlog::details {
class thread_pool;
}

namespace SkinShaker {

/**
 * Owns the mod's private async logging pool and shared rotating file sink.
 * Named loggers are ordinary spdlog loggers; release them before destroying Diagnostics.
 */
class Diagnostics {
  public:
    /** [RED4ext lifecycle] Opens the log file and starts one logging worker. */
    explicit Diagnostics(const std::filesystem::path& logPath);

    Diagnostics(const Diagnostics&) = delete;
    Diagnostics& operator=(const Diagnostics&) = delete;

    /** [RED4ext lifecycle] Drains the queue and joins the worker at plugin teardown. */
    ~Diagnostics();

    /**
     * [Lifecycle] Creates a named module logger with the supplied minimum severity.
     * The caller owns the logger and may change its level at runtime.
     */
    [[nodiscard]] std::shared_ptr<spdlog::logger>
    CreateLogger(std::string name, spdlog::level::level_enum level = spdlog::level::warn) const;

  private:
    std::shared_ptr<spdlog::sinks::sink> sink;
    std::shared_ptr<spdlog::details::thread_pool> threadPool;
};

} // namespace SkinShaker
