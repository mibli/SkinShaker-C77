#include <ironfixer/EquippedWeaponDiscovery.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace IronFixer {
namespace {

using Context = EquippedWeaponAppearancePipeline::Context;
using Step = StageResult<EquippedWeaponAppearanceFailure>;

template <class Error> Step Fail(Error error)
{
    return StageFailure<EquippedWeaponAppearanceFailure>{std::move(error)};
}

template <class Value, class... Errors, class Accept>
Step Consume(NativeResult<std::variant<Value, Errors...>> result, Accept accept)
{
    if (const auto* error = std::get_if<NativeRequestError>(&result)) {
        return Fail(*error);
    }

    return std::visit(
        [&accept](auto& value) -> Step {
            if constexpr (std::is_same_v<std::decay_t<decltype(value)>, Value>) {
                return accept(std::move(value));
            } else {
                return Fail(std::move(value));
            }
        },
        std::get<std::variant<Value, Errors...>>(result));
}

Step Equipment(Context& context, const PostNativeTask& native, bool recheck)
{
    return context.Await<EquippedWeaponResult>(
        MakeEquippedWeaponRequest(native, context.GetRecipe().index),
        [recheck](Context& resumed, EquippedWeaponResult result) {
            return Consume(result, [&](EquippedWeaponSlot slot) -> Step {
                auto& original = resumed.GetPayload().slot;
                if (recheck) {
                    if (!original || original->owner != slot.owner || original->item != slot.item) {
                        return Fail(EquippedWeaponAppearanceError::SlotChanged);
                    }
                } else {
                    original = slot;
                }

                return Advance{};
            });
        });
}

Step Composition(Context& context, const PostNativeTask& native, bool recheck)
{
    const auto& slot = context.GetPayload().slot;
    if (!slot) {
        return PipelineError::InvalidStageResult;
    }

    if (!slot->item) {
        return Advance{};
    }

    return context.Await<InstalledCompositionResult>(
        MakeInstalledCompositionRequest(native, *slot->item),
        [recheck](Context& resumed, InstalledCompositionResult result) {
            return Consume(std::move(result), [&](InstalledComposition composition) -> Step {
                auto& payload = resumed.GetPayload();
                if (!payload.slot || payload.slot->item != composition.identity) {
                    return Fail(EquippedWeaponAppearanceError::SlotChanged);
                }

                if (recheck) {
                    if (!payload.composition ||
                        !std::is_permutation(payload.composition->parts.begin(),
                                             payload.composition->parts.end(),
                                             composition.parts.begin(), composition.parts.end())) {
                        return Fail(EquippedWeaponAppearanceError::CompositionChanged);
                    }

                    return Advance{};
                }

                payload.composition = std::move(composition);
                auto add = [&payload](RED4ext::TweakDBID id) {
                    if (std::ranges::find(payload.records, id, &LogicalRecordEvidence::recordID) ==
                        payload.records.end()) {
                        payload.records.push_back({id, {}, {}});
                    }
                };
                add(payload.composition->identity.item.tdbid);

                for (const auto& part : payload.composition->parts) {
                    add(part.item.tdbid);
                }

                return Advance{};
            });
        });
}

Step Records(Context& context, const PostNativeTask& native, std::size_t index)
{
    const auto& records = context.GetPayload().records;
    if (index >= records.size()) {
        return Advance{};
    }

    return context.Await<ItemAppearanceResult>(
        MakeItemAppearanceRequest(native, records[index].recordID),
        [native, index](Context& resumed, ItemAppearanceResult result) -> Step {
            if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                return Fail(*error);
            }

            resumed.GetPayload().records[index].read =
                std::move(std::get<RecordReadResult<ItemAppearanceRecord>>(result));
            return Records(resumed, native, index + 1);
        });
}

Step Factory(Context& context, const NativeFlightRegistry::RequestFactory& factory,
             const PostNativeTask& native, FactoryCatalogueScope scope)
{
    const auto& records = context.GetPayload().records;
    const auto needs = std::ranges::any_of(records, [](const auto& evidence) {
        const auto* record =
            evidence.read ? std::get_if<ItemAppearanceRecord>(&*evidence.read) : nullptr;
        return record && !record->appearanceResourceName.IsNone();
    });
    if (!needs) {
        return Advance{};
    }

    return context.Await<FactoryCatalogueResult>(
        MakeFactoryCatalogueRequest(factory, native, scope),
        [](Context& resumed, FactoryCatalogueResult result) {
            return Consume(std::move(result), [&](FactoryCatalogue table) -> Step {
                resumed.GetPayload().factories.push_back(std::move(table));
                return Advance{};
            });
        });
}

Step JoinProviders(Context& context)
{
    auto& payload = context.GetPayload();

    for (auto& evidence : payload.records) {
        const auto* record =
            evidence.read ? std::get_if<ItemAppearanceRecord>(&*evidence.read) : nullptr;
        if (!record) {
            continue;
        }

        evidence.alias = ResolveFactoryAlias(payload.factories, FactoryAliasDomain::Appearance,
                                             record->appearanceResourceName);
        if (evidence.alias->status != FactoryLookupStatus::Unique) {
            continue;
        }

        const auto provider = evidence.alias->matches.front().row.resource;
        if (std::ranges::find(payload.pendingProviders, provider) ==
            payload.pendingProviders.end()) {
            payload.pendingProviders.push_back(provider);
        }
    }

    return Advance{};
}

// Only the equipment pipeline's single worker accesses these detached values.
struct BodySnapshot {
    EquippedProviderCatalogue catalogue;
    std::vector<FinishInspection> finishes;
};

struct BodyCache {
    LifecycleToken session;
    std::vector<BodySnapshot> bodies;
};

Step ReuseBody(Context& context, BodyCache& cache)
{
    const auto& session = context.GetRecipe().session;

    if (cache.session != session || session.stop_requested()) {
        cache.bodies.clear();
        cache.session = session;
    }

    auto& payload = context.GetPayload();

    if (!session.stop_possible() || payload.records.empty()) {
        return Advance{};
    }

    const auto& root = payload.records.front().alias;

    if (!root || root->status != FactoryLookupStatus::Unique) {
        return Advance{};
    }

    const auto path = root->matches.front().row.resource;
    const auto body = std::ranges::find_if(
        cache.bodies, [path](const auto& entry) { return entry.catalogue.provider == path; });

    if (body != cache.bodies.end()) {
        payload.providers.push_back(body->catalogue);
        payload.providers.back().reused = true;
        payload.finishes = body->finishes;
        std::erase(payload.pendingProviders, path);
    }

    return Advance{};
}

Step Catalogues(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                const PostNativeTask& native, std::size_t index, bool inspectFinishes)
{
    const auto& providers = context.GetPayload().pendingProviders;
    if (index >= providers.size()) {
        return Advance{};
    }

    const auto provider = providers[index];
    const auto& root = context.GetPayload().records.front().alias;
    const bool inspectRoot = inspectFinishes && root &&
                             root->status == FactoryLookupStatus::Unique &&
                             root->matches.front().row.resource == provider;
    return context.Await<AppearanceCatalogueResult>(
        MakeAppearanceCatalogueRequest(factory, native, provider, inspectRoot),
        [factory, native, index, provider,
         inspectFinishes](Context& resumed, AppearanceCatalogueResult result) -> Step {
            if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                return Fail(*error);
            }

            resumed.GetPayload().providers.push_back(
                {provider, std::move(std::get<AppearanceCatalogueRead>(result))});
            return Catalogues(resumed, factory, native, index + 1, inspectFinishes);
        });
}

// [Temporary] GUI4. Inspect the root provider only. Installed part catalogues are
// evidence for the current loadout and are not interchangeable with the body.
FinishStatus ClassifyFinish(bool partReview, const AppearancePackageRead& read)
{
    const auto* package = std::get_if<AppearancePackage>(&read);

    if (!package) {
        return FinishStatus::Unavailable;
    }

    if (!package->partType.IsNone() || partReview) {
        return FinishStatus::PartReview;
    }

    const bool geometry = std::ranges::any_of(package->components, [](const auto& component) {
        return component.mesh && !component.mesh->mesh.IsEmpty();
    });

    return geometry ? FinishStatus::BodyCandidate : FinishStatus::NoGeometry;
}

Step InspectFinishes(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                     const PostNativeTask& native, std::size_t index)
{
    auto& payload = context.GetPayload();

    if (payload.records.empty()) {
        return Advance{};
    }

    const auto& root = payload.records.front().alias;

    if (!root || root->status != FactoryLookupStatus::Unique) {
        return Advance{};
    }

    const auto path = root->matches.front().row.resource;
    const auto provider =
        std::ranges::find(payload.providers, path, &EquippedProviderCatalogue::provider);
    const auto* catalogue = provider == payload.providers.end()
                                ? nullptr
                                : std::get_if<AppearanceCatalogue>(&provider->read);

    if (!catalogue || provider->reused) {
        return Advance{};
    }

    while (index < catalogue->definitions.size()) {
        const auto& header = catalogue->definitions[index];
        const AppearanceDefinitionKey key{path, header.name};
        const auto lookup = FindAppearanceDefinition(*catalogue, header.name);

        if (!std::holds_alternative<AppearanceDefinitionKey>(lookup) ||
            !header.parentAppearance.IsNone()) {
            const auto reason = std::holds_alternative<AppearanceDefinitionKey>(lookup)
                                    ? AppearancePackageError::InheritedDefinition
                                    : AppearancePackageError::DefinitionAmbiguous;
            payload.finishes.push_back({key, reason, FinishStatus::Unavailable});
            ++index;
            continue;
        }

        const bool partReview = !header.visuals || header.visuals->parts ||
                                header.visuals->overrides || header.visuals->masks;
        return context.Await<AppearancePackageResult>(
            MakeAppearancePackageRequest(factory, native, key),
            [factory, native, index, key, partReview](Context& resumed,
                                                      AppearancePackageResult result) -> Step {
                if (const auto* failure = std::get_if<NativeRequestError>(&result)) {
                    return Fail(*failure);
                }

                auto read = std::get<AppearancePackageRead>(std::move(result));
                const auto status = ClassifyFinish(partReview, read);
                resumed.GetPayload().finishes.push_back({key, std::move(read), status});
                return InspectFinishes(resumed, factory, native, index + 1);
            });
    }

    return Advance{};
}

Step RememberBody(Context& context, BodyCache& cache)
{
    const auto& payload = context.GetPayload();
    const auto& session = context.GetRecipe().session;

    if (session != cache.session || !session.stop_possible() || session.stop_requested() ||
        payload.finishes.empty() || std::ranges::any_of(payload.finishes, [](const auto& finish) {
            return finish.status == FinishStatus::Unavailable;
        })) {
        return Advance{};
    }

    const auto path = payload.records.front().alias->matches.front().row.resource;
    const auto provider =
        std::ranges::find(payload.providers, path, &EquippedProviderCatalogue::provider);

    // Two in-flight queries may have started before the first result arrived.
    if (!provider->reused && std::ranges::none_of(cache.bodies, [path](const auto& entry) {
            return entry.catalogue.provider == path;
        })) {
        cache.bodies.push_back({*provider, payload.finishes});
    }

    return Advance{};
}

EquippedWeaponAppearance Finalize(EquippedWeaponAppearancePayload&& payload)
{
    if (!payload.slot) {
        throw std::logic_error("Equipment query completed without a slot");
    }

    return {*payload.slot, std::move(payload.composition), std::move(payload.records),
            std::move(payload.providers), std::move(payload.finishes)};
}

} // namespace

EquippedWeaponAppearancePipeline
MakeEquippedWeaponAppearancePipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native, bool inspectFinishes)
{
    std::vector<EquippedWeaponAppearancePipeline::StageType> stages;
    stages.emplace_back([native](Context& context) { return Equipment(context, native, false); });
    stages.emplace_back([native](Context& context) { return Composition(context, native, false); });
    stages.emplace_back([native](Context& context) { return Records(context, native, 0); });

    for (const auto scope :
         {FactoryCatalogueScope::WeaponAppearances, FactoryCatalogueScope::PartAppearances}) {
        stages.emplace_back([factory, native, scope](Context& context) {
            return Factory(context, factory, native, scope);
        });
    }

    stages.emplace_back(JoinProviders);
    auto cache = std::make_shared<BodyCache>();

    if (inspectFinishes) {
        stages.emplace_back([cache](Context& context) { return ReuseBody(context, *cache); });
    }

    stages.emplace_back([factory, native, inspectFinishes](Context& context) {
        return Catalogues(context, factory, native, 0, inspectFinishes);
    });

    if (inspectFinishes) {
        stages.emplace_back([factory, native](Context& context) {
            return InspectFinishes(context, factory, native, 0);
        });
    }

    stages.emplace_back([native](Context& context) { return Composition(context, native, true); });
    stages.emplace_back([native](Context& context) { return Equipment(context, native, true); });

    if (inspectFinishes) {
        stages.emplace_back([cache](Context& context) { return RememberBody(context, *cache); });
    }

    return {std::move(stages), Finalize};
}

} // namespace IronFixer
