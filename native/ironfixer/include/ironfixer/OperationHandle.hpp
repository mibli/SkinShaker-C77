#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <stop_token>

namespace IronFixer {

using LifecycleToken = std::stop_token;

namespace Detail {
struct OperationControl {
    std::stop_source stop;
    std::atomic_bool finished{false};
};
} // namespace Detail

template <class Recipe, class Payload, class Result, class Failure> class Pipeline;

/** Move-only cancellation ownership; destruction requests stop but never drains native work. */
class OperationHandle {
  public:
    OperationHandle(OperationHandle&& other) noexcept;
    OperationHandle& operator=(OperationHandle&& other) noexcept;
    OperationHandle(const OperationHandle&) = delete;
    OperationHandle& operator=(const OperationHandle&) = delete;
    ~OperationHandle();

    /** [ThreadSafe] Request cooperative cancellation and wake the worker once.
     * Stop-token callbacks may execute synchronously; they must only signal/wake.
     */
    void Cancel() noexcept;

    /** [ThreadSafe] Whether progression is still permitted; not a retirement fence. */
    [[nodiscard]] bool IsActive() const noexcept;

  private:
    template <class Recipe, class Payload, class Result, class Failure> friend class Pipeline;

    OperationHandle(std::shared_ptr<Detail::OperationControl> control, std::function<void()> wake);

    std::shared_ptr<Detail::OperationControl> control;
    std::function<void()> wake;
};

} // namespace IronFixer
