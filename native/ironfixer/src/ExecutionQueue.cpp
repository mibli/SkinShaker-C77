#include <ironfixer/ExecutionQueue.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <utility>

namespace IronFixer {

struct ExecutionQueue::State {
    std::mutex mutex;
    std::condition_variable_any ready;
    std::deque<Task> tasks;
    bool closed = false;
};

ExecutionQueue::ExecutionQueue() : state(std::make_shared<State>())
{
}

ExecutionQueue::~ExecutionQueue()
{
    Close();
}

PostTask ExecutionQueue::GetPoster() const
{
    return [weak = std::weak_ptr<State>(state)](Task task) {
        const auto queue = weak.lock();

        if (!queue || !task) {
            return false;
        }

        {
            std::lock_guard lock(queue->mutex);

            if (queue->closed) {
                return false;
            }

            queue->tasks.push_back(std::move(task));
        }

        queue->ready.notify_one();
        return true;
    };
}

void ExecutionQueue::Close() noexcept
{
    {
        std::lock_guard lock(state->mutex);
        state->closed = true;
    }

    state->ready.notify_all();
}

bool ExecutionQueue::RunOne()
{
    Task task;
    {
        std::lock_guard lock(state->mutex);

        if (state->tasks.empty()) {
            return false;
        }

        task = std::move(state->tasks.front());
        state->tasks.pop_front();
    }

    task();
    return true;
}

void ExecutionQueue::Run(const std::stop_token& stop)
{
    for (;;) {
        Task task;
        {
            std::unique_lock lock(state->mutex);
            state->ready.wait(lock, stop,
                              [this] { return state->closed || !state->tasks.empty(); });

            if (stop.stop_requested() || state->tasks.empty()) {
                return;
            }

            task = std::move(state->tasks.front());
            state->tasks.pop_front();
        }

        task();
    }
}

} // namespace IronFixer
