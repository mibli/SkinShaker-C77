#include <ironfixer/EquippedWeaponDiscovery.hpp>

#include <algorithm>
#include <array>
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
        MakeEquippedWeaponRequest(native, context.GetRecipe()),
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

Step Catalogues(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                const PostNativeTask& native, std::size_t index)
{
    const auto& providers = context.GetPayload().pendingProviders;
    if (index >= providers.size()) {
        return Advance{};
    }

    const auto provider = providers[index];
    return context.Await<AppearanceCatalogueResult>(
        MakeAppearanceCatalogueRequest(factory, native, provider),
        [factory, native, index, provider](Context& resumed,
                                           AppearanceCatalogueResult result) -> Step {
            if (const auto* error = std::get_if<NativeRequestError>(&result)) {
                return Fail(*error);
            }

            resumed.GetPayload().providers.push_back(
                {provider, std::move(std::get<AppearanceCatalogueRead>(result))});
            return Catalogues(resumed, factory, native, index + 1);
        });
}

EquippedWeaponAppearance Finalize(EquippedWeaponAppearancePayload&& payload)
{
    if (!payload.slot) {
        throw std::logic_error("Equipment query completed without a slot");
    }

    return {*payload.slot, std::move(payload.composition), std::move(payload.records),
            std::move(payload.providers)};
}

} // namespace

EquippedWeaponAppearancePipeline
MakeEquippedWeaponAppearancePipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native)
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
    stages.emplace_back(
        [factory, native](Context& context) { return Catalogues(context, factory, native, 0); });
    stages.emplace_back([native](Context& context) { return Composition(context, native, true); });
    stages.emplace_back([native](Context& context) { return Equipment(context, native, true); });
    return {std::move(stages), Finalize};
}

} // namespace IronFixer
