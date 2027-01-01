#include "EngineNotificationBridge.hpp"
#include "ResolutionCoordinator.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <type_traits>

namespace SkinShaker {
namespace {

using IronFixer::ComponentBatchPhase;
using IronFixer::ComponentWriteStatus;
using IronFixer::MeshTrialStatus;

using MeshClock = std::chrono::steady_clock;
// Throttle readiness observations only while a command has an outstanding continuation.
// Neither this interval nor the deadline is evidence of engine completion.
constexpr auto meshObservationInterval = std::chrono::milliseconds(100);
constexpr auto meshProgressDeadline = std::chrono::seconds(15);

const char* Label(MeshTrialStatus status)
{
    switch (status) {
    case MeshTrialStatus::DonorTargetMapped:
        return "latest donor mapped to requested target name";
    case MeshTrialStatus::ComponentsListed:
        return "component list written to log";
    case MeshTrialStatus::ComparisonObserved:
        return "muzzle/component comparison observed; read-only; see log";
    case MeshTrialStatus::InspectionLimitExceeded:
        return "mesh metadata exceeded inspection budget; comparison unavailable";
    case MeshTrialStatus::SharedAppearanceSubmitted:
        return "shared appearance submitted; wait then advance";
    case MeshTrialStatus::OriginalResourceObserved:
        return "original resource and shared appearance verified; advance to restore original "
               "appearance";
    case MeshTrialStatus::OriginalAppearanceSubmitted:
        return "original appearance submitted; wait then verify";
    case MeshTrialStatus::DeferredAppearanceSubmitted:
        return "original appearance submitted; wait then advance before final verify";
    case MeshTrialStatus::OriginalResourceFallbackObserved:
        return "original resource and native fallback verified; advance to restore original "
               "appearance";
    case MeshTrialStatus::DonorCaptured:
        return "donor captured";
    case MeshTrialStatus::ApplySubmitted:
        return "batch apply submitted; wait then advance";
    case MeshTrialStatus::AppliedObserved:
        return "batch resources and descriptors verified";
    case MeshTrialStatus::RestoreSubmitted:
        return "batch restore submitted; wait then advance";
    case MeshTrialStatus::RestoredObserved:
        return "original resources and descriptors verified; backing released";
    case MeshTrialStatus::Discarded:
        return "donor discarded";
    case MeshTrialStatus::InvalidPhase:
        return "invalid phase; no write";
    case MeshTrialStatus::AssemblyUnavailable:
        return "draw the intended weapon";
    case MeshTrialStatus::ComponentUnavailable:
        return "component absent, ambiguous, disabled or unsupported type";
    case MeshTrialStatus::IncompatibleDonor:
        return "incompatible donor identity, template, type or resource";
    case MeshTrialStatus::BindingMismatch:
        return "placement or skinning differs";
    case MeshTrialStatus::AppearanceMismatch:
        return "appearance or chunk mask differs";
    case MeshTrialStatus::SignatureMismatch:
        return "component method unavailable or incompatible";
    case MeshTrialStatus::ObservationChanged:
        return "exact observation changed; no further write";
    case MeshTrialStatus::EffectiveResourceNotObserved:
        return "verification failed; inspect log; no further automatic write";
    case MeshTrialStatus::InvocationUnconfirmed:
        return "submission unconfirmed; retain baseline; do not resubmit";
    case MeshTrialStatus::Cancelled:
        return "session or command cancelled";
    case MeshTrialStatus::PlanRejected:
        return "mixed property plan not admitted";
    case MeshTrialStatus::Pending:
        return "batch pending; no completion yet";
    case MeshTrialStatus::DescriptorVerificationPending:
        return "descriptors submitted; wait then advance";
    case MeshTrialStatus::RestoredAwaitingFinalCheck:
        return "original resources and descriptors verified; run final verify to release backing";
    }
    return "unknown mesh trial result";
}

const char* EffectiveAppearanceLabel(IronFixer::EffectiveAppearanceState state)
{
    using State = IronFixer::EffectiveAppearanceState;
    switch (state) {
    case State::Exact:
        return "exact";
    case State::NativeFallback:
        return "fallback";
    case State::Unavailable:
        return "unavailable";
    case State::Inconsistent:
        return "inconsistent";
    case State::Disabled:
        return "disabled";
    }
    return "unknown";
}

std::string EffectiveAppearanceSummary(const IronFixer::ComponentWriteResult& result)
{
    using State = IronFixer::EffectiveAppearanceState;
    const auto count = [&](State state) {
        return std::ranges::count(result.effectiveAppearances, state,
                                  &IronFixer::ComponentEffectiveAppearance::state);
    };
    return fmt::format(
        "effective exact={}; fallback={}; unavailable={}; inconsistent={}; disabled={}",
        count(State::Exact), count(State::NativeFallback), count(State::Unavailable),
        count(State::Inconsistent), count(State::Disabled));
}

std::string DescribeName(RED4ext::CName name)
{
    const auto* text = name.ToString();
    return fmt::format("{}({})", text ? text : "?", name.hash);
}

std::string DescribeName(const std::optional<RED4ext::CName>& name)
{
    return name ? DescribeName(*name) : "n/a";
}

std::string DescribeNames(const std::vector<RED4ext::CName>& names)
{
    std::string description = "[";
    for (const auto name : names) {
        if (description.size() > 1) {
            description += ", ";
        }

        description += DescribeName(name);
    }

    return description + "]";
}

void PublishLiveMeshResources(spdlog::logger& logger, AppearanceQueryReply& reply,
                              const IronFixer::LiveMeshResourceRead& read)
{
    using IronFixer::MeshResourceReadStatus;
    if (const auto* failure = std::get_if<IronFixer::LiveAssemblyFailure>(&read)) {
        reply.Publish(fmt::format("[RRI] Inspection rejected; error={}. No write.",
                                  static_cast<unsigned>(failure->error)));
        return;
    }

    const auto& inspection = std::get<IronFixer::LiveMeshResourceInspection>(read);
    std::size_t rigid = 0, skinned = 0, unsupported = 0, observed = 0, pathMatches = 0;
    std::size_t controlMatches = 0, controlMismatches = 0, declaredInCatalogue = 0;
    const auto optionalBool = [](std::optional<bool> value) {
        return value ? (*value ? "true" : "false") : "n/a";
    };

    for (const auto& mesh : inspection.meshes) {
        const auto status = mesh.status;
        const bool available = status == MeshResourceReadStatus::Observed;
        const bool pathMatchesDeclared =
            available && mesh.observedResource == mesh.declaredResource;
        const bool declaredFound =
            available && !mesh.declaredAppearance.IsNone() &&
            std::ranges::find(mesh.catalogue, mesh.declaredAppearance) != mesh.catalogue.end();
        if (status == MeshResourceReadStatus::UnsupportedClass) {
            ++unsupported;
        } else if (mesh.skinned) {
            ++skinned;
        } else {
            ++rigid;
        }

        observed += available;
        pathMatches += pathMatchesDeclared;
        declaredInCatalogue += declaredFound;
        controlMatches += mesh.typedHandleMatches == true;
        controlMismatches += mesh.typedHandleMatches == false;
        logger.info(
            "[Temporary] [RRI] occurrence={}; name={}; type={}; enabled={}; status={}; "
            "declaredResource={}; observedResource={}; pathMatches={}; "
            "declaredAppearance={}; declaredInCatalogue={}; typedHandleMatches={}; "
            "typedEffectiveAppearance={}; typedEffectiveInCatalogue={}; "
            "catalogue={}; nullAppearances={}",
            mesh.occurrence, DescribeName(mesh.name), DescribeName(mesh.type), mesh.enabled,
            static_cast<unsigned>(status), mesh.declaredResource.hash, mesh.observedResource.hash,
            available ? optionalBool(pathMatchesDeclared) : "n/a",
            DescribeName(mesh.declaredAppearance), available ? optionalBool(declaredFound) : "n/a",
            optionalBool(mesh.typedHandleMatches), DescribeName(mesh.typedAppearance),
            optionalBool(mesh.typedAppearanceInCatalogue), DescribeNames(mesh.catalogue),
            mesh.nullAppearances);
    }

    const auto summary = fmt::format(
        "[RRI] Resource inspection: rigid={}; skinned={}; other={}; observed={}; pathMatches={}; "
        "declaredInCatalogue={}; skinnedControlMatches={}; controlMismatches={}. No write; see "
        "log.",
        rigid, skinned, unsupported, observed, pathMatches, declaredInCatalogue, controlMatches,
        controlMismatches);
    logger.info("[Temporary] {} weapon={}; attempted=0; thread={}", summary,
                inspection.identity.weapon.hash, GetCurrentThreadId());
    reply.Publish(summary);
}

// [Temporary] A loaded proxy or a matching dependency does not establish visibility.
// [Temporary] VCD retains occurrence multiplicity even for repeated names and CRUIDs.
std::string LogVisualDependencies(spdlog::logger& logger,
                                  const IronFixer::ResolvedLiveAppearance& live,
                                  const IronFixer::LiveMeshResourceInspection& read)
{
    const auto& assembly = live.assembly;
    const auto& identity = assembly.identity;
    std::vector<std::size_t> hits(assembly.components.size());
    std::size_t rows{}, missing{}, ambiguous{}, uncovered{};
    const auto label =
        fmt::format("[VCD] {} weapon={}",
                    identity.context == IronFixer::ItemOwnerContext::World ? "world" : "preview",
                    identity.weapon.hash);
    logger.info(
        "[Temporary] {} record={}; seed={}; flags={}; template={}; components={}; groups={}", label,
        identity.item.tdbid.value, identity.item.rngSeed, identity.item.flags,
        assembly.entityTemplate.hash, assembly.components.size(), live.groups.size());

    for (const auto& proxy : read.meshes) {
        logger.info("[Temporary] [VCD] proxy={}; declared={}; loaded={}; status={}",
                    proxy.occurrence, proxy.declaredResource.hash, proxy.observedResource.hash,
                    static_cast<unsigned>(proxy.status));
    }

    for (const auto& controller : read.controllers) {
        const auto ordinal = controller.component.ordinal;
        logger.info("[Temporary] [VCD] controller={}; proxy={}; loaded={}; cooked={}; rows={}",
                    ordinal, controller.meshProxy.hash, controller.proxyLoaded,
                    controller.cookedData.hash, controller.dependencies.size());

        for (const auto& row : controller.dependencies) {
            const auto matches = controller.Compare(row, assembly, read.meshes);
            ++rows;
            if (matches.exact.empty()) {
                ++missing;
            } else if (matches.exact.size() > 1 || matches.multiplicity > 1) {
                ++ambiguous;
            }

            std::string indices;
            for (const auto index : matches.exact) {
                ++hits[index];
                indices += fmt::format(" {}", assembly.components[index].ordinal);
            }

            logger.info("[Temporary] [VCD] controller={}; row={}; name={}; mesh={}; appearance={}; "
                        "copies={}; nameHits={}; pathHits={}; exact=[{}]",
                        ordinal, rows, DescribeName(row.component), row.mesh.hash,
                        DescribeName(row.appearance), matches.multiplicity, matches.names,
                        matches.paths, indices);
        }
    }

    for (std::size_t i = 0; i < live.groups.size(); ++i) {
        const auto& group = live.groups[i];
        std::string candidates;
        for (const auto logical : group.logicalCandidates) {
            const auto& part = live.logical[logical].partIndex;
            if (!part) {
                candidates += " root";
            } else if (live.composition) {
                const auto& installed = live.composition->parts[*part];
                candidates += fmt::format(" part={} slot={} record={}", *part, installed.slot.value,
                                          installed.item.tdbid.value);
            }
        }

        logger.info("[Temporary] [VCD] group={}; provider={}; source={}; candidates=[{}]", i,
                    group.provider.hash, DescribeName(group.definition), candidates);
        for (const auto index : group.componentIndices) {
            const auto& component = assembly.components[index];
            const auto& descriptor = component.descriptor;
            const bool proxy = std::ranges::any_of(read.meshes, [&](const auto& value) {
                return value.occurrence == component.ordinal;
            });

            if (descriptor.mesh && !proxy && !hits[index]) {
                ++uncovered;
            }

            logger.info(
                "[Temporary] [VCD] occurrence={}; group={}; name={}; class={}; enabled={}; "
                "proxy={}; mesh={}; appearance={}; exactRows={}",
                component.ordinal, i, DescribeName(descriptor.name), DescribeName(descriptor.type),
                descriptor.enabled, proxy, descriptor.mesh ? descriptor.mesh->mesh.hash : 0,
                descriptor.mesh ? DescribeName(descriptor.mesh->appearance) : "n/a", hits[index]);
        }
    }

    return fmt::format("{} proxies={} controllers={} rows={} missing={} ambiguous={} uncovered={}",
                       label, read.meshes.size(), read.controllers.size(), rows, missing, ambiguous,
                       uncovered);
}

// [Temporary] Keep resource references separate from the controller's component tuples.
void LogDefinitionVisuals(spdlog::logger& logger, const IronFixer::AppearanceCatalogue& catalogue,
                          const IronFixer::ResolvedLiveAppearance& observed)
{
    const auto paths = [](const auto& entries) {
        std::string text;
        for (const auto& entry : entries) {
            text += fmt::format(" {}", entry.hash);
        }

        return text;
    };

    for (const auto& header : catalogue.definitions) {
        if (!header.visuals) {
            continue;
        }

        const auto& fields = *header.visuals;
        const auto stamped = std::ranges::any_of(observed.groups, [&](const auto& group) {
            return group.provider == catalogue.provider && group.definition == header.name;
        });
        logger.info("[Temporary] [VCD] appearanceAppearanceDefinition provider={}; name={}; "
                    "stamped={}; parent={}; proxy={}; appearance={}; cookedOverride={}; "
                    "forcedLod={}; masks={}; parts={}; overrides={}; resolved=[{}]; loose=[{}]",
                    catalogue.provider.hash, DescribeName(header.name), stamped,
                    DescribeName(header.parentAppearance), fields.proxy.hash,
                    DescribeName(fields.appearance), fields.cooked.hash, fields.forcedLod,
                    fields.masks, fields.parts, fields.overrides, paths(fields.resolved),
                    paths(fields.loose));
    }
}

void PublishAppearanceProxies(spdlog::logger& logger, AppearanceQueryReply& reply,
                              IronFixer::ItemOwnerContext context,
                              const IronFixer::LiveMeshResourceRead& read)
{
    const auto* slot = context == IronFixer::ItemOwnerContext::World ? "world" : "preview";

    if (const auto* failure = std::get_if<IronFixer::LiveAssemblyFailure>(&read)) {
        const auto message = fmt::format("[API] {} inspection rejected; error={}. No write.", slot,
                                         static_cast<unsigned>(failure->error));
        logger.info("[Temporary] {}", message);
        reply.Publish(message);
        return;
    }

    const auto& inspection = std::get<IronFixer::LiveMeshResourceInspection>(read);
    const auto& identity = inspection.identity;
    const auto summary =
        fmt::format("[API] {}; weapon={}; proxies={}; controllers={}. No write.", slot,
                    identity.weapon.hash, inspection.meshes.size(), inspection.controllers.size());
    logger.info("[Temporary] {} owner={}; record={}; seed={}; flags={}; appearance={}; thread={}",
                summary, identity.owner.hash, identity.item.tdbid.value, identity.item.rngSeed,
                identity.item.flags, DescribeName(inspection.entityAppearance),
                GetCurrentThreadId());

    for (const auto& mesh : inspection.meshes) {
        if (!mesh.proxy) {
            continue;
        }

        const auto& component = mesh.proxy->descriptor;
        const auto& placement = component.placement;
        const auto* parent = placement && placement->parent ? &*placement->parent : nullptr;
        logger.info(
            "[Temporary] [API] proxy={}; id={}; name={}; class={}; enabled={}; provider={}; "
            "source={}; "
            "parent={}; binding={}; bindingEnabled={}; slot={}; status={}; declared={}; loaded={}; "
            "appearance={}; catalogue={}; mask={}",
            mesh.occurrence, mesh.proxy->id.unk00, DescribeName(mesh.name), DescribeName(mesh.type),
            mesh.enabled, component.appearancePath.hash, DescribeName(component.appearanceName),
            parent ? DescribeName(parent->name) : "n/a",
            parent ? DescribeName(parent->type) : "n/a", parent && parent->enabled,
            parent ? DescribeName(parent->slot) : "n/a", static_cast<unsigned>(mesh.status),
            mesh.declaredResource.hash, mesh.observedResource.hash,
            DescribeName(mesh.declaredAppearance), DescribeNames(mesh.catalogue),
            component.mesh ? component.mesh->chunkMask : 0);
    }

    for (const auto& visual : inspection.controllers) {
        const auto& component = visual.component;
        logger.info(
            "[Temporary] [API] controller={}; id={}; name={}; class={}; enabled={}; meshProxy={}; "
            "proxyLoaded={}; cookedData={}; dependencies={}",
            component.ordinal, component.id.unk00, DescribeName(component.descriptor.name),
            DescribeName(component.descriptor.type), component.descriptor.enabled,
            visual.meshProxy.hash, visual.proxyLoaded, visual.cookedData.hash,
            visual.dependencies.size());

        for (const auto& dependency : visual.dependencies) {
            logger.info("[Temporary] [API] controller={}; component={}; mesh={}; appearance={}",
                        component.ordinal, DescribeName(dependency.component), dependency.mesh.hash,
                        DescribeName(dependency.appearance));
        }
    }

    reply.Publish(summary);
}

void PublishBinding(spdlog::logger& logger, const char* side, const char* role,
                    const std::optional<IronFixer::BindingDescriptor>& binding)
{
    if (!binding) {
        logger.info("[Temporary] [MCV] side={}; binding={}; absent", side, role);
        return;
    }

    logger.info("[Temporary] [MCV] side={}; binding={}; type={}; name={}; enabled={}; "
                "slot={}; hardTags={}; softTags={}; excludedTags={}",
                side, role, DescribeName(binding->type), DescribeName(binding->name),
                binding->enabled, DescribeName(binding->slot), DescribeNames(binding->hardTags),
                DescribeNames(binding->softTags), DescribeNames(binding->excludedTags));
}

void PublishInspection(spdlog::logger& logger, const char* side,
                       const IronFixer::MeshComponentInspection& inspection)
{
    const auto& descriptor = inspection.descriptor;
    if (!descriptor.mesh) {
        return;
    }

    logger.info("[Temporary] [MCV] side={}; weapon={}; template={}; occurrence={}; "
                "type={}; name={}; provider={}; definition={}; resource={}/{}; "
                "appearance={}/{}; mask={}; enabled={}; visibility={}; renderingPlane={}",
                side, inspection.weapon.hash, inspection.entityTemplate.hash, inspection.occurrence,
                DescribeName(descriptor.type), DescribeName(descriptor.name),
                descriptor.appearancePath.hash, DescribeName(descriptor.appearanceName),
                descriptor.mesh->mesh.hash, inspection.effectiveResource.hash,
                DescribeName(descriptor.mesh->appearance),
                DescribeName(inspection.effectiveAppearance), descriptor.mesh->chunkMask,
                descriptor.enabled, DescribeName(inspection.visibilityAnimationParam),
                DescribeName(inspection.renderingPlaneAnimationParam));

    if (descriptor.placement) {
        const auto& position = descriptor.placement->positionBits;
        const auto& rotation = descriptor.placement->rotation;
        logger.info("[Temporary] [MCV] side={}; positionBits=[{},{},{}]; "
                    "rotation=[{},{},{},{}]",
                    side, position[0], position[1], position[2], rotation[0], rotation[1],
                    rotation[2], rotation[3]);
        PublishBinding(logger, side, "parent", descriptor.placement->parent);
    } else {
        logger.info("[Temporary] [MCV] side={}; placement absent", side);
    }

    PublishBinding(logger, side, "skinning", descriptor.skinning);
    logger.info("[Temporary] [MCV] side={}; bones={}; boneRigMatrixCount={}; floatTracks={}; "
                "materialNames={}; appearances={}; nullAppearances={}",
                side, DescribeNames(inspection.bones), inspection.boneRigMatrixCount,
                DescribeNames(inspection.floatTracks), DescribeNames(inspection.materialNames),
                inspection.appearances.size(), inspection.nullAppearances);
    for (const auto& appearance : inspection.appearances) {
        logger.info("[Temporary] [MCV] side={}; meshAppearance={}; chunkMaterials={}; tags={}",
                    side, DescribeName(appearance.name), DescribeNames(appearance.chunkMaterials),
                    DescribeNames(appearance.tags));
    }
}

void PublishComparison(spdlog::logger& logger,
                       const IronFixer::MeshCompatibilityEvidence& comparison)
{
    const auto& donor = comparison.donor;
    const auto& target = comparison.target;
    const auto& left = donor.descriptor;
    const auto& right = target.descriptor;
    if (!left.mesh || !right.mesh) {
        return;
    }

    const auto hasAppearance = [](const auto& inspection, RED4ext::CName name) {
        return std::ranges::any_of(inspection.appearances,
                                   [&](const auto& appearance) { return appearance.name == name; });
    };

    std::vector<RED4ext::CName> sharedAppearances;
    for (const auto& appearance : donor.appearances) {
        if (hasAppearance(target, appearance.name)) {
            sharedAppearances.push_back(appearance.name);
        }
    }

    logger.info("[Temporary] [MCV] comparison; readOnly=true; sameAssembly={}; sameTemplate={}; "
                "sameType={}; sameProvider={}; sameResource={}; sameSelectedAppearance={}; "
                "sameMask={}; sameEnabled={}; samePlacement={}; sameSkinning={}; "
                "sameVisibility={}; sameRenderingPlane={}; sameOrderedBones={}; sameFloatTracks={}",
                comparison.sameAssembly, donor.entityTemplate == target.entityTemplate,
                left.type == right.type, left.appearancePath == right.appearancePath,
                left.mesh->mesh == right.mesh->mesh,
                left.mesh->appearance == right.mesh->appearance,
                left.mesh->chunkMask == right.mesh->chunkMask, left.enabled == right.enabled,
                left.placement == right.placement, left.skinning == right.skinning,
                donor.visibilityAnimationParam == target.visibilityAnimationParam,
                donor.renderingPlaneAnimationParam == target.renderingPlaneAnimationParam,
                donor.bones == target.bones, donor.floatTracks == target.floatTracks);
    logger.info(
        "[Temporary] [MCV] catalogue; donorHasTargetSelected={}; targetHasDonorSelected={}; "
        "sharedAppearances={}; complete={}/{}",
        hasAppearance(donor, right.mesh->appearance), hasAppearance(target, left.mesh->appearance),
        DescribeNames(sharedAppearances), donor.nullAppearances == 0, target.nullAppearances == 0);

    PublishInspection(logger, "donor", donor);
    PublishInspection(logger, "target", target);
}

void PublishResult(spdlog::logger& logger, AppearanceQueryReply& reply,
                   IronFixer::MeshTrialAction action, const IronFixer::MeshTrialResult& result,
                   bool retained, bool outstanding)
{
    const auto& adapter = result.adapter;
    const auto* marker =
        action == IronFixer::MeshTrialAction::Compare || action == IronFixer::MeshTrialAction::List
            ? "MCV"
        : result.localPosition ? "LTA"
        : result.rigid         ? "RRA"
        : result.authored      ? "RBA"
        : result.multiResource ? "MRB"
        : result.asymmetric    ? "ACI"
        : result.resourceFirst ? "RFI"
        : result.fallback      ? "MFI"
        : result.bridgeStage   ? "MGB2"
                               : "MGB";
    logger.info("[Temporary] [{}] action={}; status={}; reason={}; weapon={}; original={}; "
                "desired={}; adapterStatus={}; phase={}; attempted={}; refreshed={}; "
                "verifiedSteps={}; retained={}; "
                "outstanding={}; bridgeStage={}; nativeThread={}",
                marker, static_cast<unsigned>(action), static_cast<unsigned>(result.status),
                Label(result.status), result.weapon.hash, result.original.hash, result.desired.hash,
                adapter ? static_cast<int>(adapter->status) : -1,
                adapter ? static_cast<int>(adapter->phase) : -1, adapter ? adapter->attempted : 0,
                adapter ? adapter->refreshed : 0, adapter ? adapter->verifiedSteps.size() : 0,
                retained, outstanding,
                result.bridgeStage ? static_cast<int>(*result.bridgeStage) : -1,
                GetCurrentThreadId());
    for (const auto& evidence : result.components) {
        const auto* name = evidence.name.ToString();
        logger.info("[Temporary] [{}] occurrence={}; name={}; nameHash={}; provider={}; "
                    "resource={}/{}/{}; appearance={}/{}/{}; mask={}/{}; enabled={}/{}",
                    marker, evidence.occurrence, name ? name : "?", evidence.name.hash,
                    evidence.provider.hash, evidence.originalResource.hash,
                    evidence.observedResource.hash, evidence.effectiveResource.hash,
                    evidence.originalAppearance.hash, evidence.observedAppearance.hash,
                    evidence.effectiveAppearance.hash, evidence.originalMask, evidence.observedMask,
                    evidence.originalEnabled, evidence.observedEnabled);
        if ((result.multiResource || result.authored) && evidence.catalogue) {
            const auto& catalogue = *evidence.catalogue;
            logger.info(
                "[Temporary] [{}] occurrence={}; meshPresent={}; appearancePresent={}; "
                "declaredInCatalogue={}; effectiveInCatalogue={}; effectiveCatalogueHandle={}",
                marker, evidence.occurrence, catalogue.meshPresent, catalogue.appearancePresent,
                catalogue.declaredInEffectiveCatalogue, catalogue.effectiveInCatalogue,
                catalogue.effectiveCatalogueHandle);
        }

        if (action == IronFixer::MeshTrialAction::List || result.bridgeStage || result.fallback) {
            logger.info("[Temporary] [MCV] occurrence={}; name={}; type={}; definition={}; "
                        "visibility={}; renderingPlane={}; parent={}; skinning={}",
                        evidence.occurrence, DescribeName(evidence.name),
                        DescribeName(evidence.type), DescribeName(evidence.definition),
                        DescribeName(evidence.visibilityAnimationParam),
                        DescribeName(evidence.renderingPlaneAnimationParam),
                        DescribeName(evidence.parentBinding), DescribeName(evidence.skinBinding));
        }
    }

    if (adapter) {
        for (const auto& step : adapter->verifiedSteps) {
            logger.info("[Temporary] [{}] adapter step verified; occurrence={}; property={}",
                        marker, step.occurrence, static_cast<unsigned>(step.property));
        }
        for (const auto& observation : adapter->effectiveAppearances) {
            logger.info("[Temporary] [{}] effective appearance; occurrence={}; declared={}; "
                        "effective={}; state={}",
                        marker, observation.occurrence, DescribeName(observation.declared),
                        DescribeName(observation.effective),
                        EffectiveAppearanceLabel(observation.state));
        }
    }

    if (result.position) {
        const auto& pose = *result.position;
        logger.info("[Temporary] [LTA] original=[{},{},{}]; desired=[{},{},{}]; "
                    "observed=[{},{},{}]; world=[{},{},{}]",
                    pose.original[0], pose.original[1], pose.original[2], pose.desired[0],
                    pose.desired[1], pose.desired[2], pose.observed[0], pose.observed[1],
                    pose.observed[2], pose.world[0], pose.world[1], pose.world[2]);
    }

    if (result.localPosition || result.multiResource || result.authored ||
        (result.rigid && adapter)) {
        reply.Publish(fmt::format(
            "[{}] {}; adapterStatus={}; phase={}; attempted={}; verifiedSteps={}; "
            "observedComponents={}; outstanding={}; see log",
            marker, Label(result.status), adapter ? static_cast<int>(adapter->status) : -1,
            adapter ? static_cast<int>(adapter->phase) : -1, adapter ? adapter->attempted : 0,
            adapter ? adapter->verifiedSteps.size() : 0, result.components.size(), outstanding));
        return;
    }

    if (result.fallback) {
        const auto& fallback = *result.fallback;
        logger.info("[Temporary] [{}] evidence={}; meshPresent={}; appearancePresent={}; "
                    "declaredInCatalogue={}; effectiveInCatalogue={}; effectiveCatalogueHandle={}",
                    marker, !result.components.empty(), fallback.meshPresent,
                    fallback.appearancePresent, fallback.declaredInEffectiveCatalogue,
                    fallback.effectiveInCatalogue, fallback.effectiveCatalogueHandle);
        const auto appearance = result.components.empty()
                                    ? std::string("n/a")
                                    : DescribeName(result.components.front().observedAppearance);
        const auto effective = result.components.empty()
                                   ? std::string("n/a")
                                   : DescribeName(result.components.front().effectiveAppearance);
        reply.Publish(fmt::format(
            "[{}] {}; adapterStatus={}; phase={}; declared={}; "
            "effective={}; declaredInCatalogue={}; catalogueHandle={}; "
            "observedResource={}; effectiveResource={}; observedMask={}; outstanding={}",
            marker, Label(result.status), adapter ? static_cast<int>(adapter->status) : -1,
            adapter ? static_cast<int>(adapter->phase) : -1, appearance, effective,
            fallback.declaredInEffectiveCatalogue, fallback.effectiveCatalogueHandle,
            result.observedResource.hash, result.effectiveResource.hash,
            result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a", outstanding));
        return;
    }

    if (result.comparison) {
        PublishComparison(logger, *result.comparison);
    }

    reply.Publish(
        fmt::format("[{}] {}; original={}; desired={}; adapterStatus={}; phase={}; bridgeStage={}; "
                    "observedMask={}",
                    marker, Label(result.status), result.original.hash, result.desired.hash,
                    adapter ? static_cast<int>(adapter->status) : -1,
                    adapter ? static_cast<int>(adapter->phase) : -1,
                    result.bridgeStage ? static_cast<int>(*result.bridgeStage) : -1,
                    result.observedMask ? fmt::format("{}", *result.observedMask) : "n/a"));
}

} // namespace

std::optional<IronFixer::MeshTrialLifetimeEvidence>
ResolutionCoordinator::ReconcileMeshTrialLifetime(const char* source)
{
    using namespace IronFixer;
    const auto evidence = meshTrial.ReconcileAssemblyLifetime();
    if (!evidence) {
        return std::nullopt;
    }

    const bool expired = evidence->status == AssemblyLifetimeStatus::Expired;
    logger->info("[Temporary] [ALE] lifetime observed; source={}; weapon={}; status={}; phase={}; "
                 "retained={}; outstanding={}; nativeThread={}",
                 source, evidence->identity.weapon.hash, static_cast<unsigned>(evidence->status),
                 static_cast<unsigned>(evidence->phase), meshTrial.Active(),
                 meshTrial.Outstanding(), GetCurrentThreadId());
    if (expired) {
        meshOperation.reset();
        if (automaticMeshTrial) {
            auto retired = std::move(*automaticMeshTrial);
            automaticMeshTrial.reset();
            logger->info("[Temporary] [ALE] continuation retired; direction={}; advances={}; "
                         "mutations={}",
                         retired.restoring ? "restore" : "apply", retired.advances,
                         retired.mutations);
            retired.reply->Publish(
                "[ALE] Original assembly expired; batch retired. Restoration not performed; "
                "backing released.");
        }

        logger->info("[Temporary] [ALE] batch retired; reason=weak-expired; weapon={}; "
                     "phase={}; restorationPerformed=false; attempted=0; retained={}; "
                     "outstanding={}",
                     evidence->identity.weapon.hash, static_cast<unsigned>(evidence->phase),
                     meshTrial.Active(), meshTrial.Outstanding());
    }

    return evidence;
}

// [Temporary] A disappearing preview never authorizes a write to its replacement.
void ResolutionCoordinator::RetireDuplicateMesh(bool closing, bool nativeAccess)
{
    if (!duplicateMesh) {
        return;
    }

    auto& held = *duplicateMesh;
    if (!nativeAccess) {
        held.trial.Abandon();
        duplicateMesh.reset();
        return;
    }

    if (held.session.stop_requested() ||
        held.trial.Lifetime() == IronFixer::AssemblyLifetimeStatus::Expired) {
        duplicateMesh.reset();
        logger->warn(
            "[Temporary] [DMR] Session or original preview expired. Restoration unverified.");
        return;
    }

    if (closing || ((!held.cleanupAttempted) &&
                    (held.target.stop_requested() || held.demand.stop_requested()))) {
        held.cleanupAttempted = true;
        const auto result = held.trial.Restore(held.session);
        const bool restored = result.status == IronFixer::ComponentWriteStatus::Verified;
        if (restored || closing) {
            duplicateMesh.reset();
        }

        logger->info(
            "[Temporary] [DMR] Lifecycle restore verified={}; status={}; attempted={}; retained={}",
            restored, static_cast<unsigned>(result.status), result.attempted,
            duplicateMesh.has_value());
    }
}

bool ResolutionCoordinator::ProbeDuplicateMesh(MeshProbeInput input,
                                               const LifecycleCoordinator& lifecycle,
                                               const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using namespace IronFixer;
    const bool list = input.action == RED4ext::CName("dmr_list");
    const bool weapon = input.action == RED4ext::CName("dmr_weapon");
    const bool part = input.action == RED4ext::CName("dmr_part");
    const bool both = input.action == RED4ext::CName("dmr_both");
    const bool options = input.action == RED4ext::CName("dmr_options");
    const bool finish = input.action == RED4ext::CName("dmr_finish");
    const bool neon = input.action == RED4ext::CName("dmr_neon");
    const bool weaponGroup = input.action == RED4ext::CName("dmr_weapon_group");
    const bool partGroup = input.action == RED4ext::CName("dmr_part_group");
    const bool group = input.action == RED4ext::CName("dmr_group");
    const bool status = input.action == RED4ext::CName("dmr_status");
    const bool restore = input.action == RED4ext::CName("dmr_restore");
    if (!duplicateMesh && !list && !weapon && !part && !both && !group && !neon && !options &&
        !weaponGroup && !partGroup && !finish && !status && !restore) {
        return false;
    }

    const auto publish = [&](std::string message) {
        logger->info("[Temporary] [DMR] {}", message);
        reply->Publish("[DMR] " + message);
        return true;
    };

    if (duplicateMesh) {
        if (!status && !restore) {
            return publish("Restore the outstanding preview trial with dmr_restore first.");
        }

        auto& held = *duplicateMesh;
        const auto result =
            restore ? held.trial.Restore(held.session) : held.trial.Verify(held.session);
        const bool verified = result.status == ComponentWriteStatus::Verified;

        for (const auto& look : result.effectiveAppearances) {
            logger->info(
                "[Temporary] [DMR] restore={}; occurrence={}; declared={}; effective={}; exact={}",
                restore, look.occurrence, DescribeName(look.declared), DescribeName(look.effective),
                look.state == EffectiveAppearanceState::Exact);
        }

        if (restore && verified) {
            duplicateMesh.reset();
        }

        return publish(fmt::format(
            "{} verified={}; status={}; attempted={}; effectiveChecks={}; outstanding={}. {}",
            restore ? "Restore" : "Held state", verified, static_cast<unsigned>(result.status),
            result.attempted, result.effectiveAppearances.size(), duplicateMesh.has_value(),
            duplicateMesh ? "Use dmr_restore." : "Baseline restored."));
    }

    if (status || restore) {
        return publish("No outstanding preview trial. No write.");
    }

    const auto session = lifecycle.SessionToken();
    const auto demand = lifecycle.PreviewDemandToken();
    const auto target = lifecycle.Target(TargetContext::Preview);
    const auto current = Live(TargetContext::Preview);
    if (!session || !demand || !target || !current || !lifecycle.SessionReady() ||
        !lifecycle.PreviewOpen() || automaticMeshTrial || meshTrial.Outstanding() || intent ||
        !intentBatches.empty() || material->active || reply->Token().stop_requested()) {
        return publish(
            "Requires a resolved inventory preview without another trial or intent. No write.");
    }

    const auto& live = current->observed;
    const auto id = live.assembly.identity.weapon.hash;
    if (list) {
        const auto read = InspectDuplicateMeshes(live, *demand);
        if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
            return publish(fmt::format("Preview check failed ({}). No write.",
                                       static_cast<unsigned>(failure->error)));
        }

        const auto& pairs = std::get<std::vector<DuplicateMeshPair>>(read);
        std::string names;
        for (const auto& pair : pairs) {
            const auto& root = live.assembly.components[pair.weapon].descriptor;
            const auto& installed = live.assembly.components[pair.part].descriptor;
            logger->info("[Temporary] [DMR] preview={}; name={}; mesh={}; look={}; weaponIndex={}; "
                         "weaponProvider={}; partIndex={}; partProvider={}",
                         id, DescribeName(root.name), root.mesh ? root.mesh->mesh.hash : 0,
                         root.mesh ? DescribeName(root.mesh->appearance) : "n/a", pair.weapon,
                         root.appearancePath.hash, pair.part, installed.appearancePath.hash);
            const auto* name = root.name.ToString();
            names += fmt::format(" {}", name ? name : "?");
        }

        return publish(fmt::format("preview={} pairs={}. No write.{}", id, pairs.size(), names));
    }

    // [Temporary] DMR4 selects a single shared body finish. Keep the two-pair Grad control.
    const auto scope = neon ? DuplicateFinishScope::TwoMatchingPairs : DuplicateFinishScope::Anchor;
    auto original = RED4ext::CName("military1");
    auto desired = RED4ext::CName("neon1");

    if (finish || options) {
        const auto read = InspectDuplicateFinishes(live, input.component, scope, reply->Token());

        if (const auto* failure = std::get_if<ComponentWriteStatus>(&read)) {
            return publish(
                fmt::format("preview={} name={} finish inspection failed status={}. No write.", id,
                            DescribeName(input.component), static_cast<unsigned>(*failure)));
        }

        const auto& choices = std::get<DuplicateFinishes>(read);
        original = choices.original;
        const auto& names = choices.alternatives;
        logger->info("[Temporary] [DMR] preview={}; anchor={}; original={}; alternatives={}", id,
                     DescribeName(input.component), DescribeName(original), DescribeNames(names));

        if (names.empty()) {
            return publish(fmt::format("preview={} original={} no shared alternative. No write.",
                                       id, DescribeName(original)));
        }

        if (std::ranges::find(names, desired) == names.end()) {
            desired = names.front();
        }

        if (options) {
            return publish(
                fmt::format("preview={} original={} selected={} alternatives={}. No write.", id,
                            DescribeName(original), DescribeName(desired), DescribeNames(names)));
        }
    }

    auto& held = duplicateMesh.emplace(PreviewMeshTrial{*session, *demand, target->token});
    const auto selection = weaponGroup ? DuplicateMeshSelection::WeaponGroup
                           : partGroup ? DuplicateMeshSelection::PartGroup
                           : group     ? DuplicateMeshSelection::Group
                           : both      ? DuplicateMeshSelection::Both
                           : weapon    ? DuplicateMeshSelection::Weapon
                                       : DuplicateMeshSelection::Part;
    const bool applyFinish = finish || neon;
    const auto result = applyFinish
                            ? held.trial.ApplyFinish(live, input.component, scope, original,
                                                     desired, reply->Token())
                            : held.trial.Hide(live, input.component, selection, reply->Token());

    if (applyFinish || weaponGroup || partGroup || group) {
        for (const auto& step : result.verifiedSteps) {
            const auto& descriptor = live.assembly.components[step.occurrence].descriptor;
            logger->info(
                "[Temporary] [DMR] action={} preview={}; occurrence={}; name={}; provider={}",
                DescribeName(applyFinish ? desired : input.action), id, step.occurrence,
                DescribeName(descriptor.name), descriptor.appearancePath.hash);
        }
    }

    const bool verified = result.status == ComponentWriteStatus::Verified;
    const char* next = "Use dmr_status then dmr_restore.";
    if (!result.attempted) {
        duplicateMesh.reset();
        next = applyFinish ? "No write. Check the original finish and loaded catalogues."
                           : "No write. Check dmr_list for exact names.";
    } else if (!verified) {
        const auto recovery = held.trial.Restore(*session);
        if (recovery.status == ComponentWriteStatus::Verified) {
            duplicateMesh.reset();
            next = "Recovery verified.";
        } else {
            next = "Recovery unverified. Use dmr_restore.";
        }
    }

    return publish(fmt::format(
        "preview={} side={} name={} {}={} status={} attempted={} outstanding={}. {}", id,
        applyFinish   ? DescribeName(desired)
        : weaponGroup ? "weapon_group"
        : partGroup   ? "part_group"
        : group       ? "group"
        : both        ? "both"
        : weapon      ? "weapon"
                      : "part",
        DescribeName(input.component), applyFinish ? "descriptorsVerified" : "disableVerified",
        verified, static_cast<unsigned>(result.status), result.attempted, duplicateMesh.has_value(),
        next));
}

// [Temporary] W2b. Both owners are read independently, including retained hidden puppets.
std::string ResolutionCoordinator::InspectWardrobe(IronFixer::ItemOwnerContext context,
                                                   const std::stop_token& session, bool remember,
                                                   bool foreground, const CosmeticTrial* follow)
{
    using namespace IronFixer;
    const auto label = context == ItemOwnerContext::World ? "world" : "preview";
    const auto slots = ReadAttachedSlots(context, session);

    if (const auto* failure = std::get_if<LiveAssemblyFailure>(&slots)) {
        logger->info("[Temporary] [W2b] read={} {} foreground={} slotsError={} method={}",
                     wardrobeRead, label, foreground, static_cast<unsigned>(failure->error),
                     DescribeName(failure->method));
        return fmt::format("{} unavailable", label);
    }

    const auto& [owner, rows] = std::get<AttachedSlots>(slots);
    const auto describe = [](const RED4ext::ItemID& item) {
        return fmt::format("{}/{}/{}/{}/{}", item.tdbid.value, item.rngSeed, item.uniqueCounter,
                           item.structure, item.flags);
    };
    std::vector<std::pair<RED4ext::ItemID, std::string>> lookups;
    const auto lookup = [&](const RED4ext::ItemID& item) -> std::string {
        if (!item.tdbid.IsValid()) {
            return "empty";
        }

        for (const auto& [prior, status] : lookups) {
            if (ExactItemIDEqual(item, prior)) {
                return status;
            }
        }

        std::optional<RED4ext::CName> appearance;
        auto data = ReadTransactionAppearance({context, owner, item}, session, appearance);
        std::string status;

        if (const auto* result = std::get_if<OwnedItemIdentity>(&data)) {
            status = ExactItemIDEqual(item, result->item) ? "exact"
                                                          : "different:" + describe(result->item);
        } else {
            const auto& error = std::get<InstalledCompositionFailure>(data);
            status = error.error == InstalledCompositionError::ItemUnavailable
                         ? "unavailable"
                         : fmt::format("error({})", static_cast<unsigned>(error.error));
        }

        logger->info(
            "[Temporary] [W2b] read={} {} owner={} query={} lookup={} transactionAppearance={}",
            wardrobeRead, label, owner.hash, describe(item), status, DescribeName(appearance));
        lookups.emplace_back(item, status);
        return status;
    };

    const RED4ext::TweakDBID right("AttachmentSlots.WeaponRight");
    const AttachedSlot* weapon = nullptr;
    unsigned rightCount = 0;

    for (const auto& row : rows) {
        if (follow && row.slot != right) {
            continue;
        }

        if (row.slot == right) {
            weapon = &row;
            ++rightCount;
        }

        logger->info(
            "[Temporary] [W2b] read={} {} foreground={} owner={} slot={} right={} entity={} "
            "object={} spawning={} active={} previous={} appearance={}",
            wardrobeRead, label, foreground, owner.hash, row.slot.value, row.slot == right,
            row.entity.hash, row.objectItem ? describe(*row.objectItem) : "n/a",
            describe(row.spawning), describe(row.active), describe(row.previous),
            describe(row.appearance));

        if (row.objectItem) {
            lookup(*row.objectItem);
        }

        lookup(row.spawning);
        lookup(row.active);
        lookup(row.previous);
        lookup(row.appearance);
    }

    const auto live = ReadLiveAssembly(context, session);
    const auto* assembly = std::get_if<LiveAssemblySnapshot>(&live);
    const bool matched = rightCount == 1 && weapon && weapon->objectItem && assembly &&
                         assembly->identity.owner == owner &&
                         assembly->identity.weapon == weapon->entity &&
                         ExactItemIDEqual(assembly->identity.item, *weapon->objectItem);

    if (assembly) {
        logger->info("[Temporary] [W2b] read={} {} weapon={} mounted={} template={} "
                     "entityAppearance={} components={}",
                     wardrobeRead, label, assembly->identity.weapon.hash,
                     describe(assembly->identity.item), assembly->entityTemplate.hash,
                     DescribeName(assembly->entityAppearance), assembly->components.size());

        // A scope can change mesh while retaining the same source definition.
        for (const auto& component : assembly->components) {
            const auto& descriptor = component.descriptor;

            if (!descriptor.mesh && descriptor.appearancePath.IsEmpty()) {
                continue;
            }

            logger->info("[Temporary] [W2b] read={} {} weapon={} component={} enabled={} "
                         "provider={} definition={} mesh={} finish={} mask={}",
                         wardrobeRead, label, assembly->identity.weapon.hash,
                         DescribeName(descriptor.name), descriptor.enabled,
                         descriptor.appearancePath.hash, DescribeName(descriptor.appearanceName),
                         descriptor.mesh ? descriptor.mesh->mesh.hash : 0,
                         descriptor.mesh ? DescribeName(descriptor.mesh->appearance) : "n/a",
                         descriptor.mesh ? descriptor.mesh->chunkMask : 0);
        }
    } else {
        logger->info("[Temporary] [W2b] read={} {} assemblyError={}", wardrobeRead, label,
                     static_cast<unsigned>(std::get<LiveAssemblyFailure>(live).error));
    }

    if (follow) {
        const auto& original = *follow->baseline;
        const auto& targetID = original.composition.identity;
        const auto& donorID = follow->donor.composition.identity;
        const bool world = context == ItemOwnerContext::World;

        // A preview correlation is display evidence only. Keep the actual flags for all queries.
        const auto identify = [&](const RED4ext::ItemID& item) -> const char* {
            if (!item.tdbid.IsValid()) {
                return "empty";
            }

            const auto matches = [&](const OwnedItemIdentity& candidate) {
                if (world) {
                    return owner == candidate.owner && ExactItemIDEqual(item, candidate.item);
                }

                return item.tdbid == candidate.item.tdbid &&
                       item.rngSeed == candidate.item.rngSeed &&
                       item.uniqueCounter == candidate.item.uniqueCounter &&
                       item.structure == candidate.item.structure;
            };

            if (matches(targetID)) {
                return world ? "target" : "~target";
            }

            if (matches(donorID)) {
                return world ? "donor" : "~donor";
            }

            return "other";
        };

        const auto probe = follow->stage == CosmeticTrial::Stage::PreviewSelection ? "W2n" : "W2k";
        const auto parts = [&](const OwnedItemIdentity& identity, const char* source) {
            const auto read = ReadInstalledComposition(identity, session);

            if (const auto* failure = std::get_if<InstalledCompositionFailure>(&read)) {
                logger->info("[Temporary] [{}] read={} {} {} partsError={}", probe, wardrobeRead,
                             label, source, static_cast<unsigned>(failure->error));
                return;
            }

            const auto& list = std::get<InstalledComposition>(read).parts;
            logger->info(
                "[Temporary] [{}] read={} {} {} item={} parts={} exactWorldBaselineParts={}", probe,
                wardrobeRead, label, source, describe(identity.item), list.size(),
                list == original.composition.parts);

            for (const auto& entry : list) {
                logger->info("[Temporary] [{}] read={} {} {} slot={} part={}", probe, wardrobeRead,
                             label, source, entry.slot.value, describe(entry.item));
            }
        };

        if (matched) {
            parts({context, owner, assembly->identity.item}, "mounted");
        }

        if (world && owner == targetID.owner &&
            (!matched || !ExactItemIDEqual(assembly->identity.item, targetID.item))) {
            parts(targetID, "retainedTarget");
        }

        const auto stamps = [&](RED4ext::CName definition) {
            return assembly ? std::ranges::count_if(assembly->components,
                                                    [&](const auto& entry) {
                                                        return entry.descriptor.mesh &&
                                                               entry.descriptor.appearanceName ==
                                                                   definition;
                                                    })
                            : 0;
        };
        auto summary =
            fmt::format("{} weapon={} item={} slot={} targetMeshes={} donorMeshes={}", label,
                        weapon ? weapon->entity.hash : 0,
                        weapon && weapon->objectItem ? identify(*weapon->objectItem) : "none",
                        weapon ? identify(weapon->appearance) : "missing",
                        stamps(follow->targetFinish), stamps(follow->donorFinish));
        logger->info("[Temporary] [{}] read={} foreground={} owner={} rightRows={} matched={} "
                     "baselineEntity={} {}",
                     probe, wardrobeRead, foreground, owner.hash, rightCount, matched,
                     matched && original.assembly.identity == assembly->identity, summary);
        return summary;
    }

    std::string donor = "unset";

    if (remember) {
        donor = "rejected";

        if (matched && lookup(*weapon->objectItem) == "exact" && !session.stop_requested()) {
            wardrobeSample = WardrobeSample{session, {context, owner, *weapon->objectItem}};
            donor = "saved";
        }
    } else if (wardrobeSample && wardrobeSample->identity.context == context) {
        const auto& sample = *wardrobeSample;
        donor =
            sample.session == session && !session.stop_requested() && sample.identity.owner == owner
                ? lookup(sample.identity.item)
                : "out-of-scope";
        logger->info("[Temporary] [W2b] read={} {} saved={} donor={}", wardrobeRead, label,
                     describe(sample.identity.item), donor);
    }

    const auto relation = [&](const RED4ext::ItemID& item) {
        if (!item.tdbid.IsValid()) {
            return "empty";
        }

        if (!weapon->objectItem) {
            return "present";
        }

        return ExactItemIDEqual(item, *weapon->objectItem) ? "self" : "other";
    };

    auto summary = fmt::format("{} weapon={} matched={} active={} appearance={} donor={}", label,
                               weapon ? weapon->entity.hash : 0, matched,
                               weapon ? relation(weapon->active) : "missing",
                               weapon ? relation(weapon->appearance) : "missing", donor);
    logger->info("[Temporary] [W2b] read={} foreground={} owner={} rightRows={} {}", wardrobeRead,
                 foreground, owner.hash, rightCount, summary);
    return summary;
}

void ResolutionCoordinator::ProbeMeshResource(MeshProbeInput input,
                                              const LifecycleCoordinator& lifecycle,
                                              ExecutionHost& host,
                                              const std::shared_ptr<AppearanceQueryReply>& reply)
{
    using namespace IronFixer;
    const bool follow =
        input.action == RED4ext::CName("w2k") || input.action == RED4ext::CName("w2k_neon");

    const bool substitution =
        input.action == RED4ext::CName("w2n") || input.action == RED4ext::CName("w2n_donor");

    if (cosmeticTrial && cosmeticTrial->stage == CosmeticTrial::Stage::PreviewSelection &&
        !cosmeticTrial->session.stop_requested() && !substitution) {
        reply->Publish("[W2n] Use w2n read or stop first.");
        return;
    }

    if (substitution || follow || input.action == RED4ext::CName("w2d") ||
        input.action == RED4ext::CName("w2d_donor") ||
        input.action == RED4ext::CName("w2d_target")) {
        const auto summary = ProbeWorldCosmetic(input, lifecycle, reply->Token());
        const auto label = substitution ? "[W2n] " : follow ? "[W2k] " : "[W2d] ";
        logger->info("[Temporary] {}{}", label, summary);
        reply->Publish(label + summary);
        return;
    }

    if (cosmeticTrial && cosmeticTrial->stage == CosmeticTrial::Stage::Following &&
        !cosmeticTrial->session.stop_requested()) {
        reply->Publish("[W2k] Use w2k read or stop first. No write.");
        return;
    }

    if (ProbeDuplicateMesh(input, lifecycle, reply)) {
        return;
    }

    // [Temporary] Observe only the active context. Leave trial state and its mailbox alone.
    if (input.action == RED4ext::CName("pgp")) {
        InspectPreviewGeometry(input.component, lifecycle, host, reply);
        return;
    }

    if (input.action == RED4ext::CName("inspect_composition")) {
        InspectComposition(lifecycle, host, reply);
        return;
    }

    if (input.action == RED4ext::CName("axl10b")) {
        const auto summary = ProbePreviewComposition(input.component, lifecycle, reply->Token());
        logger->info("[Temporary] [AXL10b] {} {}", DescribeName(input.component), summary);
        reply->Publish("[AXL10b] " + summary);
        return;
    }

    // [Temporary] W3b. Start an untreated control before arming one world registration.
    if (input.action == RED4ext::CName("w3b")) {
        const auto session = lifecycle.SessionToken();

        if (input.component == RED4ext::CName("stop")) {
            EngineNotificationBridge::WatchTemplate(0, {}, logger);
            reply->Publish("[W3b] Trace stopped. No write.");
            return;
        }

        const bool arm = input.component == RED4ext::CName("arm");
        const bool start = input.component == RED4ext::CName("start");

        if (!session || !lifecycle.SessionReady() ||
            (!start && !arm && input.component != RED4ext::CName("read"))) {
            reply->Publish("[W3b] Use start, arm or read in a ready session. No write.");
            return;
        }

        if (start) {
            const auto live = ReadLiveAssembly(ItemOwnerContext::World, *session);
            const auto* weapon = std::get_if<LiveAssemblySnapshot>(&live);

            if (!weapon || weapon->entityTemplate.IsEmpty() || lifecycle.PreviewOpen() ||
                weapon->identity.item.tdbid != RED4ext::TweakDBID("Items.Preset_Nue_Default")) {
                reply->Publish("[W3b] Draw Default Nue in the world before start.");
                return;
            }

            EngineNotificationBridge::WatchTemplate(weapon->entityTemplate.hash, *session, logger,
                                                    &authoredPipeline, {},
                                                    EngineNotificationBridge::TraceMode::Lifecycle);
            wardrobeSample.reset();
            wardrobeRead = 0;
        }

        const auto mark = EngineNotificationBridge::MarkWeaponSelection(*session);

        if (!mark) {
            reply->Publish("[W3b] Trace inactive. Use start. No write.");
            return;
        }

        if (arm) {
            if (lifecycle.PreviewOpen()) {
                reply->Publish("[W3b] Arm in the world with Default drawn.");
                return;
            }

            const auto code = EngineNotificationBridge::ReadSample(
                EngineNotificationBridge::Sample::WorldRegistration, wardrobeRead);
            logger->info("[Temporary] [W3b] arm code={}", code);
            reply->Publish(code == 1 ? "[W3b] Armed once for Neon registration, 120 seconds."
                                     : fmt::format("[W3b] Arm refused ({}). Check start, drawn "
                                                   "Default, equipped Neon and quest tags.",
                                                   code));
            return;
        }

        ++wardrobeRead;
        const auto stats = EngineNotificationBridge::ReadSample(
            EngineNotificationBridge::Sample::WorldSelection, wardrobeRead);
        const auto world =
            InspectWardrobe(ItemOwnerContext::World, *session, false, !lifecycle.PreviewOpen());
        const auto summary =
            fmt::format("[W3b] #{} {} mark={} stats={} {}", wardrobeRead,
                        EngineNotificationBridge::RegistrationStatus(*session), mark, stats, world);
        logger->info("[Temporary] {}", summary);
        reply->Publish(summary);
        return;
    }

    // [Temporary] W2l. Never enter a cosmetic trial or change equipment.
    if (input.action == RED4ext::CName("w2l")) {
        const auto session = lifecycle.SessionToken();

        if (input.component == RED4ext::CName("stop")) {
            EngineNotificationBridge::WatchTemplate(0, {}, logger);
            reply->Publish("[W2l] Stopped. No write.");
            return;
        }

        if (!session || !lifecycle.SessionReady() || input.component != RED4ext::CName("read")) {
            reply->Publish("[W2l] Use read in a ready session or stop. No write.");
            return;
        }

        const auto mark = EngineNotificationBridge::MarkWeaponSelection(*session);
        reply->Publish(mark ? fmt::format("[W2l] Checkpoint {}. No write.", mark)
                            : "[W2l] Trace inactive. No write.");
        return;
    }

    if (input.action == RED4ext::CName("stop_template_watch")) {
        wardrobeSample.reset();
        EngineNotificationBridge::WatchTemplate(0, {}, logger);
        reply->Publish("[VCD] Template watch stopped. No write.");
        return;
    }

    const bool saveDonor = input.action == RED4ext::CName("w2_donor");
    const bool wardrobeSlots = saveDonor || input.action == RED4ext::CName("w2");

    if (saveDonor) {
        wardrobeSample.reset();
    }

    const bool outfitTrace = input.action == RED4ext::CName("w2c");
    const bool wardrobe = outfitTrace || input.action == RED4ext::CName("w1");
    const bool assemblyWatch = wardrobe || input.action == RED4ext::CName("ats");
    const bool attachments = input.action == RED4ext::CName("aco");
    const bool dependencies = input.action == RED4ext::CName("inspect_dependencies");
    if (wardrobeSlots || assemblyWatch || attachments || dependencies ||
        input.action == RED4ext::CName("inspect_proxy")) {
        const auto session = lifecycle.SessionToken();

        if (!session || !lifecycle.SessionReady() || automaticMeshTrial ||
            meshTrial.Outstanding() || intent || !intentBatches.empty() || material->active ||
            reply->Token().stop_requested()) {
            reply->Publish(
                assemblyWatch ? "[ATS] Requires ready session without trial or intent. No write."
                : attachments ? "[ACO] Requires ready session without trial or intent. No write."
                : dependencies
                    ? "[VCD] Requires ready session without trial or intent. No write."
                    : "[API] Requires a ready session and no active trial or intent. No write.");
            return;
        }

        const auto snapshot = [&](bool armed) {
            ++wardrobeRead;
            const auto entries = EngineNotificationBridge::ReadSample(
                EngineNotificationBridge::Sample::WardrobeSets, wardrobeRead);
            const bool preview = lifecycle.PreviewOpen();
            auto world =
                InspectWardrobe(ItemOwnerContext::World, *session, saveDonor && !preview, !preview);
            auto puppet = InspectWardrobe(ItemOwnerContext::InventoryPreview, *session,
                                          saveDonor && preview, preview);
            auto summary = fmt::format("[W2c] {}#{} outfitEntries={} {} | {}. No write.",
                                       armed ? "Armed " : "", wardrobeRead, entries, world, puppet);
            logger->info("[Temporary] {}", summary);
            reply->Publish(summary);
        };

        if (wardrobeSlots) {
            snapshot(false);
            return;
        }

        if (attachments) {
            const auto demand = lifecycle.PreviewDemandToken();

            if (!lifecycle.PreviewOpen() || !demand || demand->stop_requested()) {
                reply->Publish("[ACO] Open inventory and wait for the puppet. No write.");
                return;
            }

            reply->Publish(InspectAttachments(input.component, *demand));
            return;
        }

        const auto context =
            lifecycle.PreviewOpen() ? ItemOwnerContext::InventoryPreview : ItemOwnerContext::World;
        if (!dependencies && !assemblyWatch) {
            PublishAppearanceProxies(
                *logger, *reply, context,
                InspectLiveMeshResources(context, MeshInspection::AppearanceProxies, *session));
            return;
        }

        const auto slot = lifecycle.PreviewOpen() ? TargetContext::Preview : TargetContext::World;
        const auto current = Live(slot);
        const auto target = lifecycle.Target(slot);
        if (!current || !target) {
            reply->Publish(assemblyWatch ? "[ATS] Wait for live resolution and retry. No write."
                                         : "[VCD] Wait for live resolution and retry. No write.");
            return;
        }

        const auto& assembly = current->observed.assembly;
        const auto read = InspectLiveMeshResources(context, MeshInspection::AppearanceProxies,
                                                   *session, &assembly);
        if (const auto* failure = std::get_if<LiveAssemblyFailure>(&read)) {
            reply->Publish(
                fmt::format("[{}] Assembly check failed ({}). Re-equip and retry. No write.",
                            assemblyWatch ? "ATS" : "VCD", static_cast<unsigned>(failure->error)));
            return;
        }

        if (assemblyWatch) {
            const auto path = assembly.entityTemplate.hash;

            if (!path) {
                reply->Publish("[ATS] Missing weapon template. No write.");
                return;
            }

            EngineNotificationBridge::WatchTemplate(
                path, *session, logger, &authoredPipeline, current->observed.records,
                wardrobe ? EngineNotificationBridge::TraceMode::Wardrobe
                         : EngineNotificationBridge::TraceMode::Forecast);

            if (outfitTrace) {
                wardrobeSample.reset();
                snapshot(true);
                return;
            }

            const auto& identity = assembly.identity;
            auto summary = fmt::format(
                "[{}] Armed template={} weapon={} record={} seed={} flags={}. No write.",
                wardrobe ? "W1" : "ATS8", path, identity.weapon.hash, identity.item.tdbid.value,
                identity.item.rngSeed, identity.item.flags);
            logger->info("[Temporary] {}", summary);
            reply->Publish(summary);
            return;
        }

        const auto& inspection = std::get<LiveMeshResourceInspection>(read);
        auto summary = LogVisualDependencies(*logger, current->observed, inspection);
        EngineNotificationBridge::WatchTemplate(assembly.entityTemplate.hash, *session, logger);
        AppearanceResolutionPayload payload;
        payload.inspectVisuals = true;
        logger->info("[Temporary] {} [EAC] watch={}; requesting weapon record catalogue", summary,
                     assembly.entityTemplate.hash);
        meshOperation = host.Submit(
            authoredPipeline,
            AppearanceResolutionRecipe{RecordAppearanceSource{
                assembly.identity.item.tdbid, {FactoryCatalogueScope::WeaponAppearances}}},
            std::move(payload),
            [post = native, sink = logger, reply, current, summary, token = target->token,
             session = *session](AppearanceResolutionPipeline::Outcome outcome) noexcept {
                try {
                    if (reply->Token().stop_requested() || session.stop_requested() ||
                        token.stop_requested()) {
                        reply->Publish("[VCD] Target changed. Repeat inspection.");
                        return;
                    }

                    auto* result = std::get_if<AppearanceResolutionResult>(&outcome);
                    auto* resolved =
                        result ? std::get_if<ResolvedAppearanceCatalogue>(result) : nullptr;
                    if (!resolved) {
                        reply->Publish(summary + " catalogue unavailable. No write.");
                        return;
                    }

                    if (!post([sink, reply, current, summary, token, session,
                               catalogue =
                                   std::move(resolved->catalogue)](NativeAccess access) noexcept {
                            try {
                                if (access != NativeAccess::Available || session.stop_requested() ||
                                    token.stop_requested() || reply->Token().stop_requested()) {
                                    reply->Publish("[VCD] Target changed or session closed. Repeat "
                                                   "inspection.");
                                    return;
                                }

                                LogDefinitionVisuals(*sink, catalogue, current->observed);
                                reply->Publish(
                                    fmt::format("{} definitions={} [EAC] watch={}. No write.",
                                                summary, catalogue.definitions.size(),
                                                current->observed.assembly.entityTemplate.hash));
                            } catch (...) {
                                reply->Cancel();
                            }
                        })) {
                        reply->Publish(summary + " catalogue delivery rejected. No write.");
                    }
                } catch (...) {
                    reply->Cancel();
                }
            });
        if (!meshOperation) {
            reply->Publish(summary + " catalogue request rejected. No write.");
        }

        return;
    }

    const auto lifetime = ReconcileMeshTrialLifetime("command");
    if (input.action == RED4ext::CName("lifetime_status")) {
        if (automaticMeshTrial) {
            automaticMeshTrial->reply = reply;
        }

        if (!lifetime) {
            reply->Publish(fmt::format("[ALE] No tracked common-adapter assembly; "
                                       "retained={}; outstanding={}. See log.",
                                       meshTrial.Active(), meshTrial.Outstanding()));
        } else {
            const char* status = lifetime->status == AssemblyLifetimeStatus::Expired ? "expired"
                                 : lifetime->status == AssemblyLifetimeStatus::Alive ? "alive"
                                                                                     : "untracked";
            reply->Publish(fmt::format("[ALE] Assembly {}; weapon={}; phase={}; retained={}; "
                                       "outstanding={}. {}",
                                       status, lifetime->identity.weapon.hash,
                                       static_cast<unsigned>(lifetime->phase), meshTrial.Active(),
                                       meshTrial.Outstanding(),
                                       lifetime->status == AssemblyLifetimeStatus::Expired
                                           ? "Batch retired; restoration not performed."
                                           : "No write."));
        }

        return;
    }

    if (automaticMeshTrial) {
        auto& progress = *automaticMeshTrial;
        progress.reply = reply;
        const auto stateLabel = [&] {
            switch (progress.state) {
            case BatchProgressState::Running:
                return "running";
            case BatchProgressState::Held:
                return "held";
            case BatchProgressState::Suspended:
                return "suspended";
            }
            return "unknown";
        };

        if (input.action == RED4ext::CName("auto_status")) {
            reply->Publish(fmt::format("[ABR] {} {}; advances={}; mutations={}; outstanding={}",
                                       progress.restoring ? "restore" : "apply", stateLabel(),
                                       progress.advances, progress.mutations,
                                       meshTrial.Outstanding()));
        } else if (input.action == RED4ext::CName("resume_auto") &&
                   progress.state != BatchProgressState::Running) {
            ResumeMeshTrial(lifecycle, false);
        } else {
            // A new console mailbox supersedes the reply, not the admitted batch.
            logger->info(
                "[Temporary] [ABR] overlapping command rejected; action={}; state={}; mutations={}",
                input.action.hash, stateLabel(), progress.mutations);
            reply->Publish(fmt::format("[ABR] Batch {}; command not executed.", stateLabel()));
        }

        return;
    }

    if (input.action == RED4ext::CName("auto_status") ||
        input.action == RED4ext::CName("resume_auto")) {
        reply->Publish(fmt::format("[ABR] No active progression; outstanding={}. See log.",
                                   meshTrial.Outstanding()));
        return;
    }

    meshOperation.reset();
    const auto session = lifecycle.SessionToken();
    if (!session || !lifecycle.SessionReady() || lifecycle.PreviewOpen() || intent ||
        !intentBatches.empty() || material->active) {
        logger->info("[Temporary] [MGB] admission rejected; action={}; ready={}; previewOpen={}",
                     input.action.hash, lifecycle.SessionReady(), lifecycle.PreviewOpen());
        reply->Publish(
            "Mesh trial requires gameplay outside inventory and no other appearance batch.");
        return;
    }

    if (input.action == RED4ext::CName("inspect_resources")) {
        if (meshTrial.Outstanding() || reply->Token().stop_requested()) {
            reply->Publish("[RRI] Finish or restore the active trial first. No write.");
            return;
        }

        PublishLiveMeshResources(*logger, *reply,
                                 InspectLiveMeshResources(ItemOwnerContext::World,
                                                          MeshInspection::PlainMeshes, *session));
        return;
    }

    const bool holdApply = input.action == RED4ext::CName("apply_multi_hold");
    const bool holdRestore = input.action == RED4ext::CName("restore_hold");
    const bool rigidApply = input.action == RED4ext::CName("apply_rigid_auto");
    const bool positionApply = input.action == RED4ext::CName("apply_position_auto");
    const bool autoApply = input.action == RED4ext::CName("apply_multi_auto") || holdApply ||
                           rigidApply || positionApply;
    const bool autoRestore = input.action == RED4ext::CName("restore_auto") || holdRestore;
    const auto target = lifecycle.Target(TargetContext::World);
    if ((autoApply || autoRestore) &&
        (!target || !target->visual || target->token.stop_requested() ||
         (autoRestore && !meshTrial.AutomaticBatch()))) {
        reply->Publish("[ABR] Draw the intended world weapon; restore requires an outstanding "
                       "automatic resource batch.");
        return;
    }

    std::optional<MeshTrialAction> step;
    if (input.action == RED4ext::CName("capture")) {
        step = MeshTrialAction::Capture;
    } else if (input.action == RED4ext::CName("capture_more")) {
        step = MeshTrialAction::CaptureMore;
    } else if (input.action == RED4ext::CName("map")) {
        step = MeshTrialAction::Map;
    } else if (input.action == RED4ext::CName("list")) {
        step = MeshTrialAction::List;
    } else if (input.action == RED4ext::CName("compare")) {
        step = MeshTrialAction::Compare;
    } else if (input.action == RED4ext::CName("apply")) {
        step = MeshTrialAction::Apply;
    } else if (input.action == RED4ext::CName("apply_compatible")) {
        step = MeshTrialAction::ApplyCompatible;
    } else if (input.action == RED4ext::CName("apply_fallback")) {
        step = MeshTrialAction::ApplyFallback;
    } else if (input.action == RED4ext::CName("apply_fallback_mask")) {
        step = MeshTrialAction::ApplyFallbackMask;
    } else if (input.action == RED4ext::CName("apply_resource_first")) {
        step = MeshTrialAction::ApplyResourceFirst;
    } else if (input.action == RED4ext::CName("apply_resource_first_mask")) {
        step = MeshTrialAction::ApplyResourceFirstMask;
    } else if (input.action == RED4ext::CName("apply_asymmetric")) {
        step = MeshTrialAction::ApplyAsymmetric;
    } else if (input.action == RED4ext::CName("apply_asymmetric_mask")) {
        step = MeshTrialAction::ApplyAsymmetricMask;
    } else if (input.action == RED4ext::CName("capture_rigid")) {
        step = MeshTrialAction::CaptureRigid;
    } else if (rigidApply) {
        step = MeshTrialAction::ApplyRigid;
    } else if (input.action == RED4ext::CName("capture_position")) {
        step = MeshTrialAction::CaptureLocalPosition;
    } else if (positionApply) {
        step = MeshTrialAction::ApplyLocalPosition;
    } else if (input.action == RED4ext::CName("apply_multi_resource") || autoApply) {
        step = MeshTrialAction::ApplyMultiResource;
    } else if (input.action == RED4ext::CName("advance")) {
        step = MeshTrialAction::Advance;
    } else if (input.action == RED4ext::CName("verify")) {
        step = MeshTrialAction::Verify;
    } else if (input.action == RED4ext::CName("restore") || autoRestore) {
        step = MeshTrialAction::Restore;
    } else if (input.action == RED4ext::CName("discard")) {
        step = MeshTrialAction::Discard;
    }

    if (!step || reply->Token().stop_requested()) {
        reply->Publish(
            "Expected capture, capture_more, map, list, compare, apply, "
            "apply_compatible, apply_fallback, apply_fallback_mask, "
            "apply_resource_first, apply_resource_first_mask, apply_asymmetric, "
            "apply_asymmetric_mask, apply_multi_resource, apply_multi_auto, "
            "apply_multi_hold, restore_auto, restore_hold, auto_status, resume_auto, "
            "lifetime_status, inspect_resources, inspect_proxy, inspect_dependencies, "
            "inspect_composition, pgp, aco, dmr_list, dmr_weapon, dmr_part, dmr_group, dmr_both, "
            "dmr_weapon_group, dmr_part_group, "
            "dmr_neon, dmr_options, dmr_finish, "
            "dmr_status, dmr_restore, "
            "ats, stop_template_watch, "
            "capture_rigid, apply_rigid_auto, "
            "capture_position, apply_position_auto, "
            "advance, verify, restore "
            "or discard.");
        return;
    }

    if (*step != MeshTrialAction::Apply) {
        const auto result = meshTrial.Execute(*step, input.component, *session);
        PublishResult(*logger, *reply, *step, result, meshTrial.Active(), meshTrial.Outstanding());
        if (autoApply || autoRestore) {
            StartAutomaticMeshTrial(result, *session, target->token, reply, autoRestore,
                                    holdApply || holdRestore);
        }

        return;
    }

    auto preparation = meshTrial.PrepareApply(input.component, *session);
    if (const auto* failure = std::get_if<MeshTrialResult>(&preparation)) {
        PublishResult(*logger, *reply, *step, *failure, meshTrial.Active(),
                      meshTrial.Outstanding());
        return;
    }

    const auto relevance = reply->Token();
    meshOperation = host.Submit(
        reconciliationPipeline, std::get<AppearanceReconciliationRecipe>(std::move(preparation)),
        {},
        [coordinator = this, post = native, sink = logger, reply, relevance,
         session = *session](AppearanceReconciliationPipeline::Outcome outcome) noexcept {
            try {
                if (relevance.stop_requested() || session.stop_requested()) {
                    return;
                }

                const auto* resolved = std::get_if<ResolvedAppearanceReconciliation>(&outcome);
                if (!resolved) {
                    reply->Publish("[MGB] reconciliation pipeline failed; no write.");
                    return;
                }

                std::size_t resourcePairs = 0;
                for (const auto& group : resolved->comparison.comparisons) {
                    resourcePairs += static_cast<std::size_t>(
                        std::ranges::count_if(group.pairs, [](const auto& pair) {
                            return pair.difference == ComponentDifference::MeshResourceOnly ||
                                   pair.difference ==
                                       ComponentDifference::MeshResourceAndChunkMask ||
                                   pair.difference ==
                                       ComponentDifference::MeshResourceAndVisualFields;
                        }));
                }
                auto plan = PlanComponentBatch(*resolved);
                auto* batch = std::get_if<ComponentBatch>(&plan);
                if (!batch) {
                    sink->info("[Temporary] [MGB] plan rejected; resourcePairs={}; status={}",
                               resourcePairs,
                               static_cast<unsigned>(std::get<ComponentPlanStatus>(plan)));
                    reply->Publish("[MGB] component batch not admitted; no write.");
                    return;
                }

                sink->info("[Temporary] [MGB] worker plan; mixedResourcePairs={}; changes={}; "
                           "workerThread={}",
                           resourcePairs, batch->changes.size(), GetCurrentThreadId());
                for (const auto& change : batch->changes) {
                    const auto& descriptor =
                        batch->baseline.components[change.occurrence].descriptor;
                    const auto value = std::visit(
                        [](const auto& desired) -> std::uint64_t {
                            using Value = std::remove_cvref_t<decltype(desired)>;
                            if constexpr (std::is_same_v<Value, RED4ext::CName> ||
                                          std::is_same_v<Value, RED4ext::ResourcePath>) {
                                return desired.hash;
                            } else if constexpr (std::is_same_v<Value,
                                                                IronFixer::LocalPositionBits>) {
                                return 0; // LTA is not emitted by this planner.
                            } else {
                                return static_cast<std::uint64_t>(desired);
                            }
                        },
                        change.desired);
                    sink->info("[Temporary] [MGB] planned occurrence={}; nameHash={}; property={}; "
                               "desired={}",
                               change.occurrence, descriptor.name.hash, change.desired.index(),
                               value);
                }

                if (!post([coordinator, batch = std::move(*batch), sink, reply, relevance,
                           session](NativeAccess access) mutable noexcept {
                        try {
                            if (access != NativeAccess::Available || relevance.stop_requested() ||
                                session.stop_requested()) {
                                return;
                            }

                            const auto result = coordinator->meshTrial.ApplyPrepared(
                                std::move(batch), session, relevance);
                            PublishResult(*sink, *reply, MeshTrialAction::Apply, result,
                                          coordinator->meshTrial.Active(),
                                          coordinator->meshTrial.Outstanding());
                        } catch (...) {
                            try {
                                reply->Publish(
                                    "[MGB] native delivery failed; inspect log before retry.");
                            } catch (...) {
                                return;
                            }
                        }
                    })) {
                    reply->Publish("[MGB] native admission rejected; no write.");
                }
            } catch (...) {
                try {
                    sink->error("[Temporary] [MGB] reconciliation delivery failed.");
                } catch (...) {
                    return;
                }
            }
        });
    if (!meshOperation) {
        reply->Publish("[MGB] execution host rejected reconciliation; no write.");
    }
}

void ResolutionCoordinator::StartAutomaticMeshTrial(
    const IronFixer::MeshTrialResult& result, const std::stop_token& session,
    const std::stop_token& target, const std::shared_ptr<AppearanceQueryReply>& reply,
    bool restoring, bool held)
{
    const auto& adapter = result.adapter;
    const auto submitted =
        adapter && adapter->status == ComponentWriteStatus::Pending && adapter->attempted != 0;
    const auto restored = restoring && adapter &&
                          adapter->status == ComponentWriteStatus::Verified &&
                          adapter->phase == ComponentBatchPhase::Restored;
    if (!meshTrial.Outstanding() || (!submitted && !restored)) {
        return;
    }

    const auto now = MeshClock::now();
    automaticMeshTrial.emplace(
        AutomaticMeshTrial{session, target, reply, now + meshObservationInterval,
                           now + meshProgressDeadline, restoring, restored, 0, adapter->attempted,
                           held ? BatchProgressState::Held : BatchProgressState::Running, false,
                           std::nullopt, result.authored, result.rigid, result.localPosition});
    const auto* marker = result.localPosition ? "LTA"
                         : result.rigid       ? "RRA"
                         : result.authored    ? "RBA"
                                              : "ABR";
    logger->info("[Temporary] [{}] started; direction={}; phase={}; mutations={}; nativeThread={}",
                 marker, restoring ? "restore" : "apply", static_cast<unsigned>(adapter->phase),
                 adapter->attempted, GetCurrentThreadId());
    if (held) {
        logger->info("[Temporary] [{}] diagnostic hold; direction={}; phase={}; mutations={}; "
                     "outstanding={}",
                     marker, restoring ? "restore" : "apply", static_cast<unsigned>(adapter->phase),
                     adapter->attempted, meshTrial.Outstanding());
        reply->Publish(fmt::format("[{}] First submission made; held until interruption or "
                                   "explicit resume_auto.",
                                   marker));
    } else {
        reply->Publish(fmt::format("[{}] {} submitted; automatic progression active.", marker,
                                   restoring ? "Restore" : "Apply"));
    }
}

void ResolutionCoordinator::StartAuthoredBatch(IronFixer::ComponentBatch batch,
                                               const std::stop_token& session,
                                               const std::stop_token& target,
                                               const std::stop_token& relevance,
                                               const std::shared_ptr<AppearanceQueryReply>& reply)
{
    if (!worldMutationAllowed || session.stop_requested() || target.stop_requested() ||
        relevance.stop_requested() || meshTrial.Active() || automaticMeshTrial || intent ||
        !intentBatches.empty() || material->active) {
        reply->Publish("[RBA] Native admission rejected; no write.");
        return;
    }

    const auto result = meshTrial.ApplyAuthored(std::move(batch), session, relevance);
    PublishResult(*logger, *reply, IronFixer::MeshTrialAction::Apply, result, meshTrial.Active(),
                  meshTrial.Outstanding());
    StartAutomaticMeshTrial(result, session, target, reply, false, false);
}

void ResolutionCoordinator::ResumeMeshTrial(const LifecycleCoordinator& lifecycle, bool automatic)
{
    using namespace IronFixer;
    if (!automaticMeshTrial) {
        return;
    }

    auto& progress = *automaticMeshTrial;
    if (progress.state == BatchProgressState::Running ||
        (automatic &&
         (progress.state != BatchProgressState::Suspended || !progress.resumeOnLifecycle))) {
        return;
    }

    const auto session = lifecycle.SessionToken();
    const auto target = lifecycle.Target(TargetContext::World);
    if (!session || *session != progress.session || session->stop_requested() ||
        !lifecycle.SessionReady() || lifecycle.PreviewOpen() || !target || !target->visual ||
        target->token.stop_requested() || intent || !intentBatches.empty() || material->active ||
        (!automatic && progress.reply->Token().stop_requested())) {
        if (automatic) {
            progress.checkedResumeTarget.reset();
        } else {
            logger->info(
                "[Temporary] [ABR] resume rejected; reason=context unavailable; outstanding={}",
                meshTrial.Outstanding());
            progress.reply->Publish(
                "[ABR] Resume rejected: draw the exact original assembly outside inventory.");
        }

        return;
    }

    if (automatic) {
        // A new target can be visual before its native observation is delivered. Wait
        // for the existing delivery event rather than retrying the assembly read every frame.
        if (progress.checkedResumeTarget == target->token || !Live(TargetContext::World)) {
            return;
        }

        progress.checkedResumeTarget = target->token;
    }

    // Neither a logical token nor an observed entity ID is proof of the same assembly.
    // The native owner's read-only verification checks exact retained item/component witnesses.
    const auto check = meshTrial.CheckResume(*session);
    logger->info(
        "[Temporary] [ABR] resume check; source={}; adapterStatus={}; phase={}; attempted={}; "
        "mutations={}; outstanding={}; nativeThread={}",
        automatic ? "event" : "explicit", static_cast<unsigned>(check.status),
        static_cast<unsigned>(check.phase), check.attempted, progress.mutations,
        meshTrial.Outstanding(), GetCurrentThreadId());
    if ((check.status != ComponentWriteStatus::Pending &&
         check.status != ComponentWriteStatus::Verified) ||
        check.attempted != 0) {
        progress.reply->Publish(
            fmt::format("[ABR] Resume rejected: exact assembly not verified; adapterStatus={}; "
                        "outstanding={}. No write.",
                        static_cast<unsigned>(check.status), meshTrial.Outstanding()));
        return;
    }

    const auto now = MeshClock::now();
    progress.target = target->token;
    progress.next = now + meshObservationInterval;
    progress.deadline = now + meshProgressDeadline;
    progress.state = BatchProgressState::Running;
    progress.resumeOnLifecycle = false;
    progress.checkedResumeTarget.reset();
    logger->info("[Temporary] [ABR] resumed; source={}; direction={}; phase={}; mutations={}",
                 automatic ? "event" : "explicit", progress.restoring ? "restore" : "apply",
                 static_cast<unsigned>(check.phase), progress.mutations);
    progress.reply->Publish("[ABR] Exact assembly admitted; automatic progression resumed.");
}

void ResolutionCoordinator::ProgressMeshTrial(const LifecycleCoordinator& lifecycle)
{
    using namespace IronFixer;

    const bool resumeOpportunity = std::exchange(meshResumeOpportunity, false);
    if (resumeOpportunity) {
        // An applied batch may outlive its automatic continuation. Reconcile ownership
        // before any further progression, including when there is no scheduler state.
        static_cast<void>(ReconcileMeshTrialLifetime("event"));
    }

    if (!automaticMeshTrial) {
        return;
    }

    auto& progress = *automaticMeshTrial;
    const auto stop = [&](const char* reason) {
        auto stopped = std::move(*automaticMeshTrial);
        automaticMeshTrial.reset();
        logger->warn("[Temporary] [ABR] stopped; direction={}; reason={}; advances={}; "
                     "mutations={}; outstanding={}",
                     stopped.restoring ? "restore" : "apply", reason, stopped.advances,
                     stopped.mutations, meshTrial.Outstanding());
        stopped.reply->Publish(
            fmt::format("[ABR] Stopped: {}; outstanding={}. No automatic retry; see log.", reason,
                        meshTrial.Outstanding()));
    };

    if (progress.state == BatchProgressState::Suspended) {
        if (resumeOpportunity) {
            ResumeMeshTrial(lifecycle, true);
        }

        return;
    }

    const auto suspend = [&](const char* reason, bool resumeOnLifecycle) {
        progress.state = BatchProgressState::Suspended;
        progress.resumeOnLifecycle = resumeOnLifecycle;
        progress.checkedResumeTarget.reset();
        logger->info("[Temporary] [ABR] suspended; direction={}; reason={}; advances={}; "
                     "mutations={}; outstanding={}",
                     progress.restoring ? "restore" : "apply", reason, progress.advances,
                     progress.mutations, meshTrial.Outstanding());
        progress.reply->Publish(
            fmt::format("[ABR] Suspended: {}; outstanding={}. {}", reason, meshTrial.Outstanding(),
                        resumeOnLifecycle ? "Waiting for the exact world assembly."
                                          : "Explicit resume_auto required."));
    };

    const auto session = lifecycle.SessionToken();
    if (!session || *session != progress.session || progress.session.stop_requested() ||
        progress.target.stop_requested() || !lifecycle.SessionReady() || lifecycle.PreviewOpen()) {
        suspend("session, target or preview changed", true);
        if (resumeOpportunity) {
            ResumeMeshTrial(lifecycle, true);
        }

        return;
    }

    if (progress.state == BatchProgressState::Held) {
        return;
    }

    const auto now = MeshClock::now();
    if (now >= progress.deadline) {
        suspend("observation deadline exceeded", false);
        return;
    }

    if (now < progress.next) {
        return;
    }

    progress.next = now + meshObservationInterval;
    ++progress.advances;
    const auto action = progress.finalCheck ? MeshTrialAction::Verify : MeshTrialAction::Advance;
    try {
        const auto result = meshTrial.Execute(action, RED4ext::CName{}, progress.session);
        if (!result.adapter) {
            stop(Label(result.status));
            return;
        }

        const auto& adapter = *result.adapter;
        progress.mutations += adapter.attempted;
        // Pending with no new evidence is an observation, not an instruction to resubmit.
        if (adapter.status != ComponentWriteStatus::Pending || adapter.attempted != 0 ||
            !adapter.verifiedSteps.empty()) {
            logger->info(
                "[Temporary] [ABR] step; direction={}; advance={}; phase={}; attempted={}; "
                "mutations={}; verifiedSteps={}; nativeThread={}",
                progress.restoring ? "restore" : "apply", progress.advances,
                static_cast<unsigned>(adapter.phase), adapter.attempted, progress.mutations,
                adapter.verifiedSteps.size(), GetCurrentThreadId());
            PublishResult(*logger, *progress.reply, action, result, meshTrial.Active(),
                          meshTrial.Outstanding());
        }

        if (adapter.status == ComponentWriteStatus::Pending) {
            if (adapter.attempted != 0 || !adapter.verifiedSteps.empty()) {
                progress.reply->Publish(
                    fmt::format("[ABR] {} progressing automatically; phase={}; mutations={}.",
                                progress.restoring ? "Restore" : "Apply",
                                static_cast<unsigned>(adapter.phase), progress.mutations));
            }

            return;
        }

        if (adapter.status != ComponentWriteStatus::Verified) {
            stop(Label(result.status));
            return;
        }

        if (progress.restoring && !progress.finalCheck &&
            adapter.phase == ComponentBatchPhase::Restored) {
            progress.finalCheck = true;
            progress.reply->Publish("[ABR] Original state verified; final release check pending.");
            return;
        }

        const bool finished =
            progress.restoring
                ? progress.finalCheck && result.status == MeshTrialStatus::RestoredObserved &&
                      !meshTrial.Outstanding()
                : result.status == MeshTrialStatus::AppliedObserved &&
                      adapter.phase == ComponentBatchPhase::Applied && meshTrial.Outstanding();
        if (!finished) {
            stop("unexpected terminal phase");
            return;
        }

        auto completed = std::move(*automaticMeshTrial);
        automaticMeshTrial.reset();
        logger->info("[Temporary] [{}] completed; direction={}; advances={}; mutations={}; "
                     "verifiedSteps={}; retained={}; outstanding={}",
                     completed.localPosition ? "LTA"
                     : completed.rigid       ? "RRA"
                     : completed.authored    ? "RBA"
                                             : "ABR",
                     completed.restoring ? "restore" : "apply", completed.advances,
                     completed.mutations, adapter.verifiedSteps.size(), meshTrial.Active(),
                     meshTrial.Outstanding());
        if (completed.localPosition) {
            completed.reply->Publish(fmt::format(
                "[LTA] {} local position descriptor verified; mutations={}; verifiedSteps={}; "
                "outstanding={}. Renderer not independently verified. {}",
                completed.restoring ? "Restoration" : "Application", completed.mutations,
                adapter.verifiedSteps.size(), meshTrial.Outstanding(),
                completed.restoring ? "Backing released." : "Use restore_auto to restore."));
        } else if (completed.rigid) {
            completed.reply->Publish(fmt::format(
                "[RRA] {} resource and descriptor state verified; mutations={}; "
                "verifiedSteps={}; outstanding={}. Effective appearance not independently "
                "observed. {}",
                completed.restoring ? "Restoration" : "Application", completed.mutations,
                adapter.verifiedSteps.size(), meshTrial.Outstanding(),
                completed.restoring ? "Backing released." : "Use restore_auto to restore."));
        } else if (completed.authored) {
            const auto summary = EffectiveAppearanceSummary(adapter);
            logger->info("[Temporary] [RBA] terminal appearance observation; direction={}; {}",
                         completed.restoring ? "restore" : "apply", summary);
            completed.reply->Publish(fmt::format(
                "[RBA] {} batch state verified; mutations={}; verifiedSteps={}; "
                "outstanding={}; {}. {}",
                completed.restoring ? "Restoration" : "Application", completed.mutations,
                adapter.verifiedSteps.size(), meshTrial.Outstanding(), summary,
                completed.restoring ? "Backing released." : "Use restore_auto to restore."));
        } else {
            completed.reply->Publish(fmt::format(
                "[ABR] {} verified; mutations={}; verifiedSteps={}; outstanding={}. {}",
                completed.restoring ? "Restoration" : "Application", completed.mutations,
                adapter.verifiedSteps.size(), meshTrial.Outstanding(),
                completed.restoring ? "Backing released." : "Use restore_auto to restore."));
        }
    } catch (...) {
        // An exception may follow an engine write. Never replay a command after uncertainty.
        if (automaticMeshTrial) {
            stop("unexpected exception; submission may be unconfirmed");
        }

        throw;
    }
}

} // namespace SkinShaker
