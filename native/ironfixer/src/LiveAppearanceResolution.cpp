#include <ironfixer/LiveAppearanceResolution.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <type_traits>

namespace IronFixer {
namespace {

using Context = LiveAppearanceResolutionPipeline::Context;
using Step = StageResult<LiveAppearanceFailure>;

constexpr std::array appearanceScopes{FactoryCatalogueScope::WeaponAppearances,
                                      FactoryCatalogueScope::PartAppearances};

template <class Error> Step Fail(Error error)
{
    return StageFailure<LiveAppearanceFailure>{std::move(error)};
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

bool IncludesLogical(const LiveAppearanceRecipe& recipe)
{
    return recipe.detail == LiveAppearanceDetail::LogicalAssociations;
}

OwnedItemIdentity OwnedIdentity(const LiveAssemblyIdentity& identity)
{
    return {identity.context, identity.owner, identity.item};
}

Step ValidateRecipe(Context& context)
{
    const auto& recipe = context.GetRecipe();
    if ((recipe.context != ItemOwnerContext::World &&
         recipe.context != ItemOwnerContext::InventoryPreview) ||
        (recipe.detail != LiveAppearanceDetail::ObservedOnly &&
         recipe.detail != LiveAppearanceDetail::LogicalAssociations)) {
        return Fail(LiveAppearanceError::InvalidRecipe);
    }

    if (recipe.expected) {
        const auto valid = std::visit(
            [&recipe](const auto& value) {
                const auto& expected = [&]() -> const auto& {
                    if constexpr (std::is_same_v<std::decay_t<decltype(value)>, OwnedItemQuery>) {
                        return value.identity;
                    } else {
                        return value;
                    }
                }();
                if (expected.context != recipe.context || !expected.owner ||
                    !expected.item.tdbid.IsValid()) {
                    return false;
                }

                if constexpr (std::is_same_v<std::decay_t<decltype(expected)>,
                                             LiveAssemblyIdentity>) {
                    return static_cast<bool>(expected.weapon);
                } else {
                    return true;
                }
            },
            *recipe.expected);

        if (!valid) {
            return Fail(LiveAppearanceError::InvalidRecipe);
        }
    }

    return Advance{};
}

std::vector<ObservedAppearanceGroup> GroupOccurrences(const LiveAssemblySnapshot& assembly)
{
    std::vector<ObservedAppearanceGroup> groups;

    for (std::size_t index = 0; index < assembly.components.size(); ++index) {
        const auto& descriptor = assembly.components[index].descriptor;
        auto found = std::ranges::find_if(groups, [&](const auto& group) {
            return group.provider == descriptor.appearancePath &&
                   group.definition == descriptor.appearanceName;
        });

        if (found == groups.end()) {
            groups.push_back({descriptor.appearancePath, descriptor.appearanceName, {index}, {}});
        } else {
            found->componentIndices.push_back(index);
        }
    }

    return groups;
}

Step ReadAssembly(Context& context, const PostNativeTask& native)
{
    return context.Await<LiveAssemblyResult>(
        MakeLiveAssemblyRequest(native, context.GetRecipe().context),
        [](Context& resumed, LiveAssemblyResult result) {
            return Consume(std::move(result), [&](LiveAssemblySnapshot assembly) -> Step {
                auto& payload = resumed.GetPayload();
                // Preserve even a mismatched actual observation for the consumer.
                payload.groups = GroupOccurrences(assembly);
                payload.assembly = std::move(assembly);

                if (const auto& expected = resumed.GetRecipe().expected; expected) {
                    const auto matches = std::visit(
                        [&payload](const auto& identity) {
                            if constexpr (std::is_same_v<std::decay_t<decltype(identity)>,
                                                         LiveAssemblyIdentity>) {
                                return payload.assembly->identity == identity;
                            } else if constexpr (std::is_same_v<std::decay_t<decltype(identity)>,
                                                                OwnedItemQuery>) {
                                return OwnedIdentity(payload.assembly->identity) ==
                                       identity.identity;
                            } else {
                                return OwnedIdentity(payload.assembly->identity) == identity;
                            }
                        },
                        *expected);

                    if (!matches && !std::holds_alternative<OwnedItemQuery>(*expected)) {
                        return Fail(LiveAppearanceError::AssemblyIdentityMismatch);
                    }
                }

                return Advance{};
            });
        });
}

Step ResolveItemQuery(Context& context, const PostNativeTask& native)
{
    const auto& expected = context.GetRecipe().expected;
    const auto* query = expected ? std::get_if<OwnedItemQuery>(&*expected) : nullptr;
    if (!query) {
        return Advance{};
    }

    const auto& assembly = context.GetPayload().assembly;
    if (!assembly) {
        return PipelineError::InvalidStageResult;
    }

    const auto mounted = OwnedIdentity(assembly->identity);
    if (mounted == query->identity) {
        return Advance{};
    }

    // Never use a query to cross owner/context boundaries.
    if (mounted.context != query->identity.context || mounted.owner != query->identity.owner ||
        mounted.item.tdbid != query->identity.item.tdbid) {
        return Fail(LiveAppearanceError::AssemblyIdentityMismatch);
    }

    return context.Await<OwnedItemLookupResult>(
        MakeOwnedItemLookupRequest(native, query->identity),
        [mounted, requested = query->identity](Context& resumed, OwnedItemLookupResult result) {
            return Consume(result, [&](OwnedItemIdentity resolved) -> Step {
                if (resolved != mounted) {
                    return Fail(LiveAppearanceError::AssemblyIdentityMismatch);
                }

                resumed.GetPayload().resolvedQuery = requested;
                return Advance{};
            });
        });
}

void AddLogicalOccurrence(LiveAppearancePayload& payload, RED4ext::TweakDBID recordID,
                          std::optional<std::size_t> partIndex)
{
    const auto found =
        std::ranges::find(payload.records, recordID, &LogicalRecordEvidence::recordID);
    const auto index = static_cast<std::size_t>(found - payload.records.begin());
    if (found == payload.records.end()) {
        payload.records.push_back({recordID, {}, {}});
    }

    payload.logical.push_back({partIndex, index});
}

Step ReadComposition(Context& context, const PostNativeTask& native)
{
    if (!IncludesLogical(context.GetRecipe())) {
        return Advance{};
    }

    const auto& assembly = context.GetPayload().assembly;
    if (!assembly) {
        return PipelineError::InvalidStageResult;
    }

    return context.Await<InstalledCompositionResult>(
        MakeInstalledCompositionRequest(native, OwnedIdentity(assembly->identity)),
        [](Context& resumed, InstalledCompositionResult result) {
            return Consume(std::move(result), [&](InstalledComposition composition) -> Step {
                auto& payload = resumed.GetPayload();
                if (!payload.assembly ||
                    composition.identity != OwnedIdentity(payload.assembly->identity)) {
                    return Fail(LiveAppearanceError::CompositionIdentityMismatch);
                }

                payload.composition = std::move(composition);
                AddLogicalOccurrence(payload, payload.composition->identity.item.tdbid, {});

                for (std::size_t index = 0; index < payload.composition->parts.size(); ++index) {
                    AddLogicalOccurrence(payload, payload.composition->parts[index].item.tdbid,
                                         index);
                }

                return Advance{};
            });
        });
}

// Each resumed continuation admits at most one more distinct record. Await yields between
// reads; cancellation prevents further submissions and no native pointer crosses a stage.
Step ReadRecord(Context& context, const PostNativeTask& native, std::size_t index)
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

            auto& evidence = resumed.GetPayload().records[index];
            evidence.read = std::move(std::get<RecordReadResult<ItemAppearanceRecord>>(result));
            return ReadRecord(resumed, native, index + 1);
        });
}

bool NeedsFactories(const LiveAppearancePayload& payload)
{
    return std::ranges::any_of(payload.records, [](const auto& evidence) {
        const auto* record =
            evidence.read ? std::get_if<ItemAppearanceRecord>(&*evidence.read) : nullptr;
        return record && !record->appearanceResourceName.IsNone();
    });
}

Step ReadFactory(Context& context, const NativeFlightRegistry::RequestFactory& factory,
                 const PostNativeTask& native, FactoryCatalogueScope scope)
{
    if (!NeedsFactories(context.GetPayload())) {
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

Step RecheckComposition(Context& context, const PostNativeTask& native)
{
    if (!IncludesLogical(context.GetRecipe())) {
        return Advance{};
    }

    const auto& composition = context.GetPayload().composition;
    if (!composition) {
        return PipelineError::InvalidStageResult;
    }

    return context.Await<InstalledCompositionResult>(
        MakeInstalledCompositionRequest(native, composition->identity),
        [](Context& resumed, InstalledCompositionResult result) {
            return Consume(std::move(result), [&](InstalledComposition checked) -> Step {
                const auto& original = resumed.GetPayload().composition;
                if (!original || checked.identity != original->identity) {
                    return Fail(LiveAppearanceError::CompositionIdentityMismatch);
                }

                if (!std::is_permutation(original->parts.begin(), original->parts.end(),
                                         checked.parts.begin(), checked.parts.end())) {
                    return Fail(LiveAppearanceError::CompositionChanged);
                }

                // Preserve the first checked list's order and its occurrence indices.
                return Advance{};
            });
        });
}

Step RecheckAssembly(Context& context, const PostNativeTask& native)
{
    if (!IncludesLogical(context.GetRecipe()) && !context.GetPayload().resolvedQuery) {
        return Advance{};
    }

    return context.Await<LiveAssemblyResult>(
        MakeLiveAssemblyRequest(native, context.GetRecipe().context),
        [](Context& resumed, LiveAssemblyResult result) {
            return Consume(std::move(result), [&](LiveAssemblySnapshot checked) -> Step {
                auto& payload = resumed.GetPayload();
                if (!payload.assembly || checked.identity != payload.assembly->identity ||
                    checked.entityTemplate != payload.assembly->entityTemplate) {
                    return Fail(LiveAppearanceError::AssemblyIdentityMismatch);
                }

                // Use the latest observed descriptors; no inference that either snapshot
                // is fully assembled or that their component sets have remained unchanged.
                payload.groups = GroupOccurrences(checked);
                payload.assembly = std::move(checked);
                return Advance{};
            });
        });
}

Step Associate(Context& context)
{
    auto& payload = context.GetPayload();
    for (auto& evidence : payload.records) {
        if (!evidence.read) {
            return PipelineError::InvalidStageResult;
        }

        if (const auto* record = std::get_if<ItemAppearanceRecord>(&*evidence.read)) {
            evidence.alias = ResolveFactoryAlias(payload.factories, FactoryAliasDomain::Appearance,
                                                 record->appearanceResourceName);
        }
    }

    for (std::size_t index = 0; index < payload.logical.size(); ++index) {
        const auto& occurrence = payload.logical[index];
        const auto& alias = payload.records[occurrence.recordIndex].alias;

        // A scoped miss, duplicate row or unexpected path does not choose a provider.
        if (!alias || alias->status != FactoryLookupStatus::Unique || alias->matches.size() != 1) {
            continue;
        }

        const auto provider = alias->matches.front().row.resource;
        if (provider.IsEmpty()) {
            continue;
        }

        for (auto& group : payload.groups) {
            if (group.provider == provider) {
                group.logicalCandidates.push_back(index);
            }
        }
    }

    return Advance{};
}

ResolvedLiveAppearance Finalize(LiveAppearancePayload&& payload)
{
    if (!payload.assembly) {
        throw std::logic_error("Live appearance resolution completed without an assembly");
    }

    std::vector<FactoryCatalogueScope> scopes;
    scopes.reserve(payload.factories.size());
    for (const auto& factory : payload.factories) {
        scopes.push_back(factory.scope);
    }

    return {std::move(*payload.assembly), std::move(payload.composition), std::move(payload.groups),
            std::move(payload.logical),   std::move(payload.records),     std::move(scopes),
            payload.resolvedQuery};
}

} // namespace

LiveAppearanceResolutionPipeline
MakeLiveAppearanceResolutionPipeline(const NativeFlightRegistry::RequestFactory& factory,
                                     const PostNativeTask& native)
{
    std::vector<LiveAppearanceResolutionPipeline::StageType> stages;
    stages.reserve(8 + appearanceScopes.size());
    stages.emplace_back(ValidateRecipe);
    stages.emplace_back([native](Context& context) { return ReadAssembly(context, native); });
    stages.emplace_back([native](Context& context) { return ResolveItemQuery(context, native); });
    stages.emplace_back([native](Context& context) { return ReadComposition(context, native); });
    stages.emplace_back([native](Context& context) { return ReadRecord(context, native, 0); });

    for (const auto scope : appearanceScopes) {
        stages.emplace_back([factory, native, scope](Context& context) {
            return ReadFactory(context, factory, native, scope);
        });
    }

    stages.emplace_back([native](Context& context) { return RecheckComposition(context, native); });
    stages.emplace_back([native](Context& context) { return RecheckAssembly(context, native); });
    stages.emplace_back(Associate);
    return {std::move(stages), Finalize};
}

} // namespace IronFixer
