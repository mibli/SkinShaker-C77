add_library(SkinShaker SHARED
    src/Diagnostics.hpp
    src/Diagnostics.cpp
    src/Plugin.cpp
    src/RecordProbe.hpp
    src/RecordProbe.cpp
)
target_link_libraries(SkinShaker PRIVATE IronFixer RED4ext::SDK spdlog::spdlog)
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
