#include <ironfixer/NativeExecutionBoundary.hpp>

#include <atomic>
#include <thread>

namespace IronFixer {
namespace {

enum class Phase : std::uint8_t { Inactive, Active, Closed };

} // namespace

struct NativeExecutionBoundary::State {
    ExecutionQueue queue;
    std::atomic<Phase> phase{Phase::Inactive};
    std::thread::id contextThread;
};

NativeExecutionBoundary::NativeExecutionBoundary() : state(std::make_shared<State>())
{
}

NativeExecutionBoundary::~NativeExecutionBoundary()
{
    Close();
}

bool NativeExecutionBoundary::Activate() noexcept
{
    if (state->phase.load() != Phase::Inactive) {
        return false;
    }

    state->contextThread = std::this_thread::get_id();
    state->phase.store(Phase::Active);
    return true;
}

PostNativeTask NativeExecutionBoundary::GetPoster() const
{
    return [weak = std::weak_ptr<State>(state)](NativeTask task) {
        const auto active = weak.lock();

        if (!active || active->phase.load() != Phase::Active || !task) {
            return false;
        }

        return active->queue.GetPoster()([weak, task = std::move(task)] {
            const auto context = weak.lock();
            task(context && context->phase.load() == Phase::Active ? NativeAccess::Available
                                                                   : NativeAccess::Unavailable);
        });
    };
}

NativePumpResult NativeExecutionBoundary::Pump(std::size_t budget)
{
    if (state->phase.load() != Phase::Active) {
        return {NativePumpStatus::Inactive, 0};
    }

    if (state->contextThread != std::this_thread::get_id()) {
        return {NativePumpStatus::WrongThread, 0};
    }

    std::size_t processed = 0;

    while (processed < budget && state->queue.RunOne()) {
        ++processed;
    }

    return {NativePumpStatus::Active, processed};
}

void NativeExecutionBoundary::Close() noexcept
{
    if (state->phase.exchange(Phase::Closed) == Phase::Closed) {
        return;
    }

    state->queue.Close();

    // Close only drains value envelopes with Unavailable access; never enter SDK work here.
    while (state->queue.RunOne()) {
    }
}

} // namespace IronFixer
