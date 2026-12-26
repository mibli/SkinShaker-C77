iron_core_files = [
  'include/ironfixer/BuildStage.hpp',
  'src/BuildStage.cpp',
  'include/ironfixer/ExecutionQueue.hpp',
  'include/ironfixer/NativeExecutionBoundary.hpp',
  'include/ironfixer/NativeFlightRegistry.hpp',
  'include/ironfixer/OperationHandle.hpp',
  'include/ironfixer/ComponentDescriptorValues.hpp',
  'include/ironfixer/AppearanceComparison.hpp',
  'src/AppearanceReconciliationModel.hpp',
  'include/ironfixer/Pipeline.hpp',
  'src/ExecutionQueue.cpp',
  'src/NativeExecutionBoundary.cpp',
  'src/NativeFlightRegistry.cpp',
  'src/OperationHandle.cpp',
]
iron_plugin_files = [
  'include/ironfixer/RecordReadResult.hpp',
  'include/ironfixer/WeaponRecordView.hpp',
  'include/ironfixer/SlotRecordView.hpp',
  'include/ironfixer/PartCandidateView.hpp',
  'src/RecordViews.cpp',
  'include/ironfixer/RecordDiscovery.hpp',
  'src/RecordDiscovery.cpp',
  'include/ironfixer/FactoryDiscovery.hpp',
  'src/FactoryDiscovery.cpp',
  'include/ironfixer/ResourceFlight.hpp',
  'src/ResourceFlight.cpp',
  'include/ironfixer/AppearanceDefinitionKey.hpp',
  'include/ironfixer/AppearanceCatalogue.hpp',
  'src/AppearanceCatalogue.cpp',
  'include/ironfixer/AppearancePackage.hpp',
  'src/AppearancePackage.cpp',
  'include/ironfixer/AppearanceResolution.hpp',
  'src/AppearanceResolution.cpp',
  'include/ironfixer/ComponentDescriptor.hpp',
  'src/ComponentDescriptorReader.hpp',
  'include/ironfixer/ItemIdentity.hpp',
  'src/NativeItemAccess.hpp',
  'src/NativeItemAccess.cpp',
  'include/ironfixer/InstalledCompositionDiscovery.hpp',
  'src/InstalledCompositionDiscovery.cpp',
  'include/ironfixer/LiveAssemblyDiscovery.hpp',
  'src/NativeLiveAssemblyAccess.hpp',
  'src/LiveAssemblyDiscovery.cpp',
  'include/ironfixer/LiveAppearanceResolution.hpp',
  'src/LiveAppearanceResolution.cpp',
  'include/ironfixer/AppearanceReconciliation.hpp',
  'src/AppearanceReconciliation.cpp',
  'include/ironfixer/MaterialApplication.hpp',
  'src/MaterialApplication.cpp',
]

iron_files = iron_core_files
iron_dependencies = [threads]
if build_plugin
  iron_files += iron_plugin_files
  iron_dependencies += [red4ext_dep]
endif

iron_includes = include_directories('include')
ironfixer = static_library('IronFixer', files(iron_files),
  include_directories: iron_includes,
  dependencies: iron_dependencies,
  cpp_args: project_warnings + (build_plugin ? windows_defines : []),
  install: false,
)
ironfixer_dep = declare_dependency(link_with: ironfixer,
  include_directories: iron_includes, dependencies: iron_dependencies)

foreach file : iron_core_files + iron_plugin_files
  cpp_format_files += [meson.current_source_dir() / file]
endforeach
foreach file : iron_files
  if file.endswith('.cpp')
    cpp_lint_files += [meson.current_source_dir() / file]
  endif
endforeach
subdir('tests')
