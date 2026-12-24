add_library(IronFixer STATIC
    include/ironfixer/BuildStage.hpp
    src/BuildStage.cpp
)

target_include_directories(IronFixer PUBLIC include)
target_compile_features(IronFixer PUBLIC cxx_std_20)
skinshaker_enable_warnings(IronFixer)

if(SKIN_SHAKER_BUILD_PLUGIN)
    target_sources(IronFixer PRIVATE
        include/ironfixer/RecordReadResult.hpp
        include/ironfixer/WeaponRecordView.hpp
        include/ironfixer/SlotRecordView.hpp
        include/ironfixer/PartCandidateView.hpp
        src/RecordViews.cpp
    )
    target_link_libraries(IronFixer PUBLIC RED4ext::SDK)
    target_compile_definitions(IronFixer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
