#include "ResourceFlightProbe.hpp"
#include "DependentFlightProbe.hpp"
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
using Failure = std::variant<ProbeFailure, IronFixer::NativeRequestError,
                             IronFixer::ResourceReadError, DependentFailure>;

struct Value {
    std::string alias;
    std::string path;
    uint64_t pathHash = 0;
    uint32_t definitions = 0;
    uint32_t nativeThread = 0;
    DependentSnapshot dependent;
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

const char* Describe(DependentFailure failure) noexcept
{
    return DescribeDependentFailure(failure);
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

Step ResumeDependent(Pipeline::Context& context, DependentResult result)
{
    if (const auto* error = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return IronFixer::StageFailure<Failure>{*error};
    }

    auto& read = std::get<DependentRead>(result);
    if (const auto* error = std::get_if<DependentFailure>(&read)) {
        return IronFixer::StageFailure<Failure>{*error};
    }
    if (const auto* error = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return IronFixer::StageFailure<Failure>{*error};
    }

    context.GetPayload().dependent = std::get<DependentSnapshot>(read);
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
    enum class Phase : std::uint8_t {
        Discovery,
        Cancel,
        Success,
        Missing,
        Copy,
        Package,
        CancelCopy,
        CancelPackage,
        Done
    };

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
    std::shared_ptr<DependentObservation> dependentObservation;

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
                    } else if (phase >= Phase::Copy && phase < Phase::Done) {
                        const auto& d = mailbox->value.dependent;
                        Trace(*logger,
                              "[Temporary] [RF+] result; case={}; rawBytes={}; packageBytes={}; "
                              "version={}; rootIndex={}; roots={}; chunks={}; imports={}; "
                              "results={}; tableObjects={}; components={}; meshes={}; "
                              "heldImports={}; firstMeshHash={}; firstMeshAppearanceHash={}; "
                              "firstMeshMask={}; nativeThread={}; workerThread={}",
                              static_cast<unsigned>(phase), d.rawBytes, d.packageBytes, d.version,
                              d.rootIndex, d.roots, d.chunks, d.imports, d.results, d.tableObjects,
                              d.components, d.meshes, d.heldImports, d.firstMeshHash,
                              d.firstMeshAppearanceHash, d.firstMeshMask, d.nativeThread,
                              GetCurrentThreadId());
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

    void LoadDependent(const std::string& label, bool extract)
    {
        cancelIssued = false;
        dependentObservation = std::make_shared<DependentObservation>();
        Pipeline pipeline(
            {// Worker-stage exceptions are translated by Pipeline; this lambda is not noexcept.
             // NOLINTNEXTLINE(bugprone-exception-escape)
             [native = native, factory = factory, logger = logger, label, extract,
              observation = dependentObservation](Pipeline::Context& context) -> Step {
                 return context.Await<DependentResult>(
                     MakeDependentProbeRequest(factory, native, logger, context.GetRecipe(), label,
                                               extract, observation),
                     ResumeDependent);
             }},
            [](Value&& value) { return std::move(value); });

        Submit(pipeline, path);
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
                          {},
                          {}});
    Trace(*state->logger, "[Temporary] [RF] probe started; "
                          "cases=0:discovery,1:cancel,2:success,3:missing,4:copy,5:package,6:"
                          "cancel-copy,7:cancel-package");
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

    // Dependent jobs are admitted by poll, not by the initial native value task.
    // Cancel in this same update after actual SDK submission but before any next poll.
    if (progress.pending && !probe.cancelIssued && probe.operation && probe.dependentObservation &&
        ((probe.phase == Phase::CancelCopy &&
          probe.dependentObservation->phase == DependentPhase::Copy) ||
         (probe.phase == Phase::CancelPackage &&
          probe.dependentObservation->phase == DependentPhase::Package))) {
        const auto signaled = probe.dependentObservation->FenceObserved();
        probe.cancelIssued = true;
        probe.operation->Cancel();
        Trace(*probe.logger,
              "[Temporary] [RF+] cancel issued; case={}; retained={}; fenceObservedAtCancel={}; "
              "thread={}",
              static_cast<unsigned>(probe.phase), progress.pending, signaled, GetCurrentThreadId());
        return;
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
                  "[Temporary] [RF] RF0-3 regression controls matched; registry drained");
            if (!PinDependentProbeModule()) {
                Trace(*probe.logger,
                      "[Temporary] [RF+] cannot pin callback code; no dependent jobs admitted");
                break;
            }

            Trace(*probe.logger,
                  "[Temporary] [RF+] diagnostic DLL pinned until process exit; no hot unload");
            probe.phase = Phase::Copy;
            probe.LoadDependent("RF4-copy", false);
            return;
        }
        break;
    case Phase::Copy:
        if (probe.mailbox->success) {
            probe.phase = Phase::Package;
            probe.LoadDependent("RF5-package", true);
            return;
        }
        break;
    case Phase::Package:
        if (probe.mailbox->success) {
            probe.phase = Phase::CancelCopy;
            // Deliberately request package extraction, then cancel at the copy fence boundary.
            probe.LoadDependent("RF6a-cancel-copy", true);
            return;
        }
        break;
    case Phase::CancelCopy:
        if (probe.cancelIssued && probe.mailbox->cancelled) {
            probe.phase = Phase::CancelPackage;
            probe.LoadDependent("RF6b-cancel-package", true);
            return;
        }
        break;
    case Phase::CancelPackage:
        if (probe.cancelIssued && probe.mailbox->cancelled) {
            Trace(*probe.logger,
                  "[Temporary] [RF+] probe complete; RF4-6 controls matched; registry drained");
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
