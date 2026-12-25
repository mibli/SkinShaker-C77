#include "ResourceFlightProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/ResourceFlight.hpp>
#include <ironfixer/WeaponRecordView.hpp>

#include <RED4ext/ResourceDepot.hpp>
#include <RED4ext/Scripting/Natives/Generated/C2dArray.hpp>
#include <RED4ext/Scripting/Natives/Generated/appearance/AppearanceResource.hpp>

#include <atomic>
#include <chrono>
#include <string>
#include <string_view>

namespace SkinShaker {
namespace {

// [Temporary] One authoritative catalogue lookup, not a production index.
constexpr const char* cataloguePath =
    "base\\gameplay\\factories\\items\\weapons\\weapons_appearances.csv";
constexpr const char* missingPath =
    "skinshaker\\temporary_resource_flight_probe\\missing_control.app";

enum class ProbeFailure : uint8_t { AliasUnavailable, CatalogueInvalid, AliasNotUnique };
using Failure =
    std::variant<ProbeFailure, IronFixer::NativeRequestError, IronFixer::ResourceReadError>;

struct Value {
    std::string alias;
    std::string path;
    uint64_t pathHash = 0;
    uint32_t definitions = 0;
    uint32_t nativeThread = 0;
};

using Recipe = std::string;
using Pipeline = IronFixer::Pipeline<Recipe, Value, Value, Failure>;
using Step = IronFixer::StageResult<Failure>;
using Read = std::variant<Value, Failure>;
using Result = IronFixer::NativeResult<Read>;

const char* Status(IronFixer::ResourceFlightStatus status) noexcept
{
    using enum IronFixer::ResourceFlightStatus;
    switch (status) {
    case NotSubmitted:
        return "not-submitted";
    case LoaderUnavailable:
        return "loader-unavailable";
    case NoToken:
        return "no-token";
    case Pending:
        return "pending";
    case Failed:
        return "failed";
    case Loaded:
        return "loaded";
    }
    return "unknown";
}

const char* Describe(IronFixer::ResourceReadError error)
{
    using enum IronFixer::ResourceReadError;
    switch (error) {
    case LoaderUnavailable:
        return "loader unavailable";
    case NoToken:
        return "no token";
    case NotReady:
        return "not ready";
    case LoadFailed:
        return "load failed";
    case InvalidResource:
        return "invalid resource";
    case WrongPath:
        return "wrong path";
    case WrongType:
        return "wrong type";
    }
    return "unknown";
}

const char* Describe(IronFixer::NativeRequestError error)
{
    return error == IronFixer::NativeRequestError::ContextUnavailable ? "context unavailable"
                                                                      : "native exception";
}

const char* Describe(ProbeFailure error)
{
    switch (error) {
    case ProbeFailure::AliasUnavailable:
        return "alias unavailable";
    case ProbeFailure::CatalogueInvalid:
        return "catalogue invalid";
    case ProbeFailure::AliasNotUnique:
        return "alias missing or ambiguous";
    }
    return "unknown";
}

Read ReadAlias(const std::string& recordName)
{
    auto opened = IronFixer::WeaponRecordView::Open(RED4ext::TweakDBID(recordName.c_str()));

    if (const auto* view = std::get_if<IronFixer::WeaponRecordView>(&opened)) {
        auto result = view->ReadAppearanceResourceName();
        if (const auto* name = std::get_if<RED4ext::CName>(&result); name && !name->IsNone()) {
            if (const auto* text = name->ToString(); text && *text) {
                Value value;
                value.alias = text;
                return value;
            }
        }
    }

    return Failure{ProbeFailure::AliasUnavailable};
}

std::optional<uint32_t> FindColumn(const RED4ext::C2dArray& catalogue, std::string_view name)
{
    std::optional<uint32_t> index;

    for (uint32_t i = 0; i < catalogue.headers.Size(); ++i) {
        if (name == catalogue.headers[i].c_str()) {
            if (index) {
                return std::nullopt;
            }
            index = i;
        }
    }

    return index;
}

Read ReadCatalogue(IronFixer::ResourceFlight& flight, const std::string& alias)
{
    auto read = flight.Read(RED4ext::C2dArray::NAME);
    if (const auto* failure = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return Failure{*failure};
    }

    const auto& catalogue =
        static_cast<const RED4ext::C2dArray&>(*std::get<const RED4ext::CResource*>(read));
    const auto nameColumn = FindColumn(catalogue, "name");
    const auto pathColumn = FindColumn(catalogue, "path");

    // Refuse an incomplete scan rather than claim a unique match in a prefix.
    if (!nameColumn || !pathColumn || catalogue.data.Size() > 4096) {
        return Failure{ProbeFailure::CatalogueInvalid};
    }

    Value value;
    value.alias = alias;

    for (const auto& row : catalogue.data) {
        if (*nameColumn >= row.Size() || *pathColumn >= row.Size()) {
            return Failure{ProbeFailure::CatalogueInvalid};
        }

        if (alias != row[*nameColumn].c_str()) {
            continue;
        }

        if (!value.path.empty()) {
            return Failure{ProbeFailure::AliasNotUnique};
        }

        value.path = row[*pathColumn].c_str();
        if (!value.path.ends_with(".app")) {
            return Failure{ProbeFailure::CatalogueInvalid};
        }
    }

    if (value.path.empty()) {
        return Failure{ProbeFailure::AliasNotUnique};
    }

    value.pathHash = RED4ext::ResourcePath(value.path.c_str()).hash;
    value.nativeThread = GetCurrentThreadId();
    return value;
}

Read ReadApp(IronFixer::ResourceFlight& flight, const std::string& path)
{
    auto read = flight.Read(RED4ext::appearance::AppearanceResource::NAME);
    if (const auto* failure = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return Failure{*failure};
    }

    const auto& app = static_cast<const RED4ext::appearance::AppearanceResource&>(
        *std::get<const RED4ext::CResource*>(read));
    Value value;
    value.path = path;
    value.pathHash = app.path.hash;
    value.definitions = app.appearances.Size();
    value.nativeThread = GetCurrentThreadId();
    return value;
}

Step Resume(Pipeline::Context& context, Result result)
{
    if (const auto* error = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return IronFixer::StageFailure<Failure>{*error};
    }

    auto& read = std::get<Read>(result);
    if (const auto* error = std::get_if<Failure>(&read)) {
        return IronFixer::StageFailure<Failure>{*error};
    }

    context.GetPayload() = std::move(std::get<Value>(read));
    return IronFixer::Advance{};
}

// Diagnostic logging must not throw across an admitted native flight.
template <class... Args>
void Trace(spdlog::logger& logger, spdlog::format_string_t<Args...> format, Args&&... args) noexcept
{
    try {
        logger.info(format, std::forward<Args>(args)...);
        logger.flush();
    } catch (...) {
        // Keep ownership and terminal polling independent of diagnostic failures.
        return;
    }
}

template <class Capture>
auto Request(const IronFixer::NativeFlightRegistry::RequestFactory& factory,
             IronFixer::PostNativeTask native, const std::shared_ptr<spdlog::logger>& logger,
             const std::string& label, const std::string& path, Capture capture,
             const std::shared_ptr<IronFixer::ResourceFlightStatus>& observed = {})
{
    return factory.MakeFlightRequest<IronFixer::ResourceFlight>(
        std::move(native),
        // The native call is noexcept; all potentially throwing diagnostics are caught.
        // Clang-tidy 19 cannot follow this dependent lambda's catches.
        // NOLINTNEXTLINE(bugprone-exception-escape)
        [logger, label, path, observed](IronFixer::ResourceFlight& flight,
                                        const IronFixer::LifecycleToken&) noexcept {
            // Diagnostic conversions must not disrupt submission or retirement.
            try {
                Trace(*logger, "[Temporary] [RF] {} submit; path={}; thread={}", label, path,
                      GetCurrentThreadId());
            } catch (...) {
                // A failed observation is not a failed resource request.
                flight.Submit(path);
                if (observed) {
                    *observed = flight.GetStatus();
                }
                return;
            }

            const auto start = std::chrono::steady_clock::now();
            flight.Submit(path);
            const auto status = flight.GetStatus();

            if (observed) {
                *observed = status;
            }

            try {
                const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                                         std::chrono::steady_clock::now() - start)
                                         .count();
                Trace(*logger, "[Temporary] [RF] {} submitted; status={}; submitUs={}", label,
                      Status(status), elapsed);
            } catch (...) {
                return;
            }
        },
        // The terminal check is noexcept; logging failure cannot change the fence.
        // NOLINTNEXTLINE(bugprone-exception-escape)
        [logger, label, pendingLogged = false](IronFixer::ResourceFlight& flight,
                                               const IronFixer::LifecycleToken& token,
                                               bool) mutable noexcept {
            const bool finished = flight.IsFinished();
            if (finished || !pendingLogged) {
                pendingLogged = true;
                try {
                    Trace(
                        *logger,
                        "[Temporary] [RF] {} poll; status={}; finished={}; cancelled={}; thread={}",
                        label, Status(flight.GetStatus()), finished, token.stop_requested(),
                        GetCurrentThreadId());
                } catch (...) {
                    return finished;
                }
            }
            return finished;
        },
        std::move(capture));
}

struct Mailbox {
    Value value;
    bool success = false;
    bool cancelled = false;
    bool expectedFailure = false;
    std::atomic_bool ready = false;
};

} // namespace

struct ResourceFlightProbe::State {
    enum class Phase : std::uint8_t { Discovery, Cancel, Success, Missing, Done };

    ExecutionHost& host;
    IronFixer::PostNativeTask native;
    IronFixer::NativeFlightRegistry::RequestFactory factory;
    std::shared_ptr<spdlog::logger> logger;
    Phase phase = Phase::Discovery;
    std::optional<IronFixer::OperationHandle> operation;
    std::shared_ptr<Mailbox> mailbox;
    std::string path;
    bool cancelIssued = false;
    // Written/read only from the verified context; the worker merely copies the capability.
    std::shared_ptr<IronFixer::ResourceFlightStatus> cancellationSubmission;

    void Submit(const Pipeline& pipeline, std::string recipe)
    {
        mailbox = std::make_shared<Mailbox>();
        operation = host.Submit(
            pipeline, std::move(recipe), {},
            [mailbox = mailbox, logger = logger, phase = phase](Pipeline::Outcome outcome) {
                if (auto* value = std::get_if<Value>(&outcome)) {
                    mailbox->success = true;
                    mailbox->value = std::move(*value);
                    if (phase == Phase::Discovery) {
                        Trace(*logger,
                              "[Temporary] [RF] discovery result; alias={}; path={}; hash={}; "
                              "nativeThread={}; workerThread={}",
                              mailbox->value.alias, mailbox->value.path, mailbox->value.pathHash,
                              mailbox->value.nativeThread, GetCurrentThreadId());
                    } else {
                        Trace(*logger,
                              "[Temporary] [RF] app result; case={}; path={}; hash={}; "
                              "definitions={}; nativeThread={}; workerThread={}",
                              static_cast<unsigned>(phase), mailbox->value.path,
                              mailbox->value.pathHash, mailbox->value.definitions,
                              mailbox->value.nativeThread, GetCurrentThreadId());
                    }
                } else if (auto* failure = std::get_if<Pipeline::Failed>(&outcome)) {
                    if (const auto* reason = std::get_if<Failure>(&failure->reason)) {
                        if (const auto* resource =
                                std::get_if<IronFixer::ResourceReadError>(reason)) {
                            mailbox->expectedFailure =
                                *resource == IronFixer::ResourceReadError::LoadFailed ||
                                *resource == IronFixer::ResourceReadError::NoToken;
                        }
                        Trace(*logger, "[Temporary] [RF] failure; case={}; stage={}; reason={}",
                              static_cast<unsigned>(phase), failure->stageIndex,
                              std::visit([](auto error) { return Describe(error); }, *reason));
                    } else {
                        Trace(*logger,
                              "[Temporary] [RF] pipeline failure; case={}; stage={}; code={}",
                              static_cast<unsigned>(phase), failure->stageIndex,
                              static_cast<unsigned>(
                                  std::get<IronFixer::PipelineError>(failure->reason)));
                    }
                } else {
                    mailbox->cancelled = true;
                    Trace(*logger, "[Temporary] [RF] cancelled outcome; case={}; workerThread={}",
                          static_cast<unsigned>(phase), GetCurrentThreadId());
                }

                mailbox->ready.store(true, std::memory_order_release);
            });

        if (!operation) {
            Trace(*logger, "[Temporary] [RF] submission rejected; case={}",
                  static_cast<unsigned>(phase));
            phase = Phase::Done;
        }
    }

    void Discover()
    {
        Pipeline pipeline(
            {[native = native](Pipeline::Context& context) -> Step {
                 return context.Await<Result>(
                     IronFixer::MakeNativeRequest(
                         native,
                         [record = context.GetRecipe()](const IronFixer::LifecycleToken&) {
                             return ReadAlias(record);
                         }),
                     Resume);
             },
             [native = native, factory = factory,
              logger = logger](Pipeline::Context& context) -> Step {
                 return context.Await<Result>(
                     Request(
                         factory, native, logger, "catalogue", cataloguePath,
                         [alias = context.GetPayload().alias](IronFixer::ResourceFlight& flight) {
                             return ReadCatalogue(flight, alias);
                         }),
                     Resume);
             }},
            [](Value&& value) { return std::move(value); });

        Submit(pipeline, "Items.Preset_Grad_Default");
    }

    void Load(const char* label, std::string resourcePath)
    {
        if (phase == Phase::Cancel) {
            cancellationSubmission = std::make_shared<IronFixer::ResourceFlightStatus>(
                IronFixer::ResourceFlightStatus::NotSubmitted);
        }

        Pipeline pipeline(
            {[native = native, factory = factory, logger = logger, label,
              observed = phase == Phase::Cancel ? cancellationSubmission
                                                : nullptr](Pipeline::Context& context) -> Step {
                return context.Await<Result>(
                    Request(
                        factory, native, logger, label, context.GetRecipe(),
                        [resourcePath = context.GetRecipe()](IronFixer::ResourceFlight& flight) {
                            return ReadApp(flight, resourcePath);
                        },
                        observed),
                    Resume);
            }},
            [](Value&& value) { return std::move(value); });

        Submit(pipeline, std::move(resourcePath));
    }
};

ResourceFlightProbe::ResourceFlightProbe() = default;
ResourceFlightProbe::~ResourceFlightProbe() = default;

void ResourceFlightProbe::Start(ExecutionHost& host, IronFixer::PostNativeTask native,
                                IronFixer::NativeFlightRegistry::RequestFactory factory,
                                std::shared_ptr<spdlog::logger> logger)
{
    state.reset(new State{host,
                          std::move(native),
                          std::move(factory),
                          std::move(logger),
                          State::Phase::Discovery,
                          {},
                          {},
                          {},
                          false,
                          {}});
    Trace(*state->logger,
          "[Temporary] [RF] probe started; cases=0:discovery,1:cancel,2:success,3:missing");
    state->Discover();
}

void ResourceFlightProbe::Update(IronFixer::NativeFlightRegistry& registry)
{
    if (!state || state->phase == State::Phase::Done) {
        return;
    }

    auto& probe = *state;
    using Phase = State::Phase;
    const auto before = registry.Poll(0);

    if (before.status != IronFixer::NativePumpStatus::Active) {
        return;
    }

    // The host pumps queued submission before this callback, thus this cancels an admitted
    // SDK flight rather than merely a queued request. Do not rely on cold I/O remaining pending.
    if (probe.phase == Phase::Cancel && before.pending && !probe.cancelIssued &&
        probe.cancellationSubmission && probe.operation &&
        (*probe.cancellationSubmission == IronFixer::ResourceFlightStatus::Pending ||
         *probe.cancellationSubmission == IronFixer::ResourceFlightStatus::Loaded)) {
        probe.cancelIssued = true;
        probe.operation->Cancel();
        Trace(*probe.logger,
              "[Temporary] [RF] cancel issued after admission; retained={}; statusAtSubmit={}",
              before.pending, Status(*probe.cancellationSubmission));
        // Keep ownership across at least one update after the cancellation.
        return;
    }

    const auto progress = registry.Poll(1);
    if (progress.retired) {
        Trace(*probe.logger,
              "[Temporary] [RF] backing retired; case={}; retired={}; pending={}; thread={}",
              static_cast<unsigned>(probe.phase), progress.retired, progress.pending,
              GetCurrentThreadId());
    }

    if (!registry.IsDrained() || !probe.mailbox ||
        !probe.mailbox->ready.load(std::memory_order_acquire)) {
        return;
    }

    switch (probe.phase) {
    case Phase::Discovery:
        if (probe.mailbox->success) {
            probe.path = std::move(probe.mailbox->value.path);
            probe.phase = Phase::Cancel;
            probe.Load("cancel-app", probe.path);
            return;
        }
        break;
    case Phase::Cancel:
        if (probe.cancelIssued && probe.mailbox->cancelled) {
            probe.phase = Phase::Success;
            probe.Load("success-app", probe.path);
            return;
        }
        break;
    case Phase::Success:
        if (probe.mailbox->success) {
            auto* depot = RED4ext::ResourceDepot::Get();
            if (depot && !depot->ResourceExists(RED4ext::ResourcePath(missingPath))) {
                probe.phase = Phase::Missing;
                probe.Load("missing-app", missingPath);
                return;
            }
            Trace(*probe.logger,
                  "[Temporary] [RF] missing control skipped; depot unavailable or path exists");
        }
        break;
    case Phase::Missing:
        if (probe.mailbox->expectedFailure) {
            Trace(*probe.logger,
                  "[Temporary] [RF] probe complete; all controls matched; registry drained");
            probe.phase = Phase::Done;
            return;
        }
        break;
    case Phase::Done:
        return;
    }

    Trace(*probe.logger,
          "[Temporary] [RF] probe stopped; unexpected outcome in case={}; registry drained",
          static_cast<unsigned>(probe.phase));
    probe.phase = Phase::Done;
}

void ResourceFlightProbe::Close() noexcept
{
    if (!state) {
        return;
    }

    auto& operation = state->operation;
    if (operation.has_value()) {
        operation->Cancel();
    }
}

} // namespace SkinShaker
