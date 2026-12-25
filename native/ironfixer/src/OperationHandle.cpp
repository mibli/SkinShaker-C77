#include <ironfixer/OperationHandle.hpp>

#include <utility>

namespace IronFixer {

OperationHandle::OperationHandle(std::shared_ptr<Detail::OperationControl> control,
                                 std::function<void()> wake)
    : control(std::move(control)), wake(std::move(wake))
{
}

OperationHandle::OperationHandle(OperationHandle&& other) noexcept = default;

OperationHandle& OperationHandle::operator=(OperationHandle&& other) noexcept
{
    if (this != &other) {
        Cancel();
        control = std::move(other.control);
        wake = std::move(other.wake);
    }

    return *this;
}

OperationHandle::~OperationHandle()
{
    Cancel();
}

void OperationHandle::Cancel() noexcept
{
    if (control) {
        control->RequestStop(wake);
    }
}

bool OperationHandle::IsActive() const noexcept
{
    return control && !control->finished.load() && !control->stop.stop_requested();
}

} // namespace IronFixer
