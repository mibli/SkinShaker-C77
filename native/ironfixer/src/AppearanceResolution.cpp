#include <ironfixer/AppearanceResolution.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <type_traits>

namespace IronFixer {
namespace {

using Context = AppearanceResolutionPipeline::Context;
using Step = StageResult<AppearanceResolutionFailure>;

constexpr std::array appearanceScopes{FactoryCatalogueScope::WeaponAppearances,
                                      FactoryCatalogueScope::PartAppearances};

template <class Error> Step Fail(Error error)
{
    return StageFailure<AppearanceResolutionFailure>{std::move(error)};
}

template <class Value, class... Errors, class Accept>
Step Consume(NativeResult<std::variant<Value, Errors...>> result, Accept accept)
{
    if (const auto* error = std::get_if<NativeRequestError>(&result)) {
        return Fail(*error);
    }

    auto& read = std::get<std::variant<Value, Errors...>>(result);
    return std::visit(
        [&accept](auto& value) -> Step {
            if constexpr (std::is_same_v<std::decay_t<decltype(value)>, Value>) {
                return accept(std::move(value));
            } else {
                return Fail(std::move(value));
            }
        },
        read);
}

Step ValidateRecipe(Context& context)
{
    const auto& recipe = context.GetRecipe();
    auto& payload = context.GetPayload();

    if (const auto* source = std::get_if<RecordAppearanceSource>(&recipe)) {
        const auto& scopes = source->scopes;
        if (scopes.empty() || scopes.size() > appearanceScopes.size() ||
            std::ranges::any_of(scopes, [&](auto scope) {
                return std::ranges::find(appearanceScopes, scope) == appearanceScopes.end() ||
                       std::ranges::count(scopes, scope) != 1;
            })) {
            return Fail(AppearanceRecipeError::InvalidScope);
        }
    } else if (const auto* provider = std::get_if<RED4ext::ResourcePath>(&recipe)) {
        if (provider->IsEmpty()) {
            return Fail(AppearanceRecipeError::InvalidProvider);
        }

        payload.provider = *provider;
    } else {
        const auto& key = std::get<AppearanceDefinitionKey>(recipe);
        if (key.provider.IsEmpty() || key.definition.IsNone()) {
            return Fail(AppearanceRecipeError::InvalidDefinitionKey);
        }

        payload.provider = key.provider;
    }

    return Advance{};
}

Step ReadRecord(Context& context, const PostNativeTask& native)
{
    const auto* source = std::get_if<RecordAppearanceSource>(&context.GetRecipe());
    if (!source) {
        return Advance{};
    }

    return context.Await<ItemAppearanceResult>(
        MakeItemAppearanceRequest(native, source->recordID),
        [](Context& resumed, ItemAppearanceResult result) {
            return Consume(std::move(result), [&](ItemAppearanceRecord record) -> Step {
                auto& payload = resumed.GetPayload();
                payload.record = std::move(record);

                // None is an observed record value and cannot match a factory alias.
                if (payload.record->appearanceResourceName.IsNone()) {
                    payload.alias = FactoryAliasResolution{FactoryLookupStatus::AliasNone, {}};
                    return Fail(FactoryLookupStatus::AliasNone);
                }

                return Advance{};
            });
        });
}

Step ReadFactory(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                 const PostNativeTask& native, FactoryCatalogueScope scope)
{
    const auto* source = std::get_if<RecordAppearanceSource>(&context.GetRecipe());
    if (!source || std::ranges::find(source->scopes, scope) == source->scopes.end()) {
        return Advance{};
    }

    return context.Await<FactoryCatalogueResult>(
        MakeFactoryCatalogueRequest(factory, native, scope),
        [](Context& resumed, FactoryCatalogueResult result) {
            return Consume(std::move(result), [&](FactoryCatalogue catalogue) -> Step {
                resumed.GetPayload().factories.push_back(std::move(catalogue));
                return Advance{};
            });
        });
}

Step ResolveProvider(Context& context)
{
    auto& payload = context.GetPayload();
    if (payload.provider) {
        return Advance{};
    }

    if (!payload.record) {
        return PipelineError::InvalidStageResult;
    }

    payload.alias = ResolveFactoryAlias(payload.factories, FactoryAliasDomain::Appearance,
                                        payload.record->appearanceResourceName);

    if (payload.alias->status != FactoryLookupStatus::Unique) {
        return Fail(payload.alias->status);
    }

    payload.provider = payload.alias->matches.front().row.resource;
    return Advance{};
}

Step ReadCatalogue(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                   const PostNativeTask& native)
{
    if (std::holds_alternative<AppearanceDefinitionKey>(context.GetRecipe())) {
        return Advance{};
    }

    const auto& payload = context.GetPayload();
    if (!payload.provider) {
        return PipelineError::InvalidStageResult;
    }

    return context.Await<AppearanceCatalogueResult>(
        MakeAppearanceCatalogueRequest(factory, native, *payload.provider, payload.inspectVisuals),
        [](Context& resumed, AppearanceCatalogueResult result) {
            return Consume(std::move(result), [&](AppearanceCatalogue catalogue) -> Step {
                resumed.GetPayload().catalogue = std::move(catalogue);
                return Advance{};
            });
        });
}

Step ReadPackage(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                 const PostNativeTask& native)
{
    const auto* key = std::get_if<AppearanceDefinitionKey>(&context.GetRecipe());
    if (!key) {
        return Advance{};
    }

    return context.Await<AppearancePackageResult>(
        MakeAppearancePackageRequest(factory, native, *key),
        [](Context& resumed, AppearancePackageResult result) {
            return Consume(std::move(result), [&](AppearancePackage package) -> Step {
                resumed.GetPayload().package = std::move(package);
                return Advance{};
            });
        });
}

AppearanceResolutionResult Finalize(AppearanceResolutionPayload&& payload)
{
    if (payload.package) {
        return std::move(*payload.package);
    }

    if (!payload.catalogue) {
        throw std::logic_error("Appearance resolution completed without requested data");
    }

    std::optional<FactoryMatch> match;
    if (payload.alias && payload.alias->status == FactoryLookupStatus::Unique) {
        match = std::move(payload.alias->matches.front());
    }

    return ResolvedAppearanceCatalogue{std::move(*payload.catalogue), std::move(payload.record),
                                       std::move(match)};
}

} // namespace

DefinitionPrediction PredictDefinition(const ResolvedAppearanceCatalogue& source,
                                       RED4ext::CName rootName)
{
    if (!source.record) {
        return {};
    }

    const auto& definitions = source.catalogue.definitions;
    const auto& record = *source.record;
    auto match = [&](PredictionBasis basis, auto predicate) {
        DefinitionPrediction result{};

        for (const auto& definition : definitions) {
            if (predicate(definition)) {
                ++result.matches;
                result.name = definition.name;
            }
        }

        if (result.matches == 1) {
            result.basis = basis;
        } else {
            result.name = RED4ext::CName{};
        }

        return result;
    };

    if (!record.appearanceName.IsNone()) {
        return match(PredictionBasis::Explicit, [&](const auto& definition) {
            return definition.name == record.appearanceName;
        });
    }

    if (!record.visualTags.empty()) {
        const auto tags = match(PredictionBasis::Tags, [&](const auto& definition) {
            return std::ranges::all_of(record.visualTags, [&](auto tag) {
                return !tag.IsNone() && (std::ranges::find(definition.visualTags, tag) !=
                                             definition.visualTags.end() ||
                                         std::ranges::find(definition.inheritedVisualTags, tag) !=
                                             definition.inheritedVisualTags.end());
            });
        });

        if (tags.matches) {
            return tags;
        }
    }

    if (!rootName.IsNone()) {
        const auto sameName = match(PredictionBasis::RootName, [&](const auto& definition) {
            return definition.name == rootName;
        });

        if (sameName.matches) {
            return sameName;
        }
    }

    if (definitions.size() == 1) {
        return {definitions.front().name, PredictionBasis::Singleton, 1};
    }

    return {};
}

AppearanceResolutionPipeline
MakeAppearanceResolutionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                 const PostNativeTask& native)
{
    std::vector<AppearanceResolutionPipeline::StageType> stages;
    stages.reserve(5 + appearanceScopes.size());
    stages.emplace_back(ValidateRecipe);
    stages.emplace_back([native](Context& context) { return ReadRecord(context, native); });

    for (const auto scope : appearanceScopes) {
        stages.emplace_back([factory, native, scope](Context& context) {
            return ReadFactory(context, factory, native, scope);
        });
    }

    stages.emplace_back(ResolveProvider);
    stages.emplace_back(
        [factory, native](Context& context) { return ReadCatalogue(context, factory, native); });
    stages.emplace_back(
        [factory, native](Context& context) { return ReadPackage(context, factory, native); });
    return {std::move(stages), Finalize};
}

} // namespace IronFixer
