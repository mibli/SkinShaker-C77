add_library(IronFixer STATIC
    include/ironfixer/BuildStage.hpp
    src/BuildStage.cpp
)

target_include_directories(IronFixer PUBLIC include)
target_compile_features(IronFixer PUBLIC cxx_std_20)
skinshaker_enable_warnings(IronFixer)
