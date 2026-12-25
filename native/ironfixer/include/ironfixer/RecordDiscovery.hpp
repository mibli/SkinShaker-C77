#pragma once

#include <ironfixer/NativeExecutionBoundary.hpp>
#include <ironfixer/RecordReadResult.hpp>

#include <optional>
#include <string>
#include <vector>

namespace IronFixer {

/** Authored item-record selectors, for ordinary item/part records as well as weapons.
 * None and empty tags are successful values, not missing reads or selected definitions.
 */
struct ItemAppearanceRecord {
    RED4ext::TweakDBID recordID;
    RED4ext::CName entityName;
    RED4ext::CName appearanceResourceName;
    RED4ext::CName appearanceName;
    std::vector<RED4ext::CName> visualTags;
    bool isPart = false;
    bool usesVariants = false;
};

/** One configured candidate edge, including a successfully null item handle.
 * Weight is the raw authored value, not a selection probability.
 */
struct ConfiguredPartCandidate {
    RED4ext::TweakDBID relationshipID;
    std::optional<RED4ext::TweakDBID> itemID;
    float weight = 0.0F;
};

struct AttachmentSlotDescriptor {
    RED4ext::TweakDBID slotID;
    std::string entitySlotName;
};

/** A configured slot relationship; not a claim about installed parts or rendered geometry. */
struct ConfiguredSlot {
    RED4ext::TweakDBID relationshipID;
    std::optional<AttachmentSlotDescriptor> attachment;
    std::optional<RED4ext::TweakDBID> presetItemID;
    std::vector<ConfiguredPartCandidate> candidates;
};

/** Separate ordered base and preset lists; duplicates and null item links are preserved. */
struct WeaponSlotConfiguration {
    RED4ext::TweakDBID recordID;
    std::vector<ConfiguredSlot> baseSlots;
    std::vector<ConfiguredSlot> presetSlots;
};

using ItemAppearanceResult = NativeResult<RecordReadResult<ItemAppearanceRecord>>;
using ItemAppearanceRequest =
    std::function<bool(const LifecycleToken&, std::function<void(ItemAppearanceResult)>)>;
using WeaponSlotConfigurationResult = NativeResult<RecordReadResult<WeaponSlotConfiguration>>;
using WeaponSlotConfigurationRequest =
    std::function<bool(const LifecycleToken&, std::function<void(WeaponSlotConfigurationResult)>)>;

/** [WorkerThread] Read one exact Item_Record's selectors through the verified context.
 * Copies only values, with checked reflected return signatures; never traverses slot lists.
 */
[[nodiscard]] ItemAppearanceRequest MakeItemAppearanceRequest(PostNativeTask native,
                                                              RED4ext::TweakDBID recordID);

/** [WorkerThread] Opt-in configured slot/candidate snapshot for one exact weapon record.
 * Uses the established record views; preserves ordering/null links instead of selecting items.
 * This bounded native traversal checks cancellation between entries. It is not a time-budgeted
 * scan, and the caller should not request it when only appearance selectors are needed.
 */
[[nodiscard]] WeaponSlotConfigurationRequest
MakeWeaponSlotConfigurationRequest(PostNativeTask native, RED4ext::TweakDBID recordID);

} // namespace IronFixer
