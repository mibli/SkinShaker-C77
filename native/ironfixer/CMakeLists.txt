add_library(IronFixer STATIC
    include/ironfixer/BuildStage.hpp
    src/BuildStage.cpp
    include/ironfixer/ExecutionQueue.hpp
    include/ironfixer/NativeExecutionBoundary.hpp
    include/ironfixer/NativeFlightRegistry.hpp
    include/ironfixer/OperationHandle.hpp
    include/ironfixer/ComponentDescriptorValues.hpp
    include/ironfixer/AppearanceComparison.hpp
    src/AppearanceReconciliationModel.hpp
    include/ironfixer/Pipeline.hpp
    src/ExecutionQueue.cpp
    src/NativeExecutionBoundary.cpp
    src/NativeFlightRegistry.cpp
    src/OperationHandle.cpp
)

target_include_directories(IronFixer PUBLIC include)
target_compile_features(IronFixer PUBLIC cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(IronFixer PUBLIC Threads::Threads)
skinshaker_enable_warnings(IronFixer)

if(SKIN_SHAKER_BUILD_PLUGIN)
    target_sources(IronFixer PRIVATE
        include/ironfixer/RecordReadResult.hpp
        include/ironfixer/WeaponRecordView.hpp
        include/ironfixer/SlotRecordView.hpp
        include/ironfixer/PartCandidateView.hpp
        src/RecordViews.cpp
        include/ironfixer/RecordDiscovery.hpp
        src/RecordDiscovery.cpp
        include/ironfixer/FactoryDiscovery.hpp
        src/FactoryDiscovery.cpp
        include/ironfixer/ResourceFlight.hpp
        src/ResourceFlight.cpp
        include/ironfixer/MeshResourceEvidence.hpp
        src/MeshResourceEvidence.cpp
        include/ironfixer/AppearanceDefinitionKey.hpp
        include/ironfixer/AppearanceCatalogue.hpp
        src/AppearanceCatalogue.cpp
        include/ironfixer/AppearancePackage.hpp
        src/AppearancePackage.cpp
        include/ironfixer/CompositionInspection.hpp
        src/CompositionInspection.cpp
        include/ironfixer/AppearanceResolution.hpp
        src/AppearanceResolution.cpp
        include/ironfixer/ComponentDescriptor.hpp
        src/ComponentDescriptorReader.hpp
        include/ironfixer/ItemIdentity.hpp
        src/NativeItemAccess.hpp
        src/NativeItemAccess.cpp
        include/ironfixer/InstalledCompositionDiscovery.hpp
        include/ironfixer/LogicalAppearanceEvidence.hpp
        include/ironfixer/EquippedWeaponDiscovery.hpp
        src/EquippedWeaponDiscovery.cpp
        src/InstalledCompositionDiscovery.cpp
        include/ironfixer/LiveAssemblyDiscovery.hpp
        src/NativeLiveAssemblyAccess.hpp
        src/LiveAssemblyDiscovery.cpp
        include/ironfixer/WorldCosmetic.hpp
        src/WorldCosmetic.cpp
        include/ironfixer/LiveAppearanceResolution.hpp
        src/LiveAppearanceResolution.cpp
        include/ironfixer/AppearanceReconciliation.hpp
        src/AppearanceReconciliation.cpp
        include/ironfixer/ComponentApplication.hpp
        src/ComponentApplication.cpp
        include/ironfixer/MeshResourceTrial.hpp
        src/MeshResourceTrial.cpp
        src/MeshResourceAccess.hpp
    )
    target_link_libraries(IronFixer PUBLIC RED4ext::SDK)
    target_compile_definitions(IronFixer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(SKIN_SHAKER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
