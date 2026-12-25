#include <ironfixer/ExecutionQueue.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

namespace IronFixer {
namespace {

TEST(ExecutionQueueTest, ManualConsumerExecutesPostedTasksInOrderWithoutInlineExecution)
{
    ExecutionQueue queue;
    const auto post = queue.GetPoster();
    std::vector<int> values;
    ASSERT_TRUE(post([&] {
        values.push_back(1);
        EXPECT_TRUE(post([&] { values.push_back(3); }));
    }));
    ASSERT_TRUE(post([&] { values.push_back(2); }));
    EXPECT_TRUE(values.empty());
    ASSERT_TRUE(queue.RunOne());
    ASSERT_TRUE(queue.RunOne());
    ASSERT_TRUE(queue.RunOne());
    EXPECT_FALSE(queue.RunOne());
    EXPECT_EQ(values, (std::vector<int>{1, 2, 3}));
}

TEST(ExecutionQueueTest, WorkerWakesAndCloseDrainsAcceptedTasks)
{
    ExecutionQueue queue;
    auto post = queue.GetPoster();
    std::promise<std::thread::id> executed;
    auto result = executed.get_future();
    std::atomic_int count{0};
    std::jthread worker([&](const std::stop_token& stop) { queue.Run(stop); });
    ASSERT_TRUE(post([&] { executed.set_value(std::this_thread::get_id()); }));
    ASSERT_EQ(result.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_EQ(result.get(), worker.get_id());
    ASSERT_TRUE(post([&] { ++count; }));
    queue.Close();
    EXPECT_FALSE(post([] {}));
    worker.join();
    EXPECT_EQ(count.load(), 1);
}

TEST(ExecutionQueueTest, StopWakesIdleWorkerAndExpiredPosterRejects)
{
    PostTask post;
    {
        ExecutionQueue queue;
        post = queue.GetPoster();
        std::jthread worker([&](const std::stop_token& stop) { queue.Run(stop); });
        worker.request_stop();
        worker.join();
    }
    EXPECT_FALSE(post([] {}));
}

} // namespace
} // namespace IronFixer
