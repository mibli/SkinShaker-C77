#pragma once

#include <functional>
#include <memory>
#include <stop_token>

namespace IronFixer {

using Task = std::function<void()>;
/** Posts a task for later execution; false means the boundary no longer accepts tasks. */
using PostTask = std::function<bool(Task)>;

/**
 * A single-consumer execution boundary. The host owns the queue and execution context.
 * Stop/join its consumer before destroying it; Close is not a completion fence.
 * Tasks must not throw across the consumer boundary.
 */
class ExecutionQueue {
  public:
    ExecutionQueue();
    ~ExecutionQueue();
    ExecutionQueue(const ExecutionQueue&) = delete;
    ExecutionQueue& operator=(const ExecutionQueue&) = delete;

    /** [ThreadSafe] Returns a poster which never runs tasks inline and rejects after destruction.
     */
    [[nodiscard]] PostTask GetPoster() const;

    /** [ThreadSafe] Reject new work and wake the consumer; accepted work remains queued. */
    void Close() noexcept;

    /** [ConsumerThread] Execute one queued task, or return false without waiting for work. */
    [[nodiscard]] bool RunOne();

    /** [ConsumerThread] Sleep until work arrives; drain on Close, exit promptly on stop. */
    void Run(const std::stop_token& stop);

  private:
    struct State;
    std::shared_ptr<State> state;
};

} // namespace IronFixer
