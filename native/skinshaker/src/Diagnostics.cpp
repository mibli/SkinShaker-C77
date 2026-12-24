#include "Diagnostics.hpp"

#include <utility>

#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/rotating_file_sink.h>

namespace SkinShaker {

Diagnostics::Diagnostics(const std::filesystem::path& logPath)
    : sink(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(logPath.native(), 5 * 1024 * 1024,
                                                                  3, true)),
      threadPool(std::make_shared<spdlog::details::thread_pool>(8192, 1))
{
    sink->set_pattern("[%H:%M:%S.%e] [%n] [%l] %v");
}

Diagnostics::~Diagnostics() = default;

std::shared_ptr<spdlog::logger> Diagnostics::CreateLogger(std::string name,
                                                          spdlog::level::level_enum level) const
{
    auto logger = std::make_shared<spdlog::async_logger>(
        std::move(name), sink, threadPool, spdlog::async_overflow_policy::overrun_oldest);
    logger->set_level(level);
    logger->flush_on(spdlog::level::warn);

    return logger;
}

} // namespace SkinShaker
