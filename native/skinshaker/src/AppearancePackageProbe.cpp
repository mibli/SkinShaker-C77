#include "AppearancePackageProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearancePackage.hpp>
#include <ironfixer/WeaponRecordView.hpp>

#include <RED4ext/Scripting/Natives/Generated/C2dArray.hpp>

#include <algorithm>
#include <string>
#include <string_view>

namespace SkinShaker {
namespace {

// [Temporary] Known H/I control; the provider is discovered through the authoritative route.
constexpr const char* cataloguePath =
    "base\\gameplay\\factories\\items\\weapons\\weapons_appearances.csv";
enum class ProbeFailure : std::uint8_t {
    AliasUnavailable,
    CatalogueInvalid,
    AliasNotUnique,
    UnexpectedDefinition
};
using Failure = std::variant<ProbeFailure, IronFixer::ResourceReadError,
                             IronFixer::AppearancePackageError, IronFixer::NativeRequestError>;

struct Payload {
    std::string alias;
    RED4ext::ResourcePath provider;
    std::vector<IronFixer::AppearancePackage> packages;
    bool missingConfirmed = false;
};

using Pipeline = IronFixer::Pipeline<std::string, Payload, Payload, Failure>;
using Step = IronFixer::StageResult<Failure>;
using AliasRead = std::variant<std::string, ProbeFailure>;
using AliasResult = IronFixer::NativeResult<AliasRead>;
using ProviderRead =
    std::variant<RED4ext::ResourcePath, ProbeFailure, IronFixer::ResourceReadError>;
using ProviderResult = IronFixer::NativeResult<ProviderRead>;

AliasRead ReadAlias(const std::string& recordName)
{
    auto opened = IronFixer::WeaponRecordView::Open(RED4ext::TweakDBID(recordName.c_str()));

    if (const auto* view = std::get_if<IronFixer::WeaponRecordView>(&opened)) {
        auto result = view->ReadAppearanceResourceName();
        if (const auto* name = std::get_if<RED4ext::CName>(&result); name && !name->IsNone()) {
            if (const auto* text = name->ToString(); text && *text) {
                return std::string(text);
            }
        }
    }

    return ProbeFailure::AliasUnavailable;
}

std::optional<std::uint32_t> FindColumn(const RED4ext::C2dArray& catalogue, std::string_view name)
{
    std::optional<std::uint32_t> index;
    for (std::uint32_t i = 0; i < catalogue.headers.Size(); ++i) {
        if (name == catalogue.headers[i].c_str()) {
            if (index) {
                return std::nullopt;
            }
            index = i;
        }
    }

    return index;
}

ProviderRead ReadCatalogue(IronFixer::ResourceFlight& flight, const std::string& alias)
{
    auto read = flight.Read(RED4ext::C2dArray::NAME);
    if (const auto* failure = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return *failure;
    }

    const auto& catalogue =
        static_cast<const RED4ext::C2dArray&>(*std::get<const RED4ext::CResource*>(read));
    const auto nameColumn = FindColumn(catalogue, "name");
    const auto pathColumn = FindColumn(catalogue, "path");
    if (!nameColumn || !pathColumn || catalogue.data.Size() > 4096) {
        return ProbeFailure::CatalogueInvalid;
    }

    RED4ext::ResourcePath provider;
    for (const auto& row : catalogue.data) {
        if (*nameColumn >= row.Size() || *pathColumn >= row.Size()) {
            return ProbeFailure::CatalogueInvalid;
        }

        if (alias != row[*nameColumn].c_str()) {
            continue;
        }

        if (!provider.IsEmpty()) {
            return ProbeFailure::AliasNotUnique;
        }

        const std::string_view path(row[*pathColumn].c_str());
        if (!path.ends_with(".app")) {
            return ProbeFailure::CatalogueInvalid;
        }

        provider = RED4ext::ResourcePath(path.data(), path.size());
    }

    if (provider.IsEmpty()) {
        return ProbeFailure::AliasNotUnique;
    }

    return provider;
}

// A read failure terminates the current stage with its typed reason.
template <class Error> Step Fail(Error error)
{
    return IronFixer::StageFailure<Failure>{error};
}

Step ResumeAlias(Pipeline::Context& context, AliasResult result)
{
    if (const auto* error = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return Fail(*error);
    }

    auto& read = std::get<AliasRead>(result);
    if (const auto* error = std::get_if<ProbeFailure>(&read)) {
        return Fail(*error);
    }

    context.GetPayload().alias = std::move(std::get<std::string>(read));
    return IronFixer::Advance{};
}

Step ResumeProvider(Pipeline::Context& context, ProviderResult result)
{
    if (const auto* error = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return Fail(*error);
    }

    auto& read = std::get<ProviderRead>(result);
    if (const auto* error = std::get_if<ProbeFailure>(&read)) {
        return Fail(*error);
    }
    if (const auto* error = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return Fail(*error);
    }

    context.GetPayload().provider = std::get<RED4ext::ResourcePath>(read);
    return IronFixer::Advance{};
}

Step ResumePackage(Pipeline::Context& context, IronFixer::AppearancePackageResult result,
                   bool expectMissing)
{
    if (const auto* error = std::get_if<IronFixer::NativeRequestError>(&result)) {
        return Fail(*error);
    }

    auto& read = std::get<IronFixer::AppearancePackageRead>(result);
    if (const auto* error = std::get_if<IronFixer::ResourceReadError>(&read)) {
        return Fail(*error);
    }

    if (const auto* error = std::get_if<IronFixer::AppearancePackageError>(&read)) {
        if (expectMissing && *error == IronFixer::AppearancePackageError::DefinitionMissing) {
            context.GetPayload().missingConfirmed = true;
            return IronFixer::Advance{};
        }
        return Fail(*error);
    }

    if (expectMissing) {
        return Fail(ProbeFailure::UnexpectedDefinition);
    }

    context.GetPayload().packages.push_back(
        std::move(std::get<IronFixer::AppearancePackage>(read)));
    return IronFixer::Advance{};
}

// Report only a bounded summary from the owned values on the worker.
bool ReportPackage(spdlog::logger& logger, const IronFixer::AppearancePackage& package,
                   const char* name, std::size_t expectedComponents, std::ptrdiff_t expectedMeshes)
{
    const auto meshes = std::ranges::count_if(
        package.components, [](const auto& component) { return component.mesh.has_value(); });
    const auto placements = std::ranges::count_if(
        package.components, [](const auto& component) { return component.placement.has_value(); });
    const auto parentBindings =
        std::ranges::count_if(package.components, [](const auto& component) {
            return component.placement && component.placement->parent.has_value();
        });
    const auto skinBindings = std::ranges::count_if(
        package.components, [](const auto& component) { return component.skinning.has_value(); });
    const auto firstMesh = std::ranges::find_if(
        package.components, [](const auto& component) { return component.mesh.has_value(); });

    logger.info("[Temporary] [AP] result; definition={}; definitionHash={}; provider={}; "
                "components={}; meshes={}; placements={}; parentBindings={}; skinBindings={}; "
                "workerThread={}",
                name, package.key.definition.hash, package.key.provider.hash,
                package.components.size(), meshes, placements, parentBindings, skinBindings,
                GetCurrentThreadId());

    if (firstMesh != package.components.end() && firstMesh->mesh) {
        const auto& value = *firstMesh->mesh;
        logger.info("[Temporary] [AP] sample; definition={}; componentName={}; type={}; "
                    "meshHash={}; meshAppearanceHash={}; chunkMask={}; enabled={}",
                    name, firstMesh->name.hash, firstMesh->type.hash, value.mesh.hash,
                    value.appearance.hash, value.chunkMask, firstMesh->enabled);
    }

    return package.key.definition == RED4ext::CName(name) &&
           package.components.size() == expectedComponents && meshes == expectedMeshes;
}

const char* Describe(IronFixer::AppearancePackageError error) noexcept
{
    using enum IronFixer::AppearancePackageError;
    switch (error) {
    case InvalidKey:
        return "invalid key";
    case DefinitionMissing:
        return "definition missing";
    case DefinitionAmbiguous:
        return "definition ambiguous";
    case DefinitionInvalid:
        return "definition invalid";
    case InheritedDefinition:
        return "inherited definition unsupported";
    case SourceBusy:
        return "source busy";
    case LayoutInvalid:
        return "unsupported or invalid layout";
    case LoaderUnavailable:
        return "passive loader unavailable";
    case ResultsInvalid:
        return "package results invalid";
    case NativeException:
        return "native exception";
    case ObservationTimeout:
        return "observation deadline exceeded";
    }
    return "unknown";
}

bool PinProbeModule()
{
    static wchar_t moduleAnchor = L'\0';
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_PIN,
                              &moduleAnchor, &module) != FALSE;
}

} // namespace

void AppearancePackageProbe::Start(ExecutionHost& host, const IronFixer::PostNativeTask& native,
                                   const IronFixer::NativeFlightRegistry::RequestFactory& factory,
                                   const std::shared_ptr<spdlog::logger>& logger)
{
    if (!PinProbeModule()) {
        logger->warn("[Temporary] [AP] callback code not pinned; no jobs admitted");
        return;
    }

    logger->info("[Temporary] [AP] probe started; diagnostic DLL pinned; nativeThread={}",
                 GetCurrentThreadId());

    const auto extract = [factory, native, logger](const char* name, bool expectMissing = false) {
        return [factory, native, logger, name, expectMissing](Pipeline::Context& context) -> Step {
            logger->info("[Temporary] [AP] request; definition={}; provider={}", name,
                         context.GetPayload().provider.hash);
            logger->flush();
            return context.Await<IronFixer::AppearancePackageResult>(
                IronFixer::MakeAppearancePackageRequest(
                    factory, native, {context.GetPayload().provider, RED4ext::CName(name)}),
                [expectMissing, logger, name](Pipeline::Context& resumed,
                                              IronFixer::AppearancePackageResult result) {
                    const auto* read = std::get_if<IronFixer::AppearancePackageRead>(&result);
                    if (read) {
                        if (const auto* package = std::get_if<IronFixer::AppearancePackage>(read)) {
                            logger->info("[Temporary] [AP] delivered; definition={}; components={}",
                                         name, package->components.size());
                        }
                    }
                    return ResumePackage(resumed, std::move(result), expectMissing);
                });
        };
    };

    Pipeline pipeline(
        {[native](Pipeline::Context& context) -> Step {
             return context.Await<AliasResult>(
                 IronFixer::MakeNativeRequest(
                     native, [record = context.GetRecipe()](
                                 const IronFixer::LifecycleToken&) { return ReadAlias(record); }),
                 ResumeAlias);
         },
         [native, factory](Pipeline::Context& context) -> Step {
             return context.Await<ProviderResult>(
                 factory.MakeFlightRequest<IronFixer::ResourceFlight>(
                     native,
                     [](IronFixer::ResourceFlight& flight,
                        const IronFixer::LifecycleToken&) noexcept {
                         flight.Submit(RED4ext::ResourcePath(cataloguePath));
                     },
                     [](IronFixer::ResourceFlight& flight, const IronFixer::LifecycleToken&,
                        bool) noexcept { return flight.IsFinished(); },
                     [alias = context.GetPayload().alias](IronFixer::ResourceFlight& flight) {
                         return ReadCatalogue(flight, alias);
                     }),
                 ResumeProvider);
         },
         extract("default"), extract("panam"),
         extract("skinshaker_temporary_missing_definition", true)},
        [](Payload&& payload) { return std::move(payload); });

    operation = host.Submit(
        pipeline, std::string("Items.Preset_Grad_Default"), {},
        [logger](Pipeline::Outcome outcome) {
            try {
                if (const auto* value = std::get_if<Payload>(&outcome)) {
                    logger->info("[Temporary] [AP] provider discovered; alias={}; provider={}",
                                 value->alias, value->provider.hash);
                    if (value->packages.size() == 2) {
                        const bool defaultMatch =
                            ReportPackage(*logger, value->packages[0], "default", 20, 10);
                        const bool panamMatch =
                            ReportPackage(*logger, value->packages[1], "panam", 30, 17);
                        logger->info(
                            "[Temporary] [AP] probe complete; defaultMatch={}; panamMatch={}; "
                            "missingDefinition={}",
                            defaultMatch, panamMatch, value->missingConfirmed);
                    } else {
                        logger->warn("[Temporary] [AP] unexpected package count={}",
                                     value->packages.size());
                    }
                } else if (const auto* failed = std::get_if<Pipeline::Failed>(&outcome)) {
                    logger->warn("[Temporary] [AP] stage failed; stage={}; completedPackages={}",
                                 failed->stageIndex, failed->partial.packages.size());
                    if (const auto* reason = std::get_if<Failure>(&failed->reason)) {
                        if (const auto* packageError =
                                std::get_if<IronFixer::AppearancePackageError>(reason)) {
                            logger->warn("[Temporary] [AP] extraction failure; reason={}",
                                         Describe(*packageError));
                        }
                        logger->warn(
                            "[Temporary] [AP] domain failure; kind={}; code={}", reason->index(),
                            std::visit([](auto error) { return static_cast<unsigned>(error); },
                                       *reason));
                    } else {
                        logger->warn("[Temporary] [AP] pipeline failure; code={}",
                                     static_cast<unsigned>(
                                         std::get<IronFixer::PipelineError>(failed->reason)));
                    }
                } else {
                    logger->info("[Temporary] [AP] cancelled");
                }
                logger->flush();
            } catch (...) {
                // A diagnostic failure must not escape the consumer completion contract.
                return;
            }
        });

    if (!operation) {
        logger->warn("[Temporary] [AP] operation rejected");
    }
}

void AppearancePackageProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }
}

} // namespace SkinShaker
