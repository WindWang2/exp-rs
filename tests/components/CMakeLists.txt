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
