#include "ExecutionHost.hpp"

namespace SkinShaker {

ExecutionHost::ExecutionHost()
    : worker([this](const std::stop_token& stop) { workerQueue.Run(stop); })
{
}

ExecutionHost::~ExecutionHost()
{
    Join();
}

void ExecutionHost::RequestShutdown() noexcept
{
    // Keep the worker queue open while cancellation continuations and outcomes are pending.
    if (shutdown.request_stop()) {
        ReleaseWork();
    }
}

void ExecutionHost::Join()
{
    RequestShutdown();

    if (worker.joinable()) {
        // Do not request jthread stop: Run drains the accepted work after Close.
        worker.join();
    }
}

void ExecutionHost::ReleaseWork() noexcept
{
    if (outstanding.fetch_sub(1) == 1) {
        workerQueue.Close();
    }
}

} // namespace SkinShaker
