add_library(SkinShaker SHARED src/Plugin.cpp)
target_link_libraries(SkinShaker PRIVATE IronFixer RED4ext::SDK)
target_compile_definitions(SkinShaker PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
skinshaker_enable_warnings(SkinShaker)

install(TARGETS SkinShaker
    RUNTIME DESTINATION red4ext/plugins/SkinShaker
)
