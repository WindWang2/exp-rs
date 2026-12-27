# Component framework unit tests (Phase 1 — Qt-free, links sicnu_runtime only).
add_executable(test_component_framework
    test_component_framework.cpp
)
target_link_libraries(test_component_framework PRIVATE
    sicnu_runtime
    Catch2::Catch2WithMain
)
add_test(NAME test_component_framework COMMAND test_component_framework)
set_tests_properties(test_component_framework PROPERTIES
    LABELS "unit;runtime;components"
    TIMEOUT 30
)

# Phase 6 — Main shell componentization bootstrap test (Qt6::Core + sicnu_runtime
# + sicnu_domain_assembly only; zero qgis_core / qgis_gui / Qt6::Widgets).
add_executable(test_shell_component_bootstrap
    test_shell_component_bootstrap.cpp
    $<TARGET_OBJECTS:sicnu_domain_assembly>
    $<TARGET_OBJECTS:sicnu_app_component_bootstrap>
)
target_include_directories(test_shell_component_bootstrap PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
)
target_link_libraries(test_shell_component_bootstrap PRIVATE
    sicnu_runtime
    Qt6::Core
    Catch2::Catch2WithMain
)
target_compile_features(test_shell_component_bootstrap PRIVATE cxx_std_20)
add_test(NAME test_shell_component_bootstrap COMMAND test_shell_component_bootstrap)
set_tests_properties(test_shell_component_bootstrap PROPERTIES
    LABELS "unit;runtime;components;shell;phase6"
    TIMEOUT 30
)

# Phase 8 — cropped-profile assembly smoke test (same headless link closure as
# test_shell_component_bootstrap; cross-checks the generated sicnu_feature_flags.h
# against the assembly host so build-system profiles cannot drift from runtime).
add_executable(test_phase8_assembly
    test_phase8_assembly.cpp
    $<TARGET_OBJECTS:sicnu_domain_assembly>
    $<TARGET_OBJECTS:sicnu_app_component_bootstrap>
)
target_include_directories(test_phase8_assembly PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    # SicnuFeatureFlags.cmake sets SICNU_FEATURE_FLAGS_GENERATED_DIR only in
    # the src/plugins directory scope (where domain_assembly consumes it);
    # tests/components is outside that scope, so use the generated path.
    ${CMAKE_BINARY_DIR}/generated
)
target_link_libraries(test_phase8_assembly PRIVATE
    sicnu_runtime
    Qt6::Core
    Catch2::Catch2WithMain
)
target_compile_features(test_phase8_assembly PRIVATE cxx_std_20)
add_test(NAME test_phase8_assembly COMMAND test_phase8_assembly)
set_tests_properties(test_phase8_assembly PROPERTIES
    LABELS "unit;runtime;components;shell;phase8"
    TIMEOUT 30
)
