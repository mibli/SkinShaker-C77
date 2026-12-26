#pragma once

#include <ironfixer/FactoryDiscovery.hpp>
#include <ironfixer/RecordDiscovery.hpp>

namespace IronFixer {

/** One read per distinct record in this invocation. Read/lookup outcomes remain separate:
 * an unavailable record, None alias, scoped miss or ambiguous match is not a missing appearance.
 */
struct LogicalRecordEvidence {
    RED4ext::TweakDBID recordID;
    std::optional<RecordReadResult<ItemAppearanceRecord>> read;
    std::optional<FactoryAliasResolution> alias;
};

} // namespace IronFixer
