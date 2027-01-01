add_library(SkinShakerExecution STATIC
    src/ExecutionHost.hpp
    src/ExecutionHost.cpp
    src/LifecycleCoordinator.hpp
    src/LifecycleCoordinator.cpp
)
target_include_directories(SkinShakerExecution PUBLIC src)
target_link_libraries(SkinShakerExecution PUBLIC IronFixer)
skinshaker_enable_warnings(SkinShakerExecution)

if(SKIN_SHAKER_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(NOT SKIN_SHAKER_BUILD_PLUGIN)
    return()
endif()

add_library(SkinShaker SHARED
    src/Diagnostics.hpp
    src/Diagnostics.cpp
    src/Plugin.cpp
    src/RecordProbe.hpp
    src/RecordProbe.cpp
    src/EngineNotificationBridge.hpp
    src/EngineNotificationBridge.cpp
    src/ResolutionCoordinator.hpp
    src/AppearanceQueryReply.hpp
    src/ResolutionCoordinator.cpp
    src/AppearanceIntent.cpp
    src/MeshResourceProbe.cpp
    src/WorldCosmeticProbe.cpp
    src/CompositionProbe.cpp
    src/MaterialApplicationProbe.hpp
    src/MaterialApplicationProbe.cpp
)
target_link_libraries(SkinShaker PRIVATE SkinShakerExecution IronFixer RED4ext::SDK spdlog::spdlog)
target_compile_definitions(SkinShaker PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
skinshaker_enable_warnings(SkinShaker)

install(TARGETS SkinShaker
    RUNTIME DESTINATION red4ext/plugins/SkinShaker
)

install(FILES "${spdlog_SOURCE_DIR}/LICENSE"
    DESTINATION red4ext/plugins/SkinShaker/licenses
    RENAME spdlog-LICENSE.txt
)
install(FILES "${spdlog_SOURCE_DIR}/include/spdlog/fmt/bundled/fmt.license.rst"
    DESTINATION red4ext/plugins/SkinShaker/licenses
)

install(FILES "${red4ext_sdk_SOURCE_DIR}/LICENSE.md"
    DESTINATION red4ext/plugins/SkinShaker/licenses
    RENAME RED4ext.SDK-LICENSE.md
)

install(FILES "${PROJECT_SOURCE_DIR}/runtime/r6/scripts/skinshaker/core/EngineNotifications.reds"
    DESTINATION r6/scripts/skinshaker/core
)

# [Temporary] AXL6 package composition.
install(FILES "${PROJECT_SOURCE_DIR}/runtime/r6/scripts/ironfixer/ScopePackage.reds"
    DESTINATION r6/scripts/ironfixer
)

# [Temporary] GUI2 uses the inventory picker without the legacy CET runtime.
set(scripts "${PROJECT_SOURCE_DIR}/runtime/r6/scripts")
install(DIRECTORY "${scripts}/skinshaker/ui" DESTINATION r6/scripts/skinshaker)
install(FILES "${scripts}/skinshaker/UserSettings.reds" DESTINATION r6/scripts/skinshaker)
install(FILES
    "${scripts}/skinshaker/core/RuntimeHosts.reds"
    "${scripts}/skinshaker/core/SkinSelection.reds"
    DESTINATION r6/scripts/skinshaker/core
)
install(FILES "${scripts}/ironfixer/FittedWeapon.reds" DESTINATION r6/scripts/ironfixer)
install(FILES
    "${PROJECT_SOURCE_DIR}/tools/axl7/SkinShaker-AXL7.yaml"
    "${PROJECT_SOURCE_DIR}/tools/axl10b/SkinShaker-AXL10b.yaml"
    "${PROJECT_SOURCE_DIR}/tools/axl6/SkinShaker-AXL6.yaml"
    "${PROJECT_SOURCE_DIR}/tools/gui2/SkinShaker-GUI2.yaml"
    "${PROJECT_SOURCE_DIR}/tools/gui5/SkinShaker-GUI5.yaml"
    DESTINATION r6/tweaks
)
