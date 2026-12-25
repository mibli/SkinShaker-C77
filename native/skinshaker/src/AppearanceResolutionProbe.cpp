#include "AppearanceResolutionProbe.hpp"
#include "ExecutionHost.hpp"

#include <ironfixer/AppearanceResolution.hpp>

#include <algorithm>
#include <atomic>
#include <type_traits>

namespace SkinShaker {
namespace {

using namespace IronFixer;
enum class ProbeCase : std::uint8_t { Record, Provider, Exact, MissingDefinition, AliasNone };

struct ProbeRequest {
    ProbeCase test;
    AppearanceResolutionRecipe recipe;
};

const char* CaseName(ProbeCase test)
{
    using enum ProbeCase;
    switch (test) {
    case Record:
        return "record";
    case Provider:
        return "provider";
    case Exact:
        return "exact";
    case MissingDefinition:
        return "missing-definition";
    case AliasNone:
        return "alias-none";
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

PostNativeTask CountPosts(PostNativeTask native, const std::shared_ptr<std::atomic_size_t>& posts)
{
    return [native = std::move(native), posts](NativeTask task) {
        ++*posts;
        return native(std::move(task));
    };
}

void ReportFailure(const AppearanceResolutionPipeline::Failed& failure, spdlog::logger& logger)
{
    const auto& partial = failure.partial;
    logger.info("[Temporary] [AR] failure; stage={}; record={}; tables={}; alias={}; provider={}; "
                "catalogue={}; package={}",
                failure.stageIndex, partial.record.has_value(), partial.factories.size(),
                partial.alias.has_value(), partial.provider.has_value(),
                partial.catalogue.has_value(), partial.package.has_value());

    if (const auto* reason = std::get_if<AppearanceResolutionFailure>(&failure.reason)) {
        std::visit(
            [&logger](const auto& error) {
                using Error = std::decay_t<decltype(error)>;
                if constexpr (std::is_same_v<Error, RecordReadFailure>) {
                    logger.info("[Temporary] [AR] record failure; code={}; record={}; getter={}",
                                static_cast<unsigned>(error.error), error.recordID.value,
                                error.getter.hash);
                } else if constexpr (std::is_same_v<Error, FactoryCatalogueFailure>) {
                    logger.info("[Temporary] [AR] factory failure; scope={}; code={}",
                                static_cast<unsigned>(error.scope),
                                static_cast<unsigned>(error.error));
                } else {
                    logger.info("[Temporary] [AR] domain failure; code={}",
                                static_cast<unsigned>(error));
                }
            },
            *reason);
    }
}

template <class Error>
bool HasFailure(const AppearanceResolutionPipeline::Failed& failure, Error expected)
{
    const auto* domain = std::get_if<AppearanceResolutionFailure>(&failure.reason);
    const auto* actual = domain ? std::get_if<Error>(domain) : nullptr;
    return actual && *actual == expected;
}

std::optional<AppearanceDefinitionKey> PanamKey(const AppearanceCatalogue& catalogue)
{
    if (catalogue.definitions.size() != 11) {
        return std::nullopt;
    }

    const auto result = FindAppearanceDefinition(catalogue, RED4ext::CName("panam"));
    if (const auto* key = std::get_if<AppearanceDefinitionKey>(&result)) {
        return *key;
    }

    return std::nullopt;
}

} // namespace

struct AppearanceResolutionProbe::State {
    State(const NativeFlightRegistry::RequestFactory& factory, const PostNativeTask& native,
          std::shared_ptr<spdlog::logger> sink)
        : logger(std::move(sink)), posts(std::make_shared<std::atomic_size_t>(0)),
          pipeline(MakeAppearanceResolutionPipeline(factory, CountPosts(native, posts)))
    {
    }

    // One writer per invocation. Update consumes next/allPassed only after acquiring ready.
    // The worker never submits to the lifecycle-owned host or retains a reference to it.
    std::shared_ptr<spdlog::logger> logger;
    std::shared_ptr<std::atomic_size_t> posts;
    AppearanceResolutionPipeline pipeline;
    std::atomic_bool ready{false};
    std::optional<ProbeRequest> next;
    bool allPassed = false;

    bool Check(const ProbeRequest& request, AppearanceResolutionPipeline::Outcome& outcome)
    {
        const auto count = posts->load();
        auto* result = std::get_if<AppearanceResolutionResult>(&outcome);
        auto* failure = std::get_if<AppearanceResolutionPipeline::Failed>(&outcome);

        logger->info("[Temporary] [AR] case completed; case={}; nativePosts={}; workerThread={}",
                     CaseName(request.test), count, GetCurrentThreadId());

        if (failure) {
            ReportFailure(*failure, *logger);
        }

        if (request.test == ProbeCase::Record || request.test == ProbeCase::Provider) {
            const auto* candidates =
                result ? std::get_if<ResolvedAppearanceCatalogue>(result) : nullptr;
            if (!candidates) {
                return false;
            }

            const auto key = PanamKey(candidates->catalogue);
            logger->info("[Temporary] [AR] candidates; definitions={}; provider={}; record={}; "
                         "factoryMatch={}",
                         candidates->catalogue.definitions.size(),
                         candidates->catalogue.provider.hash, candidates->record.has_value(),
                         candidates->match.has_value());

            if (!key) {
                return false;
            }

            if (request.test == ProbeCase::Record) {
                const auto& source = std::get<RecordAppearanceSource>(request.recipe);
                if (count != 4 || !candidates->record || !candidates->match ||
                    candidates->record->recordID != source.recordID ||
                    candidates->match->row.alias != candidates->record->appearanceResourceName ||
                    candidates->match->row.resource != key->provider) {
                    return false;
                }

                next = ProbeRequest{ProbeCase::Provider, key->provider};
            } else {
                if (count != 1 || candidates->record || candidates->match ||
                    key->provider != std::get<RED4ext::ResourcePath>(request.recipe)) {
                    return false;
                }

                next = ProbeRequest{ProbeCase::Exact, *key};
            }

            return true;
        }

        if (request.test == ProbeCase::Exact) {
            const auto* package = result ? std::get_if<AppearancePackage>(result) : nullptr;
            if (!package) {
                return false;
            }

            const auto meshes = std::ranges::count_if(
                package->components, [](const auto& c) { return c.mesh.has_value(); });
            logger->info(
                "[Temporary] [AR] package; provider={}; definition={}; components={}; meshes={}",
                package->key.provider.hash, package->key.definition.hash,
                package->components.size(), meshes);

            if (count != 1 || package->key != std::get<AppearanceDefinitionKey>(request.recipe) ||
                package->components.size() != 30 || meshes != 17) {
                return false;
            }

            next = ProbeRequest{
                ProbeCase::MissingDefinition,
                AppearanceDefinitionKey{package->key.provider,
                                        RED4ext::CName("skinshaker_temporary_missing_definition")}};
            return true;
        }

        if (!failure || count != 1) {
            return false;
        }

        const auto& partial = failure->partial;
        if (request.test == ProbeCase::MissingDefinition) {
            if (!HasFailure(*failure, AppearancePackageError::DefinitionMissing) ||
                !partial.provider ||
                *partial.provider != std::get<AppearanceDefinitionKey>(request.recipe).provider ||
                partial.record || !partial.factories.empty() || partial.catalogue ||
                partial.package) {
                return false;
            }

            next = ProbeRequest{ProbeCase::AliasNone,
                                RecordAppearanceSource{RED4ext::TweakDBID("Items.Panam_scope"),
                                                       {FactoryCatalogueScope::PartAppearances}}};
            return true;
        }

        if (!HasFailure(*failure, FactoryLookupStatus::AliasNone) || !partial.record ||
            !partial.record->appearanceResourceName.IsNone() || !partial.alias ||
            partial.alias->status != FactoryLookupStatus::AliasNone || !partial.factories.empty() ||
            partial.provider || partial.catalogue || partial.package) {
            return false;
        }

        allPassed = true;
        return true;
    }

    void Complete(const ProbeRequest& request,
                  AppearanceResolutionPipeline::Outcome outcome) noexcept
    {
        try {
            const bool passed = Check(request, outcome);
            logger->info("[Temporary] [AR] control; case={}; passed={}", CaseName(request.test),
                         passed);

            if (!passed) {
                next.reset();
                allPassed = false;
                logger->warn("[Temporary] [AR] probe stopped; control failed");
            } else if (allPassed) {
                logger->info("[Temporary] [AR] probe complete; all five controls matched");
            }

            logger->flush();
        } catch (...) {
            next.reset();
            allPassed = false;
        }

        ready.store(true, std::memory_order_release);
    }
};

void AppearanceResolutionProbe::Start(ExecutionHost& host, const PostNativeTask& native,
                                      const NativeFlightRegistry::RequestFactory& factory,
                                      const std::shared_ptr<spdlog::logger>& logger)
{
    if (!PinProbeModule()) {
        logger->warn("[Temporary] [AR] callback code not pinned; no jobs admitted");
        return;
    }

    logger->flush_on(spdlog::level::info);
    logger->info("[Temporary] [AR] probe started; nativeThread={}; diagnostic DLL pinned",
                 GetCurrentThreadId());
    state = std::make_shared<State>(factory, native, logger);
    state->next = ProbeRequest{
        ProbeCase::Record, RecordAppearanceSource{RED4ext::TweakDBID("Items.Preset_Grad_Default"),
                                                  {FactoryCatalogueScope::WeaponAppearances,
                                                   FactoryCatalogueScope::PartAppearances}}};
    SubmitNext(host);
}

void AppearanceResolutionProbe::SubmitNext(ExecutionHost& host)
{
    auto request = std::move(*state->next);
    state->next.reset();
    state->posts->store(0);
    state->logger->info("[Temporary] [AR] case request; case={}", CaseName(request.test));

    auto recipe = request.recipe;
    operation = host.Submit(state->pipeline, std::move(recipe), {},
                            [mailbox = state, request = std::move(request)](
                                AppearanceResolutionPipeline::Outcome outcome) {
                                mailbox->Complete(request, std::move(outcome));
                            });

    if (!operation) {
        state->logger->warn("[Temporary] [AR] operation rejected");
    }
}

void AppearanceResolutionProbe::Update(ExecutionHost& host)
{
    if (!state || !state->ready.exchange(false, std::memory_order_acquire)) {
        return;
    }

    if (state->next) {
        SubmitNext(host);
    }
}

void AppearanceResolutionProbe::Close() noexcept
{
    if (operation) {
        operation->Cancel();
    }

    state.reset();
}

} // namespace SkinShaker
