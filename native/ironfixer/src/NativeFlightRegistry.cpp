#include <ironfixer/NativeFlightRegistry.hpp>

#include <algorithm>

namespace IronFixer {

bool NativeFlightRegistry::State::CanAdmit() const noexcept
{
    return activated && !closed && contextThread == std::this_thread::get_id();
}

NativeFlightRegistry::NativeFlightRegistry() : state(std::make_shared<State>())
{
}

NativeFlightRegistry::~NativeFlightRegistry()
{
    // This is a hard ownership invariant, not a shutdown strategy. Never let stack unwinding
    // implicitly destroy backing which a native job may still be using.
    if (!IsDrained()) {
        std::terminate();
    }
}

bool NativeFlightRegistry::Activate() noexcept
{
    if (state->activated || state->closed) {
        return false;
    }

    state->contextThread = std::this_thread::get_id();
    state->activated = true;
    return true;
}

void NativeFlightRegistry::CloseAdmission() noexcept
{
    state->closed = true;
}

NativeRetirementProgress NativeFlightRegistry::Poll(std::size_t budget)
{
    auto& flights = state->flights;

    if (!state->activated) {
        return {NativePumpStatus::Inactive, 0, 0, flights.size()};
    }

    if (state->contextThread != std::this_thread::get_id()) {
        return {NativePumpStatus::WrongThread, 0, 0, flights.size()};
    }

    const auto limit = std::min(budget, flights.size());
    std::size_t retired = 0;

    for (std::size_t polled = 0; polled < limit; ++polled) {
        if (flights.front()->TryRetire(!state->closed)) {
            auto completed = std::move(flights.front());
            flights.pop_front();
            ++retired;
            // Remove all native ownership before invoking the value-only continuation.
            completed->Publish();
        } else {
            // Fair rotation without allocating after submission or revisiting in this pump.
            flights.splice(flights.end(), flights, flights.begin());
        }
    }

    return {NativePumpStatus::Active, limit, retired, flights.size()};
}

bool NativeFlightRegistry::IsDrained() const noexcept
{
    return state->flights.empty();
}

} // namespace IronFixer
