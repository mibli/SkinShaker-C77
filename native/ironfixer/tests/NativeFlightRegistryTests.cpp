#include <ironfixer/NativeFlightRegistry.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace IronFixer {
namespace {

// Value-only stand-ins for the verified provider -> copy -> package dependency order.
// No REDengine subsystem is mocked by these tests.
enum class LeaseKind : std::uint8_t { Provider, Copy, Package };

struct Observation {
    bool fenceComplete = false;
    bool throwOnCapture = false;
    bool maySubmit = true;
    int submitted = 0;
    int polls = 0;
    int captures = 0;
    std::vector<LeaseKind> released;
    std::vector<NativeResult<int>> results;
};

struct Lease {
    std::shared_ptr<Observation> observation;
    LeaseKind kind;

    ~Lease()
    {
        if (observation) {
            EXPECT_TRUE(observation->fenceComplete);
            observation->released.push_back(kind);
        }
    }
};

struct Backing {
    Backing() = default;
    Backing(const Backing&) = delete;
    Backing& operator=(const Backing&) = delete;
    std::shared_ptr<Observation> observation;
    Lease provider{{}, LeaseKind::Provider};
    Lease copy{{}, LeaseKind::Copy};
    Lease package{{}, LeaseKind::Package};
};

const std::vector<LeaseKind> retirementOrder{LeaseKind::Package, LeaseKind::Copy,
                                             LeaseKind::Provider};

class NativeFlightRegistryTest : public testing::Test {
  protected:
    NativeExecutionBoundary boundary;
    NativeFlightRegistry registry;
    std::vector<std::shared_ptr<Observation>> observations;

    void SetUp() override
    {
        ASSERT_TRUE(boundary.Activate());
        ASSERT_TRUE(registry.Activate());
    }

    void TearDown() override
    {
        // Even a failed assertion must not destruct simulated in-flight backing.
        registry.CloseAdmission();
        boundary.Close();

        for (const auto& observation : observations) {
            observation->fenceComplete = true;
        }

        (void)registry.Poll(observations.size());
        EXPECT_TRUE(registry.IsDrained());
    }

    auto MakeRequest(const std::shared_ptr<Observation>& observation)
    {
        observations.push_back(observation);
        return registry.GetRequestFactory().MakeFlightRequest<Backing>(
            boundary.GetPoster(),
            [observation](Backing& backing, const LifecycleToken&) noexcept {
                backing.observation = observation;
                backing.provider.observation = observation;
                backing.copy.observation = observation;
                backing.package.observation = observation;
                ++observation->submitted;
            },
            [](Backing& backing, const LifecycleToken&, bool maySubmit) noexcept {
                ++backing.observation->polls;
                backing.observation->maySubmit = maySubmit;
                return backing.observation->fenceComplete;
            },
            [](Backing& backing) {
                ++backing.observation->captures;
                EXPECT_TRUE(backing.observation->released.empty());

                if (backing.observation->throwOnCapture) {
                    throw std::runtime_error("fake capture failed");
                }

                return 42;
            });
    }

    bool Queue(const std::shared_ptr<Observation>& observation, const LifecycleToken& token = {})
    {
        auto request = MakeRequest(observation);
        return request(token, [observation](auto result) {
            if (observation->submitted != 0) {
                EXPECT_EQ(observation->released, retirementOrder);
            }

            observation->results.push_back(std::move(result));
        });
    }
};

TEST_F(NativeFlightRegistryTest, RetainsNonMovableBackingUntilFenceThenReleasesBeforePublication)
{
    auto observation = std::make_shared<Observation>();
    ASSERT_TRUE(Queue(observation));
    EXPECT_EQ(observation->submitted, 0);
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_EQ(observation->submitted, 1);
    EXPECT_FALSE(registry.IsDrained());

    const auto pending = registry.Poll(1);
    EXPECT_EQ(pending.pending, 1U);
    EXPECT_EQ(pending.retired, 0U);
    EXPECT_TRUE(observation->released.empty());
    EXPECT_TRUE(observation->results.empty());

    observation->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_TRUE(registry.IsDrained());
    EXPECT_EQ(observation->captures, 1);
    EXPECT_EQ(observation->released, retirementOrder);
    ASSERT_EQ(observation->results.size(), 1U);
    EXPECT_EQ(std::get<int>(observation->results.front()), 42);
    EXPECT_EQ(registry.Poll(1).polled, 0U);
}

TEST_F(NativeFlightRegistryTest, CancellationStopsDependentSubmissionButDoesNotReleaseEarly)
{
    auto observation = std::make_shared<Observation>();
    std::stop_source scope;
    ASSERT_TRUE(Queue(observation, scope.get_token()));
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    (void)scope.request_stop();

    EXPECT_EQ(registry.Poll(1).pending, 1U);
    EXPECT_FALSE(observation->maySubmit);
    EXPECT_TRUE(observation->released.empty());
    EXPECT_EQ(observation->captures, 0);
    EXPECT_TRUE(observation->results.empty());

    observation->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_EQ(observation->released, retirementOrder);
    EXPECT_EQ(observation->captures, 0);
    EXPECT_TRUE(observation->results.empty());
}

TEST_F(NativeFlightRegistryTest, ClosedAdmissionRetiresExistingFlightAndRejectsNewFlights)
{
    auto existing = std::make_shared<Observation>();
    auto rejected = std::make_shared<Observation>();
    ASSERT_TRUE(Queue(existing));
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    registry.CloseAdmission();
    ASSERT_TRUE(Queue(rejected));
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_EQ(rejected->submitted, 0);
    ASSERT_EQ(rejected->results.size(), 1U);
    EXPECT_EQ(std::get<NativeRequestError>(rejected->results.front()),
              NativeRequestError::ContextUnavailable);

    EXPECT_EQ(registry.Poll(1).pending, 1U);
    EXPECT_FALSE(existing->maySubmit);
    EXPECT_TRUE(existing->released.empty());
    existing->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_EQ(existing->released, retirementOrder);
    EXPECT_EQ(existing->captures, 0);
    ASSERT_EQ(existing->results.size(), 1U);
    EXPECT_EQ(std::get<NativeRequestError>(existing->results.front()),
              NativeRequestError::ContextUnavailable);
}

TEST_F(NativeFlightRegistryTest, CancelledQueuedRequestNeverAdmitsBacking)
{
    auto observation = std::make_shared<Observation>();
    std::stop_source scope;
    ASSERT_TRUE(Queue(observation, scope.get_token()));
    (void)scope.request_stop();
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
    EXPECT_EQ(observation->submitted, 0);
    EXPECT_TRUE(registry.IsDrained());
    EXPECT_TRUE(observation->results.empty());
}

TEST_F(NativeFlightRegistryTest, PollBudgetRotatesPendingFlightsAndRejectsWrongThread)
{
    auto first = std::make_shared<Observation>();
    auto second = std::make_shared<Observation>();
    ASSERT_TRUE(Queue(first));
    ASSERT_TRUE(Queue(second));
    ASSERT_EQ(boundary.Pump(2).processed, 2U);
    second->fenceComplete = true;

    std::jthread otherThread(
        [&] { EXPECT_EQ(registry.Poll(2).status, NativePumpStatus::WrongThread); });
    otherThread.join();
    EXPECT_EQ(first->polls, 0);
    EXPECT_EQ(second->polls, 0);
    EXPECT_EQ(registry.Poll(1).retired, 0U);
    EXPECT_EQ(first->polls, 1);
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_EQ(second->released, retirementOrder);
    EXPECT_TRUE(first->released.empty());
    first->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_TRUE(registry.IsDrained());
}

TEST_F(NativeFlightRegistryTest, CaptureFailureAfterFenceStillRetiresBacking)
{
    auto observation = std::make_shared<Observation>();
    observation->throwOnCapture = true;
    ASSERT_TRUE(Queue(observation));
    ASSERT_EQ(boundary.Pump(1).processed, 1U);
    observation->fenceComplete = true;
    EXPECT_EQ(registry.Poll(1).retired, 1U);
    EXPECT_EQ(observation->released, retirementOrder);
    ASSERT_EQ(observation->results.size(), 1U);
    EXPECT_EQ(std::get<NativeRequestError>(observation->results.front()),
              NativeRequestError::UnexpectedException);
}

TEST(NativeFlightRegistryStandaloneTest, ExpiredRequestFactoryRejectsWithoutAdmitting)
{
    NativeExecutionBoundary boundary;
    ASSERT_TRUE(boundary.Activate());
    auto factory = [] {
        NativeFlightRegistry registry;
        return registry.GetRequestFactory();
    }();
    auto request = factory.MakeFlightRequest<Backing>(
        boundary.GetPoster(), [](Backing&, const LifecycleToken&) noexcept { ADD_FAILURE(); },
        [](Backing&, const LifecycleToken&, bool) noexcept { return true; },
        [](Backing&) { return 0; });
    std::vector<NativeResult<int>> results;
    ASSERT_TRUE(request({}, [&](auto value) { results.push_back(std::move(value)); }));
    EXPECT_EQ(boundary.Pump(1).processed, 1U);
    ASSERT_EQ(results.size(), 1U);
    EXPECT_EQ(std::get<NativeRequestError>(results.front()),
              NativeRequestError::ContextUnavailable);
}

} // namespace
} // namespace IronFixer
