#include <ironfixer/BuildStage.hpp>

// Common.hpp selects the SDK header-only implementation before the API headers.
#include <RED4ext/Common.hpp>

#include <RED4ext/Api/ApiVersion.hpp>
#include <RED4ext/Api/v1/EMainReason.hpp>
#include <RED4ext/Api/v1/PluginInfo.hpp>
#include <RED4ext/Api/v1/Runtime.hpp>
#include <RED4ext/Api/v1/Sdk.hpp>
#include <RED4ext/Api/v1/Version.hpp>

/** [RED4ext lifecycle] Returns the supported RED4ext plugin API version. */
RED4EXT_C_EXPORT uint32_t RED4EXT_CALL Supports()
{
    return RED4EXT_API_VERSION_1;
}

/**
 * [RED4ext lifecycle] Populates pluginInfo with metadata required by the loader.
 * Runtime independence is valid here because we only use RED4ext as a loader.
 */
RED4EXT_C_EXPORT void RED4EXT_CALL Query(RED4ext::v1::PluginInfo* pluginInfo)
{
    pluginInfo->name = L"SkinShaker";
    pluginInfo->author = L"mibli";
    pluginInfo->version = RED4EXT_V1_SEMVER(0, 0, 0);
    pluginInfo->runtime = RED4EXT_V1_RUNTIME_VERSION_INDEPENDENT;
    pluginInfo->sdk = RED4EXT_V1_SDK_VERSION_CURRENT;
}

/**
 * [RED4ext lifecycle] On load, reports the native scaffold's status using the
 * plugin handle and loader SDK. Returns true if the callback succeeds.
 * Unload owns no callbacks, engine objects, workers, or other resources.
 */
RED4EXT_C_EXPORT bool RED4EXT_CALL Main(RED4ext::v1::PluginHandle pluginHandle,
                                        RED4ext::v1::EMainReason reason,
                                        const RED4ext::v1::Sdk* sdk)
{
    if (reason != RED4ext::v1::EMainReason::Load) {
        return true;
    }

    if (IronFixer::GetBuildStage() != IronFixer::BuildStage::Scaffold) {
        return false;
    }

    // Startup-only diagnostic via the loader. Do not use this synchronous
    // logger for runtime traces; the asynchronous sink is a later milestone.
    sdk->logger->Info(
        pluginHandle,
        "[lifecycle] SkinShaker native initialized; IronFixer linked (scaffold only).");

    return true;
}
