# SICNU GEO RS — Unit Tests (Catch2)
include(Catch)

# Fault-tolerant PRE_TEST discovery (review P0-4): a test binary that crashes
# while listing its tests registers one `<exe>_DISCOVERY_FAILED` test instead
# of aborting the entire CTest run (previously a single segfaulting binary
# made even `ctest -N` fail). See cmake/SicnuCatchAddTests.cmake.
option(SICNU_TOLERANT_TEST_DISCOVERY
  "Turn a crashing Catch2 test discovery into one failing test instead of a CTest abort" ON)
if(SICNU_TOLERANT_TEST_DISCOVERY)
  get_property(SICNU_CATCH_ADD_TESTS_UPSTREAM CACHE _CATCH_DISCOVER_TESTS_SCRIPT PROPERTY VALUE)
  # Consumed by the wrapper's post-pass (#2361): the fragment sicnu_configure_test_harness_env
  # writes at this fixed path carries the shared test-env mods for the birth stamp.
  set(SICNU_TEST_ENV_MODS_FILE "${CMAKE_BINARY_DIR}/SicnuTestEnvMods.cmake")
  configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/SicnuCatchAddTests.cmake"
    "${CMAKE_BINARY_DIR}/cmake/SicnuCatchAddTests.cmake"
    @ONLY)
  # Directory-scoped normal variable shadows Catch2's INTERNAL cache entry,
  # which catch_discover_tests() reads when generating each include file.
  set(_CATCH_DISCOVER_TESTS_SCRIPT "${CMAKE_BINARY_DIR}/cmake/SicnuCatchAddTests.cmake")
endif()

if(WIN32 AND TARGET Catch2WithMain)
  set_property(TARGET Catch2WithMain PROPERTY SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/sicnu_test_main.cpp")
  # sicnu_test_main wires the unified-trace env bootstrap (Verification 7.0),
  # which references sicnu_runtime. Link (not just include) here so EVERY
  # Catch2 consumer inherits the dependency via LINK_ONLY — io test targets
  # and light fuzz targets link only Catch2::Catch2WithMain. tests/ is on the
  # include path for support/adopted_thread_watcher.h (the exit wait in main).
  target_include_directories(Catch2WithMain PRIVATE ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(Catch2WithMain PRIVATE sicnu_runtime)
endif()

# A test binary on Linux links Catch2's own main, and Catch2 3.7 guards only
# the test-case body: a crash in testRunEnded() or exit() (#1357 exit-phase
# family) leaves nothing behind but ctest's "SEGFAULT" or "Subprocess aborted"
# (support/teardown_crash_report.h). The reporter needs nothing a light test
# does not already link, so it rides the link interface of Catch2::Catch2WithMain.
# The exit drain (support/exit_drain.h) rides the same way and for the same
# reason: per-file opt-in left binaries out, and one process that never
# exits can hold the whole ctest queue. It needs Catch2 only — the Task
# Center is a weak reference, so the light targets stay light.
# An OBJECT library joined by plain name is dropped from every consumer;
# $<TARGET_OBJECTS:> is not.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET Catch2::Catch2WithMain)
  add_library(sicnu_test_crash_report OBJECT
    support/teardown_crash_report.cpp
    support/exit_drain.cpp)
  target_include_directories(sicnu_test_crash_report PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(sicnu_test_crash_report PRIVATE Catch2::Catch2)
  set_target_properties(sicnu_test_crash_report PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    # Pure Catch2 support code with no Qt macros: without AUTOMOC OFF the
    # target inherits the global automoc, and the generated mocs object has no
    # build rule on the consumer side when the objects ride through
    # INTERFACE_LINK_LIBRARIES of another target ($<TARGET_OBJECTS:> genex).
    AUTOMOC OFF
  )
  # Catch2::Catch2WithMain is an ALIAS of Catch2WithMain; set_property cannot
  # modify an alias target (CMake: "set_property can not be used on an ALIAS
  # target"). Append the objects on the real target so every consumer that
  # links the alias still inherits them.
  set_property(TARGET Catch2WithMain APPEND PROPERTY INTERFACE_LINK_LIBRARIES
    "$<TARGET_OBJECTS:sicnu_test_crash_report>")
  # The genex injects object file paths but carries no target-level edge, so a
  # targeted consumer build (cmake --build --target test_x) has no rule for
  # the not-yet-compiled objects. Order the imported interface after the
  # object library; consumers then transitively build it first.
  add_dependencies(Catch2WithMain sicnu_test_crash_report)
endif()

# Offscreen modal-hang watchdog (#2355): answers stuck modal prompts the way a
# test always would (Discard on the unsaved-changes box, reject elsewhere)
# instead of letting a nested exec() block the whole census forever. Unlike
# the crash reporter it needs Qt6::Widgets symbols, so it cannot ride the
# Catch2WithMain interface — light contract tests never link Widgets. Qt-heavy
# flavors (sicnu_add_test) pick the objects up explicitly.
add_library(sicnu_test_modal_watchdog OBJECT
  support/modal_watchdog.cpp)
target_include_directories(sicnu_test_modal_watchdog PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sicnu_test_modal_watchdog PRIVATE Catch2::Catch2 Qt6::Core Qt6::Gui Qt6::Widgets)
set_target_properties(sicnu_test_modal_watchdog PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
  AUTOMOC OFF
)

# Wrapper around catch_discover_tests that injects LSAN_OPTIONS when sanitizers
# are enabled, suppressing known singleton leaks (QgsExpression functions,
# QgsNumericFormatRegistry, Nvidia EGL driver). Callers may pass extra
# test PROPERTIES (e.g. RUN_SERIAL TRUE) after the NAME.
#
# DL_PATHS prepends /usr/lib for both PRE_TEST discovery and the tests
# themselves (#730): Catch discovery execute_process does not inherit
# per-test ENVIRONMENT_MODIFICATION, and conda RUNPATH otherwise shadows
# system libxml2. CTestCustom.cmake (sicnu_configure_test_harness_env)
# still pins PYTHONHOME / QT_IM_MODULE for the ctest process.
function(sicnu_discover_tests NAME)
  # Optional TEST_PREFIX (D15): forwarded to catch_discover_tests so track
  # gates can select cases by binary name (`ctest -R "test_xxx::"`).
  # Optional TEST_SPEC (#1363): a Catch2 test spec (e.g. `~[longrun]`) that
  # partitions a binary's cases across multiple registrations — each
  # registration can then carry its own LABELS/TIMEOUT/RUN_SERIAL profile.
  set(_sat_prefix "")
  set(_sat_spec "")
  cmake_parse_arguments(SDT "" "TEST_PREFIX;TEST_SPEC" "" ${ARGN})
  if(SDT_TEST_PREFIX)
    set(_sat_prefix TEST_PREFIX "${SDT_TEST_PREFIX}")
  endif()
  if(SDT_TEST_SPEC)
    set(_sat_spec TEST_SPEC ${SDT_TEST_SPEC})
  endif()
  # Catch2 returns 4 when every selected case skips. Discovery registers
  # individual cases, so CTest must report these as skipped, not failed (#1750).
  # A caller-supplied SKIP_RETURN_CODE (the offline guard's 77, for example)
  # replaces that default instead of duplicating the property key. Catch.cmake
  # appends its own SKIP_RETURN_CODE 4 unless SKIP_IS_FAILURE is set, so an
  # explicit caller value must opt out of that fallback as well.
  set(_discovery_props "")
  set(_sat_skip_is_failure "")
  if("SKIP_RETURN_CODE" IN_LIST SDT_UNPARSED_ARGUMENTS)
    set(_sat_skip_is_failure SKIP_IS_FAILURE)
  else()
    list(APPEND _discovery_props SKIP_RETURN_CODE 4)
  endif()
  if(ENABLE_SANITIZERS)
    list(APPEND _discovery_props "ENVIRONMENT_MODIFICATION" "LSAN_OPTIONS=set:detect_leaks=0")
  endif()
  # Tier ownership (R6 WP-E, #1392): every discovered case carries a cost-tier
  # label. Default is FAST (the tier-1 signal lane); callers override with
  # SLOW / LONG_RUN for the minute-scale and 20min+ clusters so
  # `ctest -LE "SLOW|LONG_RUN"` selects a genuinely fast suite and the census
  # gate (section 5 of .planning/verify-chain-r4/chain_gate_census.sh) can
  # verify that every case in the build tree has explicit tier ownership.
  # The default is injected only when the caller passed no LABELS, so an
  # explicit label always wins.
  if(NOT "LABELS" IN_LIST SDT_UNPARSED_ARGUMENTS)
    list(APPEND _discovery_props "LABELS" "${SICNU_DEFAULT_TEST_LABEL}")
  endif()
  # Hang stopgap (#2355): a registration without an explicit TIMEOUT gets
  # ctest's default, which is no timeout at all — one stuck modal exec() in an
  # offscreen GUI test then blocks the entire serial census for hours. 300 s
  # is the documented SLOW floor and the median of explicit registrations;
  # the census showed every SLOW/LONG_RUN registration already carries its
  # own value, so the default only lands on FAST-tier cases whose budget is
  # seconds. A test that legitimately needs longer must say so.
  if(NOT "TIMEOUT" IN_LIST SDT_UNPARSED_ARGUMENTS)
    list(APPEND _discovery_props "TIMEOUT" "300")
  endif()
  if(SDT_UNPARSED_ARGUMENTS)
    # Remaining args are a flat list of key/value test properties
    # (RUN_SERIAL TRUE, ...) — unchanged behavior for existing callers.
    # Callers echoing catch_discover_tests' own PROPERTIES keyword as the
    # first token get it folded away here: left in place it re-opens that
    # keyword inside catch_discover_tests' parser and shifts the property
    # count (#2173).
    list(GET SDT_UNPARSED_ARGUMENTS 0 _sat_first_arg)
    if(_sat_first_arg STREQUAL "PROPERTIES")
      list(SUBLIST SDT_UNPARSED_ARGUMENTS 1 -1 _sat_props_tail)
      set(SDT_UNPARSED_ARGUMENTS ${_sat_props_tail})
    endif()
    list(APPEND _discovery_props ${SDT_UNPARSED_ARGUMENTS})
  endif()
  set(_dl_paths "")
  if(SICNU_TEST_DL_PATHS)
    set(_dl_paths DL_PATHS ${SICNU_TEST_DL_PATHS})
  endif()
  # The property table is forwarded verbatim to catch_discover_tests, which
  # splats it after PROPERTIES; an odd-length list (e.g. a RUN_SERIAL that
  # lost its value) yields a set_tests_properties call with the wrong
  # argument count that aborts ctest at include time (#2173). Fail at
  # configure time instead.
  list(LENGTH _discovery_props _sat_props_len)
  math(EXPR _sat_props_parity "${_sat_props_len} % 2")
  if(NOT _sat_props_len EQUAL 0 AND NOT _sat_props_parity EQUAL 0)
    message(FATAL_ERROR
      "sicnu_discover_tests(${NAME}): property table has an odd number of "
      "entries (${_discovery_props}); every property needs a value "
      "(e.g. RUN_SERIAL TRUE)")
  endif()
  # PRE_TEST avoids race conditions in parallel builds where discovery
  # tries to run the test executable before it is linked.
  catch_discover_tests(${NAME}
    DISCOVERY_MODE PRE_TEST
    ${_sat_skip_is_failure}
    ${_sat_prefix}
    ${_sat_spec}
    ${_dl_paths}
    PROPERTIES ${_discovery_props})
endfunction()

# Cost-tier label vocabulary (R6 WP-E), upper-case per the LONG_RUN
# convention documented in TEST_INFRA.md:
#   FAST     — default tier-1 signal lane (every case without an explicit label)
#   SLOW     — minutes-scale (TIMEOUT >= 300 s), still required coverage
#   LONG_RUN — 20 min+ full-scale sessions (existing documented lane)
# CI tier 1 selects with `ctest -LE "SLOW|LONG_RUN"`; tier 2 (sanitizer)
# runs the full population.
set(SICNU_DEFAULT_TEST_LABEL "FAST")

# Helper function to add a test executable. Extra args (TIMEOUT n,
# RUN_SERIAL TRUE, ...) are forwarded to sicnu_discover_tests as test
# properties — previously they were accepted and silently dropped.
function(sicnu_add_test NAME)
  cmake_parse_arguments(SAT "" "TEST_PREFIX;TEST_SPEC" "" ${ARGN})
  qt_add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_data
    sicnu_processing
    sicnu_jobs
    sicnu_task_center
    sicnu_agent
    # (R6 #1394 item 1) sicnu_agent_loop rides the sicnu_agent edge with WHOLE_ARCHIVE
    # already applied (src/agent/CMakeLists.txt) via PUBLIC link (#1335/#1366);
    # duplicate whole-archive here was retired with evidence. Adding it here a second
    # time, with a different link feature, is a hard CMake >= 3.24 error.
    sicnu_operators
    # agent_workflow_executor (inside sicnu_task_center) routes through
    # WorkflowRunCoordinator; its symbols resolve at final link time here.
    sicnu_workflow_runtime
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/stubs
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set(_sat_forward "")
  if(SAT_TEST_PREFIX)
    list(APPEND _sat_forward TEST_PREFIX "${SAT_TEST_PREFIX}")
  endif()
  if(SAT_TEST_SPEC)
    list(APPEND _sat_forward TEST_SPEC ${SAT_TEST_SPEC})
  endif()
  if(SAT_UNPARSED_ARGUMENTS)
    sicnu_discover_tests(${NAME} ${_sat_forward} ${SAT_UNPARSED_ARGUMENTS})
  else()
    sicnu_discover_tests(${NAME} ${_sat_forward})
  endif()
endfunction()

# Source-contract sweep tests: read production text but link no production
# library. This lane is deliberately narrower than sicnu_add_io_test so an
# in-flight cluster's half-edit in geospatial/data/experiment cannot make an
# already-completed static regression unbuildable.
function(sicnu_add_source_contract_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# Wave-5 (#2723/#2724/#2725/#2732): source-contract pins for the #2739 fixes
# that shipped without a regression test (subagent #1 audit).
sicnu_add_source_contract_test(test_app_wave5_review2739_pins)

# W4-44 processing-algorithms narrow lane. The generic processing target links
# the monolithic processing library, which makes a completed algorithm cluster
# hostage to unrelated in-flight provider edits. This lane compiles only the
# algorithm units exercised by the behavioral cases; section GC keeps unused
# sibling functions in those units from dragging in the rest of processing.
function(sicnu_add_w4_44_algorithm_test NAME)
  add_executable(${NAME}
    ${NAME}.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/spectral_spatial_fusion.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/terrain_analysis.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal/spatiotemporal_contracts.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal/temporal_collection.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal/temporal_stac_adapter.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal_smoothing.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/trend_analysis.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/framework/input_validator.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal/temporal_time.cpp
    ${CMAKE_SOURCE_DIR}/src/data/providers/gdal_raster_source_provider.cpp
  )
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    GDAL::GDAL
    qgis_core
    Sicnu::Geospatial
    test_fixture_gdal_dataset_wrapper
  )
  sicnu_link_jsoncpp(${NAME})
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/processing
    ${CMAKE_BINARY_DIR}
    ${CMAKE_BINARY_DIR}/src/core
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  if(UNIX AND NOT APPLE)
    target_compile_options(${NAME} PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(${NAME} PRIVATE -Wl,--gc-sections)
  endif()
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# W4-49 recipes/runtime/science-context narrow lane. The test exercises real
# Qt-free leaf classes but must not link the application shell or processing
# provider monolith.
function(sicnu_add_w4_49_mixed_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    sicnu_recipes
    sicnu_repair_planner
    sicnu_runtime
    sicnu_science_context
    sicnu_scientific_state
  )
  sicnu_link_jsoncpp(${NAME})
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# QGIS-core narrow contract lane for tests that exercise processing parameter
# classes without linking the monolithic processing provider library.
function(sicnu_add_qgis_core_contract_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_BINARY_DIR}
    ${CMAKE_BINARY_DIR}/src/core
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# QGIS-GUI narrow contract lane for widget/gui sweep tests. This avoids the
# application shell and processing/agent monoliths while still exposing real
# QGIS GUI classes to behavioral tests.
function(sicnu_add_qgis_gui_contract_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/gui
    ${CMAKE_BINARY_DIR}
    ${CMAKE_BINARY_DIR}/src/core
    ${CMAKE_BINARY_DIR}/src/gui
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# Geospatial I/O Foundation 4.0: light test executables. Links only
# Catch2 + sicnu_geospatial (GDAL + jsoncpp transitively) — no Qt, no QGIS —
# so the I/O contract suites build and run without the full vendored chain.
# Fixtures are synthesized at runtime by the suites (repo convention).
function(sicnu_add_io_test NAME)
  # Forward caller-supplied ctest properties (notably SKIP_RETURN_CODE 77)
  # instead of silently dropping them; TEST_PREFIX remains configurable.
  cmake_parse_arguments(IOT "" "TEST_PREFIX" "" ${ARGN})
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::Geospatial
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  # Output next to the vcpkg-deployed runtime DLLs so the executables start
  # without per-exe DLL copies (gdal.dll & friends land in the build root).
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set(_iot_prefix "${NAME}::")
  if(IOT_TEST_PREFIX)
    set(_iot_prefix "${IOT_TEST_PREFIX}")
  elseif("${NAME}" STREQUAL "test_io_fabric_catalog")
    set(_iot_prefix "test_fabric_catalog::test_io_fabric_catalog::")
  endif()
  sicnu_discover_tests(${NAME} TEST_PREFIX "${_iot_prefix}" ${IOT_UNPARSED_ARGUMENTS})
endfunction()

# Isolation runtime 5.0: light SDK test executables. Links only Catch2 +
# sicnu_sdk (jsoncpp transitively) — no Qt, no QGIS — so the IPC/capability
# contract suites build and run fast on every platform lane.
function(sicnu_add_sdk_test NAME)
  # Optional TEST_PREFIX (D15): forwarded so track gates can select cases by
  # binary name (`ctest -R "test_xxx::"`) — bare English case names are not
  # selectable by any domain gate (R2 finding, track-16).
  # Optional LABELS: forwarded to sicnu_discover_tests so a binary can join an
  # additive selection lane (e.g. tier=platform, #1682) on top of FAST.
  cmake_parse_arguments(SDKT "" "TEST_PREFIX" "" ${ARGN})
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    sicnu_sdk
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  if(SDKT_TEST_PREFIX)
    sicnu_discover_tests(${NAME} TEST_PREFIX "${SDKT_TEST_PREFIX}")
  else()
    sicnu_discover_tests(${NAME})
  endif()
endfunction()

# RS14-07 Parameter Studio: light study test executables. Links only
# Catch2 + Sicnu::study (Qt Core + experiment authority transitively) —
# no QGIS, no GUI — so the study contract suites build and run fast offline.
function(sicnu_add_study_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::study
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(${NAME})
endfunction()

# Test fixture library (test-build-debt track): the app-shell/dialog
# production sources that this helper and its hand-written mimic used to
# compile into every consumer binary. Building them once keeps each dialog
# test's link semantics identical (same sources, same include/define
# surface; a STATIC archive pulls the same objects per binary) while a
# one-line change to any of them no longer recompiles the whole family.
#
# MOC handling (all Qt-bearing fixtures, docs/development/test-build-layout.md):
# AUTOMOC ON — the build-wiring drift gate requires it for a target whose TUs
# touch Q_OBJECT, and it resolves the in-source `.moc` includes — plus one moc
# object per Q_OBJECT header through qt6_wrap_cpp(TARGET). A single AUTOMOC
# bundle would collide at archive pull-in with the bundle of a production
# static library that compiles the same TU (libqgis_app_classify vs
# test_r27_t04_async_bench). qt6_wrap_cpp marks its inputs SKIP_AUTOMOC for the
# whole tests/ directory, so AUTOMOC never duplicates them here — and a target
# that compiles a fixture member itself must link that fixture for the moc
# (test_mission_timeline_surface).
set(TEST_FIXTURE_DIALOG_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/shell/gui_job_adapter.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/raster_layer_combo.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/raster_processing_dialog_base.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_scan_pool.h
)

qt6_wrap_cpp(TEST_FIXTURE_DIALOG_MOC_SRCS
  ${TEST_FIXTURE_DIALOG_MOC_HEADERS}
  TARGET test_fixture_dialog
)

add_library(test_fixture_dialog STATIC
  ${CMAKE_SOURCE_DIR}/src/app/widgets/raster_layer_combo.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/raster_processing_dialog_base.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/processing_job_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/gui_job_adapter.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/dialog_help_catalog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/dialog_utils.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_scan_pool.cpp
  ${TEST_FIXTURE_DIALOG_MOC_SRCS}
)

set_target_properties(test_fixture_dialog PROPERTIES AUTOMOC ON)
# The compile surface replicates what the consumers used when they compiled
# these sources themselves (include dirs, CMAKE_SOURCE_DIR define, the
# libraries whose interface includes the sources' headers pull in).
target_link_libraries(test_fixture_dialog PUBLIC
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
)

target_include_directories(test_fixture_dialog PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_dialog PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Helper function to add a Catch2 offscreen UI dialog test executable
function(sicnu_add_dialog_test NAME)
  cmake_parse_arguments(PARSE_ARGV 1 ARG "NO_DEFAULT_MAIN" "MAIN_SOURCE;TEST_PREFIX" "SOURCES;EXTRA_LIBS;EXTRA_INCLUDES")

  set(_srcs ${NAME}.cpp)
  if(ARG_MAIN_SOURCE)
    list(APPEND _srcs ${ARG_MAIN_SOURCE})
  endif()
  if(ARG_SOURCES)
    list(APPEND _srcs ${ARG_SOURCES})
  endif()
  if(ARG_UNPARSED_ARGUMENTS)
    list(APPEND _srcs ${ARG_UNPARSED_ARGUMENTS})
  endif()

  add_executable(${NAME}
    ${_srcs}
  )
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)

  set(_catch_lib Catch2::Catch2WithMain)
  if(ARG_NO_DEFAULT_MAIN OR ARG_MAIN_SOURCE)
    set(_catch_lib Catch2::Catch2)
  endif()

  target_link_libraries(${NAME} PRIVATE
    ${_catch_lib}
    test_fixture_dialog
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    Qt6::Concurrent
    sicnu_jobs
    sicnu_operators
    sicnu_task_center
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_data
    ${ARG_EXTRA_LIBS}
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}
    ${ARG_EXTRA_INCLUDES}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_link_jsoncpp(${NAME})
  # Optional TEST_PREFIX (same D15 gate-selection mechanism as the other
  # adders): forwarded so track gates can select cases by binary name.
  if(ARG_TEST_PREFIX)
    sicnu_discover_tests(${NAME} TEST_PREFIX "${ARG_TEST_PREFIX}")
  else()
    sicnu_discover_tests(${NAME})
  endif()
endfunction()

# Single jsoncpp resolution for hand-rolled test targets (#653): the canonical
# if(TARGET jsoncpp)/elseif(JSONCPP_LIBRARIES)/else fallback that used to be
# copy-pasted per target. Targets with DIFFERENT fallback policies (no-else,
# if-only, pkg-config probes) deliberately keep their own blocks.
function(sicnu_link_jsoncpp tgt)
    if(TARGET jsoncpp)
        target_link_libraries(${tgt} PRIVATE jsoncpp)
    elseif(JSONCPP_LIBRARIES)
        target_include_directories(${tgt} PRIVATE ${JSONCPP_INCLUDE_DIRS})
        target_link_libraries(${tgt} PRIVATE ${JSONCPP_LIBRARIES})
    else()
        target_link_libraries(${tgt} PRIVATE jsoncpp)
    endif()
endfunction()

# Narrow experiment/explain/faultlab sweep lane. The default W4 helper links
# the whole processing/shell stack; that would make completed longtail
# clusters hostage to unrelated in-flight processing edits even though these
# tests exercise only the science-core libraries.
function(sicnu_add_science_contract_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_experiment
    sicnu_experiment_bridge
    sicnu_experiment_capsule
    sicnu_experiment_debugger
    sicnu_experiment_studio
    sicnu_explain
    sicnu_faultlab
  )
  sicnu_link_jsoncpp(${NAME})
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/experiment
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# Core and domain tests
sicnu_add_test(test_crs)

# GOAL 05 WP A (#2809–#2814): self-test of the test-side portability seam
# (tests/support/sicnu_test_portability.h) — pid/env helpers must work on
# every platform the canonical build covers, so the target is unconditional.
sicnu_add_test(test_support_portability TEST_PREFIX "test_support_portability::")

# Lab Sample Data Foundry (D1): light fixture suite — links only Catch2 + the
# foundry (GDAL + jsoncpp transitively), no Qt/QGIS. Fixtures are generated at
# runtime into temp dirs (repo convention: no tracked rasters). The CLI
# subprocess path is pinned via the generator target's file location.
add_executable(test_sample_fixtures test_sample_fixtures.cpp)
target_link_libraries(test_sample_fixtures PRIVATE
  Catch2::Catch2WithMain
  sicnu_sample_foundry
)
target_include_directories(test_sample_fixtures PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_sample_fixtures PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_GENERATE_SAMPLES_BIN="$<TARGET_FILE:sicnu_generate_samples>"
)
# The genex above carries no build dependency; make the subprocess binary
# rebuild whenever the suite is built.
add_dependencies(test_sample_fixtures sicnu_generate_samples)
set_target_properties(test_sample_fixtures PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
# TEST_PREFIX so `ctest -R sample_fixtures` selects the suite: Catch
# discovery names entries after the English TEST_CASE titles. Everything
# else (LSAN suppression, DL_PATHS, tier label, hang-stopgap TIMEOUT) is the
# wrapper's standard injection — the previous raw catch_discover_tests call
# duplicated all of it by hand and silently missed every later addition.
sicnu_discover_tests(test_sample_fixtures
  TEST_PREFIX "sample_fixtures: "
  LABELS FAST
)


# Geospatial I/O Foundation 4.0 (light targets — see sicnu_add_io_test above).
sicnu_add_io_test(test_io_canonical_metadata)

# Track 02 WP A — Qt-free batch diagnosis seam (light geospatial target).
sicnu_add_io_test(test_data_doctor_batch)

# Track 02 WP A — Data Doctor panel (offscreen dialog over RsScanPool seam).
sicnu_add_dialog_test(test_data_doctor_dialog
  # GOAL 02: the dialog now appends batch verdicts to the notification store.
  EXTRA_LIBS sicnu_geospatial Sicnu::notification_core
  TEST_PREFIX "test_data_doctor_dialog::"
)

target_link_libraries(test_data_doctor_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Wave-5 (#2725): exportReport must fail loudly on an unwritable path and
# write real content on a valid one (QFile QString-path behavior).
sicnu_add_dialog_test(test_app_wave5_export_behavior
  EXTRA_LIBS sicnu_geospatial Sicnu::notification_core
  TEST_PREFIX "test_app_wave5_export_behavior::"
)

target_link_libraries(test_app_wave5_export_behavior PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Track 02 WP C — runtime observability panel (offscreen, read-only sections).
sicnu_add_dialog_test(test_runtime_observability_dialog
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/runtime_observability_dialog.cpp
  # GOAL 02: threshold alerts append to the notification store.
  EXTRA_LIBS sicnu_geospatial sicnu_runtime Sicnu::notification_core
  TEST_PREFIX "test_runtime_observability_dialog::"
)
target_compile_definitions(test_runtime_observability_dialog PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# GOAL 02 WP A — notification center panel (offscreen, thin shell over the
# Qt-free store lib; the store itself comes through Sicnu::notification_core).
sicnu_add_dialog_test(test_notification_center_dialog
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/notification_center_dialog.cpp
  EXTRA_LIBS Sicnu::notification_core
  TEST_PREFIX "test_notification_center_dialog::"
)

# Test fixture library (test-build-debt track): the run-history panel cluster
# (dialog + model/delegate/aggregate model) shared by the three run-history
# dialog tests. AUTOMOC ON + per-header mocs, like test_fixture_dialog.
set(TEST_FIXTURE_RUN_HISTORY_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/run_history_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_model.h
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_delegate.h
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_aggregate_model.h
)

qt6_wrap_cpp(TEST_FIXTURE_RUN_HISTORY_MOC_SRCS
  ${TEST_FIXTURE_RUN_HISTORY_MOC_HEADERS}
  TARGET test_fixture_run_history
)

add_library(test_fixture_run_history STATIC
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/run_history_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_delegate.cpp
  ${CMAKE_SOURCE_DIR}/src/app/run_history/run_history_aggregate_model.cpp
  ${TEST_FIXTURE_RUN_HISTORY_MOC_SRCS}
)

set_target_properties(test_fixture_run_history PROPERTIES AUTOMOC ON)
# Compile/link surface mirrors what sicnu_add_dialog_test consumers use for
# these sources (Qt + qgis + the shell-stack libraries the panel touches).
target_link_libraries(test_fixture_run_history PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
  Sicnu::run_history_core
  Sicnu::session_core
)

target_include_directories(test_fixture_run_history PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_run_history PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# GOAL 04 WP B — run history panel (offscreen, thin shell over the Qt-free
# run-history core): newest-first projection, search + the four filters,
# details pane, pin and the outputs link seam.
sicnu_add_dialog_test(test_run_history_dialog
  EXTRA_LIBS test_fixture_run_history
             Sicnu::run_history_core
             Sicnu::session_core
  TEST_PREFIX "test_run_history_dialog::"
)

# GOAL 04 WP C — one-click rerun: typed parameter reconstruction, schema
# drift against the current descriptor, and the resubmission through
# TaskCenter (the original seam) with the rerun landing as its own record.
sicnu_add_dialog_test(test_run_rerun
  EXTRA_LIBS test_fixture_run_history
             Sicnu::run_history_core
             Sicnu::session_core
  TEST_PREFIX "test_run_rerun::"
)

# GOAL 05 WP A — cross-project aggregation: the read-only merge across the
# per-project governance-DB volumes (core seam) plus the panel's "All
# projects" toggle (model swap, unreadable annotation, write lock-out, the
# jump-to-project seam).
sicnu_add_dialog_test(test_run_history_cross_project
  EXTRA_LIBS test_fixture_run_history
             Sicnu::run_history_core
             Sicnu::session_core
  TEST_PREFIX "test_run_history_cross_project::"
)

# GOAL 05 WP B — run-record export & prune: the Qt-free export/prune core,
# the CLI command functions over the real ADR 0211 envelope writer (the
# mirrored CliIO TU is pinned by the drift guard inside), and the Python e2e
# over the fixture binary.
add_executable(test_run_record_export
  test_run_record_export.cpp
  cli_history_export_cli_io.cpp
)
target_link_libraries(test_run_record_export PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::run_history_core
  sicnu_data
  sicnu_processing
  sicnu_sdk
)
sicnu_link_jsoncpp(test_run_record_export)
target_include_directories(test_run_record_export PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_run_record_export PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_run_record_export TEST_PREFIX "test_run_record_export::")

target_link_libraries(test_run_record_export PRIVATE
  test_fixture_cli_history
)

add_executable(cli_history_export_fixture
  cli_history_export_fixture.cpp
  cli_history_export_cli_io.cpp
)
target_link_libraries(cli_history_export_fixture PRIVATE
  Qt6::Core
  Sicnu::run_history_core
  sicnu_data
  sicnu_processing
  sicnu_sdk
)

target_link_libraries(cli_history_export_fixture PRIVATE
  test_fixture_cli_history
)
sicnu_link_jsoncpp(cli_history_export_fixture)
target_include_directories(cli_history_export_fixture PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(cli_history_export_fixture PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(
  NAME cli_history_export_fixture_setup
  COMMAND cli_history_export_fixture seed "${CMAKE_BINARY_DIR}/cli-history-export-fixture.db"
)
set_tests_properties(cli_history_export_fixture_setup PROPERTIES
  FIXTURES_SETUP cli_history_export_fixture
  TIMEOUT 300 LABELS SLOW
)
sicnu_set_test_env(cli_history_export_fixture_setup)
set(_sicnu_py_cli_history_export ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_history_export)
  set(_sicnu_py_cli_history_export python3)
endif()
add_test(
  NAME cli_history_export
  COMMAND ${_sicnu_py_cli_history_export}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_history_export.py
          $<TARGET_FILE:cli_history_export_fixture>
          "${CMAKE_BINARY_DIR}/cli-history-export-fixture.db"
)
set_tests_properties(cli_history_export PROPERTIES
  FIXTURES_REQUIRED cli_history_export_fixture
  TIMEOUT 600 LABELS SLOW
)
sicnu_set_test_env(cli_history_export)
# GOAL 05 WP C — ADR 0213 follow-ups: pipeline-step surface provenance
# (CLI-initiated steps record "cli") and MCP-process run-record persistence
# (the store-path provider wiring in McpServer::start).
sicnu_add_test(test_processing_ocr_p1_surface TEST_PREFIX "test_processing_ocr_p1_surface::")
sicnu_add_test(test_agent_ocr_p1_mcp_persist TEST_PREFIX "test_agent_ocr_p1_mcp_persist::")

# GOAL 04 WP D — copilot session workbench: the conversation list widget
# over a real checkpoint store, and the fork/export store seam.
sicnu_add_test(test_conversation_list TEST_PREFIX "test_conversation_list::")
target_link_libraries(test_conversation_list PRIVATE sicnu_agent)

sicnu_add_test(test_conversation_fork_export TEST_PREFIX "test_conversation_fork_export::")
target_link_libraries(test_conversation_fork_export PRIVATE sicnu_agent)

# Phase-2 WP C — Qt-free metrics export + threshold seam (light runtime target).
sicnu_add_io_test(test_observability_export)
target_link_libraries(test_observability_export PRIVATE sicnu_runtime)

# Track 02 WP E — toolbox sidecar coverage gate (light C++ mirror of the
# scripts/algorithm_meta Python gates).
add_executable(test_algorithm_meta_coverage processing/test_algorithm_meta_coverage.cpp)
target_link_libraries(test_algorithm_meta_coverage PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_compile_definitions(test_algorithm_meta_coverage PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_include_directories(test_algorithm_meta_coverage PRIVATE ${CMAKE_BINARY_DIR})
set_target_properties(test_algorithm_meta_coverage PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
sicnu_discover_tests(test_algorithm_meta_coverage TEST_PREFIX "test_algorithm_meta_coverage::")

# Narrow production-code lane for the catalog data-kind projection; section GC
# keeps unrelated AlgorithmMetaStore I/O helpers out of the binary.
add_executable(test_algorithm_meta_primary_kind
  test_algorithm_meta_primary_kind.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/framework/algorithm_meta_store.cpp
)
target_link_libraries(test_algorithm_meta_primary_kind PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_geospatial
)
sicnu_link_jsoncpp(test_algorithm_meta_primary_kind)
target_include_directories(test_algorithm_meta_primary_kind PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_algorithm_meta_primary_kind PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(UNIX AND NOT APPLE)
  target_compile_options(test_algorithm_meta_primary_kind PRIVATE -ffunction-sections -fdata-sections)
  target_link_options(test_algorithm_meta_primary_kind PRIVATE -Wl,--gc-sections)
endif()
sicnu_discover_tests(test_algorithm_meta_primary_kind TEST_PREFIX "test_algorithm_meta_primary_kind::")

target_link_libraries(test_algorithm_meta_primary_kind PRIVATE
  test_fixture_algorithm_descriptor
)

# Track 02 WP D — STAC COG badge + remote range validation (local HTTP fixture).
sicnu_add_dialog_test(test_stac_cog_validation
  ${CMAKE_SOURCE_DIR}/tests/support/http_range_server.cpp
  EXTRA_LIBS sicnu_geospatial Qt6::Network
  TEST_PREFIX "test_stac_cog_validation::"
)

target_link_libraries(test_stac_cog_validation PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_stac_cog_validation PRIVATE
  test_fixture_dialog_forms
)
# Phase-2 WP D — whole-item / whole-page batch COG validation + JSON export
# (same local-loopback fixture discipline; cog_batch rides the geospatial lib).
sicnu_add_dialog_test(test_stac_cog_batch
  ${CMAKE_SOURCE_DIR}/tests/support/http_range_server.cpp
  EXTRA_LIBS sicnu_geospatial
  TEST_PREFIX "test_stac_cog_batch::"
)

target_link_libraries(test_stac_cog_batch PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_stac_cog_batch PRIVATE
  test_fixture_dialog_forms
)
# RS14-07 Parameter Sensitivity & Uncertainty Studio (light study targets).
sicnu_add_study_test(test_study_spec)
sicnu_add_study_test(test_study_report_export)
sicnu_add_study_test(test_study_sampling)
sicnu_add_study_test(test_study_runner)
# The runner fault oracle arms experiment_store.lineage_commit (sicnu_runtime).
target_link_libraries(test_study_runner PRIVATE sicnu_runtime)
sicnu_add_study_test(test_study_analysis)
sicnu_add_study_test(test_study_spatial)
sicnu_add_study_test(test_study_export)

# Experiment Exploration Studio projections (Catch2 + Sicnu::experiment_studio).
# Qt Core only — no QGIS/GUI so suites stay offline-fast like study tests.
function(sicnu_add_experiment_studio_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::experiment_studio
    Sicnu::study
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_experiment_studio_test(test_experiment_studio_core)

target_link_libraries(test_study_spatial PRIVATE GDAL::GDAL)
# Shipped exemplar specs: loaded through the production reader, so the test
# needs the source tree path (light target — no QGIS).
sicnu_add_study_test(test_study_exemplars)
target_compile_definitions(test_study_exemplars PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# RS14-07 full-stack teaching e2e: the NDVI threshold exemplar runs through the
# REAL spine (ExecutionPlane → TaskCenter → JobEngine → rs:threshold_raster).
# Heavy by design — sicnu_add_test links the qgis/processing/agent chain; build
# it once and run it before final review (see .planning/RS14-07 build notes).
sicnu_add_test(test_study_e2e)
target_link_libraries(test_study_e2e PRIVATE
  Sicnu::study
  Sicnu::study_bridge
  Sicnu::experiment
  Sicnu::experiment_debugger
  Sicnu::experiment_capsule
  Sicnu::dataset
  GDAL::GDAL
)
# Studio live-execution closed loop: fake + real-shaped backend over the
# studio_live bridge, then the real spine E2E (study → spatial → divergence →
# fault sandbox → capsule reload → refs-only export). Heavy for the same
# reason as test_study_e2e.
sicnu_add_test(test_studio_live_e2e)
target_link_libraries(test_studio_live_e2e PRIVATE
  Sicnu::experiment_studio_live
  GDAL::GDAL
  SQLite::SQLite3
)
sicnu_add_io_test(test_io_crs_policy)
sicnu_add_io_test(test_io_raster_contract)
sicnu_add_io_test(test_io_vector_contract)
sicnu_add_io_test(test_io_roundtrip_matrix)
sicnu_add_io_test(test_io_cog)

# ADR 0224 product-contract rulings: geospatial-layer behavior pins
# (EN-16-P3-10 open-phase classification, EN-17-F07 semantic CRS,
# EN-17-F08 descriptor export variant, EN-18-F04 stale-size refusal,
# cn_products band aliases).
sicnu_add_io_test(test_contract_rulings_w1_geo SKIP_RETURN_CODE 77)
target_sources(test_contract_rulings_w1_geo PRIVATE support/http_range_server.cpp)
sicnu_add_io_test(test_io_stac)
sicnu_add_io_test(test_io_multidim)
# #1468: netcdf is an optional DRIVER dependency, but these suites link it
# directly. A bare find_library leaves the NOTFOUND literal in
# target_link_libraries and the io targets fail at LINK time with cryptic
# errors — refuse at configure time with an actionable message instead.
# #1468 follow-up (R12-G/G05): find_library alone is a FALSE SUCCESS — it
# proves the link artefact exists, not that <netcdf.h> resolves. FOUR suites
# below include the header directly (R1-03: the census initially missed
# test_io_roundtrip_matrix, which is exactly the TU that would still fail), so
# probe the pair and refuse at configure time with an actionable message
# instead of failing 4 targets at compile time
# with "netcdf.h: No such file or directory".
find_library(NETCDF_LIBRARY NAMES netcdf)
find_path(NETCDF_INCLUDE_DIR NAMES netcdf.h)
if(NOT NETCDF_LIBRARY OR NOT NETCDF_INCLUDE_DIR)
  message(FATAL_ERROR
    "netcdf is not usable: library='${NETCDF_LIBRARY}' header='${NETCDF_INCLUDE_DIR}', "
    "but test_io_multidim / test_io_roundtrip_matrix / "
    "test_io_subdataset_inventory / test_io_fabric_multidim_11 use it "
    "directly. Install the netcdf development package (libnetcdf-dev, "
    "netcdf, or vcpkg port), or set NETCDF_LIBRARY and NETCDF_INCLUDE_DIR to "
    "a found library and the directory containing netcdf.h, then reconfigure.")
endif()
# On Linux the system libnetcdf carries versioned curl references
# (curl_easy_init@CURL_OPENSSL_4) that the project-pinned unversioned
# libcurl cannot satisfy at static link time. The references are internal
# to netcdf and resolve at runtime through its own DT_NEEDED, so the
# correct fix is to let shared-library symbols resolve lazily instead of
# hardcoding a second libcurl path that would differ across distros.
if(UNIX AND NOT APPLE)
  add_library(sicnu_netcdf_shlib_link INTERFACE)
  target_link_options(sicnu_netcdf_shlib_link INTERFACE
    "LINKER:--unresolved-symbols=ignore-in-shared-libs")
else()
  add_library(sicnu_netcdf_shlib_link INTERFACE)
endif()
target_link_libraries(test_io_multidim PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_io_multidim PRIVATE ${NETCDF_INCLUDE_DIR})
target_link_libraries(test_io_roundtrip_matrix PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_io_roundtrip_matrix PRIVATE ${NETCDF_INCLUDE_DIR})
sicnu_add_io_test(test_io_products)
sicnu_add_io_test(test_io_doctor SKIP_RETURN_CODE 77)
# 8.0: cacheability/reproducibility doctor checks probe remote identities
# over the shared loopback fixture.
target_sources(test_io_doctor PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_doctor PRIVATE ws2_32)
endif()
sicnu_add_io_test(test_io_atomic_failures)
sicnu_add_io_test(test_io_fidelity)
sicnu_add_io_test(test_io_paths)
sicnu_add_io_test(test_io_uri)

# Cross-platform Completion: header-only portability primitives
# (src/platform/portable.h). Lightest possible lane — Catch2 only, no sicnu
# library, no Qt/QGIS/GDAL — so the UTF-8/path/pid contract compiles and
# runs on every platform lane.
add_executable(test_platform_portability test_platform_portability.cpp)
target_link_libraries(test_platform_portability PRIVATE Catch2::Catch2WithMain)
target_include_directories(test_platform_portability PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_platform_portability PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_platform_portability)

# The reporter that names a crash outside a test case (see the top of this
# file) has to keep working on its own: a broken report looks exactly like a
# crash that leaves no trace. Light lane like the one above, Linux only —
# nowhere else is there anything to report.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(test_teardown_crash_report test_teardown_crash_report.cpp)
  target_link_libraries(test_teardown_crash_report PRIVATE Catch2::Catch2WithMain)
  target_include_directories(test_teardown_crash_report PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
  )
  set_target_properties(test_teardown_crash_report PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(test_teardown_crash_report TEST_PREFIX "test_teardown_crash_report::")
endif()

# The exit drain (support/exit_drain.h) is in every Linux test binary as well,
# after the last assertion. Light lane on purpose: with no Task Center library
# in the binary, the case that expects to find none means what it says.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(test_exit_drain test_exit_drain.cpp)
  target_link_libraries(test_exit_drain PRIVATE Catch2::Catch2WithMain)
  target_include_directories(test_exit_drain PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
  )
  set_target_properties(test_exit_drain PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(test_exit_drain TEST_PREFIX "test_exit_drain::")
endif()

# R6: the single sidecar write authority (src/platform/durable_sidecar).
# Light lane like test_platform_portability: Catch2 + sicnu_platform only —
# no Qt/QGIS/GDAL — so the crash-window matrix runs on every platform lane.
add_executable(test_platform_durable_sidecar test_platform_durable_sidecar.cpp)
target_link_libraries(test_platform_durable_sidecar PRIVATE
  Catch2::Catch2WithMain
  Sicnu::Platform
)
target_include_directories(test_platform_durable_sidecar PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_platform_durable_sidecar PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_platform_durable_sidecar)

# Cross-platform R2: static-evidence source contract (reads the repo's own
# sources; same lane as test_platform_portability).
add_executable(test_portability_source_contract test_portability_source_contract.cpp)
target_link_libraries(test_portability_source_contract PRIVATE Catch2::Catch2WithMain)
target_compile_definitions(test_portability_source_contract PRIVATE
  SICNU_TEST_CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_portability_source_contract PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_portability_source_contract)

# Offline classroom deployment (goal D7): the offline gate refuses remote
# requests without any network attempt — typed error + GDAL cloud deny.
sicnu_add_test(test_offline_mode TIMEOUT 300 LABELS SLOW)
sicnu_add_io_test(test_io_product_registry)
sicnu_add_io_test(test_io_probe)
sicnu_add_io_test(test_adversarial_m3)

# Remote range harness (ADR 0139): local HTTP fixture with byte accounting.
# ADR 0146: exit 77 = skipped (matches the ladder's verdict mapping).
sicnu_add_io_test(test_io_remote_range SKIP_RETURN_CODE 77)
target_sources(test_io_remote_range PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_remote_range PRIVATE ws2_32)
endif()

# 7.0 remote source identity & validators (shared HTTP fixture).
# ADR 0146: exit 77 = skipped (matches the ladder's verdict mapping).
sicnu_add_io_test(test_io_remote_validator SKIP_RETURN_CODE 77)
target_sources(test_io_remote_validator PRIVATE support/http_range_server.cpp support/http_stac_server.cpp)
if(WIN32)
  target_link_libraries(test_io_remote_validator PRIVATE ws2_32)
endif()

# 7.0 bounded byte-range cache over remote rasters.
# ADR 0146: exit 77 = skipped (matches the ladder's verdict mapping).
sicnu_add_io_test(test_io_range_cache SKIP_RETURN_CODE 77)
target_sources(test_io_range_cache PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_range_cache PRIVATE ws2_32)

  # #1055 compile-time portability guard: the Windows branch of the disk block
  # store must not fall back to the deprecated POSIX ::getpid() alias (only
  # visible on MSVC when <process.h> arrives transitively). Suppressing UCRT
  # non-STDC names turns any such use into a hard error; the object is built as
  # a dependency of the test target and never linked.
  add_library(sicnu_range_cache_disk_pid_guard OBJECT
    ${CMAKE_SOURCE_DIR}/src/geospatial/remote/range_cache_disk.cpp)
  target_compile_definitions(sicnu_range_cache_disk_pid_guard PRIVATE _CRT_DECLARE_NONSTDC_NAMES=0)
  # The TU includes <json/json.h> and uses it (wiring-gate rule 10): declare
  # the dependency outright — bare `jsoncpp` resolves as the canonical target
  # where it exists and as -ljsoncpp on pkg-config-only hosts (never guarded:
  # foundation-test-build-debt-202612 D-037). WIN32-only block: the link is
  # not-executed on the Linux dev host (wiring-gate rule 10 verifies the text).
  target_link_libraries(sicnu_range_cache_disk_pid_guard PRIVATE Sicnu::Geospatial jsoncpp)
  add_dependencies(test_io_range_cache sicnu_range_cache_disk_pid_guard)
endif()

# 7.0 STAC API client (loopback JSON fixture).
sicnu_add_io_test(test_io_stac_client SKIP_RETURN_CODE 77)
target_sources(test_io_stac_client PRIVATE support/http_stac_server.cpp support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_stac_client PRIVATE ws2_32)
endif()

# 8.0 identity primitives: SHA-256 vectors, ISO-8601 normalization and
# fail-closed remote identity tokens (shared HTTP fixture).
sicnu_add_io_test(test_io_identity SKIP_RETURN_CODE 77)
target_sources(test_io_identity PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_identity PRIVATE ws2_32)
endif()

# 7.0 modern vector interop audit (field types / null / collections / CRS /
# streaming / driver-gated GeoParquet).
sicnu_add_io_test(test_io_vector_interop)

# 7.0 generalized grid classification & placement (rotated/flipped/GCP/RPC).
sicnu_add_io_test(test_io_grid_descriptor)

# 11.0 geospatial I/O interchange: boundary path guards, finalize manifest
# (provenance digest sidecar), dataset staging ledger (attach/sweep).
sicnu_add_io_test(test_io_param_guard)
sicnu_add_io_test(test_io_finalize_manifest)
sicnu_add_io_test(test_io_stage_ledger)
# 11.0 explicit COG production options (blocksize/overviews/determinism).
sicnu_add_io_test(test_io_cog_options)
# 11.0 capability-gated vector interchange, subdataset inventory, metadata
# write-back (validated, read-back verified, manifest continuity).
sicnu_add_io_test(test_io_vector_interchange)
sicnu_add_io_test(test_io_subdataset_inventory)
target_link_libraries(test_io_subdataset_inventory PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_io_subdataset_inventory PRIVATE ${NETCDF_INCLUDE_DIR})
# R32-T03 data/remote-IO reliability regressions (#2117/#2118/#2119/#2120/
# #2121): loopback HTTP/S3 fixtures + netCDF-authored remote containers.
sicnu_add_io_test(test_r32_t03_data_io)
target_link_libraries(test_r32_t03_data_io PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_r32_t03_data_io PRIVATE ${NETCDF_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(test_r32_t03_data_io PRIVATE support/http_range_server.cpp support/http_stac_server.cpp)
if(WIN32)
  target_link_libraries(test_r32_t03_data_io PRIVATE ws2_32)
endif()
sicnu_add_io_test(test_io_metadata_patch)
# 11.0 GDAL version/capability matrix: feature detection, corrupt/truncated
# negatives, huge logical datasets within bounded memory.
sicnu_add_io_test(test_io_gdal_matrix)

# io:* operator family suite — rides the operator chain (Qt + sicnu_operators).
sicnu_add_io_test(test_io_operators)
target_sources(test_io_operators PRIVATE support/http_range_server.cpp)
sicnu_add_io_test(test_io_catalog_query)
sicnu_add_io_test(test_io_hints)
sicnu_add_io_test(test_io_scale9)
target_link_libraries(test_io_operators PRIVATE Qt6::Core sicnu_operators)
sicnu_link_jsoncpp(test_io_operators)

# fabric-10: data fabric / data cube suites. The object-store suite runs a
# REAL /vsis3/ open against a loopback S3-shaped endpoint (header-only
# fixture); both suites need the tests/ include for shared fixtures.
sicnu_add_io_test(test_io_fabric_object_store)
target_include_directories(test_io_fabric_object_store PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
  target_link_libraries(test_io_fabric_object_store PRIVATE ws2_32)
endif()
# fabric-11 (cloud-data-fabric-11): canonical object identity + VSI-object
# range cache + offline mirror replay. Same loopback-S3 fixture shape.
sicnu_add_io_test(test_io_fabric_identity_11)
target_include_directories(test_io_fabric_identity_11 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
  target_link_libraries(test_io_fabric_identity_11 PRIVATE ws2_32)
endif()
sicnu_add_io_test(test_io_fabric_replay_11)
target_include_directories(test_io_fabric_replay_11 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
  target_link_libraries(test_io_fabric_replay_11 PRIVATE ws2_32)
endif()
# 11.0 multidim planning/execution (netCDF-authored oracle, driver-gated).
sicnu_add_io_test(test_io_fabric_multidim_11)
target_include_directories(test_io_fabric_multidim_11 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_io_fabric_multidim_11 PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_io_fabric_multidim_11 PRIVATE ${NETCDF_INCLUDE_DIR})
# 11.0 access-pattern-driven prefetch (WP F).
sicnu_add_io_test(test_io_fabric_locality_11)
target_include_directories(test_io_fabric_locality_11 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(test_io_fabric_locality_11 PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_fabric_locality_11 PRIVATE ws2_32)
endif()
sicnu_add_io_test(test_io_fabric_catalog)
target_include_directories(test_io_fabric_catalog PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(test_io_fabric_catalog PRIVATE support/http_stac_server.cpp support/http_range_server.cpp)
if(WIN32)
  # 11.0: the loopback fixtures need winsock explicitly (the targets relied
  # on a transitive ws2_32 in the tracks that built them before).
  target_link_libraries(test_io_fabric_catalog PRIVATE ws2_32)
endif()
add_custom_target(test_fabric_catalog DEPENDS test_io_fabric_catalog)

# Issue sweep 2026-12-07: geospatial fabric honesty cases (cluster W1-18) —
# catalog paging/walk bounds, intent shape refusals, chunk-plan degenerate
# grids, cross-CRS negotiation, window byte accounting, mirror manifest and
# geotransform correctness.
sicnu_add_io_test(test_geospatial_swarm_w1_18)

# Issue sweep 2026-12-07: geospatial io/metadata/products honesty cases
# (cluster W1-19). The multidim cases author netCDF fixtures directly, so the
# target links libnetcdf like test_io_multidim.
sicnu_add_io_test(test_geospatial_swarm_w1_19)
target_link_libraries(test_geospatial_swarm_w1_19 PRIVATE ${NETCDF_LIBRARY} sicnu_netcdf_shlib_link)
target_include_directories(test_geospatial_swarm_w1_19 PRIVATE ${NETCDF_INCLUDE_DIR})

# Issue sweep 2026-12-07: remote/HTTP + STAC + atomic-fs + help honesty cases
# (cluster W1-20). The redirect/egress fixtures use the loopback STAC server.
sicnu_add_io_test(test_mixed_swarm_w1_20)
target_include_directories(test_mixed_swarm_w1_20 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(test_mixed_swarm_w1_20 PRIVATE support/http_stac_server.cpp support/http_range_server.cpp)
target_link_libraries(test_mixed_swarm_w1_20 PRIVATE Sicnu::help Qt6::Core)
if(WIN32)
  target_link_libraries(test_mixed_swarm_w1_20 PRIVATE ws2_32)
endif()

# Issue sweep 2026-12-07: rs operator honesty cases (cluster W1-22). The OBIA
# cases go through the real registry, so the target mirrors the #663
# rs:obia_operators registration when OpenCV/app_obia are available.
add_executable(test_mixed_swarm_w1_22 test_mixed_swarm_w1_22.cpp)
target_include_directories(test_mixed_swarm_w1_22 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_mixed_swarm_w1_22 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
if(SICNU_HAS_OPENCV AND TARGET qgis_app_obia)
  target_compile_definitions(test_mixed_swarm_w1_22 PRIVATE SICNU_HAS_OPENCV=1)
  target_link_libraries(test_mixed_swarm_w1_22 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    qgis_app_obia
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    GDAL::GDAL
    ${OpenCV_LIBRARIES}
  )
  target_include_directories(test_mixed_swarm_w1_22 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
  )
else()
  target_link_libraries(test_mixed_swarm_w1_22 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_operators
    sicnu_processing
  )
endif()
sicnu_discover_tests(test_mixed_swarm_w1_22)

# Issue sweep 2026-12-07: SAR/registration/recode operator honesty cases
# (cluster W1-23). Registry/run seam only — the light operator lane.
add_executable(test_operators_swarm_w1_23 test_operators_swarm_w1_23.cpp)
target_link_libraries(test_operators_swarm_w1_23 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  sicnu_processing
)
target_include_directories(test_operators_swarm_w1_23 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_operators_swarm_w1_23 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_operators_swarm_w1_23)

# Issue sweep 2026-12-07: spectral/temporal operator honesty cases
# (cluster W1-24). Registry/run seam only — the light operator lane.
add_executable(test_operators_swarm_w1_24 test_operators_swarm_w1_24.cpp)
target_link_libraries(test_operators_swarm_w1_24 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  sicnu_processing
)
target_include_directories(test_operators_swarm_w1_24 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_operators_swarm_w1_24 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_operators_swarm_w1_24)

# Issue sweep 2026-12-07: runtime-plane honesty cases (cluster W1-26).
# OpenCV-gated like test_r25_b_inference_plan: the runtime headers pull cv.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
  add_executable(test_operators_swarm_w1_26 test_operators_swarm_w1_26.cpp)
  target_link_libraries(test_operators_swarm_w1_26 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
  )
  sicnu_link_jsoncpp(test_operators_swarm_w1_26)
  target_include_directories(test_operators_swarm_w1_26 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_operators_swarm_w1_26)
endif()

# Issue sweep 2026-12-07: runtime/planner honesty cases (cluster W1-27).
# OpenCV-gated like W1-26; also links the planner for the alignment-chain and
# intent-ranking cases.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
  add_executable(test_mixed_swarm_w1_27 test_mixed_swarm_w1_27.cpp)
  target_link_libraries(test_mixed_swarm_w1_27 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    sicnu_planner
    ${OpenCV_LIBS}
  )
  sicnu_link_jsoncpp(test_mixed_swarm_w1_27)
  target_include_directories(test_mixed_swarm_w1_27 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_mixed_swarm_w1_27)
endif()

# Issue sweep 2026-12-07: plugin registration/UI/IPC + preflight mirror honesty
# cases (cluster W1-28).
sicnu_add_test(test_mixed_swarm_w1_28)
target_link_libraries(test_mixed_swarm_w1_28 PRIVATE
  sicnu_plugins_framework
  sicnu_preflight
  Qt6::Test
)

# Issue sweep 2026-12-07: processing-algorithm honesty cases (cluster W1-30).
add_executable(test_processing_swarm_w1_30 test_processing_swarm_w1_30.cpp)
target_link_libraries(test_processing_swarm_w1_30 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_processing_swarm_w1_30 PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_swarm_w1_30)

# Issue sweep 2026-12-07: temporal/terrain/TPS honesty cases (cluster W1-31).
sicnu_add_test(test_processing_swarm_w1_31)
sicnu_link_jsoncpp(test_processing_swarm_w1_31)

# Issue sweep 2026-12-07: processing-framework honesty cases (cluster W1-33).
sicnu_add_test(test_processing_swarm_w1_33)
sicnu_link_jsoncpp(test_processing_swarm_w1_33)

# Issue sweep 2026-12-07: provider-wrapper argument honesty (cluster W1-35).
sicnu_add_test(test_processing_swarm_w1_35)
target_link_libraries(test_processing_swarm_w1_35 PRIVATE GDAL::GDAL)

# Issue sweep 2026-12-07: SDK/teaching honesty cases (cluster W1-38).
sicnu_add_sdk_test(test_mixed_swarm_w1_38)
target_link_libraries(test_mixed_swarm_w1_38 PRIVATE sicnu_teaching_admin)
sicnu_link_jsoncpp(test_mixed_swarm_w1_38)

# Issue sweep 2026-12-07: verify-adapter/workflow honesty cases (cluster W1-39).
sicnu_add_test(test_mixed_swarm_w1_39)
target_link_libraries(test_mixed_swarm_w1_39 PRIVATE
  sicnu_workflow
  sicnu_verify_adapters_gdal
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_mixed_swarm_w1_39)

# Issue sweep 2026-12-07: overlap_scan.py typed-failure case (cluster W1-40).
sicnu_add_test(test_scripts_swarm_w1_40)

# Issue sweep 2026-12-07: bundle symlink-walk containment case (cluster W1-41).
sicnu_add_test(test_scripts_swarm_w1_41)

# Issue sweep 2026-12-07: cross-cluster pins for W1-42 (Haralick TEXTURE
# forwarding + morphology alias guards; the cited sources are not owned here).
sicnu_add_test(test_processing_swarm_w1_42)

# Issue sweep 2026-12-07: vendored QGIS core P2 cases (cluster W2-01).
sicnu_add_test(test_core_swarm_w2_01)

# Issue sweep 2026-12-07: vendored QGIS core P2 cases (cluster W2-02).
sicnu_add_test(test_core_swarm_w2_02)

# Issue sweep 2026-12-07: vendored QGIS core P2 cases (cluster W2-03).
sicnu_add_test(test_core_swarm_w2_03)

# Issue sweep 2026-12-07: vendored QGIS core P2 cases (cluster W2-04).
sicnu_add_test(test_core_swarm_w2_04)

# Issue sweep 2026-12-07: vendored QGIS core geometry P2 cases (cluster W2-05).
sicnu_add_test(test_core_swarm_w2_05)

# Issue sweep 2026-12-07: vendored QGIS core geometry/layertree cases (W2-06).
sicnu_add_test(test_core_swarm_w2_06)

# Issue sweep 2026-12-07: vendored QGIS core layout/maprenderer cases (W2-07).
sicnu_add_test(test_core_swarm_w2_07)

# Issue sweep 2026-12-07: vendored QGIS core mesh/network cases (cluster W2-08).
sicnu_add_test(test_core_swarm_w2_08)

# Issue sweep 2026-12-07: vendored QGIS core pal/pointcloud/processing (W2-09).
sicnu_add_test(test_core_swarm_w2_09)

# Issue sweep 2026-12-07: vendored QGIS core PROJ cases (cluster W2-10).
sicnu_add_test(test_core_swarm_w2_10)

# Issue sweep 2026-12-07: vendored QGIS core provider cases (cluster W2-11).
sicnu_add_test(test_core_swarm_w2_11)

# Issue sweep 2026-12-07: vendored QGIS core raster/settings cases (W2-12).
sicnu_add_test(test_core_swarm_w2_12)

# Issue sweep 2026-12-07: vendored QGIS core symbology cases (cluster W2-13).
sicnu_add_test(test_core_swarm_w2_13)

# Issue sweep 2026-12-07: vendored QGIS core text/tiledscene/vector (W2-14).
sicnu_add_test(test_core_swarm_w2_14)

# Issue sweep 2026-12-07: vendored QGIS core vector tile (W2-15).
sicnu_add_test(test_core_swarm_w2_15)

# Issue sweep 2026-12-07: vendored QGIS gui widgets/dialogs (W2-16).
sicnu_add_test(test_gui_swarm_w2_16)

# Issue sweep 2026-12-07: vendored QGIS gui canvas/dialogs/tabs (W2-17).
sicnu_add_test(test_gui_swarm_w2_17)

# Issue sweep 2026-12-07: vendored QGIS gui editor widgets/labeling (W2-18).
sicnu_add_test(test_gui_swarm_w2_18)

# Issue sweep 2026-12-07: vendored QGIS gui layout/map tools/mesh (W2-19).
sicnu_add_test(test_gui_swarm_w2_19)

# Issue sweep 2026-12-07: vendored QGIS gui processing (W2-20).
sicnu_add_test(test_gui_swarm_w2_20)

# Issue sweep 2026-12-07: vendored QGIS gui raster/sensor/settings/stac (W2-21).
sicnu_add_test(test_gui_swarm_w2_21)

# Issue sweep 2026-12-07: vendored QGIS gui symbology/table editor (W2-22).
sicnu_add_test(test_gui_swarm_w2_22)

# Issue sweep 2026-12-07: vendored QGIS gui vector layer properties (W2-23).
sicnu_add_test(test_gui_swarm_w2_23)

# R35-T03: catalog query admission, instrument parity, bounded JSON reads and
# directory walks, checked tile math, single-open reader metadata.
sicnu_add_io_test(test_r35_t03_data_io_catalog)
sicnu_add_io_test(test_io_fabric_cube)
target_include_directories(test_io_fabric_cube PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
sicnu_add_io_test(test_io_fabric_plan)
target_include_directories(test_io_fabric_plan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(test_io_fabric_plan PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_io_fabric_plan PRIVATE ws2_32)
endif()
# R33-T03: bounded prefetch stepping / honest accounting regressions.
sicnu_add_io_test(test_r33_t03_prefetch)
# The operator suite rides the operator chain (Qt + sicnu_operators), same
# shape as test_io_operators.
sicnu_add_io_test(test_io_fabric_scale)
target_include_directories(test_io_fabric_scale PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# 12.0 — offline mirror maintenance (verify/repair/prune) over plain local
# fixtures (no network, no Qt).
sicnu_add_io_test(test_io_mirror_maintenance)
target_include_directories(test_io_mirror_maintenance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# 12.0 — out-of-core microbench: real loopback HTTP, bytes/requests/peak
# asserted as correctness gates (latencies reported, never asserted).
sicnu_add_io_test(test_io_microbench)
target_sources(test_io_microbench PRIVATE support/http_range_server.cpp)
target_include_directories(test_io_microbench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
  target_link_libraries(test_io_microbench PRIVATE ws2_32)
endif()
sicnu_add_io_test(test_io_fabric_operators)
target_include_directories(test_io_fabric_operators PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_io_fabric_operators PRIVATE Qt6::Core sicnu_operators)
sicnu_link_jsoncpp(test_io_fabric_operators)

# Geospatial I/O benchmark harness (Phase 15): run manually —
#   benchmark_io --out benchmarks/io-foundation-4.json
add_executable(benchmark_io benchmark_io.cpp)
target_link_libraries(benchmark_io PRIVATE Sicnu::Geospatial)
target_include_directories(benchmark_io PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR})
target_compile_definitions(benchmark_io PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(benchmark_io PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  QT_QML_MODULE_NO_IMPORT_SCAN TRUE
)

sicnu_add_test(test_geometry)
sicnu_add_test(test_layers)
sicnu_add_test(test_algorithm_engine)
sicnu_add_test(test_task_center)
sicnu_add_test(test_workflow_dispatch_placeholders RUN_SERIAL TRUE)
sicnu_add_test(test_atomic_algorithm_adapter)
sicnu_add_test(test_atomic_algorithm_registry)
sicnu_add_test(test_descriptor_outputs)
add_executable(test_schema_validator
  test_schema_validator.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/framework/schema_validator.cpp
)
target_link_libraries(test_schema_validator PRIVATE Catch2::Catch2WithMain)
sicnu_link_jsoncpp(test_schema_validator)
target_include_directories(test_schema_validator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_schema_validator TEST_PREFIX "test_schema_validator::")

target_link_libraries(test_schema_validator PRIVATE
  test_fixture_algorithm_descriptor
)
sicnu_add_test(test_preflight TEST_PREFIX "test_preflight::")
sicnu_add_test(test_agent_golden_workflow)
sicnu_add_test(test_atomic_registry_contract)
sicnu_add_test(test_catalog_size)
sicnu_add_test(test_provider_algorithm_adapter)
sicnu_add_test(test_agent_workflow_executor)
sicnu_add_test(test_codeeditor_stubs)
sicnu_add_test(test_vector_overlay_crs_transform)

add_executable(test_interaction_tools test_interaction_tools.cpp)
target_link_libraries(test_interaction_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_interaction_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_interaction_tools)

target_link_libraries(test_interaction_tools PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_raster_display_tools test_raster_display_tools.cpp)
target_link_libraries(test_raster_display_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_raster_display_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_display_tools)

target_link_libraries(test_raster_display_tools PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ToolCallDispatcher (ADR 0021) — headless; fake sink/watcher, real registry.
# Deliberately avoids the full sicnu_add_test link set: the dispatcher module
# is GUI-free (QtCore + jsoncpp only).
add_executable(test_tool_call_dispatcher test_tool_call_dispatcher.cpp)
target_link_libraries(test_tool_call_dispatcher PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
  sicnu_task_center
  sicnu_workflow_runtime
  sicnu_operators
)
sicnu_link_jsoncpp(test_tool_call_dispatcher)
target_include_directories(test_tool_call_dispatcher PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_tool_call_dispatcher)

# GOAL 04 (run history center): sicnu.run-record/1 model — schema round trip
# with millisecond-precision epoch-ms timestamps (double/qint64), malformed
# input rejection, surface vocabulary + source-tag mapping, sanitization,
# log-tail bounding, committed-output counting. Qt-free; links only the
# run-history core.
add_executable(test_run_record test_run_record.cpp)
target_link_libraries(test_run_record PRIVATE
  Catch2::Catch2WithMain
  Sicnu::run_history_core
)
sicnu_link_jsoncpp(test_run_record)
target_include_directories(test_run_record PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_run_record TEST_PREFIX "test_run_record::")

# GOAL 04 WP-A store + terminal hook: newest-first listing with the four
# filters, execution-id dedup, pin/unpin across reopen, the 10,000-row
# rolling cap (oldest unpinned first), volatile memory fallback + warning
# sink, four-surface terminal records (gui/cli/mcp/pi), dispatcher surface
# notes, and a real TaskCenter integration case. QtCore-only otherwise.
add_executable(test_run_record_store test_run_record_store.cpp)
target_link_libraries(test_run_record_store PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::run_history_core
  sicnu_processing
  sicnu_task_center
  sicnu_workflow_runtime
  sicnu_operators
)
sicnu_link_jsoncpp(test_run_record_store)
target_include_directories(test_run_record_store PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_run_record_store TEST_PREFIX "test_run_record_store::")

# Unified Execution Plane — the real spine (plane → TaskCenter → JobEngine →
# registry adapter) with behavioral stub algorithms; covers the #559 deadlock
# regression, exactly-once completion, cancel/timeout lifecycles, resource
# admission and transactional output commit. Needs sicnu_data for the
# DataManager/OutputCommitter path; QtCore-only otherwise.
add_executable(test_execution_plane test_execution_plane.cpp)
target_link_libraries(test_execution_plane PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  Sicnu::data
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_execution_plane)
target_include_directories(test_execution_plane PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_execution_plane)

# Performance & Benchmark test for Image Fusion (headless benchmark target)
add_executable(test_perf_fusion test_perf_fusion.cpp)
target_link_libraries(test_perf_fusion PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  Sicnu::data
)
target_include_directories(test_perf_fusion PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_perf_fusion)


# WorkspaceSnapshot capture needs ActiveViewHost translation unit + display types.
qt_add_executable(test_workspace_snapshot
  test_workspace_snapshot.cpp
)
target_link_libraries(test_workspace_snapshot PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  Sicnu::qgis_display
)
target_include_directories(test_workspace_snapshot PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workspace_snapshot)

target_link_libraries(test_workspace_snapshot PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Workspace Understanding 3.0 — stable entity ids + WorkspaceState contract.
qt_add_executable(test_workspace_state
  test_workspace_state.cpp
)
target_link_libraries(test_workspace_state PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_data
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_workspace_state PRIVATE jsoncpp)
endif()
target_include_directories(test_workspace_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workspace_state)

# Spatial Scientist 3.0 tool-level tests (capability/workflow/symbology/commands).
qt_add_executable(test_agent_tools_3
  test_agent_tools_3.cpp
)
target_link_libraries(test_agent_tools_3 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_agent_tools_3 PRIVATE jsoncpp)
endif()
target_include_directories(test_agent_tools_3 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_agent_tools_3)

# MapSpec + cartography libraries (compiler roundtrip, registries, charts,
# preflight/repair loop).
qt_add_executable(test_mapspec
  test_mapspec.cpp
  test_cartography_tokens.cpp
  test_cartography_library.cpp
  test_cartography_quality.cpp
  test_cartography_templates.cpp
  test_cartography_visual.cpp
  test_platform5.cpp
  test_platform6.cpp
  test_platform6_knowledge.cpp
  test_knowledge_drift.cpp
  test_platform7.cpp
  test_platform8.cpp
  test_platform9.cpp
  test_cartography_operators_10.cpp
)
target_compile_definitions(test_mapspec PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_mapspec PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_mapspec PRIVATE jsoncpp)
endif()
target_include_directories(test_mapspec PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mapspec)

# Cartography Production 11.0: export manifest contract, produce chain,
# atlas delivery, series planning, template governance. Standalone target so
# the 11.0 surface evolves without touching the platform aggregate suites.
qt_add_executable(test_cartography_production_11
  test_cartography_production_11.cpp
)
target_compile_definitions(test_cartography_production_11 PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_cartography_production_11 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_cartography_production_11 PRIVATE jsoncpp)
endif()
target_include_directories(test_cartography_production_11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
# X-TE-01-F03: custom-main targets link Catch2::Catch2 rather than
# Catch2WithMain, so the exit-drain/crash-report objects riding the
# WithMain interface never entered this binary — the static Task Center
# used to shut its JobEngine down inside static destruction, after
# exitQgis() and ~QgsApplication, with no drain in the process at all.
if(TARGET sicnu_test_crash_report)
  target_sources(test_cartography_production_11 PRIVATE
    $<TARGET_OBJECTS:sicnu_test_crash_report>)
  add_dependencies(test_cartography_production_11 sicnu_test_crash_report)
endif()
sicnu_discover_tests(test_cartography_production_11)

# D3 lab content expansion track: lab-chain integrity tests (pipeline JSON ->
# operator registry resolution, LabSpec artifact consistency, lab11 MapSpec
# validate + compliance preflight + offscreen compile). Standalone target so
# it stays green regardless of the visual-cartography aggregate's state.
qt_add_executable(test_lab_chains
  test_lab_chains.cpp
)
target_compile_definitions(test_lab_chains PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_lab_chains PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  qgis_core
  sicnu_agent
  # r4-teaching-lab: the suite references
  # sicnu::agent_loop::VerificationReport::aggregate, which libsicnu_agent.so
  # does not carry on this base (its missing agent_loop dependency is the
  # #1335 P0-3 root cause) — link agent_loop directly so the 34 cases can
  # run at all. Redundant (harmless) once #1335 lands.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_operators
)
if(TARGET jsoncpp)
  target_link_libraries(test_lab_chains PRIVATE jsoncpp)
endif()
target_include_directories(test_lab_chains PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_lab_chains)

# #35 — UI callers must not bypass Task Center; task views are projections.
add_executable(test_ui_task_center_contract
  test_ui_task_center_contract.cpp
  # AsyncAlgorithmRunner's implementation is compiled directly into the test
  # (a deprecated legacy type not built into any library). async_runner_base.cpp is
  # the out-of-line TU that forces the base class's moc (signals) into the link.
)
target_link_libraries(test_ui_task_center_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  qgis_core
  sicnu_jobs
  sicnu_task_center
)
target_include_directories(test_ui_task_center_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_ui_task_center_contract PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_ui_task_center_contract)

target_link_libraries(test_ui_task_center_contract PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_ui_task_center_contract PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_async_algorithm_runner
  test_async_algorithm_runner.cpp
)
target_link_libraries(test_async_algorithm_runner PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  Qt6::Test
  qgis_core
  sicnu_jobs
  sicnu_task_center
)
target_include_directories(test_async_algorithm_runner PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_async_algorithm_runner)

target_link_libraries(test_async_algorithm_runner PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_async_algorithm_runner PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_theme_selector_parity
  test_theme_selector_parity.cpp
)

# GOAL 02 (notification center / support bundle): sicnu.notification/1 store
# semantics — merge window, acknowledge/clear, rolling cap, reopen
# persistence, memory-only fallback. Qt-free; links the shared core lib.
add_executable(test_notification_store
  test_notification_store.cpp
)
target_link_libraries(test_notification_store PRIVATE
  Catch2::Catch2WithMain
  Sicnu::notification_core
)
target_include_directories(test_notification_store PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_notification_store TEST_PREFIX "test_notification_store::")

# GOAL 02 (session-resilience track WP-A): Qt-free autosave sidecar core —
# sicnu.autosave/1 marker contract, torn-copy refusal, corrupted-sidecar
# retention, atomic publish, clean clearing.
add_executable(test_autosave_store
  test_autosave_store.cpp
)
target_link_libraries(test_autosave_store PRIVATE
  Catch2::Catch2WithMain
  Sicnu::session_core
)
target_include_directories(test_autosave_store PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_autosave_store TEST_PREFIX "test_autosave_store::")

# GOAL 02 (session-resilience track WP-B): crash record core — marker
# lifecycle, startup triage, bounded live payload, torn-record tolerance.
add_executable(test_crash_record
  test_crash_record.cpp
)
target_link_libraries(test_crash_record PRIVATE
  Catch2::Catch2WithMain
  Sicnu::session_core
)
target_include_directories(test_crash_record PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_crash_record TEST_PREFIX "test_crash_record::")

# GOAL 02 (session-resilience track WP-B): one-shot safe-mode state —
# request marker lifecycle, backend-override preservation, corrupted
# markers degrade to invalid, engagement channels.
add_executable(test_safe_mode
  test_safe_mode.cpp
)
target_link_libraries(test_safe_mode PRIVATE
  Catch2::Catch2WithMain
  Sicnu::session_core
)
target_include_directories(test_safe_mode PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_safe_mode TEST_PREFIX "test_safe_mode::")

# GOAL 02 (session-resilience track WP-B): the recovery dialog's three
# choices against real sidecar/crash state — links the real shell library
# (the dialog lives there) plus the session core.
add_executable(test_recovery_dialog
  test_recovery_dialog.cpp
)
target_link_libraries(test_recovery_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  Sicnu::session_core
)
target_include_directories(test_recovery_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_recovery_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_recovery_dialog TEST_PREFIX "test_recovery_dialog::")

# GOAL 02 (session-resilience track WP-C): Qt-free recent-projects store —
# dedupe, rolling cap, pin protection, read-time missing marking.
add_executable(test_recent_projects
  test_recent_projects.cpp
)
target_link_libraries(test_recent_projects PRIVATE
  Catch2::Catch2WithMain
  Sicnu::session_core
)
target_include_directories(test_recent_projects PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_recent_projects TEST_PREFIX "test_recent_projects::")

# GOAL 02 (session-resilience track WP-C): the start page dialog — four
# entries, recent list projection with missing marks and pinned-first order.
add_executable(test_start_page_dialog
  test_start_page_dialog.cpp
)
target_link_libraries(test_start_page_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  Sicnu::session_core
)
target_include_directories(test_start_page_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_start_page_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_start_page_dialog TEST_PREFIX "test_start_page_dialog::")

# GOAL 02 (session-resilience track WP-D): the shortcut editor — modify +
# persist round trip, conflict detection, restore defaults, injection-safe
# persisted state.
add_executable(test_shortcut_editor
  test_shortcut_editor.cpp
)
target_link_libraries(test_shortcut_editor PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  Sicnu::session_core
)
target_include_directories(test_shortcut_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_shortcut_editor PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_shortcut_editor TEST_PREFIX "test_shortcut_editor::")

# GOAL 02 (review F-01/F-02 fixes): the WINDOW-level wiring the Qt-free cores
# cannot prove — safe-mode plugin skip (shell observable) and the autosave
# write path (identity + dirty preserved, real save clears). Links the real
# shell like the full-shell lifecycle suite.
# ADR 0224 product-contract rulings: app-layer behavior pins (UI3-02-F06
# clipboard skip-and-tell, UI3-02-F13 autosave backoff machine).
add_executable(test_contract_rulings_w1_app
  test_contract_rulings_w1_app.cpp
)
target_link_libraries(test_contract_rulings_w1_app PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
)
target_include_directories(test_contract_rulings_w1_app PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_contract_rulings_w1_app PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_contract_rulings_w1_app PROPERTIES AUTOMOC ON)
set_target_properties(test_contract_rulings_w1_app PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_contract_rulings_w1_app TEST_PREFIX test_contract_rulings_w1_app::)

add_executable(test_session_window_wiring
  test_session_window_wiring.cpp
)
target_link_libraries(test_session_window_wiring PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  exprs_sdk
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  Sicnu::session_core
)
target_include_directories(test_session_window_wiring PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_session_window_wiring PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_session_window_wiring TEST_PREFIX "test_session_window_wiring::")

# GOAL 03 (autosave-background-write-202701, ADR 0226): the autosave write
# must not occupy the UI thread — staging on the GUI thread, atomic publish
# on the AutosaveWriter worker, plus measurement, equivalence, merge,
# failure and close-flush gates.
add_executable(test_autosave_background
  test_autosave_background.cpp
)
target_link_libraries(test_autosave_background PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  exprs_sdk
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  Sicnu::session_core
)
target_include_directories(test_autosave_background PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_autosave_background PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_autosave_background TEST_PREFIX "test_autosave_background::")

# GOAL 02 WP-B — support-bundle assembly + redaction contract (canary keys
# must die before any byte reaches the staging directory).
add_executable(test_diagnostics_bundle_redaction
  test_diagnostics_bundle_redaction.cpp
)
target_link_libraries(test_diagnostics_bundle_redaction PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::notification_core
  ZLIB::ZLIB
)
target_include_directories(test_diagnostics_bundle_redaction PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_diagnostics_bundle_redaction TEST_PREFIX "test_diagnostics_bundle_redaction::")

# GOAL 02 WP-C — spatial:notifications read-only tool surface (the tool TU
# ships inside sicnu_agent; the test drives the public execute() seam).
add_executable(test_spatial_notifications_tool
  test_spatial_notifications_tool.cpp
)
target_link_libraries(test_spatial_notifications_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  Sicnu::notification_core
)
target_include_directories(test_spatial_notifications_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spatial_notifications_tool TEST_PREFIX "test_spatial_notifications_tool::")

# Test fixture library (test-build-debt track): the outputs-framework sources
# (catalog / export / retention + the MCP resources surface they back) that
# eleven lane binaries each compiled for themselves. AUTOMOC OFF (no Q_OBJECT
# in these TUs); the compile surface mirrors the narrow lanes: Sicnu::Geospatial
# for output_export's conversion kernels, Qt6::Core for the QString the MCP
# resources header chain includes, jsoncpp for the catalog crypto, and the
# src/ + src/processing include roots.
add_library(test_fixture_outputs_framework STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/framework/output_catalog.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/framework/output_export.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/framework/output_retention.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_resources.cpp
)

set_target_properties(test_fixture_outputs_framework PROPERTIES AUTOMOC OFF)
# mcp_resources.cpp reaches execution_id.h, which includes <QString>: Qt Core
# headers belong to the compile surface (no Qt code is linked, AUTOMOC stays OFF).
target_link_libraries(test_fixture_outputs_framework PRIVATE
  Sicnu::Geospatial
  Qt6::Core
)

sicnu_link_jsoncpp(test_fixture_outputs_framework)
target_include_directories(test_fixture_outputs_framework PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
)

target_compile_definitions(test_fixture_outputs_framework PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Test fixture library (test-build-debt track): the platform digest + vault
# crypto pair shared by the encryption-track lanes. Kept separate from
# test_fixture_outputs_framework so the Catch2+jsoncpp-only lanes do not
# inherit a Sicnu::Geospatial link edge through $<LINK_ONLY> transit.
add_library(test_fixture_digest_crypto STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/framework/output_crypto.cpp
)

set_target_properties(test_fixture_digest_crypto PROPERTIES AUTOMOC OFF)
# digest rides the shared sicnu_digest authority (single compiled copy)
# instead of a fixture-private compiled-in copy.
target_link_libraries(test_fixture_digest_crypto PUBLIC sicnu_digest)
sicnu_link_jsoncpp(test_fixture_digest_crypto)
target_include_directories(test_fixture_digest_crypto PUBLIC
  ${CMAKE_SOURCE_DIR}/src
)

target_compile_definitions(test_fixture_digest_crypto PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Outputs management track (GOAL 05 / WP-A): Qt-free OutputCatalog +
# output_export contract suite. Compiles the framework TUs directly so the
# binary links only Catch2 + jsoncpp — no Qt, no QGIS.
add_executable(test_output_catalog
  test_output_catalog.cpp
  # phase-4 (WP A): output_export now verifies archived sources via the retention core
)
target_link_libraries(test_output_catalog PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  jsoncpp
  # phase-7 (R2-x review fixes): output_export's conversion block calls the
  # geospatial kernels (makeCog/translateRaster/RasterReader) — Qt-free but
  # GDAL-linked, same recipe as test_stac_publish.
  Sicnu::Geospatial
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_catalog PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_catalog TEST_PREFIX "test_output_catalog::")

# Outputs management track (GOAL 05 / WP-B): MCP resources/* core (URI,
# pagination, bounded blob reads, manifests). Qt Core only — no QGIS, no GUI.
add_executable(test_mcp_resources
  test_mcp_resources.cpp
)
target_link_libraries(test_mcp_resources PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_mcp_resources PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_mcp_resources PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_resources TEST_PREFIX "test_mcp_resources::")

# Outputs management phase 4 (WP A): archived outputs stay readable — ledger
# location, cold-copy verification, resources/read from the cold dir and the
# archived-source export contract. Qt Core only (same source-inclusion
# pattern as test_mcp_resources / test_output_retention).
add_executable(test_output_archived_read
  test_output_archived_read.cpp
)
target_link_libraries(test_output_archived_read PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_archived_read PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_archived_read PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_archived_read TEST_PREFIX "test_output_archived_read::")

# Outputs encryption track (GOAL 04 / WP-A): sicnu.export-vault/1 container
# core. Qt-free — source-inlines only the new TU (Catch2 + jsoncpp).
add_executable(test_output_crypto
  test_output_crypto.cpp
)
target_link_libraries(test_output_crypto PRIVATE
  Catch2::Catch2WithMain
  test_fixture_digest_crypto
  jsoncpp
)
target_include_directories(test_output_crypto PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_crypto TEST_PREFIX "test_output_crypto::")

# Outputs phase-5 (GOAL 05 / WP-A): backend availability probe + diagnostics
# (`probeCryptoBackend`, `outputs pack --check-backend`). Qt-free, same
# source+link recipe as test_output_crypto — the digest fixture compiles
# output_crypto.cpp, which hosts the probe.
add_executable(test_output_crypto_backend_probe
  test_output_crypto_backend_probe.cpp
)
target_link_libraries(test_output_crypto_backend_probe PRIVATE
  Catch2::Catch2WithMain
  test_fixture_digest_crypto
  jsoncpp
)
target_include_directories(test_output_crypto_backend_probe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_crypto_backend_probe TEST_PREFIX "test_output_crypto_backend_probe::")

# ADR 0218 digest unification: the single SHA-256 (platform/digest) against
# FIPS 180-4 / RFC 4231 / RFC 7914 vectors, plus every legacy digest entry
# point (faultlab/grader/lab/planner/preflight/repair/verify/outputs/
# operators) pinned byte-equal on the same inputs. Qt-free — source-inlines
# the platform digest, the vault crypto core and the (now Qt-free) artifact
# digest TU (Catch2 + jsoncpp).
add_executable(test_digest_unification
  test_digest_unification.cpp
  ${CMAKE_SOURCE_DIR}/src/operators/framework/artifact_digest.cpp
)
target_link_libraries(test_digest_unification PRIVATE
  Catch2::Catch2WithMain
  test_fixture_digest_crypto
  jsoncpp
)
target_include_directories(test_digest_unification PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_digest_unification TEST_PREFIX "test_digest_unification::")

# Outputs encryption track (GOAL 04 / WP-B): ExportArchive orchestration —
# vault roundtrip + restored-manifest chain. Same source-inlining + link
# shape as test_mcp_resources, plus the two new framework TUs.
add_executable(test_export_archive
  test_export_archive.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/framework/export_archive.cpp
)
target_link_libraries(test_export_archive PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  test_fixture_digest_crypto
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_export_archive PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_export_archive PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_export_archive TEST_PREFIX "test_export_archive::")


# Outputs encryption `outputs pack|unpack` contract suite: the command body is
# linked into the real sicnu_geo_rs_cli (upstream cli_commands.cpp routes
# pack/unpack), and outputs_crypto_commands.cpp includes cli_commands.h while
# providing its own shim-only CliIO definitions — so a standalone shim target
# cannot satisfy Rule 11 companion pairing (cli_commands.cpp lives in the real
# CLI target). Drive the REAL sicnu_geo_rs_cli here alongside the upstream C++
# dispatch suite below (test_cli_outputs_crypto_dispatch).
set(_sicnu_py_cli_crypto ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_crypto)
  set(_sicnu_py_cli_crypto python3)
endif()
add_test(
  NAME cli_outputs_crypto
  COMMAND ${_sicnu_py_cli_crypto}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_outputs_crypto.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
)
set_tests_properties(cli_outputs_crypto PROPERTIES
  TIMEOUT 300
  LABELS SLOW
)
sicnu_set_test_env(cli_outputs_crypto)

# GOAL 01 WP A (wiring follow-up): `outputs pack|unpack` routed through the
# REAL sicnu_geo_rs_cli dispatch — popen()/WEXITSTATUS CLI-spawn fixture as
# test_cli_exit_codes_r4. POSIX-only (popen), like that family.
if(NOT WIN32)
  sicnu_add_test(test_cli_outputs_crypto_dispatch TEST_PREFIX "test_cli_outputs_crypto_dispatch::")
  target_link_libraries(test_cli_outputs_crypto_dispatch PRIVATE
    sicnu_sdk
    sicnu_plugins_framework
  )
  target_compile_definitions(test_cli_outputs_crypto_dispatch PRIVATE
    SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
  )
  add_dependencies(test_cli_outputs_crypto_dispatch sicnu_geo_rs_cli)
endif()

# Outputs management phase 4 (WP B): export-as-convert — cog/pngw/kmz via
# the existing kernels, provenance manifest fields, typed per-entry
# failures, no-CRS degradation. Source-inlines the framework TUs and links
# the geospatial kernels (GDAL transitively).
add_executable(test_output_export_convert
  test_output_export_convert.cpp
)
target_link_libraries(test_output_export_convert PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_export_convert PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_export_convert PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_export_convert TEST_PREFIX "test_output_export_convert::")

# Outputs management phase 4 (WP C): run → STAC Item publish — static
# catalog, relative hrefs, COG verdict as asset property, typed skips and
# the 500-item ceiling. Links the geospatial lib (mapper/writer/validator)
# and source-inlines the framework hashing seam.
add_executable(test_stac_publish
  test_stac_publish.cpp
)
target_link_libraries(test_stac_publish PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_stac_publish PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_stac_publish PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_stac_publish TEST_PREFIX "test_stac_publish::")

# Outputs management phase 4 (WP D): lineage graph — model assembly from
# provenance + governance mirror, node-ceiling folding, click-through and
# bounded layout. Full-stack links (mirrors test_asset_output_tools).
qt_add_executable(test_lineage_graph
  test_lineage_graph.cpp
)
target_link_libraries(test_lineage_graph PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Gui
  qgis_core
  qgis_gui
  sicnu_agent
  sicnu_processing
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_lineage_graph PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_lineage_graph TEST_PREFIX "test_lineage_graph::")

# Outputs management track (GOAL 05 / WP-E): retention evaluation semantics
# + audit-record round trip. Qt Core only (retention core is Qt-free; the
# record type rides QJsonObject).
add_executable(test_output_retention
  test_output_retention.cpp
  ${CMAKE_SOURCE_DIR}/src/data/governance/retention_records.cpp
)
target_link_libraries(test_output_retention PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  sicnu_data
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_retention PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_retention PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_retention TEST_PREFIX "test_output_retention::")

# Outputs management phase-3 (GOAL 05 三期 / WP-C): the production archive/
# restore actions — atomic move + batch rollback, lineage protection,
# metadata-first budget refusals, sicnu.output-archive/1 ledger round trip,
# export-manifest-compatible cold manifest, restore traversal guard, and
# the archived overlay (lineage + reverse index keep answering). Qt Core
# for QTemporaryDir only; the action core stays Qt-free.
add_executable(test_output_retention_archive
  test_output_retention_archive.cpp
)
target_link_libraries(test_output_retention_archive PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_retention_archive PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_retention_archive PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_retention_archive TEST_PREFIX "test_output_retention_archive::")

# Outputs management track (GOAL 05 / WP-E): the Generated Outputs
# preferences page persists its three keys and stays configuration-only.
add_executable(test_preferences_outputs
  test_preferences_outputs.cpp
)
target_link_libraries(test_preferences_outputs PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_preferences_outputs PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_preferences_outputs PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_preferences_outputs TEST_PREFIX "test_preferences_outputs::" TIMEOUT 300 LABELS SLOW)

target_link_libraries(test_preferences_outputs PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs management track (GOAL 05 / WP-C): the Dock outputs panel model +
# widget action-state contract (grouping, filters, referenced-discard gate).
qt_add_executable(test_results_panel
  test_results_panel.cpp
)
target_link_libraries(test_results_panel PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_agent
  sicnu_data
  sicnu_processing
)
target_include_directories(test_results_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_results_panel TEST_PREFIX "test_results_panel::" TIMEOUT 300 LABELS SLOW)

# Outputs management phase-3 (GOAL 05 三期 / WP-D): the DownloadCenterTab
# widget contract — history recording, sicnu.download-history/1 persistence
# round trip with the ≤ 500 rolling cap, and the open/rerun/copy-manifest
# row actions (offscreen; the store is redirected via SICNU_DOWNLOAD_HISTORY).
qt_add_executable(test_download_center
  test_download_center.cpp
)
target_link_libraries(test_download_center PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  sicnu_agent
  sicnu_data
  sicnu_processing
)
target_include_directories(test_download_center PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_download_center PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_download_center TEST_PREFIX "test_download_center::" TIMEOUT 300 LABELS SLOW)

# Outputs phase-5 (GOAL 05 五期 / WP-B + WP-C): the restore-point contract —
# the export core's hook endings (completed / failed / cancelled) recorded as
# `kind: restore-point` store rows, and the view's verify / re-export /
# cleanup actions (offscreen; store redirected via SICNU_DOWNLOAD_HISTORY).
qt_add_executable(test_download_center_restore
  test_download_center_restore.cpp
)
target_link_libraries(test_download_center_restore PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  sicnu_agent
  sicnu_data
  sicnu_processing
)
target_include_directories(test_download_center_restore PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_download_center_restore PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_download_center_restore TEST_PREFIX "test_download_center_restore::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_theme_selector_parity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_theme_selector_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_theme_selector_parity PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_theme_selector_parity TEST_PREFIX "test_theme_selector_parity::")

# Exercise toolbar font/row geometry without the full application shell.
add_executable(test_toolbar_flow_host
  test_toolbar_flow_host.cpp
)
set_target_properties(test_toolbar_flow_host PROPERTIES AUTOMOC ON)
target_link_libraries(test_toolbar_flow_host PRIVATE Catch2::Catch2WithMain Qt6::Widgets)
target_include_directories(test_toolbar_flow_host PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
sicnu_discover_tests(test_toolbar_flow_host)

target_link_libraries(test_toolbar_flow_host PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# ── Workbench 5.0 contracts (workspace model / selection context / commands) ──
add_executable(test_workbench_host
  test_workbench_host.cpp
)

target_link_libraries(test_workbench_host PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_workbench_host PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_workbench_host PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_workbench_host PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_workbench_host)

# ── Workbench 7.0 contracts (shutdown/switch policy over bench lifecycles) ──
add_executable(test_workbench_shutdown_policy
  test_workbench_shutdown_policy.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/shutdown_policy.cpp
)
target_link_libraries(test_workbench_shutdown_policy PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_workbench_shutdown_policy PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_workbench_shutdown_policy PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workbench_shutdown_policy)

# ── Workbench 7.0: provenance inspector section over DataManager + WorkspaceService ──
add_executable(test_provenance_section
  test_provenance_section.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/provenance_section.cpp
)

target_link_libraries(test_provenance_section PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_provenance_section PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
target_include_directories(test_provenance_section PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_provenance_section)
sicnu_discover_tests(test_provenance_section)

# ── Explainable Workflow (RS14-15 R3): why-this-step panel + inspector section ──
# Offscreen render surface over the deterministic explain pipeline. The panel
# and section TUs are Qt-only; the host-lifecycle lane reuses the
# test_provenance_section TU set (inspector host + selection context) so
# InspectorHost::attachSelectionContext links against the real context.
add_executable(test_explain_step_panel
  test_explain_step_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/step_explanation_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/step_explanation_section.cpp
)

target_link_libraries(test_explain_step_panel PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_explain_step_panel PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
target_include_directories(test_explain_step_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_explain_step_panel)
set_target_properties(test_explain_step_panel PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  # embedded inspector_host.cpp declares a Q_OBJECT (drift gate rule 13).
  AUTOMOC ON
)
sicnu_discover_tests(test_explain_step_panel TEST_PREFIX "test_explain_step_panel::")

# ── Workbench 7.0: unified processing history projection (TaskCenter + runs) ──
add_executable(test_processing_history_model
  test_processing_history_model.cpp
)

target_link_libraries(test_processing_history_model PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_processing_history_model PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_task_center
  sicnu_workflow
)
target_include_directories(test_processing_history_model PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_history_model)

# ── Workbench 7.0: temporal scene browser model (paged, filtered) ──
add_executable(test_temporal_scene_model
  test_temporal_scene_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/temporal_scene_model.cpp
)
target_link_libraries(test_temporal_scene_model PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_processing
)
target_include_directories(test_temporal_scene_model PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_temporal_scene_model)

add_executable(test_selection_context
  test_selection_context.cpp
)

target_link_libraries(test_selection_context PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_selection_context PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_selection_context PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_selection_context PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_selection_context)

add_executable(test_command_registry
  test_command_registry.cpp
)

target_link_libraries(test_command_registry PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_command_registry PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_command_registry PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_command_registry PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_command_registry)

add_executable(test_command_palette
  test_command_palette.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/command_palette.cpp
)

target_link_libraries(test_command_palette PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_command_palette PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_command_palette PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_command_palette PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_command_palette)

add_executable(test_inspector_host
  test_inspector_host.cpp
)

target_link_libraries(test_inspector_host PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_inspector_host PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_inspector_host PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_inspector_host PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_inspector_host)

# RS14-19 Scientific Inspector view-model contract tests (ADR 0172). The
# test file shipped orphaned (no target) and never ran; this registers it
# over the same codec sources the app compiles.
add_executable(test_sci_inspector
  test_sci_inspector.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/scientific/sci_inspection.cpp
)
target_link_libraries(test_sci_inspector PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_sci_inspector PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_sci_inspector PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_sci_inspector)

add_executable(test_adversarial_m4
  test_adversarial_m4.cpp
)

target_link_libraries(test_adversarial_m4 PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_adversarial_m4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
)
target_include_directories(test_adversarial_m4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_adversarial_m4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_adversarial_m4)

add_executable(test_adversarial_m5
  test_adversarial_m5.cpp
)
target_link_libraries(test_adversarial_m5 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_operators
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_adversarial_m5 PRIVATE sicnu_runtime)
target_include_directories(test_adversarial_m5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_adversarial_m5 PROPERTIES AUTOMOC ON)
target_compile_definitions(test_adversarial_m5 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_adversarial_m5)

target_link_libraries(test_adversarial_m5 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_adversarial_m5 PRIVATE
  test_fixture_gdal_dataset_wrapper
)
add_executable(test_adversarial_m6
  test_adversarial_m6.cpp
)
target_link_libraries(test_adversarial_m6 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_adversarial_m6 PRIVATE jsoncpp)
endif()
target_include_directories(test_adversarial_m6 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_adversarial_m6 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_adversarial_m6)

add_executable(test_interactive_session_contract
  test_interactive_session_contract.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/session_adapters.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/interactive_session.cpp
)
target_link_libraries(test_interactive_session_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
)
target_include_directories(test_interactive_session_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_interactive_session_contract PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
if(TARGET qgis_app_classify)
  target_link_libraries(test_interactive_session_contract PRIVATE qgis_app_classify)
else()
  # The adapter wraps the classification lab window; without the lab lib the
  # adapter body cannot link. The contract still compiles interface-side.
  set_source_files_properties(${CMAKE_SOURCE_DIR}/src/app/workbench/session_adapters.cpp
    PROPERTIES HEADER_FILE_ONLY ON)
endif()
sicnu_discover_tests(test_interactive_session_contract)

target_link_libraries(test_interactive_session_contract PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
qt_add_executable(test_data_manager
  test_data_manager.cpp
)
target_link_libraries(test_data_manager PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_data_manager PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_manager)

# test_paths has custom main (needs QCoreApplication for AppPaths)
add_executable(test_paths test_paths.cpp)
target_link_libraries(test_paths PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_paths PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_paths PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_paths)

# Atmospheric correction tests
add_executable(test_atmospheric test_atmospheric.cpp)
target_link_libraries(test_atmospheric PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_atmospheric PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_atmospheric)

# Radiometric calibration tests
add_executable(test_radiometric_calibration test_radiometric_calibration.cpp)
target_link_libraries(test_radiometric_calibration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_radiometric_calibration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_calibration)

# Solar-earth geometry tests (radiometric-physics-11)
add_executable(test_solar_geometry test_solar_geometry.cpp)
target_link_libraries(test_solar_geometry PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_solar_geometry)
target_include_directories(test_solar_geometry PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_solar_geometry TEST_PREFIX "test_solar_geometry::")

# Radiometric transition authority tests (radiometric-physics-11)
add_executable(test_radiometric_transition test_radiometric_transition.cpp)
target_link_libraries(test_radiometric_transition PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
)
target_include_directories(test_radiometric_transition PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_transition TEST_PREFIX "test_radiometric_transition::")

# Atmospheric provider seam tests (radiometric-physics-11)
add_executable(test_atmospheric_provider test_atmospheric_provider.cpp)
target_link_libraries(test_atmospheric_provider PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
)
target_include_directories(test_atmospheric_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_atmospheric_provider TEST_PREFIX "test_atmospheric_provider::")

# BRDF normalization tests (radiometric-physics-11)
add_executable(test_brdf_normalization test_brdf_normalization.cpp)
target_link_libraries(test_brdf_normalization PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_brdf_normalization)
target_include_directories(test_brdf_normalization PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_brdf_normalization TEST_PREFIX "test_brdf_normalization::")

# Radiometric QA flag tests (radiometric-physics-11)
add_executable(test_radiometric_qa test_radiometric_qa.cpp)
target_link_libraries(test_radiometric_qa PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_radiometric_qa)
target_include_directories(test_radiometric_qa PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_qa TEST_PREFIX "test_radiometric_qa::")

# Band math tests
add_executable(test_band_math test_band_math.cpp)
target_link_libraries(test_band_math PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_band_math PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_band_math)

# Parser resource limits need only Qt Core; keep the regression cheap to run.
add_executable(test_band_math_parser_limits test_band_math_parser_limits.cpp)
target_link_libraries(test_band_math_parser_limits PRIVATE Catch2::Catch2WithMain Qt6::Core)
target_include_directories(test_band_math_parser_limits PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_band_math_parser_limits TEST_PREFIX "test_band_math_parser_limits::")

# Spectral index tests
add_executable(test_spectral_indices test_spectral_indices.cpp)
target_link_libraries(test_spectral_indices PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_spectral_indices PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_indices)

# Shared NoData sentinel policy (Scientific Algorithms Foundation 4.0)
add_executable(test_nodata_utils test_nodata_utils.cpp)
target_link_libraries(test_nodata_utils PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_nodata_utils PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_nodata_utils)

# E2E Science Numerics, CRS and NoData Contracts (R12-A Science Hardening)
add_executable(test_e2e_science_numerics test_e2e_science_numerics.cpp)
target_link_libraries(test_e2e_science_numerics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_e2e_science_numerics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_e2e_science_numerics)

# Shared scientific primitives (Scientific Algorithm Foundation 5.0, A):
# histogram/otsu/quantile, morphology, connected components, distance
# transform, exact quantiles, window contract.
add_executable(test_primitives5 test_primitives5.cpp)
target_link_libraries(test_primitives5 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_primitives5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_primitives5)

# Topographic correction (Foundation 5.0 Milestone B1): kernel closed forms +
# synthetic-scene operator E2E + grid-refusal contract.
add_executable(test_topographic_correction test_topographic_correction.cpp)
target_link_libraries(test_topographic_correction PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_topographic_correction)
target_include_directories(test_topographic_correction PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_topographic_correction)

# Grid & resampling foundation (Foundation 6.0, Milestone D):
# rs:resample / rs:align known answers over the GDAL warp seam.
add_executable(test_grid_operators test_grid_operators.cpp)
target_link_libraries(test_grid_operators PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_grid_operators)
target_include_directories(test_grid_operators PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_grid_operators)

# Scientific contracts (Foundation 6.0): canonical numeric-domain decisions
# resolved once per raster + kernel regime consistency.
add_executable(test_scientific_contracts test_scientific_contracts.cpp)
target_link_libraries(test_scientific_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_scientific_contracts)
target_include_directories(test_scientific_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_scientific_contracts)

# Spectral table artifact + wavelength grid helpers (Hyperspectral Platform
# 10.0): digest/tamper contract, provenance/license rule, cell bound, unit
# normalization and grid validation.
add_executable(test_spectral_table test_spectral_table.cpp)
target_link_libraries(test_spectral_table PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_spectral_table PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_table)

# Complete MNF chain (Hyperspectral Platform 10.0): forward/inverse known
# answers, SNR ordering, dropped-mass RMSE, singular-noise refusal, transform
# artifact digest.
add_executable(test_mnf_transform test_mnf_transform.cpp)
target_link_libraries(test_mnf_transform PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_mnf_transform PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mnf_transform)

# Spectral derivatives (Foundation 5.0 Milestone B3): kernel closed forms +
# operator E2E over an explicit wavelength axis + index-space refusal.
add_executable(test_spectral_derivative test_spectral_derivative.cpp)
target_link_libraries(test_spectral_derivative PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_derivative)
target_include_directories(test_spectral_derivative PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_derivative)

# Spectral target detection (Foundation 5.0 Milestone C): matched filter + ACE
# kernel closed forms, planted-target E2E, target-length contract.
add_executable(test_spectral_detection test_spectral_detection.cpp)
target_link_libraries(test_spectral_detection PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_detection)
target_include_directories(test_spectral_detection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_detection)

# Spectral Intelligence 12.0 work package A: CEM target detector kernel —
# closed forms, streaming correlation accumulation, scaled loading,
# condition proxy, fail-closed refusals.
add_executable(test_spectral_cem test_spectral_cem.cpp)
target_link_libraries(test_spectral_cem PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_cem)
target_include_directories(test_spectral_cem PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_cem)

# Spectral Intelligence 12.0 work package G: detector tile-vs-whole-scene
# streaming equivalence (MF/ACE/CEM), including declared-NoData QA honesty.
add_executable(test_spectral_detection_streaming test_spectral_detection_streaming.cpp)
target_link_libraries(test_spectral_detection_streaming PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_detection_streaming)
target_include_directories(test_spectral_detection_streaming PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_detection_streaming)

# Spectral Intelligence 12.0 work package B: spatial consistency fusion —
# closed forms, NoData leak-proofness, tile-halo equivalence, operator E2E.
add_executable(test_spectral_spatial_fusion test_spectral_spatial_fusion.cpp)
target_link_libraries(test_spectral_spatial_fusion PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_spatial_fusion)
target_include_directories(test_spectral_spatial_fusion PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_spatial_fusion)

# Spectral Intelligence 12.0 work package C: library-scale matching —
# brute-force equivalence, grid-bucket resample cache, prescreened top-K,
# machine-independent scale evidence.
add_executable(test_spectral_library_scale test_spectral_library_scale.cpp)
target_link_libraries(test_spectral_library_scale PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_library_scale)
target_include_directories(test_spectral_library_scale PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_library_scale)

# SAR foundation (Foundation 5.0 Milestone D): dual-pol features + terrain
# geometry closed forms, operator E2E, geometry refusals.
add_executable(test_sar_orbit test_sar_orbit.cpp)
target_link_libraries(test_sar_orbit PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_sar_orbit PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_orbit)

# Spectral formula drift guard (Scientific Processing 8.0): operator vs
# independent documented formulas, schema-enum coverage, NaN contracts.
add_executable(test_spectral_formula_drift test_spectral_formula_drift.cpp)
target_link_libraries(test_spectral_formula_drift PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_formula_drift)
target_include_directories(test_spectral_formula_drift PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_formula_drift)

# Raster-vector analytics (Scientific Processing 8.0): rs:rasterize +
# rs:zonal_stats over GeoJSON fixtures, analytic expectations.
add_executable(test_raster_vector test_raster_vector.cpp)
target_link_libraries(test_raster_vector PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_raster_vector)
target_include_directories(test_raster_vector PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_vector)

# SAR temporal statistics (Scientific Processing 8.0): linear-domain
# aggregates, robust log-change, operator E2E.
add_executable(test_sar_temporal_stats test_sar_temporal_stats.cpp)
target_link_libraries(test_sar_temporal_stats PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_sar_temporal_stats)
target_include_directories(test_sar_temporal_stats PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_temporal_stats)

# SAR forward geocoding (Scientific Processing 8.0): scene-contract parser,
# per-cell forward range-Doppler geometry, operator E2E on analytic fixtures.
add_executable(test_sar_geocoding test_sar_geocoding.cpp)
target_link_libraries(test_sar_geocoding PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_sar_geocoding)
target_include_directories(test_sar_geocoding PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_geocoding)

# Complex (SLC) raster contract (Advanced SAR 10.0, package A): channel
# declaration grammar, complex scalar kernels, CFloat32 validation, tile
# stream round-trip + halo replication + invalid normalization.
add_executable(test_sar_complex test_sar_complex.cpp)
target_link_libraries(test_sar_complex PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_complex PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_complex)

# PolSAR decomposition kernels (Advanced SAR 10.0, package B): 3×3
# Hermitian eigensolver + Pauli / H-A-α / Freeman-Durden / Yamaguchi
# known answers.
add_executable(test_sar_polsar test_sar_polsar.cpp)
target_link_libraries(test_sar_polsar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_polsar PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_polsar)

# R33-T01: Yamaguchi helicity handedness regression (#2127) — PSD helix
# targets, |fh|/4 decontamination, clamp boundary, registry E2E.
add_executable(test_r33_t01_polsar_helix test_r33_t01_polsar_helix.cpp)
target_link_libraries(test_r33_t01_polsar_helix PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r33_t01_polsar_helix)
target_include_directories(test_r33_t01_polsar_helix PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_polsar_helix)

# R33-T01: geocodeGroundCell beam-away ENU projection (#2126) — inclined
# orbit slant geometry, shz·nz regression, independent-ENU oracle.
add_executable(test_r33_t01_geocode_beam test_r33_t01_geocode_beam.cpp)
target_link_libraries(test_r33_t01_geocode_beam PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r33_t01_geocode_beam PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_geocode_beam)

# R33-T01: network inversion velocity anchor (#2128) — reference epoch in
# the OLS fit, two-epoch finiteness, time-origin invariance, raster E2E.
add_executable(test_r33_t01_network_velocity test_r33_t01_network_velocity.cpp)
target_link_libraries(test_r33_t01_network_velocity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r33_t01_network_velocity)
target_include_directories(test_r33_t01_network_velocity PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_network_velocity)

# R33-T01: finite NoData sentinels through the InSAR chain (#2102) —
# network inversion rows, displacement phase, DEM topo-phase scaling.
add_executable(test_r33_t01_sentinels test_r33_t01_sentinels.cpp)
target_link_libraries(test_r33_t01_sentinels PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r33_t01_sentinels)
target_include_directories(test_r33_t01_sentinels PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_sentinels)

# R33-T01: multitemporal speckle scene/band/grid contract (#2129) —
# per-scene sentinels, NaN on no observation, grid/band refusals.
add_executable(test_r33_t01_speckle_multitemporal test_r33_t01_speckle_multitemporal.cpp)
target_link_libraries(test_r33_t01_speckle_multitemporal PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r33_t01_speckle_multitemporal)
target_include_directories(test_r33_t01_speckle_multitemporal PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_speckle_multitemporal)

# R33-T01: landform classification evidence gate (#2091) — isolated
# pixels/no-gradient axes are 255, legitimate planes stay classified.
add_executable(test_r33_t01_landform_evidence test_r33_t01_landform_evidence.cpp)
target_link_libraries(test_r33_t01_landform_evidence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r33_t01_landform_evidence PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_landform_evidence)

# R33-T01: multidirectional hillshade NoData fidelity (#2094) — exact
# sentinel through the 8-way mean, per-direction oracle.
add_executable(test_r33_t01_hillshade_nodata test_r33_t01_hillshade_nodata.cpp)
target_link_libraries(test_r33_t01_hillshade_nodata PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r33_t01_hillshade_nodata PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_hillshade_nodata)

# R33-T01: resolveFlats output contract on degenerate surfaces (#2095).
add_executable(test_r33_t01_resolveflats test_r33_t01_resolveflats.cpp)
target_link_libraries(test_r33_t01_resolveflats PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r33_t01_resolveflats PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_resolveflats)

# R33-T01: float32 median for large kernels (#2088) — exact selection
# median beyond OpenCV's CV_32F ksize 3|5 ceiling, spec oracle, parity.
add_executable(test_r33_t01_median_large test_r33_t01_median_large.cpp)
target_link_libraries(test_r33_t01_median_large PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r33_t01_median_large)
target_include_directories(test_r33_t01_median_large PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r33_t01_median_large)

# InSAR base-chain kernels (Advanced SAR 10.0, package C): interferogram,
# coherence, Goldstein filter, ramp fit, quality-guided unwrap,
# displacement, coregistration shift.
add_executable(test_sar_insar test_sar_insar.cpp)
target_link_libraries(test_sar_insar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_insar PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_insar)

# InSAR pair-level input truth (Advanced InSAR 11.0, package A): scene
# truth validation, wavelength/temporal consistency, per-ground-point
# baseline against an analytic translated-orbit oracle.
add_executable(test_sar_baseline test_sar_baseline.cpp)
target_link_libraries(test_sar_baseline PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_baseline PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_baseline)

# DEM/orbit topographic phase (Advanced InSAR 11.0, package B): analytic
# equator oracle + independent scan/bisect oracle off-nadir, removal
# semantics, typed refusals.
add_executable(test_sar_topographic_phase test_sar_topographic_phase.cpp)
target_link_libraries(test_sar_topographic_phase PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_topographic_phase PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_topographic_phase)

# Local offset-field co-registration (Advanced InSAR 11.0, package C):
# piecewise-shift known answers, warp reconstruction, honest degradation.
add_executable(test_sar_coregistration test_sar_coregistration.cpp)
target_link_libraries(test_sar_coregistration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_coregistration PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_coregistration)

# Phase closure QA (Advanced InSAR 11.0, package E): the algebraic
# identity closure == 0, inconsistency detection, NaN bookkeeping.
add_executable(test_sar_phase_closure test_sar_phase_closure.cpp)
target_link_libraries(test_sar_phase_closure PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_phase_closure PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_phase_closure)

# External unwrap provider adapter (Advanced InSAR 11.0, package D): the
# fake provider executable mirrors the process contract; every failure
# branch is a typed refusal with no scratch left behind.
add_executable(sar_fake_unwrap_provider support/sar_fake_unwrap_provider.cpp)
target_include_directories(sar_fake_unwrap_provider PRIVATE ${CMAKE_BINARY_DIR})

add_executable(test_sar_unwrap_provider test_sar_unwrap_provider.cpp)
target_link_libraries(test_sar_unwrap_provider PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_unwrap_provider PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_sar_unwrap_provider PRIVATE
  FAKE_PROVIDER_PATH="$<TARGET_FILE:sar_fake_unwrap_provider>"
)
add_dependencies(test_sar_unwrap_provider sar_fake_unwrap_provider)
sicnu_discover_tests(test_sar_unwrap_provider)

# Pair network (Advanced InSAR 11.0, package E): constraint filtering,
# connectivity, fail-closed metadata semantics.
add_executable(test_sar_pair_network test_sar_pair_network.cpp)
target_link_libraries(test_sar_pair_network PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_pair_network PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_pair_network)

# Small-baseline linear network inversion (Advanced InSAR 11.0, package
# F): constructed-truth recovery, missing-data degradation, weights,
# pattern bounds.
add_executable(test_sar_network_inversion test_sar_network_inversion.cpp)
target_link_libraries(test_sar_network_inversion PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_network_inversion PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_network_inversion)

# Advanced InSAR 11.0 operator E2E (package H): analytic DEM/orbit topo
# removal, external provider, pair network, network inversion, local
# co-registration through the registry.
add_executable(test_sar_platform11 test_sar_platform11.cpp)
target_link_libraries(test_sar_platform11 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_sar_platform11 PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_sar_platform11 PRIVATE
  FAKE_PROVIDER_PATH="$<TARGET_FILE:sar_fake_unwrap_provider>"
)
add_dependencies(test_sar_platform11 sar_fake_unwrap_provider)
sicnu_discover_tests(test_sar_platform11)

# Multi-temporal SAR event dating (Advanced SAR 10.0, package D): ISO 8601
# contract, irregular-interval day arithmetic, event kernel known answers.
add_executable(test_sar_temporal_events test_sar_temporal_events.cpp)
target_link_libraries(test_sar_temporal_events PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_sar_temporal_events PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_temporal_events)

# Advanced SAR / PolSAR / InSAR 10.0 operator E2E: PolSAR decomposition,
# full InSAR chain closure, temporal event dating, coregistration — through
# the live operator registry on synthetic fixtures.
add_executable(test_sar_platform10 test_sar_platform10.cpp)
target_link_libraries(test_sar_platform10 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_sar_platform10)
target_include_directories(test_sar_platform10 PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_platform10)

add_executable(test_sar_foundation5 test_sar_foundation5.cpp)
target_link_libraries(test_sar_foundation5 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_sar_foundation5)
target_include_directories(test_sar_foundation5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_sar_foundation5)

# Terrain foundation (Foundation 5.0 Milestone F): ZT curvatures, MD
# hillshade, local relief, priority-flood fill, D8 routing + operator E2E.
add_executable(test_terrain_foundation5 test_terrain_foundation5.cpp)
target_link_libraries(test_terrain_foundation5 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_terrain_foundation5)
target_include_directories(test_terrain_foundation5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_foundation5)

# Terrain hydrology 11.0: epsilon flat resolution, D∞ flow, outlets,
# threshold/Strahler stream networks + link vectorization.
add_executable(test_terrain_hydrology test_terrain_hydrology.cpp)
target_link_libraries(test_terrain_hydrology PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_terrain_hydrology PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_hydrology)

# Terrain visibility 11.0: R3 viewshed, curvature/refraction, cumulative
# observers, horizon profiles.
add_executable(test_terrain_viewshed test_terrain_viewshed.cpp)
target_link_libraries(test_terrain_viewshed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_terrain_viewshed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_viewshed)

# Terrain solar 11.0: parallel-ray shadow duration + low-precision solar
# position (tabulated astronomy oracle).
add_executable(test_terrain_solar test_terrain_solar.cpp)
target_link_libraries(test_terrain_solar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_terrain_solar PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_solar)

# Terrain landform 11.0: multiscale TPI, Weiss classes, geomorphon patterns.
add_executable(test_terrain_landform test_terrain_landform.cpp)
target_link_libraries(test_terrain_landform PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_terrain_landform PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_landform)

# Terrain analytics E2E 11.0: new products through the operator registry,
# cancellation, and the fail-closed cell budget.
add_executable(test_terrain_analytics_e2e test_terrain_analytics_e2e.cpp)
target_link_libraries(test_terrain_analytics_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_terrain_analytics_e2e)
target_include_directories(test_terrain_analytics_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_analytics_e2e)

# Terrain agent tools 11.0: spatial:terrain_profile / viewshed inspect
# JSON contracts, Unicode paths, error codes.
add_executable(test_terrain_agent_tools test_terrain_agent_tools.cpp)
target_link_libraries(test_terrain_agent_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_terrain_agent_tools)
target_include_directories(test_terrain_agent_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain_agent_tools)

# Scientific Algorithms 9.0 (M0): regression tests for the verified
# scientific defects #848/#853/#854/#855/#856/#873 (old-code-fails form).
add_executable(test_scientific_defects_9 test_scientific_defects_9.cpp)
target_link_libraries(test_scientific_defects_9 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_scientific_defects_9)
target_include_directories(test_scientific_defects_9 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_scientific_defects_9)

# Scientific Algorithms 9.0 (M1): mechanical drift guards binding the numeric
# / raster semantics contracts to anchors in the owned sources.
add_executable(test_semantic_drift_9 test_semantic_drift_9.cpp)
target_link_libraries(test_semantic_drift_9 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_semantic_drift_9)
target_include_directories(test_semantic_drift_9 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_semantic_drift_9 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_semantic_drift_9)

# Raster spatial operators (Foundation 5.0 Milestone G): morphology, labeling,
# sieve, fill holes, proximity, extrema, focal stats (operator E2E).
add_executable(test_raster_spatial5 test_raster_spatial5.cpp)
target_link_libraries(test_raster_spatial5 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_raster_spatial5)
target_include_directories(test_raster_spatial5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_spatial5)

# Spectral classification (SAM + Continuum Removal) kernel tests
add_executable(test_spectral_classification test_spectral_classification.cpp)
target_link_libraries(test_spectral_classification PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
  ${JSONCPP_LIBRARIES}
)
if(JSONCPP_CFLAGS_OTHER)
  target_compile_options(test_spectral_classification PRIVATE ${JSONCPP_CFLAGS_OTHER})
endif()
target_include_directories(test_spectral_classification PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/operators
  ${CMAKE_BINARY_DIR}
)
target_include_directories(test_spectral_classification PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_classification)

# MathUtils tests
add_executable(test_math_utils test_math_utils.cpp)
target_link_libraries(test_math_utils PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_math_utils PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_math_utils)

# GDAL utility tests
add_executable(test_gdal_utils test_gdal_utils.cpp)
target_link_libraries(test_gdal_utils PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_utils PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_utils)

# Raster NDVI algorithm tests
add_executable(test_raster_ndvi test_raster_ndvi.cpp)
target_link_libraries(test_raster_ndvi PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_raster_ndvi PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_ndvi)

# Raster merge-bands algorithm tests (mixed input types, #1035)
add_executable(test_raster_merge_bands test_raster_merge_bands.cpp)
target_link_libraries(test_raster_merge_bands PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_raster_merge_bands PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_merge_bands)

# Algorithm JSON schema and metadata tests
add_executable(test_algorithm_schema test_algorithm_schema.cpp)
target_link_libraries(test_algorithm_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_algorithm_schema PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_algorithm_schema)

# Placeholder Grammar tests
add_executable(test_placeholder_grammar test_placeholder_grammar.cpp)
target_link_libraries(test_placeholder_grammar PRIVATE
  Catch2::Catch2WithMain
  sicnu_workflow
  sicnu_workflow_runtime
)
target_include_directories(test_placeholder_grammar PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_placeholder_grammar)

# GuiJobAdapter tests
add_executable(test_gui_job_adapter test_gui_job_adapter.cpp)
target_link_libraries(test_gui_job_adapter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  sicnu_task_center
)
target_include_directories(test_gui_job_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gui_job_adapter)

target_link_libraries(test_gui_job_adapter PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# MCP server tests
add_executable(test_mcp_server test_mcp_server.cpp)
target_link_libraries(test_mcp_server PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_server PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_server PRIVATE jsoncpp)
elseif(PkgConfig_FOUND)
  pkg_check_modules(JSONCPP QUIET jsoncpp)
  if(JSONCPP_FOUND)
    target_include_directories(test_mcp_server PRIVATE ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(test_mcp_server PRIVATE ${JSONCPP_LIBRARIES})
  else()
    target_link_libraries(test_mcp_server PRIVATE jsoncpp)
  endif()
else()
  target_link_libraries(test_mcp_server PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_server PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_server)

target_link_libraries(test_mcp_server PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs encryption track (GOAL 04 / WP-D): Streamable HTTP transport —
# same registration shape as test_mcp_server (source-inlined server TU),
# plus the bridge TU and Qt6::Network. Loopback sockets only.
add_executable(test_mcp_http_bridge
  test_mcp_http_bridge.cpp
)
# Embeds mcp_http_bridge.cpp (Q_OBJECT metaobject touched): state AUTOMOC ON
# explicitly (already default via qt_standard_project_setup) for Rule 13.
set_target_properties(test_mcp_http_bridge PROPERTIES AUTOMOC ON)
target_link_libraries(test_mcp_http_bridge PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  # redactText (diagnostics bundle) for the gate-2 bundle clause of the
  # bearer-auth cases
  Sicnu::notification_core
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_http_bridge PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_http_bridge PRIVATE jsoncpp)
elseif(PkgConfig_FOUND)
  pkg_check_modules(JSONCPP_BRIDGE QUIET jsoncpp)
  if(JSONCPP_BRIDGE_FOUND)
    target_include_directories(test_mcp_http_bridge PRIVATE ${JSONCPP_BRIDGE_INCLUDE_DIRS})
    target_link_libraries(test_mcp_http_bridge PRIVATE ${JSONCPP_BRIDGE_LIBRARIES})
  else()
    target_link_libraries(test_mcp_http_bridge PRIVATE jsoncpp)
  endif()
else()
  target_link_libraries(test_mcp_http_bridge PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_http_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# D15 prefix so the gate regex `ctest -R test_mcp_http_bridge` selects the
# discovered cases (same mechanism as the other new-registration tests).
sicnu_discover_tests(test_mcp_http_bridge TEST_PREFIX "test_mcp_http_bridge::")

target_link_libraries(test_mcp_http_bridge PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs sessions/auth track (GOAL 04 / WP-A): McpHttpAuth unit contract.
# Qt-free core inlined into a light Catch2-only binary; POSIX-gated because
# the owner-only permission matrix is the heart of the suite (Windows ACL
# semantics are not-executed by design — DECISIONS D-2).
if(NOT WIN32)
  add_executable(test_mcp_http_auth
    test_mcp_http_auth.cpp
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_auth.cpp
  )
  target_link_libraries(test_mcp_http_auth PRIVATE
    Catch2::Catch2WithMain
  )
  target_include_directories(test_mcp_http_auth PRIVATE ${CMAKE_SOURCE_DIR}/src)
  sicnu_discover_tests(test_mcp_http_auth TEST_PREFIX "test_mcp_http_auth::")
endif()
# Outputs sessions/auth track (GOAL 04 / WP-B): multi-session contract of the
# bridge (isolation, capacity 503, idle reaping, DELETE isolation). Same
# registration shape as test_mcp_http_bridge; loopback sockets only.
add_executable(test_mcp_http_sessions
  test_mcp_http_sessions.cpp
)
set_target_properties(test_mcp_http_sessions PROPERTIES AUTOMOC ON)
target_link_libraries(test_mcp_http_sessions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  test_fixture_app_shell
  test_fixture_dialog
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_http_sessions PRIVATE sicnu_operators)
endif()
target_link_libraries(test_mcp_http_sessions PRIVATE jsoncpp)
target_include_directories(test_mcp_http_sessions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_http_sessions TEST_PREFIX "test_mcp_http_sessions::")
# Headless-execution track (GOAL 04 / ADR 0227): a task dispatched through an
# HTTP session completes to a typed result — the leg #3037 recorded
# not-executed. Same registration shape as test_mcp_http_sessions (loopback
# sockets only); the real-process form is pi/test/r50_headless_execution_e2e.
add_executable(test_mcp_http_headless_execution
  test_mcp_http_headless_execution.cpp
)
set_target_properties(test_mcp_http_headless_execution PROPERTIES AUTOMOC ON)
target_link_libraries(test_mcp_http_headless_execution PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  test_fixture_app_shell
  test_fixture_dialog
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_http_headless_execution PRIVATE sicnu_operators)
endif()
target_link_libraries(test_mcp_http_headless_execution PRIVATE jsoncpp)
target_include_directories(test_mcp_http_headless_execution PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_http_headless_execution TEST_PREFIX "test_mcp_http_headless_execution::")
# Network-posture track (GOAL 04): scopes / no-restart rotation / per-client
# caps & 401 throttle / remote-origin allow-list contract of the bridge. Same
# registration shape as test_mcp_http_sessions; loopback sockets only
# (127.0.0.1 and the whole 127.0.0.0/8 range — never a reachable address).
add_executable(test_mcp_http_network_posture
  test_mcp_http_network_posture.cpp
)
set_target_properties(test_mcp_http_network_posture PROPERTIES AUTOMOC ON)
target_link_libraries(test_mcp_http_network_posture PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  test_fixture_app_shell
  test_fixture_dialog
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_http_network_posture PRIVATE sicnu_operators)
endif()
target_link_libraries(test_mcp_http_network_posture PRIVATE jsoncpp)
target_include_directories(test_mcp_http_network_posture PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_http_network_posture TEST_PREFIX "test_mcp_http_network_posture::")

# tls-and-push track WP-A: in-process TLS listener over the MCP HTTP
# bridge (McpHttpTlsServer + the bridge/entry guards). Same registration
# shape as test_mcp_http_network_posture; loopback sockets only, and the
# test cases generate their own throwaway self-signed material with the
# openssl CLI (available on POSIX hosts; cases that need it skip typed
# when the binary is absent). McpHttpTlsServer itself rides sicnu_agent
# (registered in src/agent/CMakeLists.txt), the bridge comes from
# test_fixture_app_shell — the proven link closure of
# test_mcp_http_bridge above.
add_executable(test_mcp_http_tls
  test_mcp_http_tls.cpp
)
set_target_properties(test_mcp_http_tls PROPERTIES AUTOMOC ON)
target_link_libraries(test_mcp_http_tls PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  test_fixture_app_shell
  test_fixture_dialog
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_http_tls PRIVATE sicnu_operators)
endif()
target_link_libraries(test_mcp_http_tls PRIVATE jsoncpp)
target_include_directories(test_mcp_http_tls PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mcp_http_tls TEST_PREFIX "test_mcp_http_tls::")
# Track 02 WP B — MCP prompts surface (recipe-catalog projection).
add_executable(test_mcp_prompts agent/test_mcp_prompts.cpp)
target_link_libraries(test_mcp_prompts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  jsoncpp
)
target_compile_definitions(test_mcp_prompts PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_include_directories(test_mcp_prompts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_prompts PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
sicnu_discover_tests(test_mcp_prompts TEST_PREFIX "test_mcp_prompts::")

target_link_libraries(test_mcp_prompts PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Phase-2 WP E — prompts argument schemas + localized descriptions (same
# in-process compile pattern as test_mcp_prompts).
add_executable(test_mcp_prompts_schema agent/test_mcp_prompts_schema.cpp)
target_link_libraries(test_mcp_prompts_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  jsoncpp
)
target_compile_definitions(test_mcp_prompts_schema PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_include_directories(test_mcp_prompts_schema PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_prompts_schema PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
sicnu_discover_tests(test_mcp_prompts_schema TEST_PREFIX "test_mcp_prompts_schema::")

target_link_libraries(test_mcp_prompts_schema PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R14-C: run_workflow / resume_workflow server-side cancellation over the
# real protocol entry (same compile-in-process pattern as test_mcp_server).
add_executable(test_r14_C_mcp_workflow_cancel test_r14_C_mcp_workflow_cancel.cpp)
target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  sicnu_workflow
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE jsoncpp)
elseif(PkgConfig_FOUND)
  pkg_check_modules(JSONCPP_R14C QUIET jsoncpp)
  if(JSONCPP_R14C_FOUND)
    target_include_directories(test_r14_C_mcp_workflow_cancel PRIVATE ${JSONCPP_R14C_INCLUDE_DIRS})
    target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE ${JSONCPP_R14C_LIBRARIES})
  else()
    target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE jsoncpp)
  endif()
else()
  target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE jsoncpp)
endif()
target_include_directories(test_r14_C_mcp_workflow_cancel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r14_C_mcp_workflow_cancel PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r14_C_mcp_workflow_cancel)

target_link_libraries(test_r14_C_mcp_workflow_cancel PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Surface-11 discovery parity gate: union projection vs MCP tools/list vs
# dispatch tables. Compiles mcp_server.cpp in-process (same pattern as
# test_mcp_server) so both sides share one registry state.
add_executable(test_surface_parity test_surface_parity.cpp)
target_link_libraries(test_surface_parity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
    Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_surface_parity PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_surface_parity PRIVATE jsoncpp)
endif()
target_include_directories(test_surface_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_surface_parity PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_compile_definitions(test_surface_parity PRIVATE
  SICNU_TEST_SURFACE_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_surface_parity sicnu_geo_rs_cli)
sicnu_discover_tests(test_surface_parity)

target_link_libraries(test_surface_parity PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Track 9 (mcp-surface-r4): three-surface parity LOCK. The snapshot
# tests/surface_diff_snapshot.json is the shared contract consumed by BOTH
# ends: test_surface_snapshot (C++: registry vs projection vs tools/list
# wire) and pi/test/surface_snapshot.test.mjs (pi: name mapping, category
# curation, schema round-trip). When a LEGITIMATE surface change turns the
# snapshot gate red, regenerate with:
#   ninja -C build-r4 surface_snapshot_regen
# and commit the refreshed snapshot in the SAME commit as the surface
# change. Never hand-edit the snapshot: the generator is the only writer.
add_executable(surface_snapshot_gen surface_snapshot_main.cpp)
target_link_libraries(surface_snapshot_gen PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
    Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(surface_snapshot_gen PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(surface_snapshot_gen PRIVATE jsoncpp)
endif()
# Unconditional, like surface_mcp_host: these fixtures replace the
# mcp_server.cpp / processing_job_adapter.cpp sources.
target_link_libraries(surface_snapshot_gen PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
target_include_directories(surface_snapshot_gen PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(surface_snapshot_gen PROPERTIES AUTOMOC ON)
add_custom_target(surface_snapshot_regen
  COMMAND surface_snapshot_gen --output "${CMAKE_SOURCE_DIR}/tests/surface_diff_snapshot.json"
  DEPENDS surface_snapshot_gen
  COMMENT "Regenerating tests/surface_diff_snapshot.json from the in-process union projection"
)

add_executable(test_surface_snapshot test_surface_snapshot.cpp)
target_link_libraries(test_surface_snapshot PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
    Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_surface_snapshot PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_surface_snapshot PRIVATE jsoncpp)
endif()
target_include_directories(test_surface_snapshot PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_surface_snapshot PROPERTIES AUTOMOC ON)
target_compile_definitions(test_surface_snapshot PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_surface_snapshot TEST_PREFIX "test_surface_snapshot::")

target_link_libraries(test_surface_snapshot PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Track 9 (mcp-surface-r4) WP-C: protocol robustness (malformed frames,
# -32002 gate, #644 id contract, #634 cancellation bookkeeping, surface
# filter). Separate file from test_surface_protocol.cpp so in-flight #1334
# hardening of that file never conflicts with these cases.
add_executable(test_surface_protocol_r4 test_surface_protocol_r4.cpp)
target_link_libraries(test_surface_protocol_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
    Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_surface_protocol_r4 PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_surface_protocol_r4 PRIVATE jsoncpp)
endif()
target_include_directories(test_surface_protocol_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_surface_protocol_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_surface_protocol_r4 TEST_PREFIX "test_surface_protocol_r4::")

target_link_libraries(test_surface_protocol_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Track D1 (ds41-capability-help-sync): capability surface parity gate.
# registry descriptors <-> sidecar A <-> sidecar B <-> help operator topics
# <-> MCP list_algorithms/get_algorithm_schema <-> CLI algorithms list/--schema.
# Compiles mcp_server.cpp in-process (same pattern as test_surface_parity) so
# the MCP handlers share one registry state with the assertions.
add_executable(test_capability_surface_parity test_capability_surface_parity.cpp
  ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc)
target_link_libraries(test_capability_surface_parity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_capability_surface_parity PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_capability_surface_parity PRIVATE jsoncpp)
endif()
target_include_directories(test_capability_surface_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_capability_surface_parity PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_compile_definitions(test_capability_surface_parity PRIVATE
  SICNU_TEST_CAPABILITY_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_capability_surface_parity sicnu_geo_rs_cli)
sicnu_discover_tests(test_capability_surface_parity)

target_link_libraries(test_capability_surface_parity PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Track D1: capability completeness gate (summary / failure_modes / io
# contracts, with the enumerated collection-style io.inputs exemptions).
sicnu_add_test(test_capability_completeness)
sicnu_link_jsoncpp(test_capability_completeness)

# Track I (ds41-capability-search-13): authoritative algorithm-search
# contract — golden corpus over injected + live descriptor universes,
# mutation potency, bounds/typed refusal, deterministic ordering, and
# CLI<->MCP cross-surface parity (mcp_server.cpp compiled in-process so the
# tools/call path shares one registry with the engine assertions; the CLI
# runs as a real subprocess).
add_executable(test_algorithm_search test_algorithm_search.cpp)
target_link_libraries(test_algorithm_search PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_algorithm_search PRIVATE sicnu_operators)
endif()
sicnu_link_jsoncpp(test_algorithm_search)
target_include_directories(test_algorithm_search PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_algorithm_search PRIVATE
  SICNU_TEST_SEARCH_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_algorithm_search sicnu_geo_rs_cli)
sicnu_discover_tests(test_algorithm_search)

target_link_libraries(test_algorithm_search PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Surface-11 protocol suite: progress relay, artifact_read, redaction,
# initialize negatives. Same in-process mcp_server.cpp pattern.
add_executable(test_surface_protocol test_surface_protocol.cpp)
target_link_libraries(test_surface_protocol PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
    Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_surface_protocol PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_surface_protocol PRIVATE jsoncpp)
endif()
target_include_directories(test_surface_protocol PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_surface_protocol PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_surface_protocol)

target_link_libraries(test_surface_protocol PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R18-C C03: TaskCenter progress-contract pin. TaskCenter progress is a 0..1
# fraction (rs_operator_context.h, completion stamps 1.0); the
# notifications/progress relay must emit true-scale values and honour the
# 5-point rate limiter in that domain. Same in-process harness pattern as
# test_surface_protocol.
add_executable(test_r18_c_progress_units test_r18_c_progress_units.cpp)
target_link_libraries(test_r18_c_progress_units PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r18_c_progress_units PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r18_c_progress_units PRIVATE jsoncpp)
endif()
target_include_directories(test_r18_c_progress_units PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_c_progress_units PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r18_c_progress_units)

target_link_libraries(test_r18_c_progress_units PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R18-C C05: JSON-RPC id type namespace in the cancel bookkeeping. Same
# in-process harness pattern as test_r14_C_mcp_workflow_cancel.
add_executable(test_r18_c_rpc_cancel_id_namespace test_r18_c_rpc_cancel_id_namespace.cpp)
target_link_libraries(test_r18_c_rpc_cancel_id_namespace PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r18_c_rpc_cancel_id_namespace PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r18_c_rpc_cancel_id_namespace PRIVATE jsoncpp)
endif()
target_include_directories(test_r18_c_rpc_cancel_id_namespace PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_c_rpc_cancel_id_namespace PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r18_c_rpc_cancel_id_namespace)

target_link_libraries(test_r18_c_rpc_cancel_id_namespace PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R18-C C01: discovery-surface authority (cursor typing + cross-surface
# schema parity). Same in-process harness pattern as test_surface_protocol.
add_executable(test_r18_c_surface_pagination test_r18_c_surface_pagination.cpp)
target_link_libraries(test_r18_c_surface_pagination PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r18_c_surface_pagination PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r18_c_surface_pagination PRIVATE jsoncpp)
endif()
target_include_directories(test_r18_c_surface_pagination PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_c_surface_pagination PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r18_c_surface_pagination)

target_link_libraries(test_r18_c_surface_pagination PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Surface-11 WP-H: real stdio E2E. The host binary speaks the wire protocol
# through the same mcp_server.cpp the desktop binary hosts; the test spawns
# it and drives the full agent loop twice.
add_executable(surface_mcp_host surface_mcp_host_main.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # The Pi bridge drops LD_LIBRARY_PATH before it launches this build-tree
  # host. Use the configured SDK search paths for indirect dependencies
  # (notably QtKeychain -> QtDBus) as well as for its direct dependencies.
  target_link_options(surface_mcp_host PRIVATE "LINKER:--disable-new-dtags")
endif()
target_link_libraries(surface_mcp_host PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(surface_mcp_host PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(surface_mcp_host PRIVATE jsoncpp)
endif()
# Unconditional: the fixtures replace the mcp_server.cpp / processing_job_adapter.cpp
# sources this target used to compile, so their link must not inherit a guard
# (jsoncpp is not a target on pkg-config-only distros).
target_link_libraries(surface_mcp_host PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
target_include_directories(surface_mcp_host PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)

# Every target that compiles src/agent/mcp_server.cpp in-process needs the
# agent_ops closure: the scientific:agent_session tool calls
# sicnu::agent_ops::OpsDriver::apply (review P0-3 — "OpsDriver::apply
# undefined"). test_mcp_server already lists it.
foreach(_mcp_embed test_interaction_tools test_raster_display_tools
        test_surface_parity test_capability_surface_parity test_algorithm_search
        test_surface_protocol surface_mcp_host)
  if(TARGET ${_mcp_embed})
    target_link_libraries(${_mcp_embed} PRIVATE Sicnu::agent_ops)
  endif()
endforeach()

add_executable(test_surface_e2e test_surface_e2e.cpp)
target_link_libraries(test_surface_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_compile_definitions(test_surface_e2e PRIVATE
  SICNU_TEST_SURFACE_HOST="$<TARGET_FILE:surface_mcp_host>"
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(test_surface_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
add_dependencies(test_surface_e2e surface_mcp_host)
sicnu_discover_tests(test_surface_e2e)

# Agent Tool Catalog tests
add_executable(test_agent_tool_catalog test_agent_tool_catalog.cpp)
target_link_libraries(test_agent_tool_catalog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_agent
  sicnu_processing
  sicnu_operators
  sicnu_data
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_agent_tool_catalog PRIVATE jsoncpp)
endif()
target_include_directories(test_agent_tool_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_agent_tool_catalog)

# Spatial tool framework tests (ADR 0122)
sicnu_add_test(test_spatial_tools)

# Type-fuzz gate for every SpatialToolRegistry entry (#2315 acceptance).
sicnu_add_test(test_tool_type_fuzz)

# #2316 layer-guard regressions need the app shell (the tools live in src/app).
add_executable(test_maptool_layer_guard test_maptool_layer_guard.cpp)
target_link_libraries(test_maptool_layer_guard PRIVATE
  Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui sicnu_ui_language sicnu_geo_rs_shell
  sicnu_agent sicnu_data sicnu_processing
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop> Sicnu::agent_ops)
target_include_directories(test_maptool_layer_guard PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
sicnu_link_jsoncpp(test_maptool_layer_guard)
sicnu_discover_tests(test_maptool_layer_guard RUN_SERIAL TRUE TIMEOUT 120 TEST_PREFIX "layerguard::")

# Startup-loader hostile-document regression (#2315 acceptance).
sicnu_add_test(test_startup_loaders)

# Shipped-sidecar ↔ descriptor drift gate (#707) — dedicated binary so its
# RSOperatorRegistry / AtomicAlgorithmRegistry singletons are never polluted
# by other test cases' reset() calls.
sicnu_add_test(test_algorithm_meta_drift)

# ExecutionId value type: frozen wire-form contract ("task-<id>") and the
# engine-jobId rejection semantics.
sicnu_add_test(test_execution_id)

# Output verification for committed agent outputs
add_executable(test_output_verifier test_output_verifier.cpp)
target_link_libraries(test_output_verifier PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_agent
  GDAL::GDAL
)
target_include_directories(test_output_verifier PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_verifier TEST_PREFIX "test_output_verifier::")

# Spatial Scientist 3.0 contract documents (ADR 0128) — light target, no QGIS GUI.
add_executable(test_spatial_contracts test_spatial_contracts.cpp)
target_link_libraries(test_spatial_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_agent
)
sicnu_link_jsoncpp(test_spatial_contracts)
target_include_directories(test_spatial_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spatial_contracts)

# swarm-review AG-C fix regressions (2026-11-04): vector dataset-understanding
# shape, bounded vector extent scan, malformed spectral point rejection,
# invalid-raster / 0-band guards, classification JM failure semantics,
# class_count semantics, and the preflight path heuristic.
add_executable(test_swarm_fix_agent_spatial test_swarm_fix_agent_spatial.cpp)
target_link_libraries(test_swarm_fix_agent_spatial PRIVATE
  Catch2::Catch2
  Qt6::Core
  qgis_core
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_agent_spatial)
target_include_directories(test_swarm_fix_agent_spatial PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_agent_spatial)

# Spatial Scientist 3.0 benchmark harness (Phase Q) — 100+ structured tasks.
qt_add_executable(test_spatial_scientist_benchmark
  test_spatial_scientist_benchmark.cpp
)
target_compile_definitions(test_spatial_scientist_benchmark PRIVATE
  SICNU_BENCHMARK_TASKS_JSON="${CMAKE_SOURCE_DIR}/data/benchmarks/spatial_scientist_tasks.json"
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_spatial_scientist_benchmark PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_spatial_scientist_benchmark PRIVATE jsoncpp)
endif()
target_include_directories(test_spatial_scientist_benchmark PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spatial_scientist_benchmark)


# Model catalog v2 contracts: readiness states, checksums, ranking gates
sicnu_add_test(test_model_catalog_v2)

# Platform 7.0 manifest surface: multimodal inputs, typed heads, provider
# contracts, closed-vocabulary unknown-key refusal (QtCore only).
# Fixture uses a loopback runtime.provider.url; opt in to private hosts for
# this test target only (product SSRF policy unchanged, PR-owned .cpp untouched).
sicnu_add_test(test_model_manifest7 PROPERTIES ENVIRONMENT "SICNU_HTTP_ALLOW_PRIVATE=1")

# R15-C WP-C02: registration-time cross-constraints (detection fixed-frame
# contract, square-head explicit-definition rule, heads dtype vocabulary).
# QtCore only, like the manifest tests above.
# (Restored by R18-B: these six regression files were dropped from the
# #1515 merge — the source fixes landed but their tests never did.)
sicnu_add_test(test_r15_C_manifest_contracts)

# R15-C WP-C13: publish crash-suffix adoption (companion-parked detection
# suffix, sidecar-parked raster suffix) — guard-level, no provider needed.
sicnu_add_test(test_r15_C_publish_recovery)

# R15-C WP-C11/C12: RAM admission ladder (ReduceConcurrency honored) + the
# VRAM ledger's overflow/phantom-holder/partial-release contracts.
sicnu_add_test(test_r15_C_chunk_admission)

# R15-C WP-C05/C14/C16: provider degradation diagnostics, cross-provider
# failure taxonomy, and the multi-input capability preflight.
sicnu_add_test(test_r15_C_provider_degradation)

# R15-C WP-C07: the single-input engine's per-tile coverage gate.
sicnu_add_test(test_r15_C_runtime_contracts)

# R15-C WP-C06/C08: deterministic golden contracts for the detection
# postprocess surface (pure functions — dedup key width, NMS boundaries).
sicnu_add_test(test_r15_C_detection_decode)

# Model runtime registry, ONNX provider, tile inference engine and rs:infer
# integration (needs OpenCV for the cv::dnn surface).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_model_runtime test_model_runtime.cpp)
    target_link_libraries(test_model_runtime PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_runtime)
    target_include_directories(test_model_runtime PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_runtime)

    # Platform 7.0 runtime core: TensorBlob N-D value type, failure taxonomy
    # extension, inferNamed default bridge (needs OpenCV for the cv bridge).
    add_executable(test_tensor_blob test_tensor_blob.cpp)
    target_link_libraries(test_tensor_blob PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_tensor_blob)
    target_include_directories(test_tensor_blob PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_tensor_blob)

    # Platform 7.0 device planner: inventory, VRAM ledger, admission and
    # memory-pressure eviction (injectable inventory — runs without GPUs).
    add_executable(test_device_planner test_device_planner.cpp)
    target_link_libraries(test_device_planner PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_device_planner)
    target_include_directories(test_device_planner PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_device_planner)

    # Platform 7.0 multimodal / temporal tiled inference: multi-file same-grid
    # assembly, temporal stacks, coverage gate, service routing.
    add_executable(test_multimodal_inference test_multimodal_inference.cpp)
    target_link_libraries(test_multimodal_inference PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_multimodal_inference)
    target_include_directories(test_multimodal_inference PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_multimodal_inference)

    # Platform 12.0 model ensemble: manifest contract parsing/validation,
    # member resolution, weighted_mean / weighted_vote combination against
    # hand-computed answers, uncertainty bands, atomic failure and the
    # surface exclusions.
    add_executable(test_model_ensemble test_model_ensemble.cpp)
    target_link_libraries(test_model_ensemble PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_ensemble)
    target_include_directories(test_model_ensemble PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_ensemble)

    # Platform 12.0 provider strategy: ordered fallback chain over the SAME
    # artifact — registry verdicts, typed all-fail errors and the payload /
    # provenance reporting that makes a fired fallback observable.
    add_executable(test_provider_fallback test_provider_fallback.cpp)
    target_link_libraries(test_provider_fallback PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_provider_fallback)
    target_include_directories(test_provider_fallback PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_provider_fallback)

    # Platform 12.0 session-pool concurrency stress: device pinning,
    # eviction-while-held lifetime, ledger conservation under races.
    add_executable(test_model_runtime_stress test_model_runtime_stress.cpp)
    target_link_libraries(test_model_runtime_stress PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_runtime_stress)
    target_include_directories(test_model_runtime_stress PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_runtime_stress)

    # Platform 12.0 tile geometry Oracle: byte-identical probability stacks
    # across batch/tile/overlap splits, extreme-integer refusals and the
    # terminal-OOM atomicity (no output, no sidecar, no residue).
    add_executable(test_tile_semantic_equivalence test_tile_semantic_equivalence.cpp)
    target_link_libraries(test_tile_semantic_equivalence PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_tile_semantic_equivalence)
    target_include_directories(test_tile_semantic_equivalence PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_tile_semantic_equivalence)

    # Model Runtime 8.0: CRS-aware grid authority + provenance, temporal
    # sequence lane (dynamic T, timestamps, quality masks), placement policy
    # and the Labels class remap. Fake providers + synthetic rasters — runs
    # in every OpenCV-enabled build.
    add_executable(test_model_runtime_8 test_model_runtime_8.cpp)
    target_link_libraries(test_model_runtime_8 PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_runtime_8)
    target_include_directories(test_model_runtime_8 PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_runtime_8)

    # Model Runtime 9.0: contract truth (schema ⊇ parsed params, #872 class),
    # real device inventory, per-feed preprocessing, temporal chunking,
    # feather blending, packaging identity, consumer-side provenance.
    # Fake providers + synthetic rasters — runs in every OpenCV-enabled build.
    add_executable(test_model_runtime_9 test_model_runtime_9.cpp)
    target_link_libraries(test_model_runtime_9 PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_runtime_9)
    target_include_directories(test_model_runtime_9 PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_runtime_9)

    # R32-T02 WP06 (#2089): provenance verifier Never-throws contract over
    # adversarial sidecar shapes (non-object JSON, wrong-typed grid fields).
    # Real typed API + synthetic rasters — runs in every OpenCV-enabled build.
    add_executable(test_r32_t02_provenance_verify test_r32_t02_provenance_verify.cpp)
    target_link_libraries(test_r32_t02_provenance_verify PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r32_t02_provenance_verify)
    target_include_directories(test_r32_t02_provenance_verify PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r32_t02_provenance_verify)

    # R32-T02 WP04 (#2087): detection engine streamed tile grid — checked
    # INT_MAX-near counts, giant declared-VRT admission refusal before any
    # read/forward, and small-raster tile/edge-window parity.
    add_executable(test_r32_t02_detection_tiles test_r32_t02_detection_tiles.cpp)
    target_link_libraries(test_r32_t02_detection_tiles PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r32_t02_detection_tiles)
    target_include_directories(test_r32_t02_detection_tiles PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r32_t02_detection_tiles)

    # R32-T02 WP01/WP02 (#2086): feather commit order under multi-head
    # batches that cross tile rows, and NoData-row marking (both engine
    # paths, independent per-pixel cosine oracles).
    add_executable(test_r32_t02_feather_rows test_r32_t02_feather_rows.cpp)
    target_link_libraries(test_r32_t02_feather_rows PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r32_t02_feather_rows)
    target_include_directories(test_r32_t02_feather_rows PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r32_t02_feather_rows)

    # R32-T02 WP13 (C01): TensorBlob checked element→byte capacity — the
    # {2^62} float32 byte-product wrap, factory parity, transport precision.
    add_executable(test_r32_t02_tensor_blob test_r32_t02_tensor_blob.cpp)
    target_link_libraries(test_r32_t02_tensor_blob PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r32_t02_tensor_blob)
    target_include_directories(test_r32_t02_tensor_blob PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r32_t02_tensor_blob)

    # R22-03 inference track: #1706 multi-class feather accumulator
    # regression — per-slot buffers, once-per-tile weights, argmax parity,
    # window-slide isolation, NoData verdicts, uncertainty slot.
    # Fake provider + synthetic rasters — runs in every OpenCV-enabled build.
    add_executable(test_r22_inference_feather test_r22_inference_feather.cpp)
    target_link_libraries(test_r22_inference_feather PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r22_inference_feather)
    target_include_directories(test_r22_inference_feather PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r22_inference_feather)

    # Model Runtime 8.0 WP-A: the REAL ONNX Runtime lane. Built only when the
    # ORT provider is actually compiled in — hosts without the dependency skip
    # the target entirely (honest capability gate, never a fake pass).
    if(SICNU_WITH_ONNX_RUNTIME AND ONNXRUNTIME_INCLUDE_DIR AND ONNXRUNTIME_LIBRARY)
        add_executable(test_onnxruntime_provider test_onnxruntime_provider.cpp)
        target_include_directories(test_onnxruntime_provider PRIVATE ${ONNXRUNTIME_INCLUDE_DIR})
        # The CUDA-EP presence probe calls the ORT C++ API directly.
        target_link_libraries(test_onnxruntime_provider PRIVATE ${ONNXRUNTIME_LIBRARY})
        target_link_libraries(test_onnxruntime_provider PRIVATE
            Catch2::Catch2WithMain
            Qt6::Core
            qgis_core
            sicnu_processing
            sicnu_task_center
            sicnu_operators
            ${OpenCV_LIBS}
        )
        sicnu_link_jsoncpp(test_onnxruntime_provider)
        target_include_directories(test_onnxruntime_provider PRIVATE
            ${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/tests
            ${CMAKE_BINARY_DIR}
        )
        sicnu_discover_tests(test_onnxruntime_provider)
    endif()

    # Platform 7.0 external provider contracts (same registry seam).
    add_executable(test_provider_python test_provider_python.cpp)
    target_link_libraries(test_provider_python PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_provider_python)
    target_include_directories(test_provider_python PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_provider_python)

    # R35-T02 WP01: python worker absolute read deadline (trickle / silent /
    # segmented / stderr-chatter stdlib workers in tests/data).
    add_executable(test_r35_t02_python_worker_deadline test_r35_t02_python_worker_deadline.cpp)
    target_link_libraries(test_r35_t02_python_worker_deadline PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r35_t02_python_worker_deadline)
    target_include_directories(test_r35_t02_python_worker_deadline PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r35_t02_python_worker_deadline)

    # R35-T02 WP05: typed provider manifest knobs (timeout_ms / max_body_mb)
    # at the catalog and factory entries.
    add_executable(test_r35_t02_provider_manifest_typed test_r35_t02_provider_manifest_typed.cpp)
    target_link_libraries(test_r35_t02_provider_manifest_typed PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r35_t02_provider_manifest_typed)
    target_include_directories(test_r35_t02_provider_manifest_typed PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r35_t02_provider_manifest_typed)

    if(TARGET Qt6::Network)
        add_executable(test_provider_http test_provider_http.cpp)
        target_link_libraries(test_provider_http PRIVATE
            Catch2::Catch2WithMain
            Qt6::Core
            Qt6::Network
            qgis_core
            sicnu_processing
            sicnu_task_center
            sicnu_operators
            ${OpenCV_LIBS}
        )
        sicnu_link_jsoncpp(test_provider_http)
        target_include_directories(test_provider_http PRIVATE
            ${CMAKE_SOURCE_DIR}/src
            ${CMAKE_BINARY_DIR}
        )
        sicnu_discover_tests(test_provider_http SKIP_RETURN_CODE 77)
    endif()
endif()

# Platform 4.0: failure matrix + device/pool/registry contracts
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_model_failure_matrix test_model_failure_matrix.cpp)
    target_link_libraries(test_model_failure_matrix PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_failure_matrix)
    target_include_directories(test_model_failure_matrix PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_failure_matrix)

    add_executable(test_model_tasks test_model_tasks.cpp)
    target_link_libraries(test_model_tasks PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_tasks)
    target_include_directories(test_model_tasks PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_tasks)

    # Platform 10.0: F-OPS-5 regression — grid-bounded, cancellable detection NMS.
    add_executable(test_detection_nms_10 test_detection_nms_10.cpp)
    target_link_libraries(test_detection_nms_10 PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_detection_nms_10)
    target_include_directories(test_detection_nms_10 PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_detection_nms_10)

    # R14-B: model-runtime hardening regressions (decode NaN/batch/auto,
    # NMS NaN hardening, writer clamps, TensorBlob contracts).
    add_executable(test_r14_B_detection_decode test_r14_B_detection_decode.cpp)
    target_link_libraries(test_r14_B_detection_decode PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r14_B_detection_decode)
    target_include_directories(test_r14_B_detection_decode PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r14_B_detection_decode)

    # R14-B: provider-surface regressions (inferMulti detachment, HTTP
    # dispatcher-less thread refusal, randomized VRAM ledger conservation).
    add_executable(test_r14_B_runtime_providers test_r14_B_runtime_providers.cpp)
    target_link_libraries(test_r14_B_runtime_providers PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        Qt6::Network
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r14_B_runtime_providers)
    target_include_directories(test_r14_B_runtime_providers PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r14_B_runtime_providers)

    # R14-B: tile-engine regressions (strided-head halo alignment, Mask
    # tallies, morphology re-tally + stage hygiene, channel-limit refusal).
    add_executable(test_r14_B_tile_engine test_r14_B_tile_engine.cpp)
    target_link_libraries(test_r14_B_tile_engine PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r14_B_tile_engine)
    target_include_directories(test_r14_B_tile_engine PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r14_B_tile_engine)

    # Platform 10.0: EO model platform regressions (F-OPS fixes + manifest/tasks).
    add_executable(test_eo_platform_10 test_eo_platform_10.cpp)
    target_link_libraries(test_eo_platform_10 PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_eo_platform_10)
    target_include_directories(test_eo_platform_10 PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_eo_platform_10)
endif()

# Platform 4.0: model runtime benchmark (env-gated: SICNU_MODEL_BENCH=1)
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_model_runtime_bench test_model_runtime_bench.cpp)
    # The env-gated benchmark gains an ORT-lane section when the provider is
    # compiled in (the same macro the provider body uses).
    if(SICNU_WITH_ONNX_RUNTIME AND ONNXRUNTIME_INCLUDE_DIR AND ONNXRUNTIME_LIBRARY)
        target_compile_definitions(test_model_runtime_bench PRIVATE SICNU_WITH_ONNX_RUNTIME=1)
        target_include_directories(test_model_runtime_bench PRIVATE ${ONNXRUNTIME_INCLUDE_DIR})
        # OrtGetVersionString() for the bench header.
        target_link_libraries(test_model_runtime_bench PRIVATE ${ONNXRUNTIME_LIBRARY})
    endif()
    target_link_libraries(test_model_runtime_bench PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_model_runtime_bench)
    target_include_directories(test_model_runtime_bench PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_model_runtime_bench)
endif()

# Unified datasource resolver contract (GH #560)
sicnu_add_test(test_datasource_resolver)

# GDAL error handler tests
add_executable(test_gdal_errors test_gdal_errors.cpp)
target_link_libraries(test_gdal_errors PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_errors PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_errors)

# GDAL tool wrapper tests — verify error message capture
add_executable(test_gdal_tool_wrapper test_gdal_tool_wrapper.cpp)
target_link_libraries(test_gdal_tool_wrapper PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_tool_wrapper PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_tool_wrapper)

# GDAL addo wrapper parameter tests
add_executable(test_gdaladdo_params test_gdaladdo_params.cpp)
target_link_libraries(test_gdaladdo_params PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_gdaladdo_params PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdaladdo_params)

# GDAL edit/pct2rgb/rgb2pct/gdal2xyz wrapper parameter tests
add_executable(test_gdal_edit_params test_gdal_edit_params.cpp)
target_link_libraries(test_gdal_edit_params PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_gdal_edit_params PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_edit_params)

# GDAL null band handle tests
add_executable(test_gdal_null_band test_gdal_null_band.cpp)
target_link_libraries(test_gdal_null_band PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_null_band PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_null_band)

# GDAL thread safety tests
add_executable(test_gdal_thread_safety test_gdal_thread_safety.cpp)
target_link_libraries(test_gdal_thread_safety PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_thread_safety PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_thread_safety)

# GDAL wrapper tests — verify GDAL C API wrapper
add_executable(test_gdal_wrapper test_gdal_wrapper.cpp)
target_link_libraries(test_gdal_wrapper PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_wrapper PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_wrapper)

# Out-of-core GDAL block-streaming iterator tests
add_executable(test_gdal_block_stream test_gdal_block_stream.cpp)
target_link_libraries(test_gdal_block_stream PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_block_stream PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_block_stream)

# Multi-band streaming primitives (Phase E1): BIP tile read + streaming output writer.
add_executable(test_gdal_multiband_block_stream test_gdal_multiband_block_stream.cpp)
target_link_libraries(test_gdal_multiband_block_stream PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_gdal_multiband_block_stream PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_multiband_block_stream)

# Performance benchmarks (Phase B of the perf/architecture goal). Runnable via
# ctest (small sizes) or directly with SICNU_BENCH_LARGE=1 for nightly profiling.
# Uses the standard sicnu_add_test link set (operators + task_center + resource_monitor).
sicnu_add_test(test_perf_benchmarks TIMEOUT 300 RUN_SERIAL TRUE LABELS SLOW)

# Execution & Data Plane 3.0 benchmark harness (Phase A of the execution-data-
# plane-3 epic): in-process workloads through TaskCenter/JobEngine/operators
# with JSON output (SICNU_EXEC_BENCH_OUT=<dir>) merged by scripts/perf_report.py.
# RUN_SERIAL: measures peak RSS deltas and IO counters of this process.
# The remote-source fixtures (tests/support/mini_cog_server.h) use plain
# blocking POSIX sockets; Windows lane skips these two targets (see REVIEW_LOG).
if(NOT WIN32)
sicnu_add_test(test_execution_benchmarks TIMEOUT 600 RUN_SERIAL TRUE LABELS SLOW)
endif()

# Phase B chunk execution graph contracts (Qt-free; links sicnu_runtime only).
sicnu_add_test(test_chunk_graph TIMEOUT 120)
target_link_libraries(test_chunk_graph PRIVATE sicnu_runtime)

# LSEE 10.0 external-memory contracts (scratch leases, disk tile store, tile
# checkpoint; Qt-free; links sicnu_runtime only).
sicnu_add_test(test_external_memory_10 TIMEOUT 120)
target_link_libraries(test_external_memory_10 PRIVATE sicnu_runtime)

# LSEE 10.0 scale & failure matrix (fan-out joins at 10^6 logical tiles under
# SICNU_LSEE10_STRESS, scratch storms, checkpoint restart, poison-task
# convergence). Drives the real TaskCenter/JobEngine singletons: serial.
sicnu_add_test(test_large_scale_execution_10 TIMEOUT 900 RUN_SERIAL TRUE LABELS SLOW)

# Phase D artifact identity store (Phase D of the epic). SQLite link for the
# schema-guard test's direct DB surgery; sicnu_data keeps its own PRIVATE link.
sicnu_add_test(test_artifact_store TIMEOUT 120)
target_link_libraries(test_artifact_store PRIVATE SQLite::SQLite3)

# Foundation 5.0 dataset core (ADR 0134): identity/manifest/fingerprint/
# version lifecycle/store. SQLite link mirrors test_artifact_store (the
# schema-guard test pokes the DB directly).
sicnu_add_test(test_dataset_core TIMEOUT 120)
target_link_libraries(test_dataset_core PRIVATE Sicnu::dataset SQLite::SQLite3)

# R35-T03: strict manifest decoding — wrong-typed fields fail loudly instead
# of folding to empty/0 defaults; revision 0 ("not pinned") stays legal.
sicnu_add_test(test_r35_t03_dataset_manifest TIMEOUT 120)
target_link_libraries(test_r35_t03_dataset_manifest PRIVATE Sicnu::dataset)

# R33-T03: patch admission — non-finite thresholds and checked grid counts.
sicnu_add_test(test_r33_t03_patch_budget TIMEOUT 120)
target_link_libraries(test_r33_t03_patch_budget PRIVATE Sicnu::dataset)

# Track 13 R4 dataset fingerprint determinism: checkout byte perturbation
# matrix (EOL/BOM/indent/number spelling), independent known-answer vector,
# double-run + store funnel round-trip, binary loud-failure guard.
sicnu_add_test(test_dataset_fingerprint_determinism TIMEOUT 120)
target_link_libraries(test_dataset_fingerprint_determinism PRIVATE Sicnu::dataset SQLite::SQLite3)

# Track 13 R4 split reproducibility: SplitMix64/Pcg32/seedFor known-answer
# vectors, double-run manifest digest identity, seed=0 vs seed-absence gate.
sicnu_add_test(test_split_reproducibility TIMEOUT 120)
target_link_libraries(test_split_reproducibility PRIVATE Sicnu::dataset SQLite::SQLite3)

# Track 13 R4 leakage audit coverage: constructed-leakage matrix over all
# checks, input-permutation invariance, fold honest-gaps + replay.
sicnu_add_test(test_leakage_audit_coverage TIMEOUT 120)
target_link_libraries(test_leakage_audit_coverage PRIVATE Sicnu::dataset SQLite::SQLite3)

# Track 13 R4 version migration: golden v1 fixture tripwire, foreign-version
# refusal matrix, diff ordering determinism.
sicnu_add_test(test_dataset_version_migration TIMEOUT 120)
target_link_libraries(test_dataset_version_migration PRIVATE Sicnu::dataset SQLite::SQLite3)

# Foundation 5.0 sample model / label ontology / annotation chains (ADR 0135).
sicnu_add_test(test_sample_label_annotation TIMEOUT 120)
# removeSample fault-injection regression (#1457) arms the registry directly.
target_link_libraries(test_sample_label_annotation PRIVATE Sicnu::dataset SQLite::SQLite3 sicnu_runtime)

# Foundation 5.0 deterministic splits + leakage audit + patch generator
# known-answer tests (ADR 0136, goal §19/§51).
sicnu_add_test(test_split_leakage TIMEOUT 120)
target_link_libraries(test_split_leakage PRIVATE Sicnu::dataset SQLite::SQLite3)

# MLOps 9.0 split-boundary validation: #875 regression, total config
# validation (NaN/Inf/negative/overflow), degenerate-fold refusals,
# spatiotemporal_block, bounded generation summaries.
sicnu_add_test(test_mlops9_split TIMEOUT 120)
target_link_libraries(test_mlops9_split PRIVATE Sicnu::dataset SQLite::SQLite3)

# MLOps 9.0 dataset version DAG: parent validation, ancestor walks with
# corruption detection, derive/fork; sample temporal-validity governance.
sicnu_add_test(test_mlops9_version_dag TIMEOUT 120)
target_link_libraries(test_mlops9_version_dag PRIVATE Sicnu::dataset SQLite::SQLite3)

# MLOps 9.0 evidence/matrix/replay/promotion over a real ExperimentStore.
sicnu_add_test(test_mlops9_evidence TEST_PREFIX "test_mlops9_evidence::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_mlops9_evidence PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# RS14-06 Experiment Debugger (ADR 0174): normalized run snapshots, step
# alignment, first-divergence classification over recorded evidence. The
# debugger lib carries its own deps (Sicnu::experiment/dataset/workflow);
# SQLite is listed explicitly to match the experiment-suite convention.
sicnu_add_test(test_experiment_debugger TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_experiment_debugger PRIVATE
  Sicnu::experiment_debugger Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# MLOps 9.0 scale & durability: 100k-run metadata stress, concurrent
# readers/writer, corruption refusal, injected commit-fault recovery.
# RUN_SERIAL: pays 100k single-row transactions by design.
# RUN_SERIAL TRUE is forwarded through sicnu_discover_tests as a real ctest
# test property (a target-level RUN_SERIAL would be a no-op for discovered
# tests — review round 1).
# #1363 scale budget: the [longrun] 100k case is registered TWICE from the
# same binary — the regular registration below excludes it (`~[longrun]`),
# and the LONG_RUN-labeled registration runs only it, so
#   ctest -LE LONG_RUN   # fast local/PR loop
#   ctest -L LONG_RUN    # periodic full-scale session
# both stay explainable in `ctest -N -V`.
sicnu_add_test(test_mlops9_scale TEST_SPEC "~[longrun]" TIMEOUT 900 RUN_SERIAL TRUE LABELS SLOW)
if(NOT CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE MATCHES "^Debug$")
  # Debug (+sanitizer) instrumentation pays ~3x per single-row transaction
  # and the full 100k seed blew the wall-time budget (#1363). Debug asserts
  # the same linear-cost contract at 30k; Release/RelWithDebInfo keep the
  # true product SLO shape. A LONG_RUN session restores full scale via
  # SICNU_MLOPS9_SCALE_RUNS without a rebuild (see test_mlops9_scale.cpp).
  # An EMPTY CMAKE_BUILD_TYPE compiles -O0 (Debug-like cost), so it gets the
  # reduced scale too. Multi-config generators leave CMAKE_BUILD_TYPE empty:
  # there the definition then applies to ALL their configs — accepted here
  # (conservative test scale, no CI lane uses multi-config).
  target_compile_definitions(test_mlops9_scale PRIVATE SICNU_SCALE_TEST_DEFAULT_RUNS=30000)
endif()
target_link_libraries(test_mlops9_scale PRIVATE
  Sicnu::experiment Sicnu::dataset SQLite::SQLite3 sicnu_runtime)
# sicnu_discover_tests on the existing binary (created above): the
# [longrun]-only registration carries the label so periodic full runs select
# it explicitly. Generous TIMEOUT: at 100k under sanitizers the seed alone
# was measured past 900s on loaded hosts.
sicnu_discover_tests(test_mlops9_scale
  TEST_PREFIX test_mlops9_scale_longrun::
  TEST_SPEC "[longrun]"
  LABELS LONG_RUN
  RUN_SERIAL TRUE
  TIMEOUT 2400)

# MLOps 9.0 CLI auto-recording E2E: real sicnu_geo_rs_cli subprocess with
# --experiment-record; POSIX spawn (popen) like test_cli_commands_json.
if(NOT WIN32)
add_executable(test_mlops9_cli_record test_mlops9_cli_record.cpp)
target_link_libraries(test_mlops9_cli_record PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_mlops9_cli_record PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_mlops9_cli_record PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_mlops9_cli_record sicnu_geo_rs_cli)
sicnu_discover_tests(test_mlops9_cli_record TIMEOUT 300 LABELS SLOW)
endif()


# D19 Dataset Foundry: role/catalog/feature join/QA report/foundry service.
sicnu_add_test(test_d19_dataset_foundry TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_d19_dataset_foundry PRIVATE Sicnu::dataset SQLite::SQLite3)

# D19 Scientific Benchmark Definition + headless runner + compare/service.
sicnu_add_test(test_d19_benchmark TIMEOUT 180)
target_link_libraries(test_d19_benchmark PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# R5 persistence-consistency (#1360): the agent_ops ExperimentStore sink is a
# fail-closed boundary — agentbench persist documents carry no evaluation
# protocol, so the sink must refuse with a typed reason and land nothing.
add_executable(test_agent_ops_benchmark_writer
  test_agent_ops_benchmark_writer.cpp
)
target_link_libraries(test_agent_ops_benchmark_writer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::agent_ops_ui
  Sicnu::experiment
  SQLite::SQLite3
)
target_include_directories(test_agent_ops_benchmark_writer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_ops_benchmark_writer PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_agent_ops_benchmark_writer)

sicnu_add_test(test_d19_foundry_benchmark_chain TIMEOUT 180)
target_link_libraries(test_d19_foundry_benchmark_chain PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Foundation 5.0 experiment/run identity, metrics, comparison, lineage and
# reproduction bundle (ADR 0137/0138, goal §23-§31/§51).
sicnu_add_test(test_experiment_evaluation TIMEOUT 180)
target_link_libraries(test_experiment_evaluation PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Track 11 R4 experiment-consistency oracles (#1333 known-limitations list).
# LIGHT executable on purpose — links only the science-core libs
# (experiment/dataset/data + sqlite), so the red/green loop for store-level
# contracts stays independent of the full vendored QGIS build.
qt_add_executable(test_experiment_consistency_r4 test_experiment_consistency_r4.cpp)
target_link_libraries(test_experiment_consistency_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_experiment_consistency_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_experiment_consistency_r4 TEST_PREFIX test_experiment_consistency_r4:: TIMEOUT 180)

# Track 11 R4 benchmark input-contract regressions (#1333 item 2). LIGHT —
# science-core libs only.
qt_add_executable(test_experiment_benchmark_r4 test_experiment_benchmark_r4.cpp)
target_link_libraries(test_experiment_benchmark_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_experiment_benchmark_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_experiment_benchmark_r4 TEST_PREFIX test_experiment_benchmark_r4:: TIMEOUT 180)

# Track 11 R4 lab-report markdown fence regression (#1333 item 3). LIGHT —
# bridge + science-core only.
qt_add_executable(test_experiment_bridge_r4 test_experiment_bridge_r4.cpp)
target_link_libraries(test_experiment_bridge_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::experiment_debugger
  SQLite::SQLite3
)
target_include_directories(test_experiment_bridge_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_experiment_bridge_r4 TEST_PREFIX test_experiment_bridge_r4:: TIMEOUT 180)

# Track 11 R4 studio↔store parity oracles (WP-C). LIGHT — studio projection
# + study report + science-core libs.
qt_add_executable(test_experiment_parity_r4 test_experiment_parity_r4.cpp)
target_link_libraries(test_experiment_parity_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  Sicnu::study
  Sicnu::experiment_studio
  SQLite::SQLite3
)
target_include_directories(test_experiment_parity_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_experiment_parity_r4 TEST_PREFIX test_experiment_parity_r4:: TIMEOUT 180)

# Track 11 R4 store transaction-boundary oracles (WP-E). LIGHT — science
# core + the fault registry.
qt_add_executable(test_experiment_txn_r4 test_experiment_txn_r4.cpp)
target_link_libraries(test_experiment_txn_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
  sicnu_runtime
)
target_include_directories(test_experiment_txn_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_experiment_txn_r4 TEST_PREFIX test_experiment_txn_r4:: TIMEOUT 180)

# RS14-17 reproducibility capsule: LIGHT executable on purpose — links only
# the capsule projection module + experiment/dataset (Qt/Core level). The
# default sicnu_add_test chain would drag QGIS/agent/operators into a
# pure-document contract suite.
qt_add_executable(test_experiment_capsule test_experiment_capsule.cpp)
target_link_libraries(test_experiment_capsule PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment_capsule
)
target_include_directories(test_experiment_capsule PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_experiment_capsule PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_experiment_capsule TIMEOUT 120)

# Foundation 5.0 dataset composition/label QA + the 100k metadata scale
# contract (goal §20/§37/§46/§52). RUN_SERIAL: the 100k benchmark should not
# compete with other tests for memory.
sicnu_add_test(test_dataset_quality_scale TIMEOUT 600 RUN_SERIAL TRUE LABELS SLOW)
target_link_libraries(test_dataset_quality_scale PRIVATE Sicnu::dataset SQLite::SQLite3)

# 12.0 data-foundation scale Oracle (O1): 100k-sample catalog + 10k-run
# experiment store — batch ingest, keyset-cursor paging, indexed identity
# lookup, with a structured JSON perf report emitted to
# SICNU_PERF_EVIDENCE_DIR. RUN_SERIAL: the benchmark should not compete for
# memory.
sicnu_add_test(test_data_foundation_scale TIMEOUT 900 RUN_SERIAL TRUE LABELS SLOW
  ENVIRONMENT "SICNU_PERF_EVIDENCE_DIR=${CMAKE_BINARY_DIR}/test-artifacts")
target_link_libraries(test_data_foundation_scale PRIVATE Sicnu::dataset Sicnu::experiment SQLite::SQLite3)

# 12.0 data-foundation fault Oracle (O3): deterministic mid-transaction
# failures, corrupt rows and batch-commit faults leave no partial rows or
# phantom references.
sicnu_add_test(test_store_fault_injection TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_store_fault_injection PRIVATE Sicnu::dataset Sicnu::experiment SQLite::SQLite3 sicnu_runtime)

# 12.0 GC/retention Oracle (O4): governance graph fixture proves dry-run ==
# execution and reachability; experiment run prune plan/execute equivalence.
sicnu_add_test(test_gc_retention_plan TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_gc_retention_plan PRIVATE Sicnu::data Sicnu::dataset Sicnu::experiment SQLite::SQLite3)

# Foundation 5.0 end-to-end examples (goal §54): optical classification,
# SAR pair, multimodal temporal, segmentation — small data, whole chain.
sicnu_add_test(test_dataset_e2e_examples TIMEOUT 180)
target_link_libraries(test_dataset_e2e_examples PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

sicnu_add_test(test_adversarial_m2 TIMEOUT 180)
target_link_libraries(test_adversarial_m2 PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Platform 7.0 dataset/experiment surface: split-manifest + leakage-report
# persistence, MCP tool projections, honest reproducibility levels.
sicnu_add_test(test_data_platform_surface TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_data_platform_surface PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Platform 7.0 library contracts: promotion, fold audit, facets, replay
# readiness, comparison extensions.
sicnu_add_test(test_platform7_library TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_platform7_library PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Wave 7 (#2865 companion): product-side pin of the promotion generation_config
# contract (the committed platform7 fixture predates it; fixture update owned
# by PR #2869).
sicnu_add_test(test_dataset_wave7_promotion TIMEOUT 300 LABELS SLOW
  TEST_PREFIX "test_dataset_wave7_promotion::")
target_link_libraries(test_dataset_wave7_promotion PRIVATE Sicnu::dataset SQLite::SQLite3)

# Platform 8.0 MLOps bridge core: execution→experiment lifecycle recording
# (truthful states, pins, stale reconciliation). Light target; the workflow
# adapter E2E lives in test_mlops8_e2e.
sicnu_add_test(test_mlops8_bridge TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_mlops8_bridge PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Platform 8.0 scale probe: reconcile/scan boundedness at 20k stored runs
# (RUN_SERIAL: it pays 20k single-row transactions by design).
sicnu_add_test(test_mlops8_scale TIMEOUT 900 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_mlops8_scale PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# Platform 8.0 MLOps E2E: real tracked pipelines auto-recorded into the
# ExperimentStore through the workflow→experiment adapter.
add_executable(test_mlops8_e2e test_mlops8_e2e.cpp)
target_link_libraries(test_mlops8_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::experiment_bridge
  SQLite::SQLite3
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_mlops8_e2e PRIVATE jsoncpp)
endif()
target_include_directories(test_mlops8_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mlops8_e2e TIMEOUT 600 LABELS SLOW)

# D5 Lab Report & Lineage: sicnu.labreport.v1 schema/writers plus the desktop
# lab auto-recorder end-to-end (real tracked pipelines → ExperimentStore →
# report). Same link set as test_mlops8_e2e (bridge needs workflow + jobs).
add_executable(test_lab_report test_lab_report.cpp)
target_link_libraries(test_lab_report PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::experiment_bridge
  SQLite::SQLite3
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_operators
)
if(TARGET jsoncpp)
  target_link_libraries(test_lab_report PRIVATE jsoncpp)
endif()
target_include_directories(test_lab_report PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_lab_report TIMEOUT 600 LABELS SLOW)


# Phase C fused-chain equivalence (links through sicnu_task_center which
# carries fused_chain.cpp; needs the standard set only).
sicnu_add_test(test_fused_chain TIMEOUT 300 LABELS SLOW)

# Phase F remote COG caching layer (network-free data layer; POSIX sockets
# provide the fake remote endpoint).
if(NOT WIN32)
sicnu_add_test(test_remote_source_cache TIMEOUT 180)
endif()
if(NOT WIN32)
target_include_directories(test_remote_source_cache PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(test_execution_benchmarks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endif()

# RemoteDatasetPool first-use initialization concurrency (issue #1047) —
# driven through a local GeoTIFF, so unlike test_remote_source_cache it needs
# no POSIX sockets and runs on every platform. Lean link set on purpose: the
# pool is a Qt Core + GDAL data-layer primitive; pulling the GUI stack in
# would only slow the targeted lane. Discovered under Catch2 case names (no
# TEST_PREFIX), so select with `ctest -R "RemoteDatasetPool"`.
qt_add_executable(test_remote_pool_init test_remote_pool_init.cpp)
target_link_libraries(test_remote_pool_init PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_remote_pool_init PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_remote_pool_init TIMEOUT 180)

# Phase G scheduler contracts (header-only budget2 + tests).
sicnu_add_test(test_scheduler3 TIMEOUT 120)

# Phase H GPU session plane (Qt-free; fake backend).
sicnu_add_test(test_gpu_plane TIMEOUT 120)
target_link_libraries(test_gpu_plane PRIVATE sicnu_runtime)

# Phase K worker isolation (executes the real sicnu_worker binary; RUN_SERIAL
# so SIGKILL/kill escalation never disturbs neighboring tests).
# R33-T04: worker frame typed admission + capacity recovery (WP04/05, #2125)
add_executable(sicnu_r33_t04_bad_frame_worker fixtures/r33_t04_bad_frame_worker.cpp)
sicnu_link_jsoncpp(sicnu_r33_t04_bad_frame_worker)
sicnu_add_test(test_r33_t04_worker_admission TEST_PREFIX "test_r33_t04_worker_admission::" TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
target_compile_definitions(test_r33_t04_worker_admission PRIVATE
  R33_T04_BAD_FRAME_WORKER="$<TARGET_FILE:sicnu_r33_t04_bad_frame_worker>"
)
add_dependencies(test_r33_t04_worker_admission sicnu_r33_t04_bad_frame_worker)

sicnu_add_test(test_worker_host TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
target_compile_definitions(test_worker_host PRIVATE
    SICNU_WORKER_EXE="$<TARGET_FILE:sicnu_worker>"
)
add_dependencies(test_worker_host sicnu_worker)

# Execution Plane 7.0 fault matrix (retry/routing/admission/cancel/shutdown/
# stress). RUN_SERIAL: the sticky-shutdown case must run after everything and
# the routing cases spawn real worker processes.
sicnu_add_test(test_execution_plane_7 TIMEOUT 1200 LABELS SLOW RUN_SERIAL TRUE)
target_compile_definitions(test_execution_plane_7 PRIVATE
    SICNU_WORKER_EXE="$<TARGET_FILE:sicnu_worker>"
)
add_dependencies(test_execution_plane_7 sicnu_worker)

# Execution Plane 8.0: admission scaling (indexed ready heap + bucketed
# engine queue), worker containment, retry evidence, resume identity, cache
# identity. RUN_SERIAL: stress cases share the TaskCenter/JobEngine
# singletons and measure wall-clock scaling.
sicnu_add_test(test_execution_plane_8 TIMEOUT 1200 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_execution_plane_8 PRIVATE Qt6::Test)
target_compile_definitions(test_execution_plane_8 PRIVATE
    SICNU_WORKER_EXE="$<TARGET_FILE:sicnu_worker>"
)
add_dependencies(test_execution_plane_8 sicnu_worker)

# Execution / Concurrency / Lifecycle 9.0 — structured hierarchy, transient
# child admission (#862), lifecycle-safe eventing (#860), ghost-run closure
# (#876). RUN_SERIAL: heavy concurrency cases must not share CPU/RSS with
# other heavy suites (no cross-case singleton sharing — each Catch2 case is
# its own process via catch_discover_tests).
sicnu_add_test(test_execution_plane_9 TIMEOUT 2400 LABELS SLOW RUN_SERIAL TRUE)

# Track 12 TaskCenter runtime — aging fairness, bounded pending queue,
# cancel watchdog, weight admission, execution telemetry. RUN_SERIAL:
# shares the TaskCenter/JobEngine singletons and asserts wall-clock
# ordering (aged promotion) that must not race neighboring suites.
sicnu_add_test(test_task_center_12 TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)

# Phase I persistent workspace catalog.
sicnu_add_test(test_workspace_catalog TIMEOUT 300 LABELS SLOW)
if(NOT CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE MATCHES "^Debug$")
  # #1361/#1354 review: the 100k perf case separates the product gate
  # (Release/RelWithDebInfo budgets) from Debug instrumentation cost — the
  # Debug build flags its profile so the test can carry a proportional
  # budget instead of tripping the product gate (see test_workspace_catalog.cpp).
  # An EMPTY CMAKE_BUILD_TYPE compiles -O0 (Debug-like cost) and gets the
  # Debug gate too; multi-config generators see the same as above for mlops9.
  target_compile_definitions(test_workspace_catalog PRIVATE SICNU_PERF_TEST_DEBUG_PROFILE=1)
endif()

# Workspace Governance 3.0 — persistent governance store.
sicnu_add_test(test_governance_store TIMEOUT 300 LABELS SLOW)
sicnu_add_test(test_secret_locator_store TIMEOUT 300 LABELS SLOW)

# Track 13 R4 governance mirror consistency: reference-family chain walk,
# planted dangling-reference surfacing, fingerprint lookup convention.
sicnu_add_test(test_data_governance_consistency TIMEOUT 300 LABELS SLOW)

sicnu_add_test(test_workspace_services TIMEOUT 600 LABELS SLOW)

# ADR 0224 product-contract rulings: data-layer behavior pins (EN-29-F09
# workspace save refusal, X-EN-06-F15 SourceKey auth identity).
sicnu_add_test(test_contract_rulings_w1_data TIMEOUT 300 LABELS SLOW TEST_PREFIX test_contract_rulings_w1_data::)
# Workspace Governance 3.0 — scale contract (SICNU_WS3_STRESS=1 -> 100k).
sicnu_add_test(test_workspace_stress TIMEOUT 900 LABELS SLOW RUN_SERIAL TRUE)

# Workbench 5.0 — UI scale certification (Milestone O): the governance model
# pipeline the workspace browser uses, at 10k rows by default and 100k under
# SICNU_WS3_STRESS=1. Compiles the panel translation unit for the model.
add_executable(test_ui_scale_benchmark
  test_ui_scale_benchmark.cpp
)
target_link_libraries(test_ui_scale_benchmark PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
)
target_include_directories(test_ui_scale_benchmark PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_ui_scale_benchmark PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
if(TARGET Sicnu::session_map)
  target_link_libraries(test_ui_scale_benchmark PRIVATE Sicnu::session_map)
endif()
sicnu_discover_tests(test_ui_scale_benchmark TIMEOUT 900 LABELS SLOW RUN_SERIAL TRUE)

target_link_libraries(test_ui_scale_benchmark PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
sicnu_add_test(test_governance_tools TIMEOUT 300 LABELS SLOW)

# Phase M fault injection / chaos matrix (fork + kill semantics; serial).
# fork()/waitpid()-based crash-injection fixture is POSIX-only.
if(NOT WIN32)
sicnu_add_test(test_fault_injection TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
endif()
# #706: the python-bindings smoke test existed but was registered nowhere —
# it silently never ran in any lane. Guarded on the bindings target existing.
# X-AG-01 schema drift gate (#2317): per-tool inputSchema property keys vs
# the input keys execute() actually reads, scanned mechanically over
# src/agent. Pure-repo scan — no build artifacts needed beyond python3.
set(_sicnu_py_schema_drift ${Python_EXECUTABLE})
if(NOT _sicnu_py_schema_drift)
    set(_sicnu_py_schema_drift python3)
endif()
add_test(
    NAME schema_drift_scan
    COMMAND ${_sicnu_py_schema_drift} ${CMAKE_SOURCE_DIR}/tools/schema_drift/scan_schema_drift.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(schema_drift_scan PROPERTIES TIMEOUT 120)
sicnu_set_test_env(schema_drift_scan)

if(TARGET _sicnu_operators AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/test_python_bindings.py)
    set(_sicnu_py ${Python_EXECUTABLE})
    if(NOT _sicnu_py)
        set(_sicnu_py python3)
    endif()
    add_test(
        NAME python_sdk_unit
        COMMAND ${_sicnu_py} ${CMAKE_CURRENT_SOURCE_DIR}/test_python_sdk_unit.py
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(python_sdk_unit PROPERTIES TIMEOUT 120)
    sicnu_set_test_env(python_sdk_unit)
    add_test(
        NAME python_bindings_smoke
        COMMAND ${_sicnu_py} ${CMAKE_CURRENT_SOURCE_DIR}/test_python_bindings.py
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(python_bindings_smoke PROPERTIES TIMEOUT 300 LABELS SLOW)
    sicnu_set_test_env(python_bindings_smoke)
endif()

# #1355: the GDAL_DRIVER_PATH harness policy (cmake/SicnuTestEnv.cmake) is
# CMake code, so its regression test is a CMake script test — no C++ binary.
# Unit-checks the pin policy (system /usr/lib* exclusion, prepend-or-set
# semantics, path escaping) and the generated CTestCustom.cmake artifact of
# this exact build tree.
add_test(
    NAME sicnu_env_gdal_driver_path
    COMMAND ${CMAKE_COMMAND}
        -DSRC_DIR=${CMAKE_SOURCE_DIR}
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test_sicnu_env_gdal_driver_path.cmake)
set_tests_properties(sicnu_env_gdal_driver_path PROPERTIES TIMEOUT 60)
sicnu_set_test_env(sicnu_env_gdal_driver_path)

# #706: pi/ (ADR 0122) ships bridge lifecycle regression tests as node --test
# modules (the #669 respawn/fork-loop family), but like the python-bindings
# smoke test they ran in no lane. Register them in ctest when a capable node
# is available: the test imports the .ts bridge directly, which requires
# type stripping (default-on only on node >= 22.18 / >= 23.6).
find_program(SICNU_NODE_EXECUTABLE node)
if(SICNU_NODE_EXECUTABLE AND EXISTS ${CMAKE_SOURCE_DIR}/pi/test/mcp_bridge.test.mjs)
    execute_process(
        COMMAND ${SICNU_NODE_EXECUTABLE} --version
        OUTPUT_VARIABLE _sicnu_node_version
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(_sicnu_node_version MATCHES "^v([0-9]+)\\.([0-9]+)")
        set(_sicnu_node_major ${CMAKE_MATCH_1})
        set(_sicnu_node_minor ${CMAKE_MATCH_2})
        if(_sicnu_node_major GREATER 23
           OR (_sicnu_node_major EQUAL 23 AND _sicnu_node_minor GREATER_EQUAL 6)
           OR (_sicnu_node_major EQUAL 22 AND _sicnu_node_minor GREATER_EQUAL 18))
            # swarm-review PSB-1: this block used to hand-list five suites,
            # three of which pi/test/ never shipped (prompt_templates /
            # remote_sensing_assets / scientific_workflow_compiler — only the
            # _11 variant exists), so every lane with node installed failed
            # them as "test not found"; the same hand-list omitted the six
            # real suites (no_drift, bridge_parity, r18_c_*, r21_c_*,
            # surface_snapshot — the F-PI-1 / F-PI-2 behaviour anchors), so no
            # lane ran them at all. Register the suite exactly the way
            # pi/package.json's own "test" script does: node --test expands
            # the glob itself, so the registration can neither name a file
            # that does not exist nor silently drop a suite that lands later.
            # The glob guard keeps a tree with an empty pi/test from
            # registering a command node would fail on.
            file(GLOB _sicnu_pi_suites ${CMAKE_SOURCE_DIR}/pi/test/*.test.mjs)
            if(_sicnu_pi_suites)
                add_test(
                    NAME pi_test_suite
                    COMMAND ${SICNU_NODE_EXECUTABLE} --test test/*.test.mjs
                    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/pi)
                set_tests_properties(pi_test_suite PROPERTIES TIMEOUT 300 LABELS SLOW)
                sicnu_set_test_env(pi_test_suite)
            endif()
        else()
            message(STATUS "node ${_sicnu_node_version} lacks default type stripping — pi bridge lifecycle tests skipped")
        endif()
    else()
        message(STATUS "unparseable node version '${_sicnu_node_version}' — pi bridge lifecycle tests skipped")
    endif()
    unset(_sicnu_node_version)
    unset(_sicnu_node_major)
    unset(_sicnu_node_minor)
endif()


# Resource-aware scheduler tests (Phase C): pure TaskResourceBudget unit tests +
# TaskCenter integration of the RAM-budget launch gate.
sicnu_add_test(test_task_resource_budget)
target_link_libraries(test_task_resource_budget PRIVATE Qt6::Test)

# Revision-aware execution cache (Phase F): fingerprint determinism/sensitivity +
# cache opt-in/lookup/store/invalidate/invalidation.
sicnu_add_test(test_execution_fingerprint)

# Colormap tests — verify color ramps loaded from style database
# Custom main: needs QgsApplication with correct prefix path
add_executable(test_colormap test_colormap.cpp)
target_link_libraries(test_colormap PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_colormap PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_colormap)

# Processing tests — link sicnu_processing for provider/algorithm tests
add_executable(test_processing test_processing.cpp)
target_link_libraries(test_processing PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_processing PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing)

# Algorithm organization tests — verify metadata quality
add_executable(test_algorithm_organization test_algorithm_organization.cpp)
target_link_libraries(test_algorithm_organization PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_algorithm_organization PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_algorithm_organization)

# Toolbox coverage tests — manifest-driven algorithm coverage CI gate
add_executable(test_toolbox_coverage test_toolbox_coverage.cpp)
target_link_libraries(test_toolbox_coverage PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_toolbox_coverage PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_toolbox_coverage)

add_executable(test_processing_toolbox_replacement test_processing_toolbox_replacement.cpp)
target_link_libraries(test_processing_toolbox_replacement PRIVATE
  Catch2::Catch2WithMain Qt6::Widgets qgis_core qgis_gui)
target_include_directories(test_processing_toolbox_replacement PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_processing_toolbox_replacement)

# Processing Toolbox Phase 1 Task 7 — Generic CLI shipped tools
add_executable(test_generic_cli_manifest test_generic_cli_manifest.cpp)
target_link_libraries(test_generic_cli_manifest PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_generic_cli_manifest PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_generic_cli_manifest)

# Progress dialog tests
add_executable(test_progress_dialog test_progress_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/progress_dialog.cpp
)
target_link_libraries(test_progress_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_progress_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_progress_dialog)

# Spectral profile widget tests
add_executable(test_spectral_profile_widget test_spectral_profile_widget.cpp
)
target_link_libraries(test_spectral_profile_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_spectral_profile_widget PRIVATE sicnu_runtime)
target_include_directories(test_spectral_profile_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_profile_widget)

target_link_libraries(test_spectral_profile_widget PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_spectral_profile_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# ROI statistics widget tests (#429)
add_executable(test_roi_statistics_widget test_roi_statistics_widget.cpp
)
target_link_libraries(test_roi_statistics_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_roi_statistics_widget PRIVATE sicnu_runtime)
target_include_directories(test_roi_statistics_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_roi_statistics_widget)

target_link_libraries(test_roi_statistics_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_roi_statistics_widget PRIVATE
  test_fixture_gdal_dataset_wrapper
)
# Comparison widget tests
add_executable(test_comparison_widget test_comparison_widget.cpp
)
target_link_libraries(test_comparison_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_comparison_widget PRIVATE sicnu_runtime)
target_include_directories(test_comparison_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_comparison_widget)

target_link_libraries(test_comparison_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_comparison_widget PRIVATE
  test_fixture_gdal_dataset_wrapper
)
# Panel persistence tests
add_executable(test_panel_persistence test_panel_persistence.cpp)
target_link_libraries(test_panel_persistence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_panel_persistence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_panel_persistence)

# Preferences dialog tests
add_executable(test_ui_language test_ui_language.cpp)
target_link_libraries(test_ui_language PRIVATE Catch2::Catch2WithMain sicnu_ui_language)
target_compile_definitions(test_ui_language PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
add_dependencies(test_ui_language sicnu_i18n)
sicnu_discover_tests(test_ui_language RUN_SERIAL TRUE TEST_PREFIX "ui_language::")

if(TARGET sicnu_geo_rs)
  add_executable(test_ui_language_startup test_ui_language_startup.cpp)
  target_link_libraries(test_ui_language_startup PRIVATE Catch2::Catch2WithMain Qt6::Core)
  target_compile_definitions(test_ui_language_startup PRIVATE
    SICNU_TEST_DESKTOP_EXECUTABLE="$<TARGET_FILE:sicnu_geo_rs>"
    SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
  add_dependencies(test_ui_language_startup sicnu_geo_rs sicnu_i18n)
  sicnu_discover_tests(test_ui_language_startup
    RUN_SERIAL TRUE TIMEOUT 180 LABELS SLOW TEST_PREFIX "ui_language_startup::")
endif()

add_executable(test_bilingual_delivery_ui test_bilingual_delivery_ui.cpp)
target_link_libraries(test_bilingual_delivery_ui PRIVATE
  Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui sicnu_ui_language sicnu_geo_rs_shell
  sicnu_agent sicnu_data sicnu_processing
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop> Sicnu::agent_ops)
target_include_directories(test_bilingual_delivery_ui PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
target_compile_definitions(test_bilingual_delivery_ui PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
sicnu_link_jsoncpp(test_bilingual_delivery_ui)
add_dependencies(test_bilingual_delivery_ui sicnu_i18n)
sicnu_discover_tests(test_bilingual_delivery_ui RUN_SERIAL TRUE TIMEOUT 120 TEST_PREFIX "bilingual_ui::")

add_executable(test_agent_catalog_locale test_agent_catalog_locale.cpp)
target_link_libraries(test_agent_catalog_locale PRIVATE
  Catch2::Catch2 Qt6::Core Qt6::Gui Qt6::Widgets
  qgis_core qgis_gui sicnu_geo_rs_shell sicnu_ui_language
  sicnu_agent sicnu_data sicnu_processing sicnu_task_center sicnu_operators
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop> Sicnu::agent_ops)
target_include_directories(test_agent_catalog_locale PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
target_compile_definitions(test_agent_catalog_locale PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
sicnu_link_jsoncpp(test_agent_catalog_locale)
add_dependencies(test_agent_catalog_locale sicnu_i18n)
sicnu_discover_tests(test_agent_catalog_locale
  RUN_SERIAL TRUE TIMEOUT 200 LABELS SLOW TEST_PREFIX "catalog_locale::")

add_executable(test_preferences_dialog
  test_preferences_dialog.cpp
)
target_link_libraries(test_preferences_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_preferences_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_preferences_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_preferences_dialog)

target_link_libraries(test_preferences_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Processing dialog tests
add_executable(test_processing_dialog test_processing_dialog.cpp)
target_link_libraries(test_processing_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_processing_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_dialog)

# Advanced algorithms tests
add_executable(test_advanced_algorithms test_advanced_algorithms.cpp)
target_link_libraries(test_advanced_algorithms PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_advanced_algorithms PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_advanced_algorithms)

# Data format tests (GDAL drivers)
add_executable(test_data_formats test_data_formats.cpp)
target_link_libraries(test_data_formats PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  GDAL::GDAL
)
target_include_directories(test_data_formats PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_data_formats)

# Vector layer properties tests
sicnu_add_test(test_vector_properties)

# Layer tree bridge tests
sicnu_add_test(test_layer_tree_bridge)

# Workbench 5.0 — layer state-sync contract (Milestone E)
add_executable(test_layer_sync_contract
  test_layer_sync_contract.cpp
)

target_link_libraries(test_layer_sync_contract PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_layer_sync_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_layer_sync_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_layer_sync_contract PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_layer_sync_contract)

# Change detection tests
# R33-T04: change mask final-deliverable journal binding (WP09/#2104)
add_executable(test_r33_t04_change_mask_recovery test_r33_t04_change_mask_recovery.cpp)
target_link_libraries(test_r33_t04_change_mask_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_r33_t04_change_mask_recovery)
target_include_directories(test_r33_t04_change_mask_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t04_change_mask_recovery PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r33_t04_change_mask_recovery TEST_PREFIX "test_r33_t04_change_mask_recovery::")

add_executable(test_change_detection test_change_detection.cpp)
target_link_libraries(test_change_detection PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
)
sicnu_link_jsoncpp(test_change_detection)
target_include_directories(test_change_detection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_change_detection)

# Post-classification transition matrix kernel tests
add_executable(test_post_classification_kernel test_post_classification_kernel.cpp)
target_link_libraries(test_post_classification_kernel PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_post_classification_kernel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_post_classification_kernel)

# Mosaic tests
add_executable(test_mosaic test_mosaic.cpp)
target_link_libraries(test_mosaic PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_mosaic PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mosaic)

# Processing integration tests
add_executable(test_processing_integration test_processing_integration.cpp)
target_link_libraries(test_processing_integration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_processing_integration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_integration)

# Log panel tests
add_executable(test_log_panel test_log_panel.cpp
  ${CMAKE_SOURCE_DIR}/tests/test_log_panel_main.cpp
)
# Embeds rs_empty_state_widget.cpp (its header has Q_OBJECT and the TU emits
# actionClicked). qt_standard_project_setup already turns AUTOMOC ON by
# default; state it explicitly so the build-wiring drift gate's per-target
# model (set_target_properties AUTOMOC ON) sees the moc output provider.
set_target_properties(test_log_panel PROPERTIES AUTOMOC ON)
target_link_libraries(test_log_panel PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_log_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_log_panel)

target_link_libraries(test_log_panel PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Image enhancement tests
add_executable(test_image_enhancement test_image_enhancement.cpp)
target_link_libraries(test_image_enhancement PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_image_enhancement PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_enhancement)

# Histogram equalize edge case tests
add_executable(test_histogram_equalize_edge_cases test_histogram_equalize_edge_cases.cpp)
target_link_libraries(test_histogram_equalize_edge_cases PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_histogram_equalize_edge_cases PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_histogram_equalize_edge_cases)

# Terrain analysis tests (Phase 11.2)
add_executable(test_terrain test_terrain.cpp)
target_link_libraries(test_terrain PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_terrain PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_terrain)

# Image fusion tests (Phase 11.1)
add_executable(test_image_fusion test_image_fusion.cpp)
target_link_libraries(test_image_fusion PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_image_fusion PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_fusion)

# Patch dataset GeoTIFF+Mask / COCO exporter tests
add_executable(test_patch_dataset_exporter test_patch_dataset_exporter.cpp)
target_link_libraries(test_patch_dataset_exporter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::dataset
  sicnu_processing
)
target_include_directories(test_patch_dataset_exporter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_patch_dataset_exporter)

# PCA tests
add_executable(test_pca test_pca.cpp)
target_link_libraries(test_pca PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_pca PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_pca)

# Spatial filter tests
add_executable(test_spatial_filter test_spatial_filter.cpp)
target_link_libraries(test_spatial_filter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_spatial_filter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spatial_filter)

# SAR speckle filter tests (Lee, Frost, Kuan, Gamma-MAP)
add_executable(test_speckle_filter test_speckle_filter.cpp)
target_link_libraries(test_speckle_filter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_speckle_filter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_speckle_filter)

# Georeferencer least-squares tests
add_executable(test_least_squares test_least_squares.cpp)
target_link_libraries(test_least_squares PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
)
target_include_directories(test_least_squares PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_least_squares)

# Georeferencer GCP transformer tests
add_executable(test_gcp_transformer test_gcp_transformer.cpp)
target_link_libraries(test_gcp_transformer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
)
target_include_directories(test_gcp_transformer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gcp_transformer)

# Georeferencer image warper tests (Task 11.4.2)
add_executable(test_image_warper test_image_warper.cpp)
target_link_libraries(test_image_warper PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_image_warper PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_warper)

add_executable(test_image_warper_cancel test_image_warper_cancel.cpp)
target_link_libraries(test_image_warper_cancel PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Concurrent
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_image_warper_cancel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_warper_cancel)

add_executable(test_image_warper_errors test_image_warper_errors.cpp)
target_link_libraries(test_image_warper_errors PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_image_warper_errors PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_warper_errors)

add_executable(test_warp_crs_passthrough test_warp_crs_passthrough.cpp)
target_link_libraries(test_warp_crs_passthrough PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_warp_crs_passthrough PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_warp_crs_passthrough)

# Georeferencer GCP list tests (Task 11.4.3) — signal emission, residual skip-disabled
add_executable(test_gcp_list test_gcp_list.cpp)
target_link_libraries(test_gcp_list PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_list PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gcp_list)

# Georeferencer .points v2 file tests (Task 11.4.3)
add_executable(test_gcp_points_file test_gcp_points_file.cpp)
target_link_libraries(test_gcp_points_file PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_points_file PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gcp_points_file)

# Georeferencer main window shell tests (Task 11.4.4)
add_executable(test_georef_window test_georef_window.cpp)
target_link_libraries(test_georef_window PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_georef_window PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_window PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_window)

# Dual-window redesign — I2I + I2M shell smoke tests
add_executable(test_georef_dual_window test_georef_dual_window.cpp)
target_link_libraries(test_georef_dual_window PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
  sicnu_data
)
target_include_directories(test_georef_dual_window PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_dual_window PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_dual_window)

# #33 — I2I / I2M adapters share Georeferencing Session type with independence
add_executable(test_georef_session_adapters
  test_georef_session_adapters.cpp
)
target_link_libraries(test_georef_session_adapters PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_analysis
  qgis_app_georef
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_georef_session_adapters PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_session_adapters PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_session_adapters)

target_link_libraries(test_georef_session_adapters PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Georef task list (Apply → enqueue UI)
add_executable(test_georef_task_list test_georef_task_list.cpp)
target_link_libraries(test_georef_task_list PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_georef_task_list PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_task_list PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_task_list)

# Task 5 (v1.6) — mode-aware MapCoords pick canvas
add_executable(test_pick_canvas_mode test_pick_canvas_mode.cpp)
target_link_libraries(test_pick_canvas_mode PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_pick_canvas_mode PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_pick_canvas_mode PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_pick_canvas_mode)

# GCP table widget tests (Task 11.4.6)
add_executable(test_gcp_list_widget test_gcp_list_widget.cpp)
target_link_libraries(test_gcp_list_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_list_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_gcp_list_widget PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_gcp_list_widget)

# Twin canvas sync controller tests (Task 11.4.5)
add_executable(test_twincanvas_sync test_twincanvas_sync.cpp)
target_link_libraries(test_twincanvas_sync PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_twincanvas_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_twincanvas_sync)

# Dual 1x2 viewport pan/zoom sync controller tests
add_executable(test_dual_viewport_sync
  test_dual_viewport_sync.cpp
)
target_link_libraries(test_dual_viewport_sync PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_dual_viewport_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_dual_viewport_sync)

target_link_libraries(test_dual_viewport_sync PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Swipe (curtain) comparison map tool tests
add_executable(test_swipe_map_tool test_swipe_map_tool.cpp
)
target_link_libraries(test_swipe_map_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_swipe_map_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swipe_map_tool)

target_link_libraries(test_swipe_map_tool PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Render-job settlement oracles (#1389, R6): deterministic race tests for
# layer removal vs. in-flight render jobs (swipe compare snapshot, canvas
# external-job registry, workspace settle-before-detach, willBeDeleted
# tripwires) plus preview-overwrite / session-switch churn.
add_executable(test_render_job_settlement_r6 test_render_job_settlement_r6.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_session_map_workspace.cpp
)
target_link_libraries(test_render_job_settlement_r6 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  # rs_session_map_workspace.h includes display/qgis_display_manager.h and uses
  # its demandable identifiers, so that companion body must come from the link
  # closure (build-wiring Rule 11): the embedded workspace TU alone cannot
  # provide it, and the gate rejects the target until a linked target compiles
  # qgis_display_manager.cpp.
  Sicnu::qgis_display
)
target_include_directories(test_render_job_settlement_r6 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_render_job_settlement_r6)

target_link_libraries(test_render_job_settlement_r6 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Measure map tool tests (#318)
add_executable(test_measure_tool test_measure_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/measure_tool.cpp
)
target_link_libraries(test_measure_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_measure_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_measure_tool)

# ROI spectrum tool tests (#322)
add_executable(test_roi_spectrum_tool test_roi_spectrum_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/rs_roi_spectrum_tool.cpp
)
target_link_libraries(test_roi_spectrum_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  sicnu_processing
  qgis_core
  qgis_gui
  GDAL::GDAL
)
target_include_directories(test_roi_spectrum_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_roi_spectrum_tool)

# Vector layer properties lazy statistics tests (#324)
add_executable(test_vector_layer_properties_lazy test_vector_layer_properties_lazy.cpp)
target_link_libraries(test_vector_layer_properties_lazy PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_vector_layer_properties_lazy PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/gui
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_vector_layer_properties_lazy)

# RMS scatter widget tests (Task 11.4.7)
add_executable(test_rms_scatter test_rms_scatter.cpp)
target_link_libraries(test_rms_scatter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_rms_scatter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_rms_scatter)

# Warp-in-progress UI lock tests (Task 11.4.7)
add_executable(test_georef_window_warp_lock test_georef_window_warp_lock.cpp)
target_link_libraries(test_georef_window_warp_lock PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_georef_window_warp_lock PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_window_warp_lock PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_window_warp_lock)

# Task 11.4.8 — RPC physical model transformer tests
add_executable(test_rpc_transformer test_rpc_transformer.cpp)
target_link_libraries(test_rpc_transformer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
  sicnu_data
)
target_include_directories(test_rpc_transformer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_rpc_transformer)

# Task 11.4.8 — RPC mode UI test (DEM section visibility on toggle)
add_executable(test_georef_window_rpc_mode
  test_georef_window_rpc_mode.cpp
)
target_link_libraries(test_georef_window_rpc_mode PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
  sicnu_jobs
  sicnu_data
)
target_include_directories(test_georef_window_rpc_mode PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_window_rpc_mode PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_window_rpc_mode)

target_link_libraries(test_georef_window_rpc_mode PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Task 11.5.4 — DEM Z-offset wired into RPC pipeline
add_executable(test_dem_z_offset test_dem_z_offset.cpp)
target_link_libraries(test_dem_z_offset PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_dem_z_offset PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_dem_z_offset)

# Task 11.5.5 — RPC GCP linear-bias refinement
add_executable(test_rpc_gcp_refine test_rpc_gcp_refine.cpp)
target_link_libraries(test_rpc_gcp_refine PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_rpc_gcp_refine PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_rpc_gcp_refine)

# Task 11.5.1 — CRS picker persistence + signal tests
add_executable(test_crs_picker_persists test_crs_picker_persists.cpp)
target_link_libraries(test_crs_picker_persists PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_crs_picker_persists PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_crs_picker_persists PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_crs_picker_persists)

# Task 11.6.1 — Georef session state (dirty + settings)
# Compiles session_state.cpp directly (Qt-only unit) so the test does not
# require a full qgis_app_georef link chain. Source is still in the library.
# #32 — Georeferencing Session (GCP fit + immutable warp snapshot)
add_executable(test_georeferencing_session test_georeferencing_session.cpp)
target_link_libraries(test_georeferencing_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  sicnu_jobs
  sicnu_task_center
  sicnu_workflow_runtime
  GDAL::GDAL
)
target_include_directories(test_georeferencing_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georeferencing_session PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georeferencing_session)

# #34 — SIFT / template match Task Center seams + Session thin push
add_executable(test_georef_match_task_center test_georef_match_task_center.cpp)
target_link_libraries(test_georef_match_task_center PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  sicnu_jobs
  sicnu_task_center
)
target_include_directories(test_georef_match_task_center PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_match_task_center PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_match_task_center)
target_link_libraries(test_georef_match_task_center PRIVATE Qt6::Test)

add_executable(test_georef_session_state
  test_georef_session_state.cpp
)
target_link_libraries(test_georef_session_state PRIVATE
  Catch2::Catch2WithMain
  qgis_app_georef
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
)
target_include_directories(test_georef_session_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_georef_session_state)

# Task 11.6.3 — GCP hit-test (contains)
add_executable(test_gcp_contains test_gcp_contains.cpp)
target_link_libraries(test_gcp_contains PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_contains PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_gcp_contains PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_gcp_contains)

# Task 11.5.3 — Image-to-Image mode load test
add_executable(test_image_to_image_load test_image_to_image_load.cpp)
target_link_libraries(test_image_to_image_load PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_image_to_image_load PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_image_to_image_load PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_image_to_image_load)

# Task 11.5.2 — GCP canvas item paint smoke test
add_executable(test_gcp_canvas_item test_gcp_canvas_item.cpp)
target_link_libraries(test_gcp_canvas_item PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_canvas_item PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_gcp_canvas_item PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_gcp_canvas_item)

# Task 4 (v16) — REF GCP marker CRS reprojection onto canvas destination CRS
add_executable(test_gcp_canvas_crs test_gcp_canvas_crs.cpp)
target_link_libraries(test_gcp_canvas_crs PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_gcp_canvas_crs PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_gcp_canvas_crs PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_gcp_canvas_crs)

# Task 11.5.6 — RPC golden warp regression (synthetic non-trivial RPC + DEM)
add_executable(test_rpc_golden test_rpc_golden.cpp)
target_compile_definitions(test_rpc_golden PRIVATE
  GEOREF_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data/georef")
target_link_libraries(test_rpc_golden PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_rpc_golden PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_rpc_golden)

# Task 11.5.7 — SIFT auto-match matcher tests
add_executable(test_sift_matcher test_sift_matcher.cpp)
target_link_libraries(test_sift_matcher PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  qgis_app_georef
  GDAL::GDAL
)
target_include_directories(test_sift_matcher PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
if(SICNU_HAS_OPENCV)
  target_compile_definitions(test_sift_matcher PRIVATE SICNU_HAS_OPENCV=1)
  target_link_libraries(test_sift_matcher PRIVATE ${OpenCV_LIBS})
  target_include_directories(test_sift_matcher PRIVATE ${OpenCV_INCLUDE_DIRS})
endif()
sicnu_discover_tests(test_sift_matcher)

# Phase 10A Task 10.1 — ROI collection unit tests
add_executable(test_roi_collection test_roi_collection.cpp)
target_link_libraries(test_roi_collection PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_analysis
)
target_include_directories(test_roi_collection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_roi_collection PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_roi_collection)

# Phase 10A Task 10.1 — ROI shapefile + sidecar JSON I/O tests
add_executable(test_roi_io test_roi_io.cpp)
target_link_libraries(test_roi_io PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_roi_io PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_roi_io PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_roi_io)

# Band ratio and IHS transform tests
add_executable(test_band_ratio test_band_ratio.cpp)
target_link_libraries(test_band_ratio PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
)
target_include_directories(test_band_ratio PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_band_ratio)

# Phase 10A Task 10.2 — Classification main window shell tests.
# Only built when OpenCV ml component is available (qgis_app_classify exists).
if(TARGET qgis_app_classify)
  add_executable(test_classification_task_center
    test_classification_task_center.cpp
  )
  target_link_libraries(test_classification_task_center PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_analysis
    qgis_app_classify
    Sicnu::session_map
    sicnu_jobs
    sicnu_task_center
    GDAL::GDAL
    ${OpenCV_LIBRARIES}
  sicnu_data
  )
  target_include_directories(test_classification_task_center PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_classification_task_center PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_classification_task_center)

target_link_libraries(test_classification_task_center PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Shell QObject TUs live on sicnu_geo_rs only (not qgis_app_classify) to avoid
  # MOC ODR. Full-window classify tests must compile the same shell sources here.
  # Follow-up: extract a shared OBJECT/static lib (e.g. sicnu_app_shell) once more
  # tests need this list — do not add these .cpp files to qgis_app_classify.
  add_executable(test_classification_window
    test_classification_window.cpp
  )
  target_link_libraries(test_classification_window PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_gui
    qgis_analysis
    qgis_app_classify
    Sicnu::session_map
    sicnu_jobs
    sicnu_task_center
  sicnu_data
  )
  target_include_directories(test_classification_window PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_classification_window PROPERTIES AUTOMOC ON)
  target_compile_definitions(test_classification_window PRIVATE
    SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(test_classification_window)

target_link_libraries(test_classification_window PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Phase 10A Task 10.3 — Class table widget tests.
  add_executable(test_class_table_widget test_class_table_widget.cpp
  )
  target_link_libraries(test_class_table_widget PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_analysis
    qgis_app_classify
  )
  target_include_directories(test_class_table_widget PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_class_table_widget PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_class_table_widget)

target_link_libraries(test_class_table_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Global help/tooltip/confirmation sweep — catalog entries + dialog help buttons.
  add_executable(test_global_help_tips test_global_help_tips.cpp
  )
  target_link_libraries(test_global_help_tips PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_analysis
    qgis_app_classify
   $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>)
  target_include_directories(test_global_help_tips PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_global_help_tips PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_global_help_tips)

target_link_libraries(test_global_help_tips PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # RS Studio Help System & User Guide verification suite
  add_executable(test_help_system test_help_system.cpp
   )
  target_link_libraries(test_help_system PRIVATE
    sicnu_ui_language
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    sicnu_processing
    sicnu_data
    qgis_core
    qgis_gui
  )
  target_include_directories(test_help_system PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_help_system PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_help_system)

target_link_libraries(test_help_system PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_help_system PRIVATE
  test_fixture_dialog_forms
)
  # Layout Designer & Tools verification suite
  add_executable(test_layout_designer test_layout_designer.cpp
   )
  target_link_libraries(test_layout_designer PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    sicnu_processing
    sicnu_agent
    qgis_core
    qgis_gui
  )
  target_include_directories(test_layout_designer PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_layout_designer PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_layout_designer)

target_link_libraries(test_layout_designer PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

  # Phase 10A Task 10.4 — Pixel rasterizer (geometry -> pixel index set)
  add_executable(test_pixel_rasterizer test_pixel_rasterizer.cpp)
  target_link_libraries(test_pixel_rasterizer PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    qgis_analysis
    GDAL::GDAL
  )
  target_include_directories(test_pixel_rasterizer PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_pixel_rasterizer)

  # Phase 10A Task 10.4 — ROI polygon map tool (3 clicks + dblclk -> emit)
  add_executable(test_roi_tool_polygon test_roi_tool_polygon.cpp
  )
  target_link_libraries(test_roi_tool_polygon PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_gui
    qgis_analysis
    qgis_app_classify
  )
  target_include_directories(test_roi_tool_polygon PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_roi_tool_polygon PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_roi_tool_polygon)

target_link_libraries(test_roi_tool_polygon PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Magic-wand ROI tool: roiDrawn geometry must reproduce the flooded pixels (#283).
  add_executable(test_roi_tool_magicwand test_roi_tool_magicwand.cpp
  )
  target_link_libraries(test_roi_tool_magicwand PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_gui
    qgis_analysis
    qgis_app_classify
  )
  target_include_directories(test_roi_tool_magicwand PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_roi_tool_magicwand PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_roi_tool_magicwand)

target_link_libraries(test_roi_tool_magicwand PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Phase 10A Task 10.5 — Spectral curve widget tests.
  add_executable(test_spectral_curve test_spectral_curve.cpp
  )
  target_link_libraries(test_spectral_curve PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_analysis
    qgis_app_classify
  )
  target_include_directories(test_spectral_curve PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_spectral_curve PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_spectral_curve)

target_link_libraries(test_spectral_curve PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Phase 10A Task 10.6 — Jeffries-Matusita separability tests.
  add_executable(test_jm_separability test_jm_separability.cpp)
  target_link_libraries(test_jm_separability PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_jm_separability PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_jm_separability)

  # Phase 10A Task 10.7 — Magic-wand flood-fill algorithm tests.
  add_executable(test_flood_fill test_flood_fill.cpp)
  target_link_libraries(test_flood_fill PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_flood_fill PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_flood_fill)

  # Phase 10A Task 10.8 — NormalBayes backend accuracy test.
  add_executable(test_classifier_normalbayes test_classifier_normalbayes.cpp)
  target_link_libraries(test_classifier_normalbayes PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_normalbayes PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_normalbayes)

  # Phase 10A Task 10.8 — SVM (RBF) backend accuracy test.
  add_executable(test_classifier_svm test_classifier_svm.cpp)
  target_link_libraries(test_classifier_svm PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_svm PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_svm)

  # Foundation 5.0 Milestone H — kNN + statistical backends + factory mapping.
  add_executable(test_classifier_foundation5 test_classifier_foundation5.cpp)
  target_link_libraries(test_classifier_foundation5 PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_foundation5 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_foundation5)

  # Phase 10A Task 10.8 — KMeans backend cluster-centre test.
  add_executable(test_classifier_kmeans test_classifier_kmeans.cpp)
  target_link_libraries(test_classifier_kmeans PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_kmeans PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )

  # Scientific Algorithms 7.0 — ISODATA backend tests.
  add_executable(test_classifier_isodata test_classifier_isodata.cpp)
  target_link_libraries(test_classifier_isodata PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_isodata PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_kmeans)
  sicnu_discover_tests(test_classifier_isodata)

  # OBIA Classification Optimization — RandomForest backend test.
  add_executable(test_classifier_random_forest test_classifier_random_forest.cpp)
  target_link_libraries(test_classifier_random_forest PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_random_forest PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_random_forest)

  # OBIA Classification Optimization — MLP classifier test.
  add_executable(test_classifier_mlp test_classifier_mlp.cpp)
  target_link_libraries(test_classifier_mlp PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_mlp PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_mlp)

  # OBIA Classification Optimization — MinMax feature scaler test.
  add_executable(test_feature_scaler_minmax test_feature_scaler_minmax.cpp)
  target_link_libraries(test_feature_scaler_minmax PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_feature_scaler_minmax PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_feature_scaler_minmax)

  # OBIA Classification Optimization — Hierarchy class consolidator test.
  add_executable(test_hierarchy_class_consolidator test_hierarchy_class_consolidator.cpp)
  target_link_libraries(test_hierarchy_class_consolidator PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_hierarchy_class_consolidator PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_hierarchy_class_consolidator)

  # OBIA Classification Optimization — Feature selection tree test.
  add_executable(test_feature_selection test_feature_selection.cpp)
  target_link_libraries(test_feature_selection PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_feature_selection PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_feature_selection)

  # Phase 10A review patch — stratified train/test split helper test.
  add_executable(test_stratified_split test_stratified_split.cpp)
  target_link_libraries(test_stratified_split PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_stratified_split PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_stratified_split)

  # Classification v1.1 Task 1 — feature scaler (z-score + JSON).
  add_executable(test_feature_scaler test_feature_scaler.cpp)
  target_link_libraries(test_feature_scaler PRIVATE
    Catch2::Catch2WithMain
    qgis_analysis
    Qt6::Core
    ${OpenCV_LIBS}
  )
  target_include_directories(test_feature_scaler PRIVATE
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_feature_scaler)

  # Classification v1.1 — viewport map extent → pixel window.
  add_executable(test_pixel_window test_pixel_window.cpp)
  target_link_libraries(test_pixel_window PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    GDAL::GDAL
  )
  target_include_directories(test_pixel_window PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_pixel_window)

  # Classification edge handling — NoData + user ignore values.
  add_executable(test_pixel_ignore_options test_pixel_ignore_options.cpp)
  target_link_libraries(test_pixel_ignore_options PRIVATE
    Catch2::Catch2WithMain
    qgis_analysis
    Qt6::Core
  )
  target_include_directories(test_pixel_ignore_options PRIVATE
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_pixel_ignore_options)

  # Classification workflow — .rscproj JSON project persistence.
  add_executable(test_classification_project test_classification_project.cpp)
  target_link_libraries(test_classification_project PRIVATE
    Catch2::Catch2WithMain
    qgis_analysis
    Qt6::Core
  sicnu_data
  )
  target_include_directories(test_classification_project PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classification_project)

  # Classification v1.1 — dirty flag + workflow QSettings session.
  add_executable(test_classify_session_state
    test_classify_session_state.cpp
    ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_session_state.cpp
  )
  target_link_libraries(test_classify_session_state PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
  sicnu_data
  )
  target_include_directories(test_classify_session_state PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app/classification
  )
  sicnu_discover_tests(test_classify_session_state)

  # Classification workflow — soft gates + step completion.
  add_executable(test_classify_workflow_controller test_classify_workflow_controller.cpp
    # SicnuUi chrome symbols pulled transitively via qgis_app_classify moc unit.
    # qgsclassificationmainwindow.cpp drives RsScanPool /
    # operatorPreflightSummary, both defined in the shell library.
  )
  target_link_libraries(test_classify_workflow_controller PRIVATE
    Catch2::Catch2WithMain
    qgis_app_classify
    Qt6::Core
    Qt6::Widgets
  sicnu_data
  )
  target_include_directories(test_classify_workflow_controller PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_classify_workflow_controller PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_classify_workflow_controller)

target_link_libraries(test_classify_workflow_controller PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # Phase 10A Task 10.9 — confusion matrix + Kappa accuracy assessment.
  add_executable(test_accuracy_assessment test_accuracy_assessment.cpp)
  target_link_libraries(test_accuracy_assessment PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_accuracy_assessment PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_accuracy_assessment)

  # Classification accuracy panel wiring tests (#326)
  add_executable(test_accuracy_panel_wiring test_accuracy_panel_wiring.cpp
  )
  target_link_libraries(test_accuracy_panel_wiring PRIVATE
    Catch2::Catch2
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_accuracy_panel_wiring PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_accuracy_panel_wiring)

target_link_libraries(test_accuracy_panel_wiring PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_accuracy_panel_wiring PRIVATE
  test_fixture_dialog_forms
)
  # Classification workflow — post-process pure operators (sieve/majority/clump/recode).
  add_executable(test_post_process test_post_process.cpp)
  target_link_libraries(test_post_process PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    sicnu_operators
    Qt6::Core
    Qt6::Gui
    GDAL::GDAL
    ${OpenCV_LIBS}
    ${JSONCPP_LIBRARIES}
  )
  target_include_directories(test_post_process PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_post_process)

  # Phase 10A.1.1 — Hungarian min-cost assignment (Munkres O(n^3)).
  add_executable(test_hungarian_assignment test_hungarian_assignment.cpp)
  target_link_libraries(test_hungarian_assignment PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_hungarian_assignment PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_hungarian_assignment)

  # Phase 10A.1.2 — Stratified 5-fold cross validation.
  add_executable(test_cross_validation test_cross_validation.cpp)
  target_link_libraries(test_cross_validation PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    ${OpenCV_LIBS}
  )
  target_include_directories(test_cross_validation PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_cross_validation)

  # Phase 10A.1.3 — Classifier isFitted state + save/load round-trip.
  add_executable(test_classifier_load_save test_classifier_load_save.cpp)
  target_link_libraries(test_classifier_load_save PRIVATE
    Catch2::Catch2WithMain
    qgis_core
    qgis_analysis
    Qt6::Core
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classifier_load_save PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classifier_load_save)

  # Phase 10A Task 10.8 — End-to-end classification task test.
  add_executable(test_classification_e2e test_classification_e2e.cpp
  )
  target_link_libraries(test_classification_e2e PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    qgis_app_classify
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classification_e2e PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_classification_e2e PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_classification_e2e)

target_link_libraries(test_classification_e2e PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
  # ADR 0019 S1 — unified training-sample extraction module tests.
  add_executable(test_training_data_extraction test_training_data_extraction.cpp)
  target_link_libraries(test_training_data_extraction PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_training_data_extraction PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_training_data_extraction)

  # ADR 0019 S2 — classification pipeline module tests (seam-level, no QgsTask).
  add_executable(test_classification_pipeline test_classification_pipeline.cpp)
  target_link_libraries(test_classification_pipeline PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_classification_pipeline PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_classification_pipeline)
else()
  message(STATUS "OpenCV-dependent classification tests skipped: qgis_app_classify unavailable")
endif()

# Headless MCP cartographic layout tools (Cartographic Layout Studio). This
# MCP/layout contract is OpenCV-independent and must remain registered even
# when the classification block above is unavailable.
sicnu_add_test(test_layout_tools)

# Classification & Object Intelligence 11.0 — OpenCV-free contract tests
# (class order, probability calibration, uncertainty, feature schema).
add_executable(test_class_order test_class_order.cpp)
target_link_libraries(test_class_order PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  Qt6::Core
)
target_include_directories(test_class_order PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_class_order)

add_executable(test_probability_calibration test_probability_calibration.cpp)
target_link_libraries(test_probability_calibration PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  Qt6::Core
)
target_include_directories(test_probability_calibration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_probability_calibration)

add_executable(test_uncertainty test_uncertainty.cpp)
target_link_libraries(test_uncertainty PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  Qt6::Core
)
target_include_directories(test_uncertainty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_uncertainty)

add_executable(test_feature_schema test_feature_schema.cpp)
target_link_libraries(test_feature_schema PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  Qt6::Core
)
target_include_directories(test_feature_schema PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_feature_schema)

# Phase 10B.1 — Segment data model + feature extraction tests
add_executable(test_segment_features test_segment_features.cpp)
target_link_libraries(test_segment_features PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_segment_features PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
if(SICNU_HAS_OPENCV)
  target_link_libraries(test_segment_features PRIVATE ${OpenCV_LIBS})
  target_include_directories(test_segment_features PRIVATE ${OpenCV_INCLUDE_DIRS})
endif()
sicnu_discover_tests(test_segment_features)

# Hierarchical OBIA V1 — parent-link, hierarchy, F2a, writeback (#16–#21)
add_executable(test_object_hierarchy test_object_hierarchy.cpp)
target_link_libraries(test_object_hierarchy PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_object_hierarchy PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
if(SICNU_HAS_OPENCV)
  target_link_libraries(test_object_hierarchy PRIVATE ${OpenCV_LIBS})
  target_include_directories(test_object_hierarchy PRIVATE ${OpenCV_INCLUDE_DIRS})
endif()
sicnu_discover_tests(test_object_hierarchy)

# Phase 10B.4 — OBIA classification task tests (OpenCV required)
if(SICNU_HAS_OPENCV AND TARGET qgis_app_obia)
  # #30 — OBIA flat segmentation Task Center seam
  add_executable(test_obia_task_center test_obia_task_center.cpp)
  target_link_libraries(test_obia_task_center PRIVATE
    sicnu_operators
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    qgis_app_obia
    sicnu_jobs
    sicnu_task_center
    GDAL::GDAL
    ${OpenCV_LIBRARIES}
  )
  target_include_directories(test_obia_task_center PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/app/obia
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_obia_task_center PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_obia_task_center)
  target_link_libraries(test_obia_task_center PRIVATE Qt6::Test)

  # #663 — rs:obia_* operator contract tests (engine matrix, CSV interchange,
  # interactive classify, hierarchy rehydrate).
  add_executable(test_obia_operators test_obia_operators.cpp)
  target_link_libraries(test_obia_operators PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    qgis_app_obia
    sicnu_operators
    sicnu_task_center
    GDAL::GDAL
    ${OpenCV_LIBRARIES}
  )
  target_include_directories(test_obia_operators PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_obia_operators)

  # #663 architectural guardrail: OBIA GUI stays an operator client.
  add_executable(test_obia_architecture test_obia_architecture.cpp)
  target_link_libraries(test_obia_architecture PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
  )
  target_compile_definitions(test_obia_architecture PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(test_obia_architecture)

  # Phase 10B.6 — OBIA end-to-end integration tests
  add_executable(test_obia_integration
    test_obia_integration.cpp
  )
  target_link_libraries(test_obia_integration PRIVATE
    sicnu_operators
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    qgis_analysis
    qgis_app_obia
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_obia_integration PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
    ${CMAKE_SOURCE_DIR}/src/app/obia
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_obia_integration PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_obia_integration)

target_link_libraries(test_obia_integration PRIVATE
  test_fixture_app_shell
  # same archive-order shape as test_obia_main_window below: this TU pulls
  # none of the classify members that reference GuiJobHandle/RsScanPool today,
  # so the transitive classify archive after the fixture is harmless — a
  # future reference breaks identically; fix by linking qgis_app_classify
  # before test_fixture_dialog, as test_obia_main_window does.
  test_fixture_dialog
)
  # Phase 10B.5 — OBIA main window UI smoke tests
  add_executable(test_obia_main_window
    test_obia_main_window.cpp
  )
    target_link_libraries(test_obia_main_window PRIVATE
    sicnu_operators
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    qgis_analysis
    qgis_app_obia
    sicnu_jobs
    sicnu_task_center
    # qgis_app_classify (pulled in via qgis_app_obia) references
    # WorkflowRuntime (rs_classify_workflow_bridge); resolve it here.
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_agent
    GDAL::GDAL
    ${OpenCV_LIBRARIES}
  )
  target_include_directories(test_obia_main_window PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/app/obia
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_obia_main_window PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(test_obia_main_window TIMEOUT 60)

target_link_libraries(test_obia_main_window PRIVATE
  test_fixture_app_shell
  # qgis_app_classify (transitive via qgis_app_obia; a1029d69d9) references
  # sicnu::app::GuiJobHandle / RsScanPool, whose TUs (shell/gui_job_adapter.cpp,
  # widgets/rs_scan_pool.cpp) live in test_fixture_dialog. Static archives
  # resolve left-to-right and nothing before the classify archive references
  # those symbols, so the classify archive must precede the fixture — link it
  # directly here to pin that order.
  qgis_app_classify
  test_fixture_dialog
)
  add_executable(test_obia_segmentation test_obia_segmentation.cpp)
  target_link_libraries(test_obia_segmentation PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    qgis_analysis
    qgis_app_obia
    GDAL::GDAL
    ${OpenCV_LIBS}
  )
  target_include_directories(test_obia_segmentation PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app/obia
    ${OpenCV_INCLUDE_DIRS}
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_obia_segmentation)
endif()

# ---------------------------------------------------------------------------
# Orphan tests: pipeline runner + RS/OpenCV operators (link only when deps exist)
# ---------------------------------------------------------------------------
if(TARGET sicnu_operators)
  # Pipeline runner (CLI) — needs runner sources + operators + jsoncpp
  add_executable(test_pipeline_runner
    test_pipeline_runner.cpp
    ${CMAKE_SOURCE_DIR}/src/cli/rs_pipeline_runner.cpp
  )
  target_link_libraries(test_pipeline_runner PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_python_isolated
    Sicnu::qgis_display
    Sicnu::data
    qgis_core
    qgis_gui
    GDAL::GDAL
  )
  target_include_directories(test_pipeline_runner PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(test_pipeline_runner PRIVATE
    TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
  )
  # Headless plugin hosting (ADR 0023): the runner composes PluginHost with a
  # view-less ProjectContext and a widget-free SicnuAppInterface — linked from
  # the python-host fixture when embedded-Python support is enabled (mirrors
  # plugin_host.cpp; #2996 needs-source-seam).
  if(SICNU_EMBED_PYTHON)
    target_link_libraries(test_pipeline_runner PRIVATE test_fixture_python_host)
    target_include_directories(test_pipeline_runner PRIVATE
      ${CMAKE_SOURCE_DIR}/src/core
      ${CMAKE_SOURCE_DIR}/src/app
    )
    target_compile_definitions(test_pipeline_runner PRIVATE SICNU_EMBED_PYTHON=1)
  endif()
  sicnu_link_jsoncpp(test_pipeline_runner)
  sicnu_discover_tests(test_pipeline_runner)

  # RSOperator framework unit tests (no OpenCV required)
  add_executable(test_rs_operator test_rs_operator.cpp)
  target_link_libraries(test_rs_operator PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_operators
  )
  target_include_directories(test_rs_operator PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_rs_operator)
  sicnu_discover_tests(test_rs_operator)

  # Native RS operator integration tests (registry, schema, execution on
  # synthetic rasters; OpenCV-backed cases compile out without OpenCV).
  # ADR 0019 S3 — previously an orphan file registered in no target.
  add_executable(test_rs_operators test_rs_operators.cpp)
  target_link_libraries(test_rs_operators PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_rs_operators PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_rs_operators)
  sicnu_discover_tests(test_rs_operators)

  add_executable(test_adversarial_m1 test_adversarial_m1.cpp)
  target_link_libraries(test_adversarial_m1 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_adversarial_m1 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_adversarial_m1)
  sicnu_discover_tests(test_adversarial_m1)

  # Desktop Workbench UX 4.0 — band tool operator promotions (Milestone C)
  add_executable(test_rs_band_tools_operators test_rs_band_tools_operators.cpp)
  target_link_libraries(test_rs_band_tools_operators PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_rs_band_tools_operators PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_rs_band_tools_operators)
  sicnu_discover_tests(test_rs_band_tools_operators)

  # OTB operator tests
  add_executable(test_otb_operators test_otb_operators.cpp)
  target_link_libraries(test_otb_operators PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_otb_operators PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_otb_operators)
  sicnu_discover_tests(test_otb_operators)

  # RS Operation Logger tests
  add_executable(test_operation_logger test_operation_logger.cpp)
  target_link_libraries(test_operation_logger PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_operation_logger PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_operation_logger)
  sicnu_discover_tests(test_operation_logger)

  # GDAL operator tests (orthorectification / reproject / clip / polygonize).
  # ADR 0091 — previously an orphan file registered in no target; the reproject
  # `reference` grid-alignment path and the ortho/GCP contracts need coverage.
  add_executable(test_gdal_ortho_operators test_gdal_ortho_operators.cpp)
  target_link_libraries(test_gdal_ortho_operators PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_gdal_ortho_operators PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_gdal_ortho_operators)
  sicnu_discover_tests(test_gdal_ortho_operators)

  # QA mask operator + kernel tests (Landsat QA_PIXEL / Sentinel-2 SCL /
  # generic bitmask; role-resolved QA band).
  add_executable(test_qa_mask test_qa_mask.cpp)
  target_link_libraries(test_qa_mask PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_qa_mask PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_qa_mask)
  sicnu_discover_tests(test_qa_mask)

  # Temporal (multi-date) remote sensing: core semantics, scientific operator
  # correctness, agent/registry integration.
  # Platform 3.0 SAR kernel numeric references (goal §6/§12).
  sicnu_add_test(test_sar_kernels)

  # Platform 3.0 SAR operator end-to-end (synthetic fixtures).
  sicnu_add_test(test_sar_operators)

  # SAR Radiometric State 13.0 (Track E): operator census, declared-state
  # behavioral gates, derived-product semantics, DN LUT calibration and the
  # end-to-end chain provenance oracle.
  sicnu_add_test(test_sar_radiometric_state)

  # Wave 7 (#2865 companion): the #1165 linear-power domain-assumption contract
  # for both terrain operators, including the declared-sigma0 leg that
  # rs_sar_terrain_correction missed (the committed radiometric-state file is
  # owned by PR #2871).
  sicnu_add_test(test_sar_wave7_domain_assumed
    TEST_PREFIX "test_sar_wave7_domain_assumed::")

  # Platform 3.0 feature cube contract.
  sicnu_add_test(test_feature_cube)

  # Platform 3.0 temporal fit numeric references (goal §7/§12).
  sicnu_add_test(test_temporal_fit)

  # Temporal Phenology 12.0 (WP2): day-axis smoothing kernels and gap-fill
  # provenance on irregular time axes.
  sicnu_add_test(test_temporal_irregular)

  # Platform 3.0 model library gate: every shipped manifest parses cleanly,
  # names uniquely, and carries honest template readiness.
  sicnu_add_test(test_model_library_manifests)

  # Platform 3.0 spatiotemporal observation contracts: modality vocabulary,
  # STAC multimodal ingest, product metadata population, modality preflight.
  add_executable(test_spatiotemporal_contracts test_spatiotemporal_contracts.cpp)
  target_link_libraries(test_spatiotemporal_contracts PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_spatiotemporal_contracts PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spatiotemporal_contracts)
  sicnu_discover_tests(test_spatiotemporal_contracts)

  # Temporal Platform 10.0: regular-calendar normalization, joint
  # seasonal-trend change, multi-region extraction, region features.
  add_executable(test_temporal_calendar test_temporal_calendar.cpp)
  target_link_libraries(test_temporal_calendar PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_calendar PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_calendar)
  sicnu_discover_tests(test_temporal_calendar)

  add_executable(test_temporal_change test_temporal_change.cpp)
  target_link_libraries(test_temporal_change PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_change PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_change)
  sicnu_discover_tests(test_temporal_change)

  # Temporal Intelligence 11.0: attribution/model-selection, uncertainty and
  # phenology-2.0 kernels over the shared synthetic corpus helper.
  add_executable(test_temporal_selection test_temporal_selection.cpp)
  target_link_libraries(test_temporal_selection PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_selection PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_selection)
  sicnu_discover_tests(test_temporal_selection)

  add_executable(test_temporal_uncertainty test_temporal_uncertainty.cpp)
  target_link_libraries(test_temporal_uncertainty PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_uncertainty PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_uncertainty)
  sicnu_discover_tests(test_temporal_uncertainty)

  add_executable(test_temporal_phenology_multi test_temporal_phenology_multi.cpp)
  target_link_libraries(test_temporal_phenology_multi PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_phenology_multi PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_phenology_multi)
  sicnu_discover_tests(test_temporal_phenology_multi)

  add_executable(test_temporal_operators_ti11 test_temporal_operators_ti11.cpp)
  target_link_libraries(test_temporal_operators_ti11 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_temporal_operators_ti11 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_operators_ti11)
  sicnu_discover_tests(test_temporal_operators_ti11)

  add_executable(test_temporal_regions test_temporal_regions.cpp)
  target_link_libraries(test_temporal_regions PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_regions PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_regions)
  sicnu_discover_tests(test_temporal_regions)

  add_executable(test_temporal_operators_10 test_temporal_operators_10.cpp)
  target_link_libraries(test_temporal_operators_10 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_temporal_operators_10 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_operators_10)
  sicnu_discover_tests(test_temporal_operators_10)

  add_executable(test_temporal_core test_temporal_core.cpp)
  target_link_libraries(test_temporal_core PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_core PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_core)
  sicnu_discover_tests(test_temporal_core)

  add_executable(test_temporal_algorithms test_temporal_algorithms.cpp)
  target_link_libraries(test_temporal_algorithms PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    Sicnu::data
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_temporal_algorithms PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_algorithms)
  sicnu_discover_tests(test_temporal_algorithms)

  # Temporal workspace: DataManager records, STAC ingestion, execution cache.
  add_executable(test_temporal_workspace test_temporal_workspace.cpp)
  target_link_libraries(test_temporal_workspace PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Xml
    Sicnu::data
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_temporal_workspace PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_workspace)
  sicnu_discover_tests(test_temporal_workspace)

  add_executable(test_temporal_agent_tools test_temporal_agent_tools.cpp)
  target_link_libraries(test_temporal_agent_tools PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    Sicnu::data
    sicnu_processing
    sicnu_operators
    sicnu_agent
    GDAL::GDAL
  )
  target_include_directories(test_temporal_agent_tools PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_temporal_agent_tools)
  sicnu_discover_tests(test_temporal_agent_tools)

  # MNF transform tests - kernel (SNR ordering, signal recovery) + operator.
  add_executable(test_mnf test_mnf.cpp)
  target_link_libraries(test_mnf PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_mnf PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_mnf)
  sicnu_discover_tests(test_mnf)

  # Linear spectral unmixing tests - kernel (abundance recovery, error) + operator.
  add_executable(test_spectral_unmixing test_spectral_unmixing.cpp)
  target_link_libraries(test_spectral_unmixing PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_spectral_unmixing PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_unmixing)
  sicnu_discover_tests(test_spectral_unmixing)

  # RX anomaly detection tests - kernel (outlier flagging) + operator.
  add_executable(test_spectral_anomaly test_spectral_anomaly.cpp)
  target_link_libraries(test_spectral_anomaly PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_spectral_anomaly PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_anomaly)
  sicnu_discover_tests(test_spectral_anomaly)

  # Spectral resampling tests - kernel (interpolation, guards) + operator.
  add_executable(test_spectral_resampling test_spectral_resampling.cpp)
  target_link_libraries(test_spectral_resampling PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_spectral_resampling PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_resampling)
  sicnu_discover_tests(test_spectral_resampling)

  # Endmember extraction (PPI) tests - kernel (vertex recovery) + operator.
  add_executable(test_endmember_extraction test_endmember_extraction.cpp)
  target_link_libraries(test_endmember_extraction PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_endmember_extraction PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_endmember_extraction)
  sicnu_discover_tests(test_endmember_extraction)

  # Spectral Intelligence 11.0: dual-window local RX (kernel known answers).
  add_executable(test_spectral_local_rx test_spectral_local_rx.cpp)
  target_link_libraries(test_spectral_local_rx PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
  )
  target_include_directories(test_spectral_local_rx PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_local_rx)
  sicnu_discover_tests(test_spectral_local_rx)

  # Spectral Intelligence 11.0: sparse (L1/non-negative) unmixing closed forms.
  add_executable(test_spectral_sparse_unmixing test_spectral_sparse_unmixing.cpp)
  target_link_libraries(test_spectral_sparse_unmixing PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
  )
  target_include_directories(test_spectral_sparse_unmixing PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_sparse_unmixing)
  sicnu_discover_tests(test_spectral_sparse_unmixing)

  # Spectral Intelligence 11.0: SID-SAM hybrid similarity closed forms.
  add_executable(test_spectral_hybrid_similarity test_spectral_hybrid_similarity.cpp)
  target_link_libraries(test_spectral_hybrid_similarity PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
  )
  target_include_directories(test_spectral_hybrid_similarity PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_hybrid_similarity)
  sicnu_discover_tests(test_spectral_hybrid_similarity)

  # Spectral Intelligence 11.0: endmember analysis (reduction, angle matrix,
  # sensor projection on the master resampling seam).
  add_executable(test_endmember_analysis test_endmember_analysis.cpp)
  target_link_libraries(test_endmember_analysis PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
  )
  target_include_directories(test_endmember_analysis PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_endmember_analysis)
  sicnu_discover_tests(test_endmember_analysis)

  # Spectral Intelligence 11.0: 256-1024 band scale evidence (closed forms,
  # determinism, memory-bound refusals; wall-clock is never a gate).
  add_executable(test_spectral_scale test_spectral_scale.cpp)
  target_link_libraries(test_spectral_scale PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_processing
  )
  target_include_directories(test_spectral_scale PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_spectral_scale)

  # Spectral Intelligence 11.0: end-to-end artifact chain over the registry
  # (PPI table -> endmember analysis -> sparse unmixing; local RX; hybrid
  # similarity) with provenance custody assertions at every hop.
  add_executable(test_spectral_pipeline_11 test_spectral_pipeline_11.cpp)
  target_link_libraries(test_spectral_pipeline_11 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    qgis_core
    sicnu_processing
    sicnu_operators
    GDAL::GDAL
  )
  target_include_directories(test_spectral_pipeline_11 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_spectral_pipeline_11)
  sicnu_discover_tests(test_spectral_pipeline_11)

  # Spectral Workbench 11 panel: offscreen widget test (compiles the widget
  # TU directly, mirroring the test_spectral_profile_widget pattern).
  add_executable(test_spectral_workbench_panel test_spectral_workbench_panel.cpp
  )
  target_link_libraries(test_spectral_workbench_panel PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    sicnu_processing
  )
  target_include_directories(test_spectral_workbench_panel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_spectral_workbench_panel)

target_link_libraries(test_spectral_workbench_panel PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

  # Spectral library domain tests - JSON round-trip, malformed input.
  add_executable(test_spectral_library test_spectral_library.cpp)
  target_link_libraries(test_spectral_library PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_core
    sicnu_processing
  )
  target_include_directories(test_spectral_library PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_spectral_library)

  # Built-in spectral library data contract (D12): strict validation of the
  # shipped data/spectral/ deliverable, provenance/LICENSES drift guards,
  # material-prior queries, sensor resampling and SAM/SID smoke matching.
  add_executable(test_spectral_library_data test_spectral_library_data.cpp)
  target_link_libraries(test_spectral_library_data PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_processing
  )
  target_include_directories(test_spectral_library_data PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(test_spectral_library_data PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(test_spectral_library_data)

  # ROI mean spectrum tests - mean/stddev over a polygon, wavelengths, guards.
  add_executable(test_spectral_roi test_spectral_roi.cpp)
  target_link_libraries(test_spectral_roi PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_processing
    GDAL::GDAL
  )
  target_include_directories(test_spectral_roi PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_spectral_roi)

  # OpenCV-backed operators (only when OpenCV operators were compiled in)
  if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
    add_executable(test_opencv_operators test_opencv_operators.cpp)
    target_link_libraries(test_opencv_operators PRIVATE
      Catch2::Catch2WithMain
      Qt6::Core
      sicnu_operators
      sicnu_processing
      GDAL::GDAL
      ${OpenCV_LIBS}
    )
    target_include_directories(test_opencv_operators PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_BINARY_DIR}
      ${OpenCV_INCLUDE_DIRS}
    )
    sicnu_link_jsoncpp(test_opencv_operators)
    sicnu_discover_tests(test_opencv_operators)
  endif()
endif()

# Phase 10B.3 — Simple segmenter fallback tests
add_executable(test_simple_segmenter test_simple_segmenter.cpp)
target_link_libraries(test_simple_segmenter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_simple_segmenter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_simple_segmenter)

# Phase 10B.2 — OTB segmentation parameter tests
add_executable(test_otb_segmentation_params test_otb_segmentation_params.cpp)
target_link_libraries(test_otb_segmentation_params PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_otb_segmentation_params PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_otb_segmentation_params)

# Processing Toolbox Phase 1 Task 4 — new OTB algorithm parameter tests
add_executable(test_otb_new_algorithms_params test_otb_new_algorithms_params.cpp)
target_link_libraries(test_otb_new_algorithms_params PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_otb_new_algorithms_params PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_otb_new_algorithms_params)

# Processing Toolbox Phase 1 Task 5 — OTB info upgrades + stereo rectification
add_executable(test_otb_info_upgrades test_otb_info_upgrades.cpp)
target_link_libraries(test_otb_info_upgrades PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_otb_info_upgrades PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_otb_info_upgrades)

# Comprehensive hooks test suite — 100% branch coverage for all hooks
add_executable(test_hooks_comprehensive test_hooks_comprehensive.cpp)
target_link_libraries(test_hooks_comprehensive PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_analysis
  qgis_app_georef
)
target_include_directories(test_hooks_comprehensive PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_hooks_comprehensive PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_hooks_comprehensive)

# Histogram Widget tests — data structures + widget-level scan behavior
# (Workbench 9.0 M0: failed GDALOpen must surface an error on the GUI thread)
add_executable(test_histogram_widget
  test_histogram_widget.cpp
)
target_link_libraries(test_histogram_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  GDAL::GDAL
)
target_include_directories(test_histogram_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_histogram_widget PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_histogram_widget)

target_link_libraries(test_histogram_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Display stretch core — pure resolve + port apply (no GUI)
add_executable(test_display_stretch
  test_display_stretch.cpp
)
target_link_libraries(test_display_stretch PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_display_stretch PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_display_stretch)

target_link_libraries(test_display_stretch PRIVATE
  test_fixture_display_stretch
)

# Display stretch panel — algorithm switch / deleted-layer safety (UAF regression)
add_executable(test_histogram_stretch_widget
  test_histogram_stretch_widget.cpp
)
target_link_libraries(test_histogram_stretch_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  GDAL::GDAL
)
target_include_directories(test_histogram_stretch_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_histogram_stretch_widget PROPERTIES AUTOMOC ON)
target_compile_definitions(test_histogram_stretch_widget PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
add_dependencies(test_histogram_stretch_widget sicnu_i18n)
sicnu_discover_tests(test_histogram_stretch_widget)

target_link_libraries(test_histogram_stretch_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_histogram_stretch_widget PRIVATE
  test_fixture_display_stretch
)

target_link_libraries(test_histogram_stretch_widget PRIVATE
  test_fixture_dialog_forms
)

# Guided Workflow Widget tests — the LabSpec data layer AND the widget's own
# session-boundary state machine. The widget-level tests construct the real
# widget offscreen, so the target also compiles the widget + GuiJobHandle and
# links sicnu_task_center (GuiJobHandle's default TaskCenter) plus the QGIS
# headers pulled in by the main_window.h include chain.
add_executable(test_guided_workflow_widget test_guided_workflow_widget.cpp
)
target_link_libraries(test_guided_workflow_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_task_center
  jsoncpp
  sicnu_agent
)
target_include_directories(test_guided_workflow_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_guided_workflow_widget PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_guided_workflow_widget PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_guided_workflow_widget)

target_link_libraries(test_guided_workflow_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# LabSpec drift guards: shipped labs vs the Processing Registry (operator ids,
# param schemas, grading refs, generated docs). Full processing stack needed.
sicnu_add_test(test_labspec)
target_link_libraries(test_labspec PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_sources(test_labspec PRIVATE
)

sicnu_add_qgis_gui_contract_test(test_stac_item_list_model)
sicnu_add_qgis_gui_contract_test(test_stac_object_details_dialog)

# STAC Client tests
add_executable(test_stac_client
  test_stac_client.cpp
)
target_link_libraries(test_stac_client PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
)
target_include_directories(test_stac_client PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# StacClient has Q_OBJECT — needs AUTOMOC
set_target_properties(test_stac_client PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_stac_client)

target_link_libraries(test_stac_client PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# GDAL Safe Call tests
add_executable(test_gdal_safe_call test_gdal_safe_call.cpp)
target_link_libraries(test_gdal_safe_call PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  GDAL::GDAL
)
target_include_directories(test_gdal_safe_call PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_gdal_safe_call)

# Input Validator tests
add_executable(test_input_validator test_input_validator.cpp)
target_link_libraries(test_input_validator PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_processing
)
target_include_directories(test_input_validator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_input_validator)

# X-TE-01-F08: test_processing_dialogs was a retired fixture whose only
# case SKIPped — registration and file removed; real coverage lives in
# test_processing_dialog.cpp and the dialog-specific suites.

# Dialog Edge Cases tests
add_executable(test_dialog_edge_cases test_dialog_edge_cases.cpp)
target_link_libraries(test_dialog_edge_cases PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_data
)
target_include_directories(test_dialog_edge_cases PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_dialog_edge_cases)

# Raster processing dialog base — run lifecycle (JobEngine-backed)
sicnu_add_dialog_test(test_raster_processing_dialog_base
  MAIN_SOURCE test_raster_processing_dialog_base_main.cpp
)

# Workflow engine runtime smoke test (Qt-free headers; may link Qt6::Core via sicnu_operators)
# Band selection / library selection operators (Hyperspectral Platform
# 10.0 work packages F/G): wavelength-window picks with unit normalization,
# bad-band exclusion, material filters and near-duplicate QA.
add_executable(test_spectral_selection test_spectral_selection.cpp)
target_link_libraries(test_spectral_selection PRIVATE
  Catch2::Catch2WithMain
sicnu_operators
sicnu_processing
  Qt6::Core
  qgis_core
  GDAL::GDAL
)
if(TARGET jsoncpp)
target_link_libraries(test_spectral_selection PRIVATE jsoncpp)
endif()
target_include_directories(test_spectral_selection PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_spectral_selection)

if(TARGET sicnu_workflow)
  add_executable(test_workflow_runtime test_workflow_runtime.cpp)
  target_link_libraries(test_workflow_runtime PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    sicnu_agent
    Sicnu::data
    Qt6::Core
    Qt6::Gui
    qgis_core
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(test_workflow_runtime PRIVATE jsoncpp)
  endif()
  target_include_directories(test_workflow_runtime PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
  sicnu_discover_tests(test_workflow_runtime)

  # Spectral pipeline (Hyperspectral Platform 10.0): PPI -> unmixing/SAM in
  # one workflow through placeholder-bound spectral-table artifacts, plus the
  # shared reference seam's typed refusals.
  add_executable(test_spectral_pipeline test_spectral_pipeline.cpp)
  target_link_libraries(test_spectral_pipeline PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    Sicnu::data
    Qt6::Core
    qgis_core
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(test_spectral_pipeline PRIVATE jsoncpp)
  endif()
  target_include_directories(test_spectral_pipeline PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
  sicnu_discover_tests(test_spectral_pipeline)

  add_executable(test_workflow_cancel test_workflow_cancel.cpp)
  target_link_libraries(test_workflow_cancel PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    sicnu_agent
    Sicnu::data
    Qt6::Core
    Qt6::Gui
    qgis_core
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(test_workflow_cancel PRIVATE jsoncpp)
  endif()
  target_include_directories(test_workflow_cancel PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
  sicnu_discover_tests(test_workflow_cancel)

  add_executable(test_workflow_execution_plane test_workflow_execution_plane.cpp)
  target_link_libraries(test_workflow_execution_plane PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    sicnu_agent
    Sicnu::data
    Qt6::Core
    Qt6::Gui
    qgis_core
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(test_workflow_execution_plane PRIVATE jsoncpp)
  elseif(JSONCPP_LIBRARIES)
    target_include_directories(test_workflow_execution_plane PRIVATE ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(test_workflow_execution_plane PRIVATE ${JSONCPP_LIBRARIES})
  endif()
  target_include_directories(test_workflow_execution_plane PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_workflow_execution_plane)

endif()

# JobEngine scheduling tests (submit/cancel/workers + RSOperator execution)
if(TARGET sicnu_jobs)
  add_executable(test_job_engine test_job_engine.cpp)
  target_link_libraries(test_job_engine PRIVATE Catch2::Catch2WithMain sicnu_jobs)
  if(TARGET sicnu_operators)
    target_link_libraries(test_job_engine PRIVATE sicnu_operators)
  endif()
  target_include_directories(test_job_engine PRIVATE ${CMAKE_SOURCE_DIR}/src)
  sicnu_discover_tests(test_job_engine)

  # R30-T04 WP02/D1: host-thread lane Pending/Running/Abandoned state
  # contract with controlled interleavings (needs a live QCoreApplication,
  # unlike the Qt-free test_job_engine binary).
  add_executable(test_r30_t04_host_lane test_r30_t04_host_lane.cpp)
  target_link_libraries(test_r30_t04_host_lane PRIVATE
    Catch2::Catch2WithMain Qt6::Core sicnu_jobs)
  if(TARGET sicnu_operators)
    target_link_libraries(test_r30_t04_host_lane PRIVATE sicnu_operators)
  endif()
  target_include_directories(test_r30_t04_host_lane PRIVATE ${CMAKE_SOURCE_DIR}/src)
  sicnu_discover_tests(test_r30_t04_host_lane)
endif()

# Data source provider tests — GDAL raster + OGR vector structural resolution
qt_add_executable(test_data_source_providers
  test_data_source_providers.cpp
)
target_link_libraries(test_data_source_providers PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_data_source_providers PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_source_providers)

# OCR P1 #2790/#2791 — GDAL safe-open gate vs nested /vsicurl/ and
# /vsicurl_streaming/ spellings (loopback-only behavioral proof).
qt_add_executable(test_data_providers_ocr_p1_2790
  test_data_providers_ocr_p1_2790.cpp
)
target_link_libraries(test_data_providers_ocr_p1_2790 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Network
  sicnu_data
)
target_include_directories(test_data_providers_ocr_p1_2790 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_providers_ocr_p1_2790 TEST_PREFIX "test_data_providers_ocr_p1_2790::")

qt_add_executable(test_data_providers_ocr_p1_2791
  test_data_providers_ocr_p1_2791.cpp
)
target_link_libraries(test_data_providers_ocr_p1_2791 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Network
  sicnu_data
)
target_include_directories(test_data_providers_ocr_p1_2791 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_providers_ocr_p1_2791 TEST_PREFIX "test_data_providers_ocr_p1_2791::")

# OCR P1 #2778 — the unguarded CPL HTTP path must enforce the byte budget
# during the transfer (loopback fixture with byte accounting).
sicnu_add_io_test(test_io_remote_ocr_p1_2778 SKIP_RETURN_CODE 77)
target_sources(test_io_remote_ocr_p1_2778 PRIVATE support/http_range_server.cpp)

# OCR P1 #2846 — parse-side body/DOCTYPE/depth gates for the registration
# probe's capabilities parsing.
qt_add_executable(test_remote_map_parser_ocr_p1_2846
  test_remote_map_parser_ocr_p1_2846.cpp
)
target_link_libraries(test_remote_map_parser_ocr_p1_2846 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
)
target_include_directories(test_remote_map_parser_ocr_p1_2846 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_remote_map_parser_ocr_p1_2846 TEST_PREFIX "test_remote_map_parser_ocr_p1_2846::")

# OCR P1 #2779/#2780/#2781 — WMS capabilities receive-stage byte cap,
# WMS-T single-instant time, and WMTS empty TileMatrixSet rejection.
qt_add_executable(test_wms_capabilities_ocr_p1_2779
  test_wms_capabilities_ocr_p1_2779.cpp
)
target_link_libraries(test_wms_capabilities_ocr_p1_2779 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)
target_include_directories(test_wms_capabilities_ocr_p1_2779 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_wms_capabilities_ocr_p1_2779 TEST_PREFIX "test_wms_capabilities_ocr_p1_2779::")

qt_add_executable(test_wms_provider_ocr_p1_2780
  test_wms_provider_ocr_p1_2780.cpp
)
target_link_libraries(test_wms_provider_ocr_p1_2780 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)
target_include_directories(test_wms_provider_ocr_p1_2780 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_wms_provider_ocr_p1_2780 TEST_PREFIX "test_wms_provider_ocr_p1_2780::")

# ADR 0224 product-contract rulings: WMS response caps (EN-20-F11).
qt_add_executable(test_contract_rulings_w1_wms
  test_contract_rulings_w1_wms.cpp
)
target_link_libraries(test_contract_rulings_w1_wms PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_contract_rulings_w1_wms PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_contract_rulings_w1_wms PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_contract_rulings_w1_wms PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_contract_rulings_w1_wms TEST_PREFIX test_contract_rulings_w1_wms::)

qt_add_executable(test_wms_provider_ocr_p1_2781
  test_wms_provider_ocr_p1_2781.cpp
)
target_link_libraries(test_wms_provider_ocr_p1_2781 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)
target_include_directories(test_wms_provider_ocr_p1_2781 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_wms_provider_ocr_p1_2781 TEST_PREFIX "test_wms_provider_ocr_p1_2781::")

qt_add_executable(test_wms_redirect_ocr_p1_2844
  test_wms_redirect_ocr_p1_2844.cpp
)
target_link_libraries(test_wms_redirect_ocr_p1_2844 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)
target_include_directories(test_wms_redirect_ocr_p1_2844 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_wms_redirect_ocr_p1_2844 TEST_PREFIX "test_wms_redirect_ocr_p1_2844::")

# OCR P1 #2776/#2849 — URL redaction through sicnu::url::redact() at the
# probe output and the governance persistence sinks.
qt_add_executable(test_geospatial_probe_ocr_p1_2776
  test_geospatial_probe_ocr_p1_2776.cpp
)
target_sources(test_geospatial_probe_ocr_p1_2776 PRIVATE support/http_range_server.cpp)
target_link_libraries(test_geospatial_probe_ocr_p1_2776 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::Geospatial
)
target_include_directories(test_geospatial_probe_ocr_p1_2776 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_geospatial_probe_ocr_p1_2776 TEST_PREFIX "test_geospatial_probe_ocr_p1_2776::")

sicnu_add_test(test_governance_ocr_p1_2849 TIMEOUT 300 LABELS SLOW)

# QGIS Display Manager tests — independent QGIS layer instances per Data Asset
qt_add_executable(test_qgis_display_manager
  test_qgis_display_manager.cpp
)
target_link_libraries(test_qgis_display_manager PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_qgis_display_manager PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_qgis_display_manager)

target_link_libraries(test_qgis_display_manager PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# LayerManager compatibility facade — one legacy load seam into project data/display
qt_add_executable(test_active_view_host_data_context
  test_active_view_host_data_context.cpp
)
target_link_libraries(test_active_view_host_data_context PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_active_view_host_data_context PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_active_view_host_data_context)

target_link_libraries(test_active_view_host_data_context PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
qt_add_executable(test_active_view_host_viewport
  test_active_view_host_viewport.cpp
)
target_link_libraries(test_active_view_host_viewport PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_active_view_host_viewport PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_active_view_host_viewport)

target_link_libraries(test_active_view_host_viewport PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# pi-acceptance-partial-rows-202612: direct regression for the visible-row
# harness workaround — displayAsset itself must schedule the first render.
qt_add_executable(test_active_view_host_refresh
  test_active_view_host_refresh.cpp
)
target_link_libraries(test_active_view_host_refresh PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  GDAL::GDAL
  test_fixture_app_shell
  test_fixture_dialog
)
target_include_directories(test_active_view_host_refresh PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_active_view_host_refresh TEST_PREFIX "test_active_view_host_refresh::")

qt_add_executable(test_workflow_session_controller
  test_workflow_session_controller.cpp
)
target_link_libraries(test_workflow_session_controller PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_core
  Sicnu::data
  Sicnu::help
)
target_include_directories(test_workflow_session_controller PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/workflow
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_session_controller)

target_link_libraries(test_workflow_session_controller PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_workflow_session_controller PRIVATE
  test_fixture_workflow_canvas
)

qt_add_executable(test_classify_workflow_bridge
  test_classify_workflow_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_workflow_bridge.cpp
)
target_link_libraries(test_classify_workflow_bridge PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
)
target_include_directories(test_classify_workflow_bridge PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/workflow
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_classify_workflow_bridge)

target_link_libraries(test_classify_workflow_bridge PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

if(SICNU_EMBED_PYTHON)
# Test fixture library (test-build-debt track, #2996 needs-source-seam): the
# python-host lane compiled these six production TUs into every one of its
# targets. One fixture builds them once; the lane targets link it. The
# SICNU_EMBED_PYTHON=1 definition rides the fixture PUBLICly because
# rs_pipeline_runner.cpp (and plugin_host.cpp) switch on it — the same
# definition the consumers previously compiled these TUs with on this lane.
qt6_wrap_cpp(TEST_FIXTURE_PYTHON_HOST_MOC_SRCS
  ${CMAKE_SOURCE_DIR}/src/python/qgis_python.h
  ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_api.h
  ${CMAKE_SOURCE_DIR}/src/app/python/sicnu_app_interface.h
  ${CMAKE_SOURCE_DIR}/src/core/plugin_host.h
  TARGET test_fixture_python_host
)
add_library(test_fixture_python_host STATIC
  ${CMAKE_SOURCE_DIR}/src/python/qgis_python.cpp
  ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_api.cpp
  ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/app/python/sicnu_app_interface.cpp
  ${CMAKE_SOURCE_DIR}/src/core/plugin_host.cpp
  ${CMAKE_SOURCE_DIR}/src/cli/rs_pipeline_runner.cpp
  ${TEST_FIXTURE_PYTHON_HOST_MOC_SRCS}
)
set_target_properties(test_fixture_python_host PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_python_host PUBLIC
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow
  sicnu_workflow_runtime
  Sicnu::data
  sicnu_python_isolated
  Python::Python
  CURL::libcurl
  xml2
  jsoncpp
  ${PCRE2_16}
  ${PCRE2_8}
  GDAL::GDAL
)
target_include_directories(test_fixture_python_host PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/python
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_fixture_python_host PUBLIC
  SICNU_EMBED_PYTHON=1
)

qt_add_executable(test_python_engine
  test_python_engine.cpp
)
target_link_libraries(test_python_engine PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow
  sicnu_workflow_runtime
  Python::Python
  CURL::libcurl
  ${PCRE2_16}
  ${PCRE2_8}
  xml2
)
target_include_directories(test_python_engine PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_engine PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_python_engine RUN_SERIAL TRUE)

target_link_libraries(test_python_engine PRIVATE
  test_fixture_python_host
  test_fixture_app_shell
  test_fixture_dialog
)

qt_add_executable(test_python_plugin_manager
  test_python_plugin_manager.cpp
)
target_link_libraries(test_python_plugin_manager PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  Python::Python
  CURL::libcurl
  xml2
  jsoncpp
  ${PCRE2_16}
  ${PCRE2_8}
)
target_include_directories(test_python_plugin_manager PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/python
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_plugin_manager PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
# RUN_SERIAL: each binary spawns its own embedded Python + worker_daemon.py
# subprocesses; running several Python-initializing binaries concurrently
# under `ctest -j4` races Python runtime startup and causes flaky IPC
# timeouts. Serialize them so no two Python worker pools run at once.
sicnu_discover_tests(test_python_plugin_manager RUN_SERIAL TRUE)



target_link_libraries(test_python_plugin_manager PRIVATE
  test_fixture_python_host
)

qt_add_executable(test_plugin_host
  test_plugin_host.cpp
)
target_link_libraries(test_plugin_host PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  Python::Python
  CURL::libcurl
  xml2
  jsoncpp
  ${PCRE2_16}
  ${PCRE2_8}
)
target_include_directories(test_plugin_host PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/python
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_plugin_host PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_plugin_host RUN_SERIAL TRUE)

target_link_libraries(test_plugin_host PRIVATE
  test_fixture_python_host
)

qt_add_executable(test_python_plugin_host
  test_python_plugin_host.cpp
)
target_link_libraries(test_python_plugin_host PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow
  sicnu_workflow_runtime
  Sicnu::data
  qgis_core
  GDAL::GDAL
)
target_include_directories(test_python_plugin_host PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_plugin_host PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_python_plugin_host RUN_SERIAL TRUE)

target_link_libraries(test_python_plugin_host PRIVATE
  test_fixture_python_host
)

qt_add_executable(test_python_processing_provider
  test_python_processing_provider.cpp
)
target_link_libraries(test_python_processing_provider PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  jsoncpp
  Sicnu::qgis_display
  Python::Python
  CURL::libcurl
  ${PCRE2_16}
  ${PCRE2_8}
)
target_include_directories(test_python_processing_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_processing_provider PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_python_processing_provider RUN_SERIAL TRUE)

target_link_libraries(test_python_processing_provider PRIVATE
  test_fixture_python_host
  test_fixture_app_shell
  test_fixture_dialog
)

qt_add_executable(test_python_script_editor
  test_python_script_editor.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/python_script_editor.cpp
)
target_link_libraries(test_python_script_editor PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  Python::Python
  CURL::libcurl
  ${PCRE2_16}
  ${PCRE2_8}
  xml2
)
target_include_directories(test_python_script_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_script_editor PRIVATE
  SICNU_EMBED_PYTHON=1
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_python_script_editor RUN_SERIAL TRUE)
target_link_libraries(test_python_script_editor PRIVATE
  test_fixture_python_host
  test_fixture_app_shell
  test_fixture_dialog
)

endif()

# ADR 0224 product-contract rulings: python-layer behavior pins (EN-23-F07
# typed start outcome; EN-23-F10 embed-python symbol gate registers below).
qt_add_executable(test_contract_rulings_w1_python
  test_contract_rulings_w1_python.cpp
)
target_link_libraries(test_contract_rulings_w1_python PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  CURL::libcurl
  xml2
  jsoncpp
  ${PCRE2_16}
  ${PCRE2_8}
)
target_include_directories(test_contract_rulings_w1_python PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/core
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/python
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_contract_rulings_w1_python PRIVATE
  TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
)
sicnu_discover_tests(test_contract_rulings_w1_python TEST_PREFIX test_contract_rulings_w1_python:: RUN_SERIAL TRUE)

# EN-23-F10 scripted symbol gate (Linux): the default-build host executable
# carries no Py_Initialize symbol. Runs against the actually-built binary.
# The CMake-configured interpreter, never a PATH "python3": the harness pins
# PYTHONHOME/PYTHONPATH to Python_EXECUTABLE (TEST_INFRA.md #730), and a
# different interpreter under that pin dies at import time.
if(TARGET sicnu_geo_rs AND UNIX AND NOT APPLE)
  add_test(NAME test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate
    COMMAND "${Python_EXECUTABLE}" ${CMAKE_SOURCE_DIR}/tests/support/py_embed_symbol_gate.py $<TARGET_FILE:sicnu_geo_rs>)
  set_property(TEST test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate
    PROPERTY SKIP_RETURN_CODE 2)
endif()

sicnu_add_test(test_llm_streaming_client)
target_link_libraries(test_llm_streaming_client PRIVATE
  sicnu_agent
  sicnu_processing
  # Robustness regression: the oversized-line oracle serves a hostile SSE
  # stream from a loopback QTcpServer (real transport, not the parse seam).
  Qt6::Network
)
# R4 WP-G: the corpus-driven SSE cases consume jsoncpp (adversarial_corpus.h).
sicnu_link_jsoncpp(test_llm_streaming_client)

sicnu_add_test(test_pi_process TIMEOUT 1100 LABELS SLOW TEST_PREFIX "pi_process::")
target_link_libraries(test_pi_process PRIVATE Qt6::Concurrent)
target_compile_definitions(test_pi_process PRIVATE SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}")

sicnu_add_test(test_conversation_metrics)
target_link_libraries(test_conversation_metrics PRIVATE sicnu_agent sicnu_runtime)

sicnu_add_test(test_native_conversation_runtime)
target_link_libraries(test_native_conversation_runtime PRIVATE sicnu_agent sicnu_runtime Qt6::Network)
# TEST_PREFIX lets `ctest -R test_native_conversation_runtime_limits` select it
# by binary name like the other version-locked gates expect.
sicnu_add_test(test_native_conversation_runtime_limits TEST_PREFIX "test_native_conversation_runtime_limits::")
target_link_libraries(test_native_conversation_runtime_limits PRIVATE sicnu_agent sicnu_runtime Qt6::Network)
sicnu_add_test(test_pi_conversation_runtime TIMEOUT 1100 LABELS SLOW TEST_PREFIX "pi_conversation::")
target_link_libraries(test_pi_conversation_runtime PRIVATE sicnu_agent Qt6::Network)
sicnu_add_test(test_agent_tool_host)
sicnu_add_test(test_conversation_checkpoint_store TIMEOUT 120 TEST_PREFIX "conversation_store::")
target_link_libraries(test_agent_tool_host PRIVATE sicnu_agent sicnu_data sicnu_processing GDAL::GDAL)
sicnu_add_test(test_python_approval_snapshot TIMEOUT 300 LABELS SLOW TEST_PREFIX "python_approval::")
target_link_libraries(test_python_approval_snapshot PRIVATE sicnu_agent sicnu_operators)
sicnu_add_test(test_python_output_discard)
target_link_libraries(test_python_output_discard PRIVATE sicnu_processing sicnu_task_center)

sicnu_add_test(test_agent_copilot_ui TEST_PREFIX "test_agent_copilot_ui::")
target_link_libraries(test_agent_copilot_ui PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)

# foundation-ci-green-and-new-code-review-202612: R2-01/R2-02 regression cases
# (modal-loop record lifetime; pool-thread marshal target).
sicnu_add_test(test_results_panel_wave3_modal_refresh TEST_PREFIX "test_results_panel_wave3::")
target_link_libraries(test_results_panel_wave3_modal_refresh PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)
set_target_properties(test_results_panel_wave3_modal_refresh PROPERTIES AUTOMOC ON)

# R2-02 regression: the doctor dialog's pool marshal target (dialog sources
# bundled per the sicnu_add_dialog_test pattern, like test_data_doctor_dialog).
sicnu_add_dialog_test(test_dialog_wave3_pool_marshal
  # GOAL 02: dialog sources now reference the notification store.
  EXTRA_LIBS sicnu_geospatial Sicnu::notification_core
  TEST_PREFIX "test_dialog_wave3::"
)

target_link_libraries(test_dialog_wave3_pool_marshal PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

qt_add_executable(test_agent_canvas_sync
  test_agent_canvas_sync.cpp
)
target_link_libraries(test_agent_canvas_sync PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_agent
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_processing
)
target_include_directories(test_agent_canvas_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/workflow
)
sicnu_discover_tests(test_agent_canvas_sync)

target_link_libraries(test_agent_canvas_sync PRIVATE
  test_fixture_workflow_canvas
)

# Project persistence — SICNU Data identity plus standard QGIS presentation
qt_add_executable(test_data_project_roundtrip
  test_data_project_roundtrip.cpp
)
target_link_libraries(test_data_project_roundtrip PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_data_project_roundtrip PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_data_project_roundtrip)

# Workspace Governance 3.0 — project format v3 (roundtrip, migration,
# forward tolerance, atomic-save hygiene).
qt_add_executable(test_workspace_project_v3
  test_workspace_project_v3.cpp
)
target_link_libraries(test_workspace_project_v3 PRIVATE
  Catch2::Catch2
  Qt6::Core  Qt6::Gui  Qt6::Widgets  Qt6::Xml
  qgis_core  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_workspace_project_v3 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workspace_project_v3)

# Data Manager panel tests — asset catalog projection, separate from layer tree
add_executable(test_data_manager_panel
  test_data_manager_panel.cpp
)
target_link_libraries(test_data_manager_panel PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  Sicnu::qgis_display
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_data_manager_panel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_data_manager_panel PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_data_manager_panel)

target_link_libraries(test_data_manager_panel PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Desktop Workbench UX 4.0 — 工作区治理 panel wiring contract (Milestone A)
add_executable(test_workspace_browser_wiring
  test_workspace_browser_wiring.cpp
)
target_link_libraries(test_workspace_browser_wiring PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
)
target_include_directories(test_workspace_browser_wiring PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_workspace_browser_wiring PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_workspace_browser_wiring PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_workspace_browser_wiring)

target_link_libraries(test_workspace_browser_wiring PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Adoption safety net — legacy QGIS layers adopted into the Data Manager
add_executable(test_layer_adoption_safety_net
  test_layer_adoption_safety_net.cpp
)
target_link_libraries(test_layer_adoption_safety_net PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_layer_adoption_safety_net PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_layer_adoption_safety_net)

# Phase 1 first-deliverable acceptance — end-to-end data/display separation
add_executable(test_data_phase1_acceptance
  test_data_phase1_acceptance.cpp
)
target_link_libraries(test_data_phase1_acceptance PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_data_phase1_acceptance PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_data_phase1_acceptance)

# Processing Asset Resolver tests — AssetRef to immutable snapshot with Task lease
qt_add_executable(test_processing_asset_resolver
  test_processing_asset_resolver.cpp
)
target_link_libraries(test_processing_asset_resolver PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_processing_asset_resolver PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_processing_asset_resolver)

# R33-T03: managed virtual-raster generation retention (lease + sweep).
qt_add_executable(test_r33_t03_vrt_generations
  test_r33_t03_vrt_generations.cpp
)
target_link_libraries(test_r33_t03_vrt_generations PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_r33_t03_vrt_generations PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_r33_t03_vrt_generations)

# Derivation Record tests — serializable provenance value, credential exclusion
qt_add_executable(test_derivation_record
  test_derivation_record.cpp
)
target_link_libraries(test_derivation_record PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_derivation_record PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_derivation_record)

# Output Committer tests — transactional algorithm output commit via Task Center seam
qt_add_executable(test_output_committer
  test_output_committer.cpp
)
target_link_libraries(test_output_committer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_output_committer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_output_committer)

# Outputs management track (GOAL 05 / WP-B): asset:list_outputs / asset:export
# / asset:discard over a seeded DataManager + WorkspaceService mirror, plus the
# host admission contract (export/discard stay behind approval).
qt_add_executable(test_asset_output_tools
  test_asset_output_tools.cpp
)
target_link_libraries(test_asset_output_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_agent
  sicnu_processing
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_asset_output_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_asset_output_tools TEST_PREFIX "test_asset_output_tools::" TIMEOUT 300 LABELS SLOW)

# Outputs management track (GOAL 05 / WP-D): `outputs` CLI e2e. The fixture
# target builds a REAL governed project; cli_outputs drives the actual
# sicnu_geo_rs_cli binary over list/export/verify/purge (subprocess).
add_executable(cli_outputs_fixture
  cli_outputs_fixture.cpp
)
target_link_libraries(cli_outputs_fixture PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
  sicnu_processing
)
target_include_directories(cli_outputs_fixture PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(cli_outputs_fixture PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(
  NAME cli_outputs_fixture_setup
  COMMAND cli_outputs_fixture "${CMAKE_BINARY_DIR}/cli-outputs-fixture"
)
set_tests_properties(cli_outputs_fixture_setup PROPERTIES
  FIXTURES_SETUP cli_outputs_fixture
  TIMEOUT 300
  LABELS SLOW
)
sicnu_set_test_env(cli_outputs_fixture_setup)
set(_sicnu_py_cli_outputs ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_outputs)
  set(_sicnu_py_cli_outputs python3)
endif()
add_test(
  NAME cli_outputs
  COMMAND ${_sicnu_py_cli_outputs}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_outputs.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
          "${CMAKE_BINARY_DIR}/cli-outputs-fixture"
)
set_tests_properties(cli_outputs PROPERTIES
  FIXTURES_REQUIRED cli_outputs_fixture
  TIMEOUT 600
  LABELS SLOW
)
set_tests_properties(cli_outputs PROPERTIES RESOURCE_LOCK cli_outputs_fixture)
sicnu_set_test_env(cli_outputs)
# Phase-4 WP C: `outputs publish` e2e over the real CLI binary (same
# fixture; ordered after cli_outputs_archive, whose restore puts the
# committed asset back on disk before the publish copies it).
set(_sicnu_py_cli_outputs_publish ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_outputs_publish)
  set(_sicnu_py_cli_outputs_publish python3)
endif()
add_test(
  NAME cli_outputs_publish
  COMMAND ${_sicnu_py_cli_outputs_publish}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_outputs_publish.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
          "${CMAKE_BINARY_DIR}/cli-outputs-fixture"
)
set_tests_properties(cli_outputs_publish PROPERTIES
  FIXTURES_REQUIRED cli_outputs_fixture
  TIMEOUT 600
  LABELS SLOW
)
set_tests_properties(cli_outputs_publish PROPERTIES RESOURCE_LOCK cli_outputs_fixture)
sicnu_set_test_env(cli_outputs_publish)

# Run history center track (GOAL 04 / WP-C): `history` CLI e2e. The fixture
# seeds a real sicnu.run-record/1 store; cli_history drives the actual
# sicnu_geo_rs_cli binary over list/show (subprocess, ADR 0211 contract).
add_executable(cli_history_fixture
  cli_history_fixture.cpp
)
target_link_libraries(cli_history_fixture PRIVATE
  Qt6::Core
  Sicnu::run_history_core
)
target_include_directories(cli_history_fixture PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(cli_history_fixture PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(
  NAME cli_history_fixture_setup
  COMMAND cli_history_fixture "${CMAKE_BINARY_DIR}/cli-history-fixture.db"
)
set_tests_properties(cli_history_fixture_setup PROPERTIES
  FIXTURES_SETUP cli_history_fixture
  TIMEOUT 300
  LABELS SLOW
)
sicnu_set_test_env(cli_history_fixture_setup)
set(_sicnu_py_cli_history ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_history)
  set(_sicnu_py_cli_history python3)
endif()
add_test(
  NAME cli_history
  COMMAND ${_sicnu_py_cli_history}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_history.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
          "${CMAKE_BINARY_DIR}/cli-history-fixture.db"
)
set_tests_properties(cli_history PROPERTIES
  FIXTURES_REQUIRED cli_history_fixture
  TIMEOUT 600
  LABELS SLOW
)
sicnu_set_test_env(cli_history)

# Phase-2 WP B: `data-doctor run|report` driven as a real subprocess against
# scratch inputs (ADR 0211 exit codes + envelope; no governed-project fixture
# needed — the doctor reads plain files honestly).
set(_sicnu_py_cli_data_doctor ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_data_doctor)
  set(_sicnu_py_cli_data_doctor python3)
endif()
add_test(
  NAME cli_data_doctor
  COMMAND ${_sicnu_py_cli_data_doctor}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_data_doctor.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
)
set_tests_properties(cli_data_doctor PROPERTIES
  LABELS SLOW
  TIMEOUT 600
)
sicnu_set_test_env(cli_data_doctor)
# GOAL 02 WP-B: `doctor bundle --out` driven as a real subprocess (ADR 0211
# usage/partial-success exit codes; zip unpacked with Python zipfile).
set(_sicnu_py_cli_doctor_bundle ${Python_EXECUTABLE})
if(NOT _sicnu_py_cli_doctor_bundle)
  set(_sicnu_py_cli_doctor_bundle python3)
endif()
add_test(
  NAME cli_doctor_bundle
  COMMAND ${_sicnu_py_cli_doctor_bundle}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_doctor_bundle.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
)
set_tests_properties(cli_doctor_bundle PROPERTIES
  LABELS SLOW
  TIMEOUT 600
)
sicnu_set_test_env(cli_doctor_bundle)
# Outputs management phase-2 (GOAL 05 二期 / WP-C): --split-size / --resume
# e2e over the REAL CLI binary against the same governed-project fixture
# (which carries a ~4 MiB committed artifact under task-105).
add_test(
  NAME cli_outputs_split
  COMMAND ${_sicnu_py_cli_outputs}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_outputs_split.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
          "${CMAKE_BINARY_DIR}/cli-outputs-fixture"
)
set_tests_properties(cli_outputs_split PROPERTIES
  FIXTURES_REQUIRED cli_outputs_fixture
  LABELS SLOW
  TIMEOUT 600
)
set_tests_properties(cli_outputs_split PROPERTIES RESOURCE_LOCK cli_outputs_fixture)
sicnu_set_test_env(cli_outputs_split)

# Outputs management phase-3 (GOAL 05 三期 / WP-C): `outputs archive` /
# `outputs restore` e2e over the REAL CLI binary against the same governed
# fixture (containment refusal, dry-run, applied archive + cold verify +
# archived projection, restore back to the original path).
add_test(
  NAME cli_outputs_archive
  COMMAND ${_sicnu_py_cli_outputs}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_outputs_archive.py
          $<TARGET_FILE:sicnu_geo_rs_cli>
          "${CMAKE_BINARY_DIR}/cli-outputs-fixture"
)
set_tests_properties(cli_outputs_archive PROPERTIES
  FIXTURES_REQUIRED cli_outputs_fixture
  LABELS SLOW
  TIMEOUT 600
)
set_tests_properties(cli_outputs_archive PROPERTIES RESOURCE_LOCK cli_outputs_fixture)
sicnu_set_test_env(cli_outputs_archive)

# Spectral-index asset pipeline tests — first real caller of resolver + committer
qt_add_executable(test_spectral_index_asset_pipeline
  test_spectral_index_asset_pipeline.cpp
)
target_link_libraries(test_spectral_index_asset_pipeline PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_operators
  sicnu_processing
  sicnu_data
)
target_include_directories(test_spectral_index_asset_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_spectral_index_asset_pipeline)

# Data Manager reap tests - temporary-asset reaping with DeletableSource
qt_add_executable(test_data_manager_reap
  test_data_manager_reap.cpp
)
target_link_libraries(test_data_manager_reap PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  sicnu_data
)
target_include_directories(test_data_manager_reap PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_manager_reap)

# ProjectContext session-close reap tests
add_executable(test_project_context_reap
  test_project_context_reap.cpp
)
target_link_libraries(test_project_context_reap PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  Sicnu::session_map
)
target_include_directories(test_project_context_reap PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_project_context_reap)

# ── Workbench 9.0 M0: project clear/switch/exit churn stress (#859 family) ──
add_executable(test_project_lifecycle_stress
  test_project_lifecycle_stress.cpp
)
target_link_libraries(test_project_lifecycle_stress PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_project_lifecycle_stress PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# Heavy churn loop — run serially, never parallel with other heavy suites.
sicnu_discover_tests(test_project_lifecycle_stress RUN_SERIAL TRUE TIMEOUT 600 LABELS SLOW)

# Data Manager promote tests - temporary -> ProjectPersistent
qt_add_executable(test_data_manager_promote
  test_data_manager_promote.cpp
)
target_link_libraries(test_data_manager_promote PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_data
)
target_include_directories(test_data_manager_promote PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_manager_promote)

# Data Manager collection tests - Data Collection catalog node
qt_add_executable(test_data_manager_collection
  test_data_manager_collection.cpp
)
target_link_libraries(test_data_manager_collection PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_data
)
target_include_directories(test_data_manager_collection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_manager_collection)

# Collection import service tests - read-only probe with stub + real discoverer
qt_add_executable(test_collection_import_service
  test_collection_import_service.cpp
)
target_link_libraries(test_collection_import_service PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  sicnu_data
)
target_include_directories(test_collection_import_service PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_collection_import_service)

# Satellite product discovery/import tests (Landsat / Sentinel-2 / MODIS) —
# discovery, stacking, semantic band-role metadata, and the import operators.
# This file was previously an orphan (registered in no target); registered here
# so the discovery + stacking + role-metadata coverage actually runs.
add_executable(test_satellite_products test_satellite_products.cpp)
target_link_libraries(test_satellite_products PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_satellite_products PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_satellite_products)
sicnu_discover_tests(test_satellite_products)

# Chinese satellite product adapters (GF-1/2/6, ZY-3, HJ-1A/1B CCD; ADR 0146) —
# identity/refusal, CRESDA sidecar parsing, band-role tables, import operators,
# and the headless GF-1 end-to-end chain (import → NDVI → supervised
# classification). Synthetic fixtures only; no real imagery.
add_executable(test_cn_products test_cn_products.cpp)
target_link_libraries(test_cn_products PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_geospatial
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_cn_products PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_cn_products)
sicnu_discover_tests(test_cn_products)

# CN sensor registry schema 2.0 (ADR 0159) — strict field validation,
# band_axis contracts, registry-wide validator and the committed-data drift
# gate. Qt-free; fixtures are handwritten minimal registry JSON.
sicnu_add_io_test(test_sensor_schema)

# ADR 0159 CN product families (GF-3 SAR, GF-4 PMI, GF-5 AHSI, ZY-1
# 02B/02D/02E, CBERS-4 INPE generation) — identity, sidecar generation
# separation, declared-metadata parsing, hyperspectral band-axis aggregation,
# refined refusals. Synthetic fixtures only.
add_executable(test_cn_product_families11 test_cn_product_families11.cpp)
target_link_libraries(test_cn_product_families11 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_geospatial
  GDAL::GDAL
)
target_include_directories(test_cn_product_families11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_cn_product_families11 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_cn_product_families11)
sicnu_discover_tests(test_cn_product_families11)

# ADR 0159 import-plan hardening — dry-run constituent graph with checksums,
# cooperative cancellation (zero-half-product), read-only sources, Chinese
# paths, and the GF-3 SAR family through plan→execute. Synthetic fixtures.
add_executable(test_product_import_plan11 test_product_import_plan11.cpp)
target_link_libraries(test_product_import_plan11 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_geospatial
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_product_import_plan11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_product_import_plan11)
sicnu_discover_tests(test_product_import_plan11)

# ADR 0159 CN product fixture corpus — sidecar XML fixtures + golden
# metadata + manifest drift gate. TIFFs are synthesized at runtime.
add_executable(test_cn_product_fixtures test_cn_product_fixtures.cpp)
target_link_libraries(test_cn_product_fixtures PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_geospatial
  GDAL::GDAL
)
target_include_directories(test_cn_product_fixtures PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_cn_product_fixtures PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_cn_product_fixtures)
sicnu_discover_tests(test_cn_product_fixtures)

# Product import dialog tests - probe-preview-commit transaction (headless;
# Landsat + Sentinel-2 fixtures, sensor-agnostic dialog).
add_executable(test_product_import_dialog
  test_product_import_dialog.cpp
  # product_import_dialog.cpp calls SicnuDialogHelp::htmlForTool/shortForTool/tip,
  # whose impls live in dialog_help_catalog.cpp. The other dialog tests
  # (lines ~1739/2844/3267) already compile it; this target was missing it,
  # which left the dialog import test unlinked (_NOT_BUILT in ctest).
  ${CMAKE_SOURCE_DIR}/src/operators/rs/rs_product_import_plan.cpp
)
target_link_libraries(test_product_import_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
  sicnu_operators
)
target_include_directories(test_product_import_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_product_import_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_product_import_dialog)

target_link_libraries(test_product_import_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_product_import_dialog PRIVATE
  test_fixture_dialog_forms
)
# Orthorectification dialog tests - headless param building over the
# gdal:orthorectification operator contract (mirrors the base-class test's
# JobEngine-backed dependency chain).
sicnu_add_dialog_test(test_orthorectification_dialog
)

target_link_libraries(test_orthorectification_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_orthorectification_dialog PRIVATE
  test_fixture_dialog_forms
)

# Batch processing dialog — RS-operator listing and per-file batch execution
add_executable(test_batch_processing_dialog
  test_batch_processing_dialog.cpp
)
target_link_libraries(test_batch_processing_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
)
target_include_directories(test_batch_processing_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_batch_processing_dialog)
set_target_properties(test_batch_processing_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_batch_processing_dialog)

target_link_libraries(test_batch_processing_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_batch_processing_dialog PRIVATE
  test_fixture_dialog_forms
)
# Dialog grid-preflight helper — shared pre-run compatibility check
add_executable(test_grid_compat_dialog_utils
  test_grid_compat_dialog_utils.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/resolution_widget.cpp
)
target_link_libraries(test_grid_compat_dialog_utils PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
)
target_include_directories(test_grid_compat_dialog_utils PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_grid_compat_dialog_utils)
set_target_properties(test_grid_compat_dialog_utils PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_grid_compat_dialog_utils)

target_link_libraries(test_grid_compat_dialog_utils PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Change-detection dialog — method/mask parameter alignment with the backend
sicnu_add_dialog_test(test_change_detection_dialog
)

target_link_libraries(test_change_detection_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_change_detection_dialog PRIVATE
  test_fixture_dialog_forms
)

# Apply-mask dialog — operator JSON assembly from widget state
sicnu_add_dialog_test(test_apply_mask_dialog
)

target_link_libraries(test_apply_mask_dialog PRIVATE
  test_fixture_dialog_forms
)

# Outputs encryption track (GOAL 04 / WP-C): ExportCryptoDialog offscreen —
# strength hint, confirm gate, real ExportArchive pack path, password wipe.
sicnu_add_dialog_test(test_export_crypto_dialog
  TEST_PREFIX "test_export_crypto_dialog::"
  SOURCES ${CMAKE_SOURCE_DIR}/src/app/dialogs/export_crypto_dialog.cpp
)

# Spectral library matching dialog — SAM-ranked match table + save round trip
add_executable(test_spectral_library_dialog
  test_spectral_library_dialog.cpp
)
target_link_libraries(test_spectral_library_dialog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_data
)
target_include_directories(test_spectral_library_dialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_spectral_library_dialog)
set_target_properties(test_spectral_library_dialog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_spectral_library_dialog)

target_link_libraries(test_spectral_library_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_spectral_library_dialog PRIVATE
  test_fixture_dialog_forms
)
# Post-classification comparison dialog — operator JSON assembly
sicnu_add_dialog_test(test_post_classification_dialog
)

target_link_libraries(test_post_classification_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_post_classification_dialog PRIVATE
  test_fixture_dialog_forms
)

# Shared band-role selector widget (C5)
add_executable(test_band_role_combo
  test_band_role_combo.cpp
)
target_link_libraries(test_band_role_combo PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_band_role_combo PRIVATE sicnu_runtime)
target_include_directories(test_band_role_combo PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_band_role_combo)

target_link_libraries(test_band_role_combo PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_band_role_combo PRIVATE
  test_fixture_gdal_dataset_wrapper
)
# Shared raster layer picker widget (C5)
add_executable(test_raster_layer_combo
  test_raster_layer_combo.cpp
)
target_link_libraries(test_raster_layer_combo PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
# gdal_dataset_wrapper.cpp calls SICNU_FAULT_POINT (sicnu_runtime, SHARED).
target_link_libraries(test_raster_layer_combo PRIVATE sicnu_runtime)
target_include_directories(test_raster_layer_combo PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_layer_combo)

target_link_libraries(test_raster_layer_combo PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_raster_layer_combo PRIVATE
  test_fixture_gdal_dataset_wrapper
)
# Shared CRS input widget (C5)
add_executable(test_crs_selector
  test_crs_selector.cpp
)
target_link_libraries(test_crs_selector PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
target_include_directories(test_crs_selector PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_crs_selector)

target_link_libraries(test_crs_selector PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Schema-driven Operator UI (UX 4.0 Milestone B)
add_executable(test_schema_form_builder_v2
  test_schema_form_builder_v2.cpp
)
target_link_libraries(test_schema_form_builder_v2 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_data
  GDAL::GDAL
  Sicnu::help
)
target_include_directories(test_schema_form_builder_v2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_schema_form_builder_v2)
set_target_properties(test_schema_form_builder_v2 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_schema_form_builder_v2)

target_link_libraries(test_schema_form_builder_v2 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# SchemaForm 4.0 (Professional Workbench 8.0): nested objects, object arrays,
# dynamic enum sources, async checks, a11y.
add_executable(test_schema_form_4
  test_schema_form_4.cpp
)
target_link_libraries(test_schema_form_4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_data
  GDAL::GDAL
  Sicnu::help
)
target_include_directories(test_schema_form_4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_schema_form_4)
set_target_properties(test_schema_form_4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_schema_form_4)

target_link_libraries(test_schema_form_4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# AssetPreviewService (Professional Workbench 8.0, package E): bounded async
# raster/vector previews with cache + cancellation semantics.
add_executable(test_asset_preview_service
  test_asset_preview_service.cpp
)
target_link_libraries(test_asset_preview_service PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Concurrent
  qgis_core
  qgis_gui
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_asset_preview_service PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_asset_preview_service PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_asset_preview_service)

target_link_libraries(test_asset_preview_service PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Context facts + suggested next action (Professional Workbench 8.0, package C)
add_executable(test_context_facts_8
  test_context_facts_8.cpp
)

target_link_libraries(test_context_facts_8 PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_context_facts_8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_context_facts_8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_context_facts_8 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_context_facts_8)

# Asset catalog index + panel scaling contract (Professional Workbench 8.0,
# package D): filter, bounded truthful rendering, lazy collection children.
add_executable(test_asset_catalog_index
  test_asset_catalog_index.cpp
)
target_link_libraries(test_asset_catalog_index PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  sicnu_workflow
  Sicnu::qgis_display
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_asset_catalog_index PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_asset_catalog_index)
set_target_properties(test_asset_catalog_index PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_asset_catalog_index)

target_link_libraries(test_asset_catalog_index PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Shared RsResultSummary widget (UX 4.0 Milestone E)
add_executable(test_rs_result_summary
  test_rs_result_summary.cpp
)
target_link_libraries(test_rs_result_summary PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_rs_result_summary PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_rs_result_summary)
set_target_properties(test_rs_result_summary PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_rs_result_summary)

target_link_libraries(test_rs_result_summary PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Keyboard conflict guardrail (UX 4.0 Milestone G)
add_executable(test_shortcut_conflicts
  test_shortcut_conflicts.cpp
)
target_link_libraries(test_shortcut_conflicts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_shortcut_conflicts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_shortcut_conflicts PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_shortcut_conflicts)

# Behavior-level shortcut host guardrail (UI review C1): real key events
# against the hidden-menubar vs window-hosted action contract.
add_executable(test_shortcut_hosting
  test_shortcut_hosting.cpp
)

target_link_libraries(test_shortcut_hosting PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_shortcut_hosting PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_shortcut_hosting PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_shortcut_hosting PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_shortcut_hosting)

# ── Workbench 6.0 Milestone C: bounded UI scan pool (#797) ──────────────────
add_executable(test_scan_pool
  test_scan_pool.cpp
)
target_link_libraries(test_scan_pool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_scan_pool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_scan_pool PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_scan_pool)

target_link_libraries(test_scan_pool PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── Workbench 9.0 M8: plugin command lifecycle (placement → registry) ──────
add_executable(test_plugin_ui_placement
  test_plugin_ui_placement.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/plugin_command_defs.cpp
)

target_link_libraries(test_plugin_ui_placement PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_plugin_ui_placement PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_plugin_ui_placement PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_plugin_ui_placement PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_plugin_ui_placement)

# ── Workbench 9.0 M7: bounded catalog pagination ───────────────────────────
add_executable(test_catalog_pagination
  test_catalog_pagination.cpp
)
target_link_libraries(test_catalog_pagination PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  Sicnu::qgis_display
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_catalog_pagination PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_catalog_pagination PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_catalog_pagination)

target_link_libraries(test_catalog_pagination PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── Workbench 9.0 M6: production schema enum provider ──────────────────────
add_executable(test_workbench_enum_provider
  test_workbench_enum_provider.cpp
  # schema_form_builder.cpp schedules async checks on RsScanPool::instance().
)
target_link_libraries(test_workbench_enum_provider PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  sicnu_data
  sicnu_operators
  GDAL::GDAL
  Sicnu::help
  # crs_selector.cpp (embedded by fce8703e) is a QWidget over
  # QgsProjectionSelectionDialog: needs the QGIS GUI/core closure.
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_workbench_enum_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_workbench_enum_provider PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_workbench_enum_provider)

target_link_libraries(test_workbench_enum_provider PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── Workbench 9.0 M1: explicit workbench state model ───────────────────────
add_executable(test_workbench_state_model
  test_workbench_state_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_state.cpp
)

target_link_libraries(test_workbench_state_model PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_workbench_state_model PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_workbench_state_model PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_workbench_state_model PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_workbench_state_model)

# ── Workbench 9.0 M0: worker→UI completion delivery helper ─────────────────
add_executable(test_marshal_ui
  test_marshal_ui.cpp
)
target_link_libraries(test_marshal_ui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_marshal_ui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_marshal_ui PROPERTIES AUTOMOC ON)
# AUTOUIC would treat the marshal header as a Qt Designer ui_*.h output.
set_property(SOURCE test_marshal_ui.cpp PROPERTY SKIP_AUTOUIC ON)
sicnu_discover_tests(test_marshal_ui)

# Spectral index dialog — role-based band preselection via BandRoleCombo (C5)
sicnu_add_dialog_test(test_spectral_index_dialog
)

target_link_libraries(test_spectral_index_dialog PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_spectral_index_dialog PRIVATE
  test_fixture_dialog_forms
)

# M2 processing dialogs empirical stress and adversarial testing suite
sicnu_add_dialog_test(test_m2_dialog_stress
  MAIN_SOURCE test_raster_processing_dialog_base_main.cpp
  SOURCES
  EXTRA_LIBS
    GDAL::GDAL
    Sicnu::qgis_display
  EXTRA_INCLUDES
    ${CMAKE_SOURCE_DIR}/src/app/classification
    ${CMAKE_SOURCE_DIR}/src/app/georeferencer
)
target_link_libraries(test_m2_dialog_stress PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)


target_link_libraries(test_m2_dialog_stress PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_m2_dialog_stress PRIVATE
  test_fixture_dialog_forms
)

# Virtual raster recipe tests - recipe value type + JSON round-trip (#55)
qt_add_executable(test_virtual_raster_recipe
  test_virtual_raster_recipe.cpp
)
target_link_libraries(test_virtual_raster_recipe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_virtual_raster_recipe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_virtual_raster_recipe)

# Remote map structure model tests - RemoteMapStructure + AssetStructure arm (#61)
qt_add_executable(test_remote_map_structure
  test_remote_map_structure.cpp
)
target_link_libraries(test_remote_map_structure PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_remote_map_structure PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_remote_map_structure)

# XYZ source provider + NetworkProbe + registration tests (#62)
qt_add_executable(test_xyz_source_provider
  test_xyz_source_provider.cpp
)
target_link_libraries(test_xyz_source_provider PRIVATE
  Catch2::Catch2WithMain
  Catch2::Catch2
  Qt6::Core
  sicnu_data
)
target_include_directories(test_xyz_source_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_xyz_source_provider)

# WMS/WMTS/TMS source providers - shared XYZ shape (#63)
qt_add_executable(test_remote_map_services
  test_remote_map_services.cpp
)
target_link_libraries(test_remote_map_services PRIVATE
  Catch2::Catch2WithMain
  Catch2::Catch2
  Qt6::Core
  sicnu_data
)
target_include_directories(test_remote_map_services PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_remote_map_services)

# Remote-map display materialization + AuthResolver seam (#64)
qt_add_executable(test_remote_map_display
  test_remote_map_display.cpp
)
target_link_libraries(test_remote_map_display PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
)
target_include_directories(test_remote_map_display PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_remote_map_display)

# Per-service remote-map URI builder (pure function) (#64)
qt_add_executable(test_remote_map_uri
  test_remote_map_uri.cpp
)
target_link_libraries(test_remote_map_uri PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
)
target_include_directories(test_remote_map_uri PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_remote_map_uri)

# Data Manager dependency tests - strong-dependency DAG (#56)
qt_add_executable(test_data_manager_dependency
  test_data_manager_dependency.cpp
)
target_link_libraries(test_data_manager_dependency PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_data
)
target_include_directories(test_data_manager_dependency PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_manager_dependency)

# Virtual raster preflight tests - pure classification over snapshots (#57)
qt_add_executable(test_virtual_raster_preflight
  test_virtual_raster_preflight.cpp
)
target_link_libraries(test_virtual_raster_preflight PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  sicnu_data
)
target_include_directories(test_virtual_raster_preflight PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_virtual_raster_preflight TEST_PREFIX "test_virtual_raster_preflight::")

# Shared raster-grid compatibility service tests (pure structure comparisons).
qt_add_executable(test_raster_grid_compat
  test_raster_grid_compat.cpp
)
target_link_libraries(test_raster_grid_compat PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_raster_grid_compat PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_raster_grid_compat)

# Virtual raster creation tests - provider + createVirtualRaster (#58)
add_executable(test_virtual_raster_create
  test_virtual_raster_create.cpp
)
target_link_libraries(test_virtual_raster_create PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
)
target_include_directories(test_virtual_raster_create PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_virtual_raster_create PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_virtual_raster_create)

# #66 real NetworkProbe: pure GetCapabilities XML parser (TDD slice 1). The
# parser lives in sicnu_qgis_display; the test links it (transitively pulls
# Qt6::Xml + Sicnu::data).
qt_add_executable(test_remote_map_capabilities_parser
  test_remote_map_capabilities_parser.cpp
)
target_link_libraries(test_remote_map_capabilities_parser PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
)
target_include_directories(test_remote_map_capabilities_parser PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_remote_map_capabilities_parser)

# #66 real NetworkProbe: the concrete QgisNetworkProbe with an injected stub
# fetcher (TDD slice 2). The probe + parser live in sicnu_qgis_display.
qt_add_executable(test_network_probe
  test_network_probe.cpp
)
target_link_libraries(test_network_probe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Network
  Sicnu::qgis_display
)
target_include_directories(test_network_probe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_network_probe)

# #66 real NetworkProbe: end-to-end host wiring (TDD slice 3). The probe +
# parser live in sicnu_qgis_display, which also owns project_context.cpp.
qt_add_executable(test_project_context_remote_probe
  test_project_context_remote_probe.cpp
)
target_link_libraries(test_project_context_remote_probe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_project_context_remote_probe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_project_context_remote_probe)

qt_add_executable(test_workflow_pipeline
  test_workflow_pipeline.cpp
)
target_link_libraries(test_workflow_pipeline PRIVATE
  Catch2::Catch2
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
)
target_include_directories(test_workflow_pipeline PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/workflow
)
sicnu_discover_tests(test_workflow_pipeline)

qt_add_executable(test_workflow_pipeline_ui
  test_workflow_pipeline_ui.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/preset_catalog_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_editor_dock.cpp
)
target_link_libraries(test_workflow_pipeline_ui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_data
  Sicnu::help
)
target_include_directories(test_workflow_pipeline_ui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/workflow
)
sicnu_discover_tests(test_workflow_pipeline_ui)

target_link_libraries(test_workflow_pipeline_ui PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_workflow_pipeline_ui PRIVATE
  test_fixture_workflow_canvas
)

# Production Golden E2E Optical Remote Sensing Test
add_executable(test_rs_golden_e2e test_rs_golden_e2e.cpp)
target_link_libraries(test_rs_golden_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
  sicnu_operators
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_rs_golden_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
if(OpenCV_FOUND)
  target_include_directories(test_rs_golden_e2e PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(test_rs_golden_e2e PRIVATE ${OpenCV_LIBRARIES})
endif()
sicnu_link_jsoncpp(test_rs_golden_e2e)
set_target_properties(test_rs_golden_e2e PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_rs_golden_e2e)

add_executable(test_image_enhancement_panel_band_ratio test_image_enhancement_panel_band_ratio.cpp)
target_link_libraries(test_image_enhancement_panel_band_ratio PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_image_enhancement_panel_band_ratio PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_enhancement_panel_band_ratio)

add_executable(test_image_enhancement_panel_ihs test_image_enhancement_panel_ihs.cpp)
target_link_libraries(test_image_enhancement_panel_ihs PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_image_enhancement_panel_ihs PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_image_enhancement_panel_ihs)

add_executable(test_subsystem_stability test_subsystem_stability.cpp
)
target_link_libraries(test_subsystem_stability PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_subsystem_stability)
target_include_directories(test_subsystem_stability PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_subsystem_stability PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_subsystem_stability)

target_link_libraries(test_subsystem_stability PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_e2e_phase2 test_e2e_phase2.cpp)
target_link_libraries(test_e2e_phase2 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_e2e_phase2)
target_include_directories(test_e2e_phase2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_e2e_phase2 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_e2e_phase2)

# ---------------------------------------------------------------------------
# E2E Test Suite for Open Issues #773 - #817
# ---------------------------------------------------------------------------
add_executable(test_e2e_open_issues
  test_e2e_open_issues.cpp
)

target_link_libraries(test_e2e_open_issues PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_e2e_open_issues PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  Sicnu::qgis_display
  Sicnu::dataset
  Sicnu::experiment
  Sicnu::Geospatial
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_e2e_open_issues)
target_include_directories(test_e2e_open_issues PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_e2e_open_issues PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_e2e_open_issues PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_e2e_open_issues)

# ---------------------------------------------------------------------------
# R12-B E2E Durability, Security & Provenance test suite
# ---------------------------------------------------------------------------
add_executable(test_r12b_e2e_durability
  test_r12b_e2e_durability.cpp
)
target_link_libraries(test_r12b_e2e_durability PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::Geospatial
  Sicnu::dataset
  Sicnu::experiment
  sicnu_data
  sicnu_processing
  GDAL::GDAL
  SQLite::SQLite3
)
sicnu_link_jsoncpp(test_r12b_e2e_durability)
target_include_directories(test_r12b_e2e_durability PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
  ${CMAKE_SOURCE_DIR}/tests
)
target_compile_definitions(test_r12b_e2e_durability PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r12b_e2e_durability PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r12b_e2e_durability TEST_PREFIX "test_r12b_e2e_durability::")

# R15-B geodata chain / stores / recoverable persistence oracles
add_executable(test_r15_B_geodata_persistence
  test_r15_B_geodata_persistence.cpp
  support/http_stac_server.cpp
  support/http_range_server.cpp
)
target_link_libraries(test_r15_B_geodata_persistence PRIVATE
  Catch2::Catch2WithMain Qt6::Core Sicnu::Geospatial Sicnu::dataset Sicnu::experiment
  GDAL::GDAL SQLite::SQLite3
)
if(WIN32)
  target_link_libraries(test_r15_B_geodata_persistence PRIVATE ws2_32)
endif()
sicnu_link_jsoncpp(test_r15_B_geodata_persistence)
target_include_directories(test_r15_B_geodata_persistence PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r15_B_geodata_persistence TEST_PREFIX "test_r15_B_geodata_persistence::")

add_executable(test_r15_B_stores test_r15_B_stores.cpp)
target_link_libraries(test_r15_B_stores PRIVATE
  Catch2::Catch2WithMain Qt6::Core Sicnu::data Sicnu::dataset Sicnu::experiment SQLite::SQLite3
)
target_include_directories(test_r15_B_stores PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r15_B_stores TEST_PREFIX "test_r15_B_stores::")

add_executable(test_r15_B_partition_metadata test_r15_B_partition_metadata.cpp)
target_link_libraries(test_r15_B_partition_metadata PRIVATE
  Catch2::Catch2WithMain Qt6::Core Sicnu::data Sicnu::dataset GDAL::GDAL SQLite::SQLite3
)
target_include_directories(test_r15_B_partition_metadata PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r15_B_partition_metadata TEST_PREFIX "test_r15_B_partition_metadata::")

add_executable(test_r15_B_post1505 test_r15_B_post1505.cpp)
target_link_libraries(test_r15_B_post1505 PRIVATE
  Catch2::Catch2WithMain Qt6::Core Sicnu::Geospatial GDAL::GDAL
)
target_include_directories(test_r15_B_post1505 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r15_B_post1505 TEST_PREFIX "test_r15_B_post1505::")

# R15-B #1505 T11: CLI remote entry points block private networks by default
# (popen of the real CLI against a loopback fixture, like test_cli_commands_json).
if(NOT WIN32)
add_executable(test_r15_B_cli_private_network test_r15_B_cli_private_network.cpp
  support/http_range_server.cpp)
target_link_libraries(test_r15_B_cli_private_network PRIVATE Catch2::Catch2WithMain)
sicnu_link_jsoncpp(test_r15_B_cli_private_network)
target_include_directories(test_r15_B_cli_private_network PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_r15_B_cli_private_network PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>")
add_dependencies(test_r15_B_cli_private_network sicnu_geo_rs_cli)
sicnu_discover_tests(test_r15_B_cli_private_network TEST_PREFIX "test_r15_B_cli_private_network::" SKIP_RETURN_CODE 77)
endif()


# ---------------------------------------------------------------------------
# Workflow Engine 2.0 test suites
# ---------------------------------------------------------------------------
add_executable(test_workflow_engine_v2 test_workflow_engine_v2.cpp)
target_link_libraries(test_workflow_engine_v2 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_engine_v2 PRIVATE jsoncpp)
endif()
target_include_directories(test_workflow_engine_v2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_engine_v2)

add_executable(test_workflow_incremental_cache test_workflow_incremental_cache.cpp)
target_link_libraries(test_workflow_incremental_cache PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
)
target_include_directories(test_workflow_incremental_cache PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_incremental_cache)

add_executable(test_workflow_recovery test_workflow_recovery.cpp)
target_link_libraries(test_workflow_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_recovery PRIVATE jsoncpp)
endif()
target_include_directories(test_workflow_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_recovery)

# Track 10 durability R4: real-process crash-recovery matrix. The helper
# binary runs the PRODUCTION coordinator/lock/checkpoint stack in a child
# process; the parent test SIGKILLs it at the injection point and reconciles
# every assertion against the on-disk artifacts. Helper output goes to the
# build root and its path is compiled into the parent target (the
# exprs_ep_helper pattern).
add_executable(workflow_crash_helper workflow_crash_helper.cpp)
set_target_properties(workflow_crash_helper PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
target_link_libraries(workflow_crash_helper PRIVATE
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(workflow_crash_helper PRIVATE jsoncpp)
endif()
target_include_directories(workflow_crash_helper PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)

add_executable(test_workflow_crash_recovery_r4 test_workflow_crash_recovery_r4.cpp
  workflow_crash_injector.cpp
)
target_link_libraries(test_workflow_crash_recovery_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_crash_recovery_r4 PRIVATE jsoncpp)
endif()
target_compile_definitions(test_workflow_crash_recovery_r4 PRIVATE
  SICNU_TEST_CRASH_HELPER="$<TARGET_FILE:workflow_crash_helper>"
)
add_dependencies(test_workflow_crash_recovery_r4 workflow_crash_helper)
target_include_directories(test_workflow_crash_recovery_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
# TEST_PREFIX makes the matrix cases selectable by the durability oracle lane
# regex (workflow|durability|run_lock|lowering), which matches case names.
sicnu_discover_tests(test_workflow_crash_recovery_r4 TEST_PREFIX "test_workflow_crash_recovery_r4::")

add_executable(test_workflow_resume_provenance test_workflow_resume_provenance.cpp
  ${CMAKE_SOURCE_DIR}/src/cli/rs_pipeline_runner.cpp
)
target_link_libraries(test_workflow_resume_provenance PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  sicnu_operators
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow
  sicnu_workflow_runtime
  Sicnu::qgis_display
  Sicnu::data
  qgis_core
  GDAL::GDAL
)
target_include_directories(test_workflow_resume_provenance PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/cli
  ${CMAKE_BINARY_DIR}
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_resume_provenance PRIVATE jsoncpp)
endif()
if(SICNU_EMBED_PYTHON)
  target_link_libraries(test_workflow_resume_provenance PRIVATE
    test_fixture_python_host
    sicnu_python_isolated
  )
  target_include_directories(test_workflow_resume_provenance PRIVATE
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/app
  )
  target_compile_definitions(test_workflow_resume_provenance PRIVATE SICNU_EMBED_PYTHON=1)
endif()
sicnu_link_jsoncpp(test_workflow_resume_provenance)
sicnu_discover_tests(test_workflow_resume_provenance RUN_SERIAL TRUE)

add_executable(test_workflow_run_coordinator test_workflow_run_coordinator.cpp)
target_link_libraries(test_workflow_run_coordinator PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_run_coordinator PRIVATE jsoncpp)
endif()
target_include_directories(test_workflow_run_coordinator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_run_coordinator)

# SIGSTOP/SIGCONT process-freezing race fixture is POSIX-only.
if(NOT WIN32)
add_executable(test_workflow_cache_e2e test_workflow_cache_e2e.cpp)
target_link_libraries(test_workflow_cache_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_workflow_cache_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_workflow_cache_e2e PRIVATE
  SICNU_CLI_BINARY="${CMAKE_BINARY_DIR}/sicnu_geo_rs_cli"
)
sicnu_link_jsoncpp(test_workflow_cache_e2e)
if(TARGET sicnu_geo_rs_cli)
  add_dependencies(test_workflow_cache_e2e sicnu_geo_rs_cli)
endif()
sicnu_discover_tests(test_workflow_cache_e2e)
endif()

add_executable(test_workflow_artifact_gc test_workflow_artifact_gc.cpp)
target_link_libraries(test_workflow_artifact_gc PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_processing
  sicnu_data
  sicnu_task_center
  sicnu_jobs
)
if(TARGET jsoncpp)
  target_link_libraries(test_workflow_artifact_gc PRIVATE jsoncpp)
endif()
target_include_directories(test_workflow_artifact_gc PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_artifact_gc)

# Milestone 2 Batch A Dialogs Empirical Challenge Suite
sicnu_add_dialog_test(test_m2_batch_a_dialogs
  EXTRA_LIBS GDAL::GDAL
)
target_link_libraries(test_m2_batch_a_dialogs PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_m2_batch_a_dialogs PRIVATE
  test_fixture_dialog_forms
)

target_link_libraries(test_m2_batch_a_dialogs PRIVATE
  test_fixture_display_stretch
)


# Milestone 2 Batch B Dialogs Empirical Challenge Suite
# sicnu_algorithm_dialog.cpp is compiled here on purpose (see the note at
# test_fixture_dialog_forms).
sicnu_add_dialog_test(test_m2_batch_b_dialogs
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/sicnu_algorithm_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_accuracy_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classifier_load_dialog.cpp
  EXTRA_LIBS GDAL::GDAL Sicnu::Geospatial qgis_analysis
)

target_link_libraries(test_m2_batch_b_dialogs PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_m2_batch_b_dialogs PRIVATE
  test_fixture_dialog_forms
)
# wave8: QgsProcessingAlgorithmDialogBase::moveShortHelpToTab double free
# regression (#2875 table 4 item 2) — open an algorithm dialog with short
# help offscreen and close it; the delete-before-addTab fix must hold.
# sicnu_algorithm_dialog.cpp is compiled here on purpose (see the note at
# test_fixture_dialog_forms).
sicnu_add_dialog_test(test_gui_wave8_short_help_dialog
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/sicnu_algorithm_dialog.cpp
  TEST_PREFIX "test_gui_wave8_short_help_dialog::"
  EXTRA_LIBS GDAL::GDAL Sicnu::Geospatial qgis_analysis
)

target_link_libraries(test_gui_wave8_short_help_dialog PRIVATE
  test_fixture_dialog_forms
)

# Milestone 3 RsEmptyStateWidget Unit Tests
add_executable(test_rs_empty_state_widget
  test_rs_empty_state_widget.cpp
)
target_link_libraries(test_rs_empty_state_widget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
)
target_include_directories(test_rs_empty_state_widget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_rs_empty_state_widget PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_rs_empty_state_widget)

target_link_libraries(test_rs_empty_state_widget PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Milestone 3 Empirical Challenger Stress Suite
add_executable(test_m3_stress
  test_m3_stress.cpp
)
target_link_libraries(test_m3_stress PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_m3_stress PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_m3_stress PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_m3_stress)

target_link_libraries(test_m3_stress PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)



# Milestone 3 Challenger 2 Adversarial Stress Suite
add_executable(test_m3_adversarial_challenge
  test_m3_adversarial_challenge.cpp
)
target_link_libraries(test_m3_adversarial_challenge PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_m3_adversarial_challenge PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_m3_adversarial_challenge PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_m3_adversarial_challenge PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_m3_adversarial_challenge)

target_link_libraries(test_m3_adversarial_challenge PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Final Challenger 1 Verification Suite
add_executable(test_final_challenge
  test_final_challenge.cpp
  ${CMAKE_SOURCE_DIR}/docs/design/ui/svg-icons/icons.qrc
)
set_target_properties(test_final_challenge PROPERTIES AUTORCC ON)
target_link_libraries(test_final_challenge PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_final_challenge PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_final_challenge PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_final_challenge)

target_link_libraries(test_final_challenge PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Final Challenger 2 Empirical Verification Suite
add_executable(test_final_challenger_2_empirical
  test_final_challenger_2_empirical.cpp
)
target_link_libraries(test_final_challenger_2_empirical PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_final_challenger_2_empirical PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_final_challenger_2_empirical PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_final_challenger_2_empirical)

target_link_libraries(test_final_challenger_2_empirical PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
###############################################################################
# ExpRS Developer Platform 3.0 — plugin/SDK/CLI test matrix
###############################################################################
add_library(hello_plugin MODULE fixtures/hello_plugin/hello_plugin.cpp)
target_include_directories(hello_plugin PRIVATE
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_SOURCE_DIR}/src
)
# RSOperator's out-of-line virtuals live in the shared sicnu_operators target;
# Windows MODULE links must resolve them (Linux allows undefined).
target_link_libraries(hello_plugin PRIVATE sicnu_operators sicnu_operators_core jsoncpp)
set_target_properties(hello_plugin PROPERTIES
  LIBRARY_OUTPUT_NAME hello_plugin
  PREFIX "lib"
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin
)

# Isolation runtime 5.0: misbehaving fixture plugin (crash/hang/flood) for
# the host-process suites + the out-of-process plugin host test.
add_library(isolation_plugin MODULE fixtures/isolation_plugin/isolation_plugin.cpp)
target_include_directories(isolation_plugin PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/sdk
)
target_link_libraries(isolation_plugin PRIVATE sicnu_operators sicnu_operators_core jsoncpp)
set_target_properties(isolation_plugin PROPERTIES
  LIBRARY_OUTPUT_NAME isolation_plugin
  PREFIX "lib"
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugin_fixtures/isolation_plugin
)

sicnu_add_sdk_test(test_plugin_host_process)
target_link_libraries(test_plugin_host_process PRIVATE sicnu_plugins_hostprocess sicnu_operators_core)
target_compile_definitions(test_plugin_host_process PRIVATE
  SICNU_TEST_ISOLATION_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/isolation_plugin"
  SICNU_TEST_PLUGIN_HOST_WORKER="$<TARGET_FILE:exprs_plugin_host_worker>"
)
# #1186: target-scoped builds must build runtime-loaded fixtures first.
add_dependencies(test_plugin_host_process isolation_plugin exprs_plugin_host_worker)

# Review P1-5: legacy in-process PluginHost allowlist / IID gate. Default
# configuration (sicnu_core only); test_plugin_host needs SICNU_EMBED_PYTHON.
add_executable(test_plugin_host_allowlist test_plugin_host_allowlist.cpp)
target_link_libraries(test_plugin_host_allowlist PRIVATE Catch2::Catch2WithMain Qt6::Core sicnu_core)
target_include_directories(test_plugin_host_allowlist PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_plugin_host_allowlist)

sicnu_add_test(test_plugin_manifest)
target_link_libraries(test_plugin_manifest PRIVATE sicnu_sdk)

# Plugin packaging e2e uses rm -rf /tmp, symlink(2) and /etc — POSIX-only.
if(NOT WIN32)
sicnu_add_test(test_exprs_plugin_system)
target_link_libraries(test_exprs_plugin_system PRIVATE sicnu_sdk)
endif()

sicnu_add_test(test_exprs_plugin_loader)
target_link_libraries(test_exprs_plugin_loader PRIVATE sicnu_sdk)
target_compile_definitions(test_exprs_plugin_loader PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_exprs_plugin_loader hello_plugin)

# POSIX-only test (setenv + /tmp path semantics); the Windows lane has no
# equivalent coverage today. See test_help_* for the help-system suites.
if(NOT WIN32)
  sicnu_add_test(test_exprs_external_process)
  target_link_libraries(test_exprs_external_process PRIVATE sicnu_sdk)

  # R14-C FIX-7: loader-injection env deny-list. POSIX-only registration
  # (probes /bin/echo + /bin/sh): the deny-list helper itself is shared with
  # the Windows run() lane, but that lane's refusal is not executed here.
  sicnu_add_test(test_r14_C_external_process_env)
  target_link_libraries(test_r14_C_external_process_env PRIVATE sicnu_sdk)
endif()
# Isolation runtime 5.0: behavior helper + Windows external-process lane
# (CreateProcessW implementation). The helper is cross-platform so the same
# assertions can run on any lane.
add_executable(exprs_ep_helper helper_external_process.cpp)
set_target_properties(exprs_ep_helper PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
if(WIN32)
  sicnu_add_sdk_test(test_exprs_external_process_win)
  target_compile_definitions(test_exprs_external_process_win PRIVATE
    SICNU_TEST_EP_HELPER="${CMAKE_BINARY_DIR}/exprs_ep_helper.exe"
  )
endif()

# Isolation runtime 5.0: host-process protocol contract suites (sdk-only).
sicnu_add_sdk_test(test_exprs_ipc)
sicnu_add_sdk_test(test_plugin_capabilities)
# Plugin-platform 8.0: declarative out-of-process UI schema contract.
sicnu_add_sdk_test(test_plugin_ui_schema)
# Public SDK install surface: installed-header include closure + the
# four-site plugin API version parity. Reads the source tree only.
sicnu_add_sdk_test(test_sdk_public_surface)
# #2315: bounded JSON reader. Header-only, jsoncpp comes through sicnu_sdk.
sicnu_add_sdk_test(test_jsonio)
# CLI 3.0 public command surface: accepted ↔ dispatched ↔ documented parity.
# Reads src/cli/cli_commands.cpp + docs/headless/README.md (source tree only).
sicnu_add_sdk_test(test_cli_command_surface)

sicnu_add_test(test_exprs_workflow_schema)
target_link_libraries(test_exprs_workflow_schema PRIVATE sicnu_sdk)

if(Python_EXECUTABLE AND TARGET sicnu_geo_rs_cli)
  add_test(NAME cli_workflow_execution
    COMMAND "${Python_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cli_workflow_execution.py"
            "$<TARGET_FILE:sicnu_geo_rs_cli>")
  set_tests_properties(cli_workflow_execution PROPERTIES TIMEOUT 300 LABELS SLOW)
  sicnu_set_test_env(cli_workflow_execution)
endif()

# popen()/WEXITSTATUS CLI-spawn fixture is POSIX-only.
if(NOT WIN32)
# Surface-11: batch manifest runner (unit level, no CLI binary needed).
# #2833: the CTest names must carry the target stem so the lane selection
# regex (`…|cli_batch`) matches the per-case discoveries, not just aliases —
# without the prefix the 12 [cli_batch] cases deterministically missed the run.
sicnu_add_test(test_cli_batch_manifest TEST_PREFIX "test_cli_batch_manifest::")
target_link_libraries(test_cli_batch_manifest PRIVATE sicnu_cli_batch sicnu_sdk $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>)

sicnu_add_test(test_cli_commands_json)
# Track 14: sicnu_agent (reached PRIVATELY through sicnu_plugins_framework)
# references agent_loop symbols; the executable link must name the archive
# itself. Same link-graph class as open PR #1335 - rebase note in the PR body.
target_link_libraries(test_cli_commands_json PRIVATE sicnu_sdk sicnu_plugins_framework $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>)
# 8.0: data identity / data cache check tests drive the CLI against an
# in-test loopback range server (shared fixture with the io suites).
target_sources(test_cli_commands_json PRIVATE support/http_range_server.cpp)
target_include_directories(test_cli_commands_json PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_cli_commands_json PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_cli_commands_json sicnu_geo_rs_cli)

# Track 14 (WP-A): per-command exit-code contract conformance. Same POSIX
# popen()/WEXITSTATUS CLI-spawn fixture as test_cli_commands_json.
if(NOT WIN32)
sicnu_add_test(test_cli_exit_codes_r4)
target_link_libraries(test_cli_exit_codes_r4 PRIVATE sicnu_sdk sicnu_plugins_framework)
target_compile_definitions(test_cli_exit_codes_r4 PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_cli_exit_codes_r4 sicnu_geo_rs_cli)

# Track 14 (WP-B): structured error-message four-tuple on failure paths.
sicnu_add_test(test_cli_error_messages_r4)
target_link_libraries(test_cli_error_messages_r4 PRIVATE sicnu_sdk sicnu_plugins_framework)
target_compile_definitions(test_cli_error_messages_r4 PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_cli_error_messages_r4 sicnu_geo_rs_cli)

# Track 14 (WP-E): parse-time rejection with zero side effects.
sicnu_add_test(test_cli_fail_fast_r4)
target_link_libraries(test_cli_fail_fast_r4 PRIVATE sicnu_sdk sicnu_plugins_framework)
target_compile_definitions(test_cli_fail_fast_r4 PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_cli_fail_fast_r4 sicnu_geo_rs_cli)

# Track 14 (WP-C): README command vocabulary <-> CLI, bidirectional. Reads
# the source tree (like test_cli_command_surface) and spawns the real binary
# (like test_cli_commands_json) — POSIX popen only.
if(NOT WIN32)
sicnu_add_sdk_test(test_cli_help_vocabulary_r4)
target_compile_definitions(test_cli_help_vocabulary_r4 PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_cli_help_vocabulary_r4 sicnu_geo_rs_cli)
endif()

# Track 14 (WP-D): CLI-side parity assertions for the three-surface table.
sicnu_add_test(test_surface_parity_r4)
target_link_libraries(test_surface_parity_r4 PRIVATE sicnu_sdk sicnu_plugins_framework)
target_compile_definitions(test_surface_parity_r4 PRIVATE
  SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
)
add_dependencies(test_surface_parity_r4 sicnu_geo_rs_cli)
endif()
endif()

# The plugins host runtime: registry bridging + external tool operator.
sicnu_add_test(test_plugins_runtime_host TIMEOUT 120)
target_link_libraries(test_plugins_runtime_host PRIVATE sicnu_plugins_framework sicnu_sdk sicnu_workflow_runtime)

# R14-C FIX-5/FIX-6: provider take-over + builtin operator shadowing refusals.
sicnu_add_test(test_r14_C_plugin_registration)
target_link_libraries(test_r14_C_plugin_registration PRIVATE sicnu_plugins_framework sicnu_sdk sicnu_workflow_runtime)

# Owner-scoped unload barrier (#747).
sicnu_add_test(test_plugin_execution_barrier)
target_link_libraries(test_plugin_execution_barrier PRIVATE sicnu_plugins_framework sicnu_sdk)

# Plugin-platform 8.0: declarative UI schema renderer (host-owned widgets,
# fake delegate; offscreen Qt).
sicnu_add_test(test_plugin_ui_schema_host)
target_link_libraries(test_plugin_ui_schema_host PRIVATE Qt6::Test)
target_link_libraries(test_plugin_ui_schema_host PRIVATE sicnu_plugins_framework sicnu_sdk)


# — Harness 4.0 (Pi Spatial Scientist & Agent Harness) —
# Error taxonomy (Phase 12) and canonical tool manifest/taxonomy (Phases 1/2).
sicnu_add_test(test_harness_error)
sicnu_link_jsoncpp(test_harness_error)

# — Track 8 R4 WP-A: model-authored plan layer of the LLM failure matrix —
# adversarial pins + new contracts (type confusion, duplicate outputs,
# step bound). See .planning/agent-harness-r4/PLAN.md.
sicnu_add_test(test_harness_adversarial_matrix TEST_PREFIX "test_harness_adversarial_matrix::")
sicnu_link_jsoncpp(test_harness_adversarial_matrix)

# — Track 8 R4 WP-B/WP-C/WP-D/WP-E: adversarial hardening lanes —
# verifier robustness, ledger completeness, grounding/evidence oracle,
# session-checkpoint recovery pressure. See .planning/agent-harness-r4/PLAN.md.
sicnu_add_test(test_verifier_robustness_r4 TEST_PREFIX "test_verifier_robustness_r4::")
sicnu_link_jsoncpp(test_verifier_robustness_r4)

sicnu_add_test(test_context_ledger_completeness_r4)
sicnu_link_jsoncpp(test_context_ledger_completeness_r4)

sicnu_add_test(test_grounding_evidence_r4 TEST_PREFIX "test_grounding_evidence_r4::")
sicnu_link_jsoncpp(test_grounding_evidence_r4)

sicnu_add_test(test_runloop_recovery_r4)
sicnu_link_jsoncpp(test_runloop_recovery_r4)

# — Track 8 R4 WP-F: boundary matrix over harness tool entry points + the
# error taxonomy envelope. See .planning/agent-harness-r4/PLAN.md.
sicnu_add_test(test_harness_boundaries_r4)
sicnu_link_jsoncpp(test_harness_boundaries_r4)


# — Scientific Workflow Compiler 10.0 (ADR 0149) —
# Typed WorkflowIR: fail-closed reader, closed fact vocabulary, bounds,
# deterministic normalize/fingerprint, structural validation.
sicnu_add_test(test_workflow_ir)
sicnu_link_jsoncpp(test_workflow_ir)

# Static analysis: typed issues over typed facts, fact-status severity
# discipline, deterministic order.
sicnu_add_test(test_workflow_analysis)
sicnu_link_jsoncpp(test_workflow_analysis)

# Deterministic repair insertion: closed rule table, risk classes, evidence
# records, decision refusals, idempotence.
sicnu_add_test(test_workflow_repair)
sicnu_link_jsoncpp(test_workflow_repair)

# Fact model 2.0 (compiler & grounding 11): temporal cadence/regularity,
# unit-aware resolution, quality masks, product/model/resource facts.
sicnu_add_test(test_workflow_facts_11)
sicnu_link_jsoncpp(test_workflow_facts_11)

# Analysis 2.0 (compiler & grounding 11): temporal calendar, numeric-domain
# chain, band identity, output identity.
sicnu_add_test(test_workflow_analysis_11)
sicnu_link_jsoncpp(test_workflow_analysis_11)

# Bounded grounding probes (compiler & grounding 11).
sicnu_add_test(test_grounding_probes_11)
sicnu_link_jsoncpp(test_grounding_probes_11)

# Provenance projection + prepared decisions + explain (compiler & grounding 11).
sicnu_add_test(test_provenance_projection_11)
sicnu_link_jsoncpp(test_provenance_projection_11)

# Harness session checkpoint/resume with stale invalidation + budgeted
# deterministic tool shortlist.
sicnu_add_test(test_context_checkpoint TEST_PREFIX "test_context_checkpoint::")
sicnu_link_jsoncpp(test_context_checkpoint)
sicnu_add_test(test_tool_shortlist)
sicnu_link_jsoncpp(test_tool_shortlist)

# The staged planner: compileWorkflow over IR/recipe, plan<->IR conversion,
# lowering with provenance.
sicnu_add_test(test_workflow_planner)
sicnu_link_jsoncpp(test_workflow_planner)
# R3 track 14: the ScientificPlan → projectPlanToIr → compileWorkflow chain
# cases compile into this target (planner is a Qt-free leaf; the harness
# compiler stays the only lowering authority).
target_link_libraries(test_workflow_planner PRIVATE sicnu_planner)

sicnu_add_test(test_harness_catalog)
sicnu_link_jsoncpp(test_harness_catalog)


sicnu_add_test(test_harness_grounding)
sicnu_link_jsoncpp(test_harness_grounding)


# Harness 4.0 evals: six deterministic RS scenarios + anti-hallucination +
# token budgets (mission Phases 18-20).
sicnu_add_test(test_harness_evals)
sicnu_add_test(test_harness_evidence TEST_PREFIX "test_harness_evidence::")
sicnu_add_test(test_harness_eval_corpus)
sicnu_add_source_contract_test(test_eval_corpus_references)
sicnu_link_jsoncpp(test_eval_corpus_references)
sicnu_add_source_contract_test(test_recipe_substitution)
sicnu_link_jsoncpp(test_recipe_substitution)

# Recipe → operator schema gate (2026-11-28 review): every recipe step's
# literal params must name a live operator param inside its enum vocabulary.
# Baseline ratchet — see tests/test_recipe_operator_contract.cpp header.
sicnu_add_test(test_recipe_operator_contract)
sicnu_link_jsoncpp(test_harness_evals)

# D9: lab copilot (teaching mode) evaluation suite — must-refuse reverse
# cases, diagnostic brain, step anchoring, budgets.
sicnu_add_test(test_harness_lab_evals)
sicnu_link_jsoncpp(test_harness_lab_evals)

# Teacher credential gate (SICNU_LAB_TEACHER_TOKEN): focused, minimal-link
# regression test for the inverted constant-time comparison (#1202). Kept
# tiny on purpose so it builds even when the heavy harness suites do not.
add_executable(test_teacher_credential test_teacher_credential.cpp)
target_link_libraries(test_teacher_credential PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_teacher_credential PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_link_jsoncpp(test_teacher_credential)
sicnu_discover_tests(test_teacher_credential)


# Harness 7.0 capability-knowledge drift guard: entries vs the live operator
# registry, operator x-rs-contract facts, and the closed intent vocabulary.
sicnu_add_test(test_capability_drift)
sicnu_link_jsoncpp(test_capability_drift)

# R6 source-of-truth gates (operator registration parity, recipe operator
# ids, living-docs surface ids) — full registry stack needed for the live
# RSOperatorRegistry authority.
sicnu_add_test(test_source_truth_gates)
sicnu_link_jsoncpp(test_source_truth_gates)


# Contract Platform 9.0: mechanical implementation↔schema projection guard
# (the permanent fix class for #872/#879/#880) + canonical descriptor tests.
sicnu_add_test(test_contract_projection_9)
target_link_libraries(test_contract_projection_9 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_projection_9)

# Exercise source scanning with small trees, independent of the live registry.
add_executable(test_contract_scanner_regressions test_contract_scanner_regressions.cpp)
target_link_libraries(test_contract_scanner_regressions PRIVATE Catch2::Catch2WithMain sicnu_contracts)
sicnu_discover_tests(test_contract_scanner_regressions)

# Contract Platform 9.0: command/help/action reference graph (#869/#881/#882)
# and the HelpContentStore single-load regression (#871).
sicnu_add_test(test_command_contract_9)
target_link_libraries(test_command_contract_9 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_command_contract_9)

# Contract Platform 9.0: error-taxonomy ↔ diagnostics census (#870).
sicnu_add_test(test_diagnostics_contract_9)
target_link_libraries(test_diagnostics_contract_9 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_diagnostics_contract_9)

# Contract Platform 9.0: capability knowledge / tool / recipe floors (M4).
sicnu_add_test(test_capability_contract_9)
target_link_libraries(test_capability_contract_9 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_capability_contract_9)

# Contract Platform 9.0: contract inventory graph + snapshot freshness (M0).
sicnu_add_test(test_contract_platform_9)
target_link_libraries(test_contract_platform_9 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_platform_9)

# RS14-11: evidence-first agent session core (pure C++; no Qt/GDAL link).
add_executable(test_agent_loop_core test_agent_loop_core.cpp)
target_link_libraries(test_agent_loop_core PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_core)

# RS14-11 journal publication oracle: torn-publish stress, Unicode/deep-path
# reopen, failed-publish recovery (pure C++; no Qt/GDAL link).
add_executable(test_agent_loop_journal_durability test_agent_loop_journal_durability.cpp)
target_link_libraries(test_agent_loop_journal_durability PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_journal_durability)

# R30-T05 WP06: journal reader byte-bound envelope (at-cap load, over-cap
# typed refusal, multi-chunk documents read to the end; pure C++).
add_executable(test_r30_t05_journal_read_bound test_r30_t05_journal_read_bound.cpp)
target_link_libraries(test_r30_t05_journal_read_bound PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_r30_t05_journal_read_bound)

# RS14-11: seam interfaces, deterministic offline doubles, session policy.
add_executable(test_agent_loop_seams test_agent_loop_seams.cpp)
target_link_libraries(test_agent_loop_seams PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_seams)

# RS14-11: session driver — dry-run / plan-only / execute-with-verify modes.
add_executable(test_agent_loop_modes test_agent_loop_modes.cpp)
target_link_libraries(test_agent_loop_modes PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_modes)

# RS14-11: full-loop E2E on deterministic offline doubles (slices D/E/F).
add_executable(test_agent_loop_e2e test_agent_loop_e2e.cpp)
target_link_libraries(test_agent_loop_e2e PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_e2e)

# RS14-11: journal restart/resume of a cancelled session.
add_executable(test_agent_loop_resume test_agent_loop_resume.cpp)
target_link_libraries(test_agent_loop_resume PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_agent_loop_resume)

# Agent Operations & Recovery Control Center (Qt-free core).
add_executable(test_agent_ops_core test_agent_ops_core.cpp)
target_link_libraries(test_agent_ops_core PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
)
sicnu_discover_tests(test_agent_ops_core TEST_PREFIX "test_agent_ops_core::")

# OCR P1 #2760 — the ops session channel must honor the installed course
# policy and ignore the model-reachable wire domain.
add_executable(test_agent_ops_ocr_p1_2760 test_agent_ops_ocr_p1_2760.cpp)
target_link_libraries(test_agent_ops_ocr_p1_2760 PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
)
sicnu_discover_tests(test_agent_ops_ocr_p1_2760 TEST_PREFIX "test_agent_ops_ocr_p1_2760::")

# Milestone 3: TaskCenterExecutor Seam & Admission Convergence
add_executable(test_agent_ops_task_center_executor
  test_agent_ops_task_center_executor.cpp
)
target_link_libraries(test_agent_ops_task_center_executor PRIVATE
  Catch2::Catch2WithMain
  # sicnu_agent_loop arrives via sicnu_agent_ops's PUBLIC WHOLE_ARCHIVE edge
  # (#1394 one-edge-one-feature): a second plain item here is a hard CMake
  # >= 3.24 generate error.
  sicnu_agent_ops
  sicnu_task_center
  sicnu_jobs
  sicnu_processing
  sicnu_workflow
  sicnu_workflow_runtime
  qgis_core
  Qt6::Core
)
target_include_directories(test_agent_ops_task_center_executor PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_agent_ops_task_center_executor
  TEST_PREFIX "test_agent_ops_task_center_executor::"
  PROPERTIES TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE
)

# Agent ops driver: per-session bookkeeping + reconcile + seam gate
# (Qt-free core, Catch2 only).
add_executable(test_agent_ops_driver test_agent_ops_driver.cpp)
target_link_libraries(test_agent_ops_driver PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
)
sicnu_discover_tests(test_agent_ops_driver)

# CLI `session` command: flag parsing + typed exit codes over an injected
# driver (needs Qt6::Core for the CliIO envelope contract).
add_executable(test_cli_agent_ops test_cli_agent_ops.cpp)
target_link_libraries(test_cli_agent_ops PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_cli_agent_ops
  sicnu_agent_ops
)
sicnu_discover_tests(test_cli_agent_ops)

# Production agent_loop verifier seam over harness::verifyArtifact (needs
# GDAL for the real-raster oracle; sicnu_agent for harness + adapter).
add_executable(test_agent_session_adapter test_agent_session_adapter.cpp)
target_link_libraries(test_agent_session_adapter PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_agent
  sicnu_processing
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_agent_session_adapter PRIVATE jsoncpp)
else()
  target_link_libraries(test_agent_session_adapter PRIVATE jsoncpp)
endif()
sicnu_discover_tests(test_agent_session_adapter)

# Agent Ops Control Center UI offscreen smoke (optional when UI lib present).
if(TARGET sicnu_agent_ops_ui)
  add_executable(test_agent_ops_ui_smoke test_agent_ops_ui_smoke.cpp)
  target_link_libraries(test_agent_ops_ui_smoke PRIVATE
    Catch2::Catch2WithMain
    sicnu_agent_ops_ui
    Qt6::Widgets
    Qt6::Test
  )
  sicnu_discover_tests(test_agent_ops_ui_smoke)
endif()

# Unified Scientific Verifier Slice A (#1191): status lattice, versioned
# spec/report serde, error codes, sha256 (pure C++; no Qt/GDAL link).
add_executable(test_verifier_schema test_verifier_schema.cpp)
target_link_libraries(test_verifier_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_schema TEST_PREFIX "test_verifier_schema::")

# ADR 0218 verification-core merge pin: one lattice behind three spellings,
# fail-closed engine verdicts, pack rejection and digest refusals, exercised
# through the authority headers (src/verification) since the forwarding
# layer was removed. Light target like the other verifier lanes:
# sicnu_verification + Catch2 only.
add_executable(test_verify_core_unification test_verify_core_unification.cpp)
target_link_libraries(test_verify_core_unification PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verify_core_unification TEST_PREFIX "test_verify_core_unification::")

# arch-debt-layer2 forwarding-removal pin: the src/verify forwarding headers
# must not resolve again; the authority surface is the only include path.
add_executable(test_verify_forwarding_removed test_verify_forwarding_removed.cpp)
target_link_libraries(test_verify_forwarding_removed PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verify_forwarding_removed TEST_PREFIX "test_verify_forwarding_removed::")


# Unified Scientific Verifier engine completion (#1191 slices B..G): check
# dispatch, packs, two-level rollup, renders, projections and the
# adversarial battery. All light targets: sicnu_verification + Catch2 + jsoncpp
# only — no Qt, no GDAL, no QGIS link.
add_executable(test_verifier_engine test_verifier_engine.cpp)
target_link_libraries(test_verifier_engine PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_engine TEST_PREFIX "test_verifier_engine::")

add_executable(test_verifier_numeric test_verifier_numeric.cpp)
target_link_libraries(test_verifier_numeric PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_numeric TEST_PREFIX "test_verifier_numeric::")

add_executable(test_verifier_provenance test_verifier_provenance.cpp)
target_link_libraries(test_verifier_provenance PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_provenance TEST_PREFIX "test_verifier_provenance::")

add_executable(test_verifier_packs test_verifier_packs.cpp)
target_link_libraries(test_verifier_packs PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_packs TEST_PREFIX "test_verifier_packs::")

add_executable(test_verifier_levels test_verifier_levels.cpp)
target_link_libraries(test_verifier_levels PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_levels TEST_PREFIX "test_verifier_levels::")

add_executable(test_verifier_render test_verifier_render.cpp)
target_link_libraries(test_verifier_render PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_render TEST_PREFIX "test_verifier_render::")

add_executable(test_verifier_adversarial test_verifier_adversarial.cpp)
target_link_libraries(test_verifier_adversarial PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
sicnu_discover_tests(test_verifier_adversarial TEST_PREFIX "test_verifier_adversarial::")

# ADR 0172 real provider adapters (R3 track): filesystem/provenance/
# checkpoint adapters driving the REAL engine over real records, the
# cross-projection no-verdict-flip seam (harness / lab evidence / teaching)
# and the canonical-text locale-invariant contract. Qt/GDAL-free.
add_executable(test_verify_adapters test_verify_adapters.cpp)
target_link_libraries(test_verify_adapters PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
  sicnu_verify_adapters
  sicnu_teaching
)
sicnu_discover_tests(test_verify_adapters TEST_PREFIX "test_verify_adapters::")

# The GDAL grid probe over real GTiff/VRT fixtures written through the
# driver itself: size/bands/CRS/NoData/NaN fractions, open failure,
# tamper-evidence and CRS-less mismatches through the real engine.
add_executable(test_verify_adapters_grid test_verify_adapters_grid.cpp)
target_link_libraries(test_verify_adapters_grid PRIVATE
  Catch2::Catch2WithMain
  sicnu_verify_adapters_gdal
)
sicnu_discover_tests(test_verify_adapters_grid TEST_PREFIX "test_verify_adapters_grid::")

# RS14-02 Scientific Preflight Engine: typed findings + versioned, deterministic
# PreflightReport schema (pure C++; no Qt/GDAL link).
add_executable(test_preflight_report_schema test_preflight_report_schema.cpp)
target_link_libraries(test_preflight_report_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_report_schema TEST_PREFIX "test_preflight_report_schema::")

# RS14-03 Scientific Repair Planner: versioned repair_plan/1.0 schema,
# SHA-256/16 fingerprints, fail-closed envelope reader (Qt-free leaf).
add_executable(test_repair_planner_schema test_repair_planner_schema.cpp)
target_link_libraries(test_repair_planner_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_repair_planner
)
sicnu_discover_tests(test_repair_planner_schema)

# RS14-03 completion: requirement synthesis, provider-driven candidates,
# auto policy, deterministic plan/result/fragment, teaching/agent views and
# the tamper-evident planning state (Qt-free leaf; the integration case reads
# the real capability knowledge documents).
add_executable(test_repair_planner_completion test_repair_planner_completion.cpp)
target_link_libraries(test_repair_planner_completion PRIVATE
  Catch2::Catch2WithMain
  sicnu_repair_planner
)
target_compile_definitions(test_repair_planner_completion PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_repair_planner_completion)

# RS14-20 Scientific Recipe Compiler (#1206): schema, compiler, validator,
# registry, lookup, equivalence and the lab document/source contract —
# Qt-free leaves over sicnu_recipes.
add_executable(test_recipe_schema test_recipe_schema.cpp)
target_link_libraries(test_recipe_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_recipe_schema)

add_executable(test_recipe_compiler test_recipe_compiler.cpp)
target_link_libraries(test_recipe_compiler PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_recipe_compiler)

add_executable(test_recipe_validator test_recipe_validator.cpp)
target_link_libraries(test_recipe_validator PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_recipe_validator TEST_PREFIX "test_recipe_validator::")

add_executable(test_recipe_registry test_recipe_registry.cpp)
target_link_libraries(test_recipe_registry PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_recipe_registry)

add_executable(test_recipe_lookup test_recipe_lookup.cpp)
target_link_libraries(test_recipe_lookup PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_recipe_lookup)

add_executable(test_recipe_equivalence test_recipe_equivalence.cpp)
target_link_libraries(test_recipe_equivalence PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
# The equivalence gate reads the shipped labs, sidecar catalogs and committed
# artifacts straight from the source tree.
target_compile_definitions(test_recipe_equivalence PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_recipe_equivalence)

add_executable(test_lab_document test_lab_document.cpp)
target_link_libraries(test_lab_document PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_lab_document)

add_executable(test_lab_source test_lab_source.cpp)
target_link_libraries(test_lab_source PRIVATE
  Catch2::Catch2WithMain
  sicnu_recipes
)
sicnu_discover_tests(test_lab_source)


# Structure oracle: build/test wiring drift gate — every src/**/CMakeLists
# reachable from root, every src/**/*.cpp named by an eligible build script,
# every test_*.cpp registered. Pure std::filesystem; no Qt/GDAL link.
add_executable(test_build_wiring_drift test_build_wiring_drift.cpp)
target_link_libraries(test_build_wiring_drift PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_build_wiring_drift PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_build_wiring_drift PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_build_wiring_drift PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
sicnu_discover_tests(test_build_wiring_drift)

# RS14-18 Undergraduate Curriculum Pack: curriculum catalog/progress/availability
# over the agent harness (sicnu_agent already in the sicnu_add_test stack).
sicnu_add_test(test_curriculum)
sicnu_link_jsoncpp(test_curriculum)
# The shipped-manifest case anchors the real repo data; without this define
# it falls back to "." and only passes when run from the source root.
target_compile_definitions(test_curriculum PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# RS14-15 Explainable Scientific Workflow: provenance + step explanation schema
# (sicnu_explain links jsoncpp PUBLIC).
add_executable(test_explain_schema test_explain_schema.cpp)
target_link_libraries(test_explain_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_explain
)
sicnu_discover_tests(test_explain_schema)

# RS14-13 Scientific Fault Injection Lab: registry, expectations, fixtures,
# observables, diagnosis (sicnu_faultlab links jsoncpp PUBLIC).
add_executable(test_faultlab test_faultlab.cpp)
target_link_libraries(test_faultlab PRIVATE
  Catch2::Catch2WithMain
  sicnu_faultlab
)
sicnu_discover_tests(test_faultlab)

# R8 (#1464): closed param vocabulary honesty — declared params must be
# consumed by their transform (cell_size was accepted-and-inert).
add_executable(test_faultlab_params_r8 test_faultlab_params_r8.cpp)
target_link_libraries(test_faultlab_params_r8 PRIVATE
  Catch2::Catch2WithMain
  sicnu_faultlab
)
target_compile_definitions(test_faultlab_params_r8 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# TEST_PREFIX so the discovered names are "<binary>::<case>": without it they
# are bare Catch2 case names, so `-R test_faultlab_params_r8…` matched zero
# tests and this binary's cases silently never ran (GOAL-02 I3; #3002 §6).
sicnu_discover_tests(test_faultlab_params_r8 TEST_PREFIX "test_faultlab_params_r8::")

# R16-A T02: canonical/digest fail-closed alignment + scenario loader operand
# honesty (faultlab track; same leaf lane, no new links).
add_executable(test_r16_a_faultlab test_r16_a_faultlab.cpp)
target_link_libraries(test_r16_a_faultlab PRIVATE
  Catch2::Catch2WithMain
  sicnu_faultlab
)
sicnu_discover_tests(test_r16_a_faultlab TEST_PREFIX "test_r16_a_faultlab::")

# R16-A T02: grader canonical-walk depth budget (grader track; jsoncpp leaf).
add_executable(test_r16_a_grader test_r16_a_grader.cpp)
target_link_libraries(test_r16_a_grader PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_r16_a_grader TEST_PREFIX "test_r16_a_grader::")

# RS14-05 Process-aware Experiment Grader: engine/types/error/json/sha256
# schema (sicnu_grader links jsoncpp PUBLIC).
add_executable(test_grader_schema test_grader_schema.cpp)
target_link_libraries(test_grader_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_grader_schema TEST_PREFIX "test_grader_schema::")

# RS14-05 Slices B/C: matching/scoring engine, document-shape adapters and
# report renderers (same leaf lane, no new links).
add_executable(test_grader_engine test_grader_engine.cpp)
target_link_libraries(test_grader_engine PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_grader_engine TEST_PREFIX "test_grader_engine::")

# Wave-5 (SP-04-F01 #2313): sequencing/requiredStages probes must honor a
# criterion's acceptedAlternatives. Same leaf lane as test_grader_engine.
add_executable(test_grader_wave5_alternatives test_grader_wave5_alternatives.cpp)
target_link_libraries(test_grader_wave5_alternatives PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_grader_wave5_alternatives TEST_PREFIX "test_grader_wave5_alternatives::")

add_executable(test_grader_adapters test_grader_adapters.cpp)
target_link_libraries(test_grader_adapters PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_grader_adapters TEST_PREFIX "test_grader_adapters::")

add_executable(test_grader_render test_grader_render.cpp)
target_link_libraries(test_grader_render PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_grader_render TEST_PREFIX "test_grader_render::")

# LabSpec v3 runtime: checkpoint verify, hint policy, session state/store,
# spec runtime (sicnu_lab_runtime links jsoncpp PUBLIC).
add_executable(test_lab_runtime test_lab_runtime.cpp)
target_link_libraries(test_lab_runtime PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
sicnu_discover_tests(test_lab_runtime)

# Contract Platform 10.0: scientific contract registry completeness and
# known answers against the LIVE operator registry (append-only block).
sicnu_add_test(test_scientific_contract_10)
target_link_libraries(test_scientific_contract_10 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_scientific_contract_10)

# Contract Platform 10.0: cross-projection drift gates for the projections
# contract-9 did not bind (determinism agreement, sidecar io projection,
# LabSpec operator references).
sicnu_add_test(test_drift_projection_10)
target_link_libraries(test_drift_projection_10 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_drift_projection_10)

# Verification Platform 10.0: metamorphic invariants, reproducibility
# replay, seed determinism, bounded CRS refusal fuzz, provenance checks.
sicnu_add_test(test_science_verification_10 TEST_PREFIX "test_science_verification_10::")
target_link_libraries(test_science_verification_10 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_science_verification_10)

# Verification Platform 11.0 (F09 census 2.0): determinism & contract
# coverage census bound to the live registry; scanner honesty via a
# synthetic registration tree; committed census snapshot byte gate
# (append-only block).
sicnu_add_test(test_contract_census_11)
target_link_libraries(test_contract_census_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_census_11)

# Contract Platform 9.0: contract generation cost baseline (M8). Evidence
# artifact via `benchmark_contract9 --out <json>`.
# Temporal Platform 10.0 scale evidence (regularize / harmonic-breaks /
# 100k-region reducer / per-year phenology). Evidence only, never a gate:
# benchmark_temporal10 --out benchmarks/temporal10.json
add_executable(benchmark_temporal10
  benchmark_temporal10.cpp
)
target_link_libraries(benchmark_temporal10 PRIVATE
  sicnu_processing
  Qt6::Core
)
if(TARGET jsoncpp)
  target_link_libraries(benchmark_temporal10 PRIVATE jsoncpp)
endif()
target_include_directories(benchmark_temporal10 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}
)

add_executable(benchmark_contract9
  benchmark_contract9.cpp
)
target_link_libraries(benchmark_contract9 PRIVATE
  sicnu_contracts
  sicnu_operators
  Qt6::Core
)
if(TARGET jsoncpp)
  target_link_libraries(benchmark_contract9 PRIVATE jsoncpp)
endif()
target_include_directories(benchmark_contract9 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_definitions(benchmark_contract9 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Token registry load-failure contract: deliberately minimal linkage
# (cartography token/style parsing only) so corrupt catalog files can be
# exercised without building the qgis/mapspec monolith.
add_executable(test_cartography_token_registry test_cartography_token_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/cartography/design_tokens.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/cartography/style_spec.cpp)
target_link_libraries(test_cartography_token_registry PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui)
target_include_directories(test_cartography_token_registry PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_cartography_token_registry PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_link_jsoncpp(test_cartography_token_registry)
sicnu_discover_tests(test_cartography_token_registry TEST_PREFIX "test_cartography_token_registry::")

# Recipe output-path contract: deliberately minimal linkage (catalog +
# controlled resolver stub) so non-raster output extensions are behaviorally
# pinned without building the processing monolith.
add_executable(test_recipe_output_extensions test_recipe_output_extensions.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/harness/recipe_catalog.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/harness/harness_error.cpp
)

target_link_libraries(test_recipe_output_extensions PRIVATE
  test_fixture_agent_tools
)

target_link_libraries(test_recipe_output_extensions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_recipe_output_extensions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_recipe_output_extensions PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_link_jsoncpp(test_recipe_output_extensions)
sicnu_discover_tests(test_recipe_output_extensions)

# Harness 9.0 contract floors: suggested-action resolution (#881) and recipe
# gate truth/degradation semantics (#867), cross-checked against the live
# tool registry and the authoritative workbench command definitions.
sicnu_add_test(test_harness9_contracts)
sicnu_link_jsoncpp(test_harness9_contracts)
sicnu_add_test(test_harness_loop_termination)
sicnu_link_jsoncpp(test_harness_loop_termination)

# #2321 icon resource smoke — deliberately light: the qrc compiles into the
# test binary itself (AUTORCC), NOT through the shell static lib, so the
# smoke exercises the resource file exactly as shipped and links in seconds.
qt_add_executable(test_icon_resources test_icon_resources.cpp
  ${CMAKE_SOURCE_DIR}/docs/design/ui/svg-icons/icons.qrc)
target_link_libraries(test_icon_resources PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets)
target_include_directories(test_icon_resources PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
sicnu_discover_tests(test_icon_resources TEST_PREFIX "test_icon_resources::")



# ── Unified Help System 6.0 ────────────────────────────────────────────────
# Knowledge-layer tests: Qt Core + jsoncpp only (no GUI/qgis linkage), so the
# suite builds and runs fast while guarding the bounded-resource contracts.
# NOTE: help_content.qrc is compiled into the *executable* — RCC initializers
# inside static libraries are discarded by the linker.
function(sicnu_add_help_test NAME)
  qt_add_executable(${NAME} ${NAME}.cpp
    ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
  )
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Sicnu::help
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_help_test(test_help_core)

# ── RS14-12 teaching autonomy ladder ───────────────────────────────────────
# Policy-layer tests: Catch2 + Sicnu::autonomy (jsoncpp transitively) only —
# no Qt, no QGIS — so the level semantics, schema, decision engine, audit
# log and projection suites build and run fast. Gate-wiring tests that must
# exercise the real seams use the standard heavy helper (sicnu_add_test).
function(sicnu_add_autonomy_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::autonomy
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_autonomy_test(test_autonomy_policy)
sicnu_add_autonomy_test(test_autonomy_classification)
sicnu_add_autonomy_test(test_autonomy_decision)
sicnu_add_autonomy_test(test_autonomy_precedence)
sicnu_add_autonomy_test(test_autonomy_audit)
sicnu_add_autonomy_test(test_autonomy_projection)
sicnu_add_autonomy_test(test_autonomy_holder)

# Gate wiring: exercises the real seams (lab copilot entry point, the
# SpatialToolRegistry execute path for harness:execute_plan), so it uses the
# standard heavy helper.
sicnu_add_test(test_autonomy_gate)
sicnu_link_jsoncpp(test_autonomy_gate)

# Coverage & drift contracts against the LIVE operator registry + harness
# taxonomy: reuses the standard heavy test helper (sicnu_operators +
# sicnu_agent + processing) because the whole point is real schemas/codes.
sicnu_add_test(test_help_coverage)
target_sources(test_help_coverage PRIVATE
  # availability fact adapter pulls ContextRules, whose implementation lives
  # in the shell sources — compile the trio here as well (workbench host
  # satisfies selection_context's dependency chain)
  # embed the help knowledge content (RCC init must live in the executable)
  ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
)
target_include_directories(test_help_coverage PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_help_coverage PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Fixture last so single-pass archive resolution sees the help libraries'
# undefined workbench symbols before the archive that satisfies them.
target_link_libraries(test_help_coverage PRIVATE Sicnu::help Sicnu::help_adapters Sicnu::help_gui sicnu_contracts test_fixture_workbench_shell)

# F20 UX guidance corpus: scenario table over the live help registry +
# diagnostics catalog + contextual resolver. Same shape as test_help_coverage
# (help_gui pulls the app-side adapter; the shell trio is compiled in).
sicnu_add_test(test_ux_guidance_corpus)
target_sources(test_ux_guidance_corpus PRIVATE
  ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
)
target_include_directories(test_ux_guidance_corpus PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_ux_guidance_corpus PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Fixture last so single-pass archive resolution sees the help libraries'
# undefined workbench symbols before the archive that satisfies them.
target_link_libraries(test_ux_guidance_corpus PRIVATE Sicnu::help Sicnu::help_adapters Sicnu::help_gui test_fixture_workbench_shell)

# =============================================================================
# Verification / Observability / Performance Engineering 7.0
# (feat/verification-observability-7) — appended at end of file on purpose:
# this track and feat/cloud-geospatial-io-7 both edit this file; appending
# keeps integration conflicts trivial.
# =============================================================================

# Unified trace contract (task F): ids, NDJSON encoding, ring/file sinks.
sicnu_add_test(test_trace_contract TIMEOUT 120)
target_link_libraries(test_trace_contract PRIVATE sicnu_runtime)

# Fault-injection registry semantics (task B): the registry lives in
# sicnu_runtime; production seams probe it through SICNU_FAULT_POINT and the
# fast path is one relaxed atomic load when nothing is armed.
sicnu_add_test(test_fault_registry TIMEOUT 120)
target_link_libraries(test_fault_registry PRIVATE sicnu_runtime)

# Portable fault matrix (task B): OutputCommitter / ArtifactObjectPool /
# WorkflowCheckpointManager failure paths via the fault registry. Runs on
# Windows/MSVC where the POSIX-only test_fault_injection cannot.
sicnu_add_test(test_fault_matrix TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_fault_matrix PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_data
  sicnu_workflow
  sicnu_runtime
  # R12-E (E12): the teaching behavior benchmark drives real fault scenarios;
  # link the leaf library instead of compiling its sources into the TU.
  sicnu_faultlab
)

# Bounded contract fuzz (task D): ResourceUri total-function/credential/
# traversal properties. Deterministic seeds, hard input caps.
sicnu_add_test(test_contract_fuzz_io TIMEOUT 180)
target_link_libraries(test_contract_fuzz_io PRIVATE Sicnu::Geospatial)
target_include_directories(test_contract_fuzz_io PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Bounded contract fuzz (task D): MapSpec condition AST + workflow placeholder
# grammar. Compiles the two Qt-free/light production sources directly so the
# fuzz target needs no sicnu_agent/sicnu_workflow closure.
add_executable(test_contract_fuzz_lang
  test_contract_fuzz_lang.cpp
)
target_link_libraries(test_contract_fuzz_lang PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
if(TARGET jsoncpp)
  target_link_libraries(test_contract_fuzz_lang PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(test_contract_fuzz_lang SYSTEM PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(test_contract_fuzz_lang PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(test_contract_fuzz_lang PRIVATE jsoncpp)
endif()
target_include_directories(test_contract_fuzz_lang PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_definitions(test_contract_fuzz_lang PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_contract_fuzz_lang)

target_link_libraries(test_contract_fuzz_lang PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_contract_fuzz_lang PRIVATE
  test_fixture_mapspec
)

# JobEngine concurrency/lifecycle stress (task E). Links the Qt-free static
# sicnu_jobs (which PUBLIC-links sicnu_operators for the registry seam).
# Deterministic condition-wait synchronization, no sleeps. RUN_SERIAL:
# saturates all workers; keep timing measurements uncontended.
add_executable(test_concurrency_stress
  test_concurrency_stress.cpp
)
target_link_libraries(test_concurrency_stress PRIVATE
  Catch2::Catch2WithMain
  sicnu_jobs
  sicnu_runtime
)
if(TARGET jsoncpp)
  target_link_libraries(test_concurrency_stress PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(test_concurrency_stress SYSTEM PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(test_concurrency_stress PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(test_concurrency_stress PRIVATE jsoncpp)
endif()
target_include_directories(test_concurrency_stress PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)
sicnu_discover_tests(test_concurrency_stress TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE)

# Scientific known-answer corpus (task C): analytically derivable fixtures for
# spectral / change / terrain / radiometric / transition-matrix / temporal
# statistics. Physical invariants with documented derivations, not shapes.
sicnu_add_test(test_known_answer_corpus TIMEOUT 180)
target_link_libraries(test_known_answer_corpus PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators_core
)

# Machine-readable diagnostic envelope (task G): exp.diag.v1 contract.
sicnu_add_test(test_diagnostic_report TIMEOUT 60)
target_link_libraries(test_diagnostic_report PRIVATE sicnu_runtime)

# Quality-platform micro-baselines (task H) — run MANUALLY, never a ctest
# gate: benchmark_quality7 --out benchmarks/quality7.json
add_executable(benchmark_quality7
  benchmark_quality7.cpp
)
target_link_libraries(benchmark_quality7 PRIVATE
  Qt6::Core
  GDAL::GDAL
  sicnu_jobs
  sicnu_operators_core
  sicnu_geospatial
  sicnu_runtime
)
if(TARGET jsoncpp)
  target_link_libraries(benchmark_quality7 PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(benchmark_quality7 SYSTEM PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(benchmark_quality7 PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(benchmark_quality7 PRIVATE jsoncpp)
endif()

target_link_libraries(benchmark_quality7 PRIVATE
  test_fixture_mapspec
)
target_include_directories(benchmark_quality7 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)

# Bounded contract fuzz (task D): DatasetManifest unknown-field tolerance,
# total parse on mutated payloads, typed negative cases. Light closure
# (Qt + SQLite only).
sicnu_add_test(test_contract_fuzz_data TIMEOUT 180)
target_link_libraries(test_contract_fuzz_data PRIVATE
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_contract_fuzz_data PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Bounded contract fuzz (task D): AgentPlan reader + MapSpec validate/patch.
# Heavy closure (sicnu_agent) — part of the full-tree lane.
sicnu_add_test(test_contract_fuzz_agent TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_contract_fuzz_agent PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
target_include_directories(test_contract_fuzz_agent PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)

# =============================================================================
# Verification Platform 8.0 — appended at end of file on purpose (same
# convention as the 7.0 block above: this file is shared across tracks).
# =============================================================================

# Cross-platform/GDAL compile contract (task A): gdal_compat.h capability
# coherence + behavioral pin of the version-selected VSI code. Light lane
# (Catch2 + Sicnu::Geospatial only).
sicnu_add_io_test(test_portability_contract)

# core-foundations-r4 (Track 5): atomic_fs caller contract lane — runtime
# contract cases over atomic_fs itself + source pins for the caller-side
# fsync gate / staged-cleanup unification. Light lane (Catch2 +
# Sicnu::Geospatial only).
sicnu_add_io_test(test_atomic_fs_caller_contract)

# wave8: publishStagedGroup sidecar pairing OOB + cross-member regression
sicnu_add_io_test(test_atomic_wave8_sidecar_pairing)

# core-foundations-r4 (Track 5): controlled error-path failure injection
# (RO-DIR / MISSING / AS-DIR / CORRUPT / INTERRUPT devices) through public
# geospatial seams. POSIX-only: the injection devices are chmod-based (the
# same lane precedent as test_fault_injection).
if(NOT WIN32)
  sicnu_add_io_test(test_core_failure_injection_r4)
endif()

# core-foundations-r4 (Track 5): hot publish-path concurrency stress with
# pre-declared criteria (16-thread staging uniqueness; 8-thread same-target
# atomic publish storm with a torn-state monitor). Light lane.
if(NOT WIN32)
  sicnu_add_io_test(test_core_concurrency_stress_r4)
endif()

# Header self-containment probes (task A, failure class F1 / PR #833): every
# nominated first-party leaf header must compile as the FIRST include of a
# cold translation unit. OBJECT libraries = compile-only (nothing to link,
# no runtime test); the L0 lane of scripts/verification_ladder.py builds the
# aggregate target so a missing-include regression fails before any heavy
# target compiles.
function(sicnu_add_header_probes)
  set(_probe_libs "")
  foreach(header IN LISTS ARGN)
    string(REGEX REPLACE "[/\\.-]" "_" probe "header_probe_${header}")
    set(_probe_src "${CMAKE_CURRENT_BINARY_DIR}/generated/${probe}.cpp")
    file(WRITE "${_probe_src}"
"// generated by tests/CMakeLists.txt — header self-containment probe\n"
"#include \"${header}\"\n"
"int main() { return 0; }\n")
    add_library(${probe} OBJECT "${_probe_src}")
    target_include_directories(${probe} PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_link_libraries(${probe} PRIVATE Sicnu::Geospatial)
    list(APPEND _probe_libs ${probe})
  endforeach()
  # Depend on the probe TARGETS, not $<TARGET_OBJECTS> file paths: the
  # AUTOMOC object files (mocs_compilation.cpp.o) have no forwarding rules in
  # the custom target's build.make under the Unix Makefiles generator, which
  # broke the aggregate with "no rule to make ..." (platform 10.0).
  add_custom_target(sicnu_header_probes DEPENDS ${_probe_libs})
endfunction()
sicnu_add_header_probes(
  runtime/observability/trace_id.h
  runtime/observability/trace.h
  runtime/observability/fault_point.h
  runtime/observability/fault_registry.h
  runtime/observability/diagnostic_report.h
  runtime/observability/execution_telemetry.h
  geospatial/util/gdal_compat.h
  geospatial/util/resource_uri.h
  support/bounded_fuzz.h
  contracts/text_scan.h
  contracts/contract_descriptor.h
  contracts/contract_graph.h
  contracts/operator_param_scanner.h
  contracts/command_ref_scanner.h
  contracts/error_code_scanner.h
  contracts/graph_assembly.h
  # fabric-10: data fabric / data cube module headers.
  geospatial/fabric/object_store.h
  geospatial/fabric/catalog_service.h
  geospatial/fabric/virtual_cube.h
  geospatial/fabric/chunk_plan.h
  geospatial/fabric/query_planner.h
  geospatial/fabric/prefetch.h
  geospatial/fabric/mirror.h
)

# Trace chain (task F) + store fault contracts (task E), Verification
# Platform 8.0: OutputCommitter/DatasetStore/ExperimentStore trace records +
# truthful injected-commit-failure contracts. Heavy closure (committer pulls
# the Data Manager; workflow pulls TaskCenter) — same shape as test_fault_matrix.
sicnu_add_test(test_trace_chain_8 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_trace_chain_8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_data
  Sicnu::dataset
  sicnu_experiment
  sicnu_runtime
)
target_include_directories(test_trace_chain_8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)

# Known-answer corpus expansion (task C), Verification Platform 8.0: grid
# window/block algebra + dataset split largest-remainder and block-atomicity
# invariants. Light lane (Catch2 + Sicnu::Geospatial + Sicnu::dataset).
add_executable(test_known_answer_corpus_8
  test_known_answer_corpus_8.cpp
)
target_link_libraries(test_known_answer_corpus_8 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::Geospatial
  Sicnu::dataset
  Qt6::Core
)
target_include_directories(test_known_answer_corpus_8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_known_answer_corpus_8 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_known_answer_corpus_8 TIMEOUT 180)

# Bounded contract fuzz (task D), Verification Platform 8.0: worker protocol
# frames + plugin manifests + split configs. Light closure — worker_protocol
# is header-only (sicnu_runtime include), plugin_manifest.cpp compiles in
# Qt-free, splits come from Sicnu::dataset.
add_executable(test_contract_fuzz_ipc
  test_contract_fuzz_ipc.cpp
  ${CMAKE_SOURCE_DIR}/src/sdk/exprs/plugin_manifest.cpp
  ${CMAKE_SOURCE_DIR}/src/sdk/exprs/plugin_permissions.cpp
)
target_link_libraries(test_contract_fuzz_ipc PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::dataset
)
target_include_directories(test_contract_fuzz_ipc PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_CURRENT_SOURCE_DIR}
)
if(TARGET jsoncpp)
  target_link_libraries(test_contract_fuzz_ipc PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(test_contract_fuzz_ipc SYSTEM PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(test_contract_fuzz_ipc PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(test_contract_fuzz_ipc PRIVATE jsoncpp)
endif()
sicnu_discover_tests(test_contract_fuzz_ipc TIMEOUT 180)

# Bounded contract fuzz (task D), Verification Platform 8.0: operator schema
# builders + parameter projection + model manifest validation. Heavy closure
# (ModelCatalog) — full-tree lane, same shape as test_contract_fuzz_agent.
sicnu_add_test(test_contract_fuzz_ops TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_contract_fuzz_ops PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
target_include_directories(test_contract_fuzz_ops PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)

# Scale benchmarks (task G), Verification Platform 8.0: JobEngine 1k/10k/100k
# scheduling, DatasetStore 100k metadata, RasterReader window reads, trace
# file-sink overhead. Evidence artifact via `benchmark_scale8 --out <json>`.
add_executable(benchmark_scale8
  benchmark_scale8.cpp
)
target_link_libraries(benchmark_scale8 PRIVATE
  Qt6::Core
  GDAL::GDAL
  sicnu_jobs
  sicnu_operators_core
  sicnu_geospatial
  Sicnu::dataset
  sicnu_runtime
)
if(TARGET jsoncpp)
  target_link_libraries(benchmark_scale8 PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(benchmark_scale8 SYSTEM PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(benchmark_scale8 PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(benchmark_scale8 PRIVATE jsoncpp)
endif()
target_include_directories(benchmark_scale8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)

# D4 Lab Auto-Grading (ADR 0146): rule-DSL validation, byte-identical
# determinism, wrong-answer discrimination vs the committed corpus, reference
# corpus scoring, and windowed memory-budget behaviour — all through the
# OutputVerifier::gradeArtifact teaching seam.
sicnu_add_test(test_lab_grading TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_grading)
# CLI/in-process transcript-contract parity oracle: the in-process engine
# (OutputVerifier::gradeArtifact) is mapped through the teaching admin's ONE
# gradeFromTranscript mapper and must agree verdict/score/digest-wise.
target_link_libraries(test_lab_grading PRIVATE Sicnu::teaching_admin)

# D7 batch grading: streaming engine + CSV export over the gradeArtifact
# seam; CLI-level contract for --batch (error isolation, BOM, schema).
sicnu_add_test(test_lab_batch TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_batch)
target_link_libraries(test_lab_batch PRIVATE sicnu_lab_batch)

# teaching-lab-platform-11: sicnu.lab-pack/1 data pack contract (load + verify).
# The pack parser/validator truth is the Qt-free sicnu_lab_pack leaf; this
# test links ONLY the leaf (+jsoncpp via the leaf) instead of the heavy
# sicnu_agent closure the pack contract never needed.
add_executable(test_lab_data_pack test_lab_data_pack.cpp)
target_link_libraries(test_lab_data_pack PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_pack
)
target_compile_definitions(test_lab_data_pack PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_lab_data_pack PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_lab_data_pack TIMEOUT 300 LABELS SLOW)

# teaching-lab-platform-11: batch classroom v2 (identity, roster, caps, cancel,
# deterministic summaries).
sicnu_add_test(test_lab_batch_v2 TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_batch_v2)
target_link_libraries(test_lab_batch_v2 PRIVATE sicnu_lab_batch)

# classroom-safety 13.0: in-process CSV formula-injection neutralization,
# typed-unavailable grading (never a fabricated zero) and course-scale
# invariants. The corpus it replays is generated by scripts/gen_csv_golden.py.
sicnu_add_test(test_lab_batch_classroom_safety TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_batch_classroom_safety)
target_link_libraries(test_lab_batch_classroom_safety PRIVATE sicnu_lab_batch)

# teaching-lab-platform-11: headless sicnu.labreport.v1 export (`lab --report`)
# and the recorded grade embedding seam.
sicnu_add_test(test_lab_report_cli TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_report_cli)
target_link_libraries(test_lab_report_cli PRIVATE sicnu_lab_report)

# teaching-lab-platform-11: systematic prompt-injection / answer-leak corpus.
sicnu_add_test(test_harness_lab_injection TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_harness_lab_injection)

# teaching-lab-platform-11: `lab --self-check` environment diagnostics.
sicnu_add_test(test_lab_self_check TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_self_check)
target_link_libraries(test_lab_self_check PRIVATE sicnu_lab_self_check)

# teaching-lab-platform-11: grader 2.0 kernel unit tests (independent
# in-test arithmetic oracle over raw-GDAL-written scenes).
sicnu_add_test(test_lab_grader_kernels TEST_PREFIX "test_lab_grader_kernels::" TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_grader_kernels)
target_link_libraries(test_lab_grader_kernels PRIVATE GDAL::GDAL ZLIB::ZLIB)

# teaching-lab-platform-11: classroom scale (bounded daily gate; the
# 1000-submission evidence run is opt-in via SICNU_LAB_SCALE_1000=1).
sicnu_add_test(test_lab_scale TIMEOUT 600 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_scale)
target_link_libraries(test_lab_scale PRIVATE GDAL::GDAL sicnu_lab_batch)

# teaching-lab-platform-11: offline classroom chain (gate + grade + batch +
# self-check + report) — the zero-network oracle.
sicnu_add_test(test_lab_offline_e2e TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_lab_offline_e2e)
target_link_libraries(test_lab_offline_e2e PRIVATE
  GDAL::GDAL
  sicnu_lab_batch
  sicnu_lab_report
  sicnu_lab_self_check
)

# teaching-lab-platform-11: deterministic grading fixture generator for the
# labspec labs (committed products under tests/fixtures/lab; osgeo-free
# regeneration path). Not a test — a corpus maintenance tool.
add_executable(lab_grading_fixture_gen EXCLUDE_FROM_ALL lab_grading_fixture_gen.cpp)
target_link_libraries(lab_grading_fixture_gen PRIVATE
  Qt6::Core
  GDAL::GDAL
  ZLIB::ZLIB
)
target_include_directories(lab_grading_fixture_gen PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)

# D8 capability knowledge layer: generator tool (data-driven sidecars +
# generated pi/knowledge pages) and the drift/coverage/composition guard.
add_executable(capability_knowledge_tool
  ${CMAKE_SOURCE_DIR}/scripts/capability_knowledge_tool.cpp
)
target_link_libraries(capability_knowledge_tool PRIVATE
  Qt6::Core
  sicnu_agent
  sicnu_operators
)
sicnu_link_jsoncpp(capability_knowledge_tool)
target_include_directories(capability_knowledge_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
target_compile_definitions(capability_knowledge_tool PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

sicnu_add_test(test_capability_knowledge)
sicnu_link_jsoncpp(test_capability_knowledge)

# D6 i18n guards: .ts completeness, glossary resolution, unwrapped-string audit
add_executable(test_i18n
  test_i18n.cpp
)
target_link_libraries(test_i18n PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Xml
  Sicnu::help
)
target_include_directories(test_i18n PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_i18n PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_i18n PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_i18n)

# ── Workbench 10.0 — unified object identity + agent context projection ──
add_executable(test_object_identity
  test_object_identity.cpp
  # selection_context.cpp references WorkbenchHost; workbench_host.cpp is
  # Qt-only, so link the REAL implementation instead of stubbing it (the
  # out-of-tree targets were link-broken since the Workbench 5.0 seam).
)

target_link_libraries(test_object_identity PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_object_identity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_object_identity PRIVATE jsoncpp)
endif()
target_include_directories(test_object_identity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_object_identity PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_object_identity)

# D18 — MissionContext (Qt Core only + selection_context / object_identity)
add_executable(test_mission_context
  test_mission_context.cpp
  # selection_context.cpp references WorkbenchHost (same pairing as
  # test_object_identity / test_mission_runtime_store).
)

target_link_libraries(test_mission_context PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_mission_context PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_mission_context PRIVATE jsoncpp)
endif()
target_include_directories(test_mission_context PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mission_context PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mission_context)

# Mission Runtime 13.0 single-authority persistence: load/save contract, the
# boundary-reset → fresh-mission rule the window's New/Open Project boundary
# relies on, and the poisoned-authority save refusal. Qt XML channel included.
add_executable(test_mission_runtime_store
  test_mission_runtime_store.cpp
  # selection_context pulls ContextRules + WorkbenchHost (same pair as
  # test_workbench_host); mission_context pulls ContextRules helpers.
)

target_link_libraries(test_mission_runtime_store PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_mission_runtime_store PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_mission_runtime_store PRIVATE jsoncpp)
endif()
target_include_directories(test_mission_runtime_store PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mission_runtime_store PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mission_runtime_store)

add_executable(test_mission_e2e_scaffolding
  test_mission_e2e_scaffolding.cpp
  # selection_context.cpp references WorkbenchHost (same pairing as
  # test_object_identity / test_mission_runtime_store).
)

target_link_libraries(test_mission_e2e_scaffolding PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_mission_e2e_scaffolding PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_mission_e2e_scaffolding PRIVATE jsoncpp)
endif()
target_include_directories(test_mission_e2e_scaffolding PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mission_e2e_scaffolding PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mission_e2e_scaffolding)

# ---------------------------------------------------------------------------
# Unified Mission Workbench 12.0 — mission task space gates.
#
# These four targets deliberately link Qt Core (+Xml) ONLY: the task space
# (state machine, projection, paged model, sidecar store) must stay free of
# QGIS / Qt Widgets dependencies so the stage, parity, scale and end-to-end
# gates stay cheap to build and run. The desktop wiring and the MCP tool
# provider live in the sicnu_geo_rs / sicnu_agent targets instead.
# ---------------------------------------------------------------------------
# This list stays literal and exactly equal to the gates' include closure:
# test_mission_surface_parity ([build-wiring]) parses this very set() call
# and fails on a missing or stale entry (#1300). It is compiled once by
# test_fixture_workbench_shell, whose archive (objects pulled on demand) the
# gates below link instead of embedding the sources each.
set(SICNU_MISSION_TASK_SPACE_SOURCES
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_stage.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_projection.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_model.cpp
)

function(sicnu_add_mission_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    test_fixture_workbench_shell
    Qt6::Core
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # The parity gate parses the real Pi bridge and MCP allow-list from the
  # source tree, so a forgotten surface wiring fails the test.
  target_compile_definitions(${NAME} PRIVATE
    SICNU_MISSION_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_mission_test(test_mission_stage)
sicnu_add_mission_test(test_mission_surface_parity)
sicnu_add_mission_test(test_mission_scale_benchmark)

# Mission timeline desktop surface lifecycle: the selection the panel pushes
# into SelectionContext must mirror the authority (a model reset clears it, an
# incremental apply refreshes its status). The panel is a QgsDockWidget, so
# this target — unlike the task-space gates above — links qgis_gui; the value
# model underneath stays Qt Core only.
# It compiles these workbench TUs directly, not via test_fixture_workbench_shell:
# test_mission_surface_parity ([build-wiring]) pins this literal add_executable
# list — every TU of the panel's include closure must be spelled out here.
# It compiles workbench members itself, so AUTOMOC skips their (wrapped)
# headers; the fixture supplies those mocs.
add_executable(test_mission_timeline_surface
  test_mission_timeline_surface.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_projection.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_stage.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/selection_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/adapters.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/object_identity.cpp
)
target_link_libraries(test_mission_timeline_surface PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  # R6: mission sidecar writes route through the platform authority.
  Sicnu::Platform
  test_fixture_workbench_shell
)
if(TARGET jsoncpp)
  target_link_libraries(test_mission_timeline_surface PRIVATE jsoncpp)
endif()
target_include_directories(test_mission_timeline_surface PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mission_timeline_surface PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mission_timeline_surface)


add_executable(test_agent_workbench_context
  test_agent_workbench_context.cpp
)

target_link_libraries(test_agent_workbench_context PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_agent_workbench_context PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_agent_workbench_context PRIVATE jsoncpp)
endif()
target_include_directories(test_agent_workbench_context PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_agent_workbench_context)
set_target_properties(test_agent_workbench_context PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_agent_workbench_context)

add_executable(test_visual_analytics
  test_visual_analytics.cpp
  ${CMAKE_SOURCE_DIR}/src/app/visualanalytics/va_source.cpp
  ${CMAKE_SOURCE_DIR}/src/app/visualanalytics/va_chart_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/visualanalytics/va_selection_hub.cpp
)
target_link_libraries(test_visual_analytics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
)
target_include_directories(test_visual_analytics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/widgets
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_visual_analytics PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_visual_analytics)

target_link_libraries(test_visual_analytics PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_view_link
  test_view_link.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/view_link_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/visualanalytics/va_cursor_probe.cpp
  ${CMAKE_SOURCE_DIR}/src/app/visualanalytics/va_layer_link_controller.cpp
)
target_link_libraries(test_view_link PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  Sicnu::Geospatial
  sicnu_qgis_display
)
if(TARGET jsoncpp)
  target_link_libraries(test_view_link PRIVATE jsoncpp)
endif()
target_include_directories(test_view_link PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/widgets
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_view_link PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_view_link)

target_link_libraries(test_view_link PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_processing_catalog_ux
  test_processing_catalog_ux.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_operator_catalog_panel.cpp
)
target_link_libraries(test_processing_catalog_ux PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_processing
)
if(TARGET jsoncpp)
  target_link_libraries(test_processing_catalog_ux PRIVATE jsoncpp)
endif()
target_include_directories(test_processing_catalog_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_catalog_ux PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_processing_catalog_ux)

  # ---- D16 Temporal Phenology Timeline Studio ----------------------------
  # Light-pattern tests: link sicnu_temporal_timeline (+ Sicnu::Geospatial,
  # GDAL for runtime fixtures) — no qgis_core/sicnu_processing in the chain.
  add_executable(test_virtual_cube_memory test_virtual_cube_memory.cpp)
  target_link_libraries(test_virtual_cube_memory PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
    Sicnu::Geospatial
    GDAL::GDAL
  )
  target_include_directories(test_virtual_cube_memory PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(test_virtual_cube_memory PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    CMAKE_BINARY_DIR="${CMAKE_BINARY_DIR}"
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_virtual_cube_memory COMMAND test_virtual_cube_memory)
  set_tests_properties(test_virtual_cube_memory PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_whittaker_smooth test_whittaker_smooth.cpp)
  target_link_libraries(test_whittaker_smooth PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_whittaker_smooth PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_whittaker_smooth COMMAND test_whittaker_smooth)
  set_tests_properties(test_whittaker_smooth PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_phenology_extraction test_phenology_extraction.cpp)
  target_link_libraries(test_phenology_extraction PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_phenology_extraction PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_phenology_extraction COMMAND test_phenology_extraction)
  set_tests_properties(test_phenology_extraction PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_bfast_harmonic_breaks test_bfast_harmonic_breaks.cpp)
  target_link_libraries(test_bfast_harmonic_breaks PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_bfast_harmonic_breaks PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_bfast_harmonic_breaks COMMAND test_bfast_harmonic_breaks)
  set_tests_properties(test_bfast_harmonic_breaks PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_d16_temporal_trend test_d16_temporal_trend.cpp)
  target_link_libraries(test_d16_temporal_trend PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_temporal_trend PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_d16_temporal_trend COMMAND test_d16_temporal_trend)
  set_tests_properties(test_d16_temporal_trend PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_d16_starfm test_d16_starfm.cpp)
  target_link_libraries(test_d16_starfm PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_starfm PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_d16_starfm COMMAND test_d16_starfm)
  set_tests_properties(test_d16_starfm PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  # D16 Package G: timeline scrubber + temporal profile (offscreen Qt).
  # Spec file name kept (test_timeline_scrubber_widget.cpp); the target
  # carries the test_d16_ prefix so the acceptance filter gates it.
  add_executable(test_d16_timeline_scrubber_widget test_timeline_scrubber_widget.cpp)
  target_link_libraries(test_d16_timeline_scrubber_widget PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_timeline_scrubber_widget PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_d16_timeline_scrubber_widget PROPERTIES AUTOMOC ON)
  add_test(NAME test_d16_timeline_scrubber_widget COMMAND test_d16_timeline_scrubber_widget)
  set_tests_properties(test_d16_timeline_scrubber_widget PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_d16_temporal_profile_widget test_temporal_profile_widget.cpp)
  target_link_libraries(test_d16_temporal_profile_widget PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_temporal_profile_widget PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(test_d16_temporal_profile_widget PROPERTIES AUTOMOC ON)
  add_test(NAME test_d16_temporal_profile_widget COMMAND test_d16_temporal_profile_widget)
  set_tests_properties(test_d16_temporal_profile_widget PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_d16_temporal_tools test_d16_temporal_tools.cpp)
  target_link_libraries(test_d16_temporal_tools PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_temporal_tools PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_link_jsoncpp(test_d16_temporal_tools)
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_d16_temporal_tools COMMAND test_d16_temporal_tools)
  set_tests_properties(test_d16_temporal_tools PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )

  add_executable(test_d16_temporal_phenology_e2e test_d16_temporal_phenology_e2e.cpp)
  target_link_libraries(test_d16_temporal_phenology_e2e PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    sicnu_temporal_timeline
  )
  target_include_directories(test_d16_temporal_phenology_e2e PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(test_d16_temporal_phenology_e2e PRIVATE
    CMAKE_BINARY_DIR="${CMAKE_BINARY_DIR}"
  )
  sicnu_link_jsoncpp(test_d16_temporal_phenology_e2e)
  # D16 acceptance gate registers the whole binary under its target
  # name (ctest -R test_d16_|... matches verbatim, -j1, headless).
  add_test(NAME test_d16_temporal_phenology_e2e COMMAND test_d16_temporal_phenology_e2e)
  set_tests_properties(test_d16_temporal_phenology_e2e PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600
    LABELS SLOW
  )
# ---- D14: geometric registration workbench (ADR 0159) ----
sicnu_add_test(test_gcp_manager)
sicnu_add_test(test_geometric_transform)
sicnu_add_test(test_tps_interpolator)
sicnu_add_test(test_feature_matcher)
qt_add_executable(test_resampler test_resampler.cpp)
target_link_libraries(test_resampler PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_resampler PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_resampler)

qt_add_executable(test_pansharpening test_pansharpening.cpp)
target_link_libraries(test_pansharpening PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_pansharpening PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_pansharpening)

# D14 Package G: dual-window georeferencing workbench (app sources compiled in).
add_executable(test_georef_dual_window_workbench
  test_georef_dual_window_workbench.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/georef_dual_window.cpp
)
target_link_libraries(test_georef_dual_window_workbench PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_georef_dual_window_workbench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_dual_window_workbench PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_dual_window_workbench)

target_link_libraries(test_georef_dual_window_workbench PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
sicnu_add_test(test_geometric_agent_tools)
sicnu_add_test(test_d14_geometric_registration_e2e)
# ---- F13: multimodal registration & geometric accuracy ----
sicnu_add_test(test_registration_fft)
sicnu_add_test(test_multimodal_matcher)
sicnu_add_test(test_model_selector)
sicnu_add_test(test_rpc_bias_model)
sicnu_add_test(test_stack_registrator)
sicnu_add_test(test_registration_quality)
sicnu_add_test(test_registration_operators)
sicnu_add_test(test_registration_e2e)
# F13 #1005 fail-closed pick transform (app source compiled in).
add_executable(test_georef_crs_pick_failclosed
  test_georef_crs_pick_failclosed.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_georef_crs_pick.cpp
)
target_link_libraries(test_georef_crs_pick_failclosed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)
target_include_directories(test_georef_crs_pick_failclosed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_georef_crs_pick_failclosed PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_georef_crs_pick_failclosed)
# =============================================================================
# D17 — workflow pipeline designer (ADR 0162)
# =============================================================================
# The D17 engine sources call SICNU_FAULT_POINT (workflow_checkpoint.cpp,
# pipeline_run_coordinator.cpp); the Qt-free leaf registry lives in
# test_fixture_fault_registry so the light targets stay independent of
# sicnu_runtime. Engine TUs come from test_fixture_workflow_narrow and the
# designer canvas from test_fixture_app_pipeline.
# D17 test targets are deliberately MINIMAL: Catch2 + Qt (Core/Gui/Widgets as
# needed) + jsoncpp where the LabSpec loader is compiled in. They do not link
# the qgis/processing/task_center chain, so the whole designer suite builds
# and runs hermetically (ADR 0162). Widget/engine sources are compiled into
# the test targets — the established repo pattern for UI suites.
function(sicnu_add_d17_test NAME)
  cmake_parse_arguments(D17 "" "" "SOURCES;LIBS" ${ARGN})
  add_executable(${NAME} ${NAME}.cpp ${D17_SOURCES})
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    ${D17_LIBS}
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${NAME})
endfunction()


# --- Package A: Workflow IR 2.0
sicnu_add_d17_test(test_workflow_ir_v2
  SOURCES
)

target_link_libraries(test_workflow_ir_v2 PRIVATE
  test_fixture_workflow_narrow
)

# --- Package B: DAG analyzer
sicnu_add_d17_test(test_workflow_dag_analysis
  SOURCES
)

target_link_libraries(test_workflow_dag_analysis PRIVATE
  test_fixture_workflow_narrow
)

# --- Package B2: subflow composition (WP2)
# (sicnu_data: plan_optimizer.cpp canonicalizes parameters through the #1387
# digest authority — every target compiling that TU links it.)
sicnu_add_d17_test(test_workflow_composition
  SOURCES
  LIBS sicnu_data
)

target_link_libraries(test_workflow_composition PRIVATE
  test_fixture_workflow_narrow
)

# --- Package C: contract checker + repair engine
sicnu_add_d17_test(test_workflow_repair_rules
  SOURCES
)

target_link_libraries(test_workflow_repair_rules PRIVATE
  test_fixture_workflow_narrow
)

# --- Package D: plan optimizer + cost estimator
sicnu_add_d17_test(test_workflow_cost_estimator
  SOURCES
  LIBS sicnu_data
)

target_link_libraries(test_workflow_cost_estimator PRIVATE
  test_fixture_workflow_narrow
)

# --- D18: IR2 port→param mapping + registry executor honesty (#1002/#1006)
sicnu_add_d17_test(test_ir2_port_param_mapping
  SOURCES
    ${CMAKE_SOURCE_DIR}/src/workflow/ir2_port_param_mapping.cpp
    ${CMAKE_SOURCE_DIR}/src/workflow/ir2_registry_node_executor.cpp
  LIBS Qt6::Widgets Qt6::Test Qt6::Network jsoncpp sicnu_operators sicnu_data
)

target_link_libraries(test_ir2_port_param_mapping PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_ir2_port_param_mapping PRIVATE
  test_fixture_fault_registry
)

# --- Package E: run coordinator + checkpoints
sicnu_add_d17_test(test_workflow_checkpoint_cache
  SOURCES
  LIBS Qt6::Widgets Qt6::Test Qt6::Network sicnu_data
)

target_link_libraries(test_workflow_checkpoint_cache PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_workflow_checkpoint_cache PRIVATE
  test_fixture_fault_registry
)

# R14-C FIX-2: #1448 Engine-2 lane — a failed TERMINAL checkpoint publish must
# keep the run-ownership flock held (peer resume refused).
sicnu_add_d17_test(test_r14_C_d17_terminal_persist
  SOURCES
  LIBS Qt6::Widgets Qt6::Test Qt6::Network sicnu_data
)

target_link_libraries(test_r14_C_d17_terminal_persist PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_r14_C_d17_terminal_persist PRIVATE
  test_fixture_fault_registry
)

# --- Package F: canvas
sicnu_add_d17_test(test_pipeline_canvas_widget
  SOURCES
  LIBS Qt6::Widgets
)

target_link_libraries(test_pipeline_canvas_widget PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_pipeline_canvas_widget PRIVATE
  test_fixture_app_pipeline
)

# --- Package G: guided workbench (dual view)
sicnu_add_d17_test(test_guided_workflow_sync
  SOURCES ${CMAKE_SOURCE_DIR}/src/app/pipeline/guided_workflow_workbench.cpp
  LIBS Qt6::Widgets Qt6::Test jsoncpp
)

target_link_libraries(test_guided_workflow_sync PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_guided_workflow_sync PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_guided_workflow_sync PRIVATE
  test_fixture_app_pipeline
)

# --- Package H: agent orchestrator tool
sicnu_add_d17_test(test_workflow_agent_tools
  SOURCES
    ${CMAKE_SOURCE_DIR}/src/agent/tools/workflow_orchestrator_tool.cpp
  LIBS sicnu_operators
)

target_link_libraries(test_workflow_agent_tools PRIVATE
  test_fixture_workflow_narrow
)

# --- Package I: end-to-end (labs corpus needs the LabSpec loader -> jsoncpp)
sicnu_add_d17_test(test_d17_workflow_pipeline_e2e
  SOURCES
  LIBS Qt6::Widgets Qt6::Test Qt6::Network jsoncpp sicnu_data
)

target_link_libraries(test_d17_workflow_pipeline_e2e PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_d17_workflow_pipeline_e2e PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_d17_workflow_pipeline_e2e PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_d17_workflow_pipeline_e2e PRIVATE
  test_fixture_app_pipeline
)

# Targets that compile pipeline_run_coordinator.cpp directly (instead of
# linking sicnu_workflow) must define the library's EXPORTS macro so
# SICNU_WORKFLOW_EXPORT resolves to dllexport -- otherwise the local moc
# output defines PipelineRunCoordinator::staticMetaObject as a dllimport
# data member, which MSVC rejects (C2491).
foreach(_d17_embeds_coordinator
    test_ir2_port_param_mapping
    test_workflow_checkpoint_cache
    test_r14_C_d17_terminal_persist
    test_d17_workflow_pipeline_e2e)
  target_compile_definitions(${_d17_embeds_coordinator} PRIVATE sicnu_workflow_EXPORTS)
  # pipeline_run_coordinator.cpp publishes checkpoint/provenance through the
  # sidecar authority (ADR 0166) -- same direct link as the light-lane suites.
  target_link_libraries(${_d17_embeds_coordinator} PRIVATE Sicnu::Platform)
endforeach()

# --- Track 13 (workflow durability): Engine-2.0 lineage envelope, checkpoint
# election, legacy migration and runId fuzz. Light lane: the checkpoint/run
# sources are compiled directly so the suite stays independent of the
# qgis/task_center chain (same pattern as the D17 targets above).
add_executable(test_workflow_durability_13 test_workflow_durability_13.cpp
)
target_link_libraries(test_workflow_durability_13 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Network
  jsoncpp
  # workflow_checkpoint.cpp publishes through the sidecar authority (ADR 0166),
  # so the light lane links it directly.
  Sicnu::Platform
)
target_include_directories(test_workflow_durability_13 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_durability_13)

target_link_libraries(test_workflow_durability_13 PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_workflow_durability_13 PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_workflow_durability_13 PRIVATE
  test_fixture_atomic_fs
)

# Track 10 durability R4: lock-semantics + checkpoint-durability light lane
# (same compiled-sources pattern as durability_13, plus the runtime fault
# registry so the PRODUCTION workflow_checkpoint.write/.publish fault points
# route through their real failure branches).
add_executable(test_workflow_run_lock_r4 test_workflow_run_lock_r4.cpp
)
target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Network
  jsoncpp
  # Same sidecar-authority link as the durability_13 light lane above.
  Sicnu::Platform
)
target_include_directories(test_workflow_run_lock_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_workflow_run_lock_r4 TEST_PREFIX "test_workflow_run_lock_r4::")
# ---------------------------------------------------------------------------
# D15 classification-change-studio track (Packages A-I).
# ---------------------------------------------------------------------------

# Package A: spatial leakage defense (block split + Moran's I audit).
sicnu_add_test(test_spatial_block_leakage TIMEOUT 120 TEST_PREFIX "test_spatial_block_leakage::")

# Package B: GLCM texture features.
sicnu_add_test(test_glcm_texture TIMEOUT 120 TEST_PREFIX "test_glcm_texture::")

# Package C: classifier kernels (KMeans/ISODATA/RF/SVM/NormalBayes).
sicnu_add_test(test_classifier_engine TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_classifier_engine::")

# Package D: post-classification morphology.
sicnu_add_test(test_classification_postprocess TIMEOUT 120 TEST_PREFIX "test_classification_postprocess::")

# F12: object-level thematic cleanup (segment adjacency, min-area, smoothing).
# Direct link (sicnu_processing only) — the module is pure STL and does not
# need the sicnu_add_test full stack, which is currently unbuildable on this
# host toolchain by two PRE-EXISTING master compile errors unrelated to F12
# (see .planning/classification-intelligence-11/EVIDENCE.md).
add_executable(test_classification_object_postprocess test_classification_object_postprocess.cpp)
target_link_libraries(test_classification_object_postprocess PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  sicnu_processing
  Qt6::Core
)
target_include_directories(test_classification_object_postprocess PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing/algorithms
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_classification_object_postprocess TIMEOUT 120)

# F12: spatially aware k-fold CV with leakage audit (qgis_analysis + OpenCV).
add_executable(test_spatial_cross_validation test_spatial_cross_validation.cpp)
target_link_libraries(test_spatial_cross_validation PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  ${OpenCV_LIBS}
)
target_include_directories(test_spatial_cross_validation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spatial_cross_validation)

# F12: end-to-end chains (uncertainty raster semantics, sidecar v2 replay,
# v1 compatibility, imbalanced classes).
add_executable(test_classification_intelligence_e2e test_classification_intelligence_e2e.cpp)
target_link_libraries(test_classification_intelligence_e2e PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_classification_intelligence_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_classification_intelligence_e2e TIMEOUT 300 LABELS SLOW)

# F12: bounded logical-scale evidence (100k samples; invariants only).
add_executable(test_classification_intelligence_scale test_classification_intelligence_scale.cpp)
target_link_libraries(test_classification_intelligence_scale PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  ${OpenCV_LIBS}
)
target_include_directories(test_classification_intelligence_scale PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_classification_intelligence_scale TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE)

# Packages E/F: pixel change detection + accuracy assessment.
sicnu_add_test(test_change_detector TIMEOUT 120 TEST_PREFIX "test_change_detector::")
sicnu_add_test(test_confusion_matrix TIMEOUT 120 TEST_PREFIX "test_confusion_matrix::")

# Package H: agent classification diagnostics.
sicnu_add_test(test_classification_agent_tools TIMEOUT 120 TEST_PREFIX "test_classification_agent_tools::")

# Package G: studio workbench (widget translation unit is compiled into the
# test executables, mirroring the test_view_link pattern; the app target
# also lists the TU).
foreach(_d15_g_test test_magic_wand_roi test_feature_scatter test_classification_studio_widget)
  add_executable(${_d15_g_test}
    ${_d15_g_test}.cpp
  )
  target_link_libraries(${_d15_g_test} PRIVATE
    Catch2::Catch2WithMain
    test_fixture_workbench_shell
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    qgis_core
    qgis_gui
    GDAL::GDAL
  )
  target_include_directories(${_d15_g_test} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}
  )
  # classification_studio_widget → object_identity.h → <json/json.h>
  sicnu_link_jsoncpp(${_d15_g_test})
  set_target_properties(${_d15_g_test} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${_d15_g_test} TIMEOUT 120 TEST_PREFIX "${_d15_g_test}::")
endforeach()

# UI3-03-F04 productization track: magic-wand growing core (Qt-free) +
# RsMagicWandTool map tool + asset:export split execution.
add_executable(test_magic_wand_core test_magic_wand_core.cpp)
target_link_libraries(test_magic_wand_core PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_magic_wand_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_magic_wand_core TIMEOUT 120 TEST_PREFIX "test_magic_wand_core::")

# GuiJobHandle comes from test_fixture_dialog (its qt6_wrap_cpp marks the
# header SKIP_AUTOMOC directory-wide, so a target that compiles the TU itself
# must link the fixture for the moc — test_fixture_dialog comment above).
add_executable(test_magic_wand_map_tool test_magic_wand_map_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/rs_magic_wand_tool.cpp
)
target_link_libraries(test_magic_wand_map_tool PRIVATE
  Catch2::Catch2WithMain
  test_fixture_workbench_shell
  test_fixture_dialog
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  qgis_analysis
  GDAL::GDAL
  sicnu_task_center
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_magic_wand_map_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_magic_wand_map_tool)
set_target_properties(test_magic_wand_map_tool PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_magic_wand_map_tool TIMEOUT 120 TEST_PREFIX "test_magic_wand_map_tool::")

add_executable(test_asset_export_background test_asset_export_background.cpp)
target_link_libraries(test_asset_export_background PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Concurrent
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_agent
  sicnu_processing
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_asset_export_background PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_asset_export_background TEST_PREFIX "test_asset_export_background::" TIMEOUT 300 LABELS SLOW)

# ExperimentStudioDock offscreen lifecycle fixture (R3 studio track): the real
# dock TU is compiled into the test (Package G pattern) and driven headlessly
# through the public seams — no file dialogs, no display server.
add_executable(test_experiment_studio_dock
  test_experiment_studio_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_experiment_studio_dock PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  # rs:threshold_raster resolves through the operator registry — link it
  # explicitly instead of leaning on sicnu_jobs' transitive PUBLIC link.
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_experiment_studio_dock PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# dock → studio_live → faultlab/jsoncpp headers
sicnu_link_jsoncpp(test_experiment_studio_dock)
set_target_properties(test_experiment_studio_dock PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_experiment_studio_dock TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_experiment_studio_dock::")

target_link_libraries(test_experiment_studio_dock PRIVATE
  test_fixture_experiment_studio
)

# ── R29-T04 (Workbench、实验复现与教学交付) registration block ──────────────
# Studio spec unification (D1): the designer and the live run consume ONE
# normalized spec — real registry schema, real input raster field.
add_executable(test_r29_t04_studio_spec_unification
  test_r29_t04_studio_spec_unification.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r29_t04_studio_spec_unification PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r29_t04_studio_spec_unification PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r29_t04_studio_spec_unification)
set_target_properties(test_r29_t04_studio_spec_unification PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_studio_spec_unification TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r29_t04_studio_spec::")

target_link_libraries(test_r29_t04_studio_spec_unification PRIVATE
  test_fixture_experiment_studio
)

# Studio session persistence + offline bundle import through the dock (D4).
add_executable(test_r29_t04_studio_session_and_import
  test_r29_t04_studio_session_and_import.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r29_t04_studio_session_and_import PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r29_t04_studio_session_and_import PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r29_t04_studio_session_and_import)
set_target_properties(test_r29_t04_studio_session_and_import PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_studio_session_and_import TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r29_t04_studio_session::")

target_link_libraries(test_r29_t04_studio_session_and_import PRIVATE
  test_fixture_experiment_studio
)

# History action identity + selection restore + multi-artifact pick (D2).
add_executable(test_r29_t04_history_actions
  test_r29_t04_history_actions.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
)
target_link_libraries(test_r29_t04_history_actions PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r29_t04_history_actions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  sicnu_workflow
  sicnu_data
)
target_include_directories(test_r29_t04_history_actions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_history_actions PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_history_actions TIMEOUT 120 TEST_PREFIX "test_r29_t04_history::")

# Run comparison through the experiment layer's authority (D3).
add_executable(test_r29_t04_run_comparison
  test_r29_t04_run_comparison.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
)
target_link_libraries(test_r29_t04_run_comparison PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r29_t04_run_comparison PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::dataset
  Sicnu::experiment
)
target_include_directories(test_r29_t04_run_comparison PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_run_comparison PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_run_comparison TIMEOUT 120 TEST_PREFIX "test_r29_t04_compare::")

# CompletionLedger → course home loop (D5): real grading engine, real
# ledger, restart + artifact-drift demotion.
add_executable(test_r29_t04_completion_ledger_loop
  test_r29_t04_completion_ledger_loop.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.h
)
target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  sicnu_agent
  Sicnu::experiment
  Sicnu::dataset
  Sicnu::experiment_capsule
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  GDAL::GDAL
)
target_include_directories(test_r29_t04_completion_ledger_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r29_t04_completion_ledger_loop PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r29_t04_completion_ledger_loop PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_completion_ledger_loop TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r29_t04_ledger::")

target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  test_fixture_teaching
)

target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  test_fixture_teaching
)

# Step identity sync: why pane + per-step drafts (D6).
add_executable(test_r29_t04_step_sync
  test_r29_t04_step_sync.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
)
target_link_libraries(test_r29_t04_step_sync PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
)
target_include_directories(test_r29_t04_step_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_step_sync PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r29_t04_step_sync PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
add_dependencies(test_r29_t04_step_sync sicnu_i18n)
sicnu_discover_tests(test_r29_t04_step_sync TIMEOUT 120 TEST_PREFIX "test_r29_t04_steps::")

target_link_libraries(test_r29_t04_step_sync PRIVATE
  test_fixture_teaching
)
# ── end R29-T04 registration block ─────────────────────────────────────────

# Package I: full-pipeline E2E + lab grading contracts (needs the agent
# grader seam, jsoncpp for the OutputVerifier header, GDAL for synthesis).
add_executable(test_d15_classification_change_e2e
  test_d15_classification_change_e2e.cpp
  ${CMAKE_SOURCE_DIR}/tests/support/d15_e2e_pipeline.cpp
)
target_link_libraries(test_d15_classification_change_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_agent
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_d15_classification_change_e2e PRIVATE jsoncpp)
endif()
target_include_directories(test_d15_classification_change_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_d15_classification_change_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_d15_classification_change_e2e TIMEOUT 600 LABELS SLOW TEST_PREFIX "test_d15_classification_change_e2e::")

# Execution Runtime Convergence 11.0 — authority gate, unified chunk contract,
# crash-safe resume, resource governor, worker lease, per-chunk telemetry,
# adoption kit, scale/fault matrix (all link the world via sicnu_add_test).
sicnu_add_test(test_execution_authority_11 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_execution_authority_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_contract_11 TIMEOUT 120)
target_link_libraries(test_chunk_contract_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_resume_11 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_chunk_resume_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_governor_11 TIMEOUT 180)
target_link_libraries(test_execution_governor_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_worker_lease_11 TIMEOUT 120)
target_link_libraries(test_worker_lease_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_telemetry_11 TIMEOUT 180)
target_link_libraries(test_execution_telemetry_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_adoption_11 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_chunk_adoption_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_scale_fault_11 TIMEOUT 600 LABELS SLOW)
target_link_libraries(test_execution_scale_fault_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunked_fabric_e2e TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_chunked_fabric_e2e PRIVATE sicnu_runtime)
sicnu_add_test(test_chunked_operators_parity TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_chunked_operators_parity PRIVATE sicnu_runtime)
# R35-T04 (t04-chunk-evidence): Phase A chunk-contract regressions — strict
# TileSpec admission, overflow-identifiable memory planning, cancel/close
# queue semantics, thread-start survival, typed graph topology; DiskTileStore
# read ceilings, journal corruption discrimination, resume bitmap caps and the
# strict identity-key parse.
sicnu_add_test(test_r35_t04_chunk_contracts TIMEOUT 180)
target_link_libraries(test_r35_t04_chunk_contracts PRIVATE sicnu_runtime)
sicnu_add_test(test_r35_t04_resume_store TIMEOUT 180)
target_link_libraries(test_r35_t04_resume_store PRIVATE sicnu_runtime)
sicnu_add_test(test_r35_t04_study_report_parse TIMEOUT 120)
target_link_libraries(test_r35_t04_study_report_parse PRIVATE Sicnu::study)
sicnu_add_test(test_r35_t04_promotion_admission TIMEOUT 120)
target_link_libraries(test_r35_t04_promotion_admission PRIVATE Sicnu::experiment)
# #1494: milestone-1 memory-governance challenger harness (own main(), no
# Catch2) — present in the tree but registered nowhere, so it never compiled
# or ran. Registered beside the other challenger harnesses; TIMEOUT bounds a
# hung stress suite instead of letting ctest wait forever.
qt_add_executable(test_challenger_m1_2_harness test_challenger_m1_2_harness.cpp)
target_link_libraries(test_challenger_m1_2_harness PRIVATE
  Qt6::Core
  sicnu_runtime
)
target_include_directories(test_challenger_m1_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m1_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m1_2_harness COMMAND test_challenger_m1_2_harness)
set_tests_properties(test_challenger_m1_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)
qt_add_executable(test_challenger_m3_2_harness test_challenger_m3_2_harness.cpp)
target_link_libraries(test_challenger_m3_2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_data
  sicnu_processing
  sicnu_operators
  sicnu_runtime
)
target_include_directories(test_challenger_m3_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m3_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m3_2_harness COMMAND test_challenger_m3_2_harness)
set_tests_properties(test_challenger_m3_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m2_1_harness test_challenger_m2_1_harness.cpp)
target_link_libraries(test_challenger_m2_1_harness PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m2_1_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m2_1_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m2_1_harness COMMAND test_challenger_m2_1_harness)
set_tests_properties(test_challenger_m2_1_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m2_2_harness test_challenger_m2_2_harness.cpp)
target_link_libraries(test_challenger_m2_2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m2_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m2_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m2_2_harness COMMAND test_challenger_m2_2_harness)
set_tests_properties(test_challenger_m2_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m3_1_harness test_challenger_m3_1_harness.cpp)
target_link_libraries(test_challenger_m3_1_harness PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m3_1_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m3_1_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m3_1_harness COMMAND test_challenger_m3_1_harness)
set_tests_properties(test_challenger_m3_1_harness PROPERTIES TIMEOUT 300 LABELS SLOW)
# ---- F15: large-scale mosaic, fusion & quality composite (mosaic-fusion-11) ----
# Algorithm-layer tests: link sicnu_processing (+GDAL for fixture rasters and
# OGR CRS oracles) without the full operator/agent chain.
add_executable(test_mosaic_plan test_mosaic_plan.cpp)
target_link_libraries(test_mosaic_plan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_mosaic_plan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mosaic_plan TEST_PREFIX "test_mosaic_plan::")

# F15: mosaic/fusion algorithm kernels — balancing, seamline, blend, quality,
# fusion quality report.
foreach(_f15_test
    test_mosaic_balancing
    test_mosaic_seamline
    test_mosaic_blend
    test_mosaic_quality
    test_fusion_quality_report
    test_mosaic_scale)
  add_executable(${_f15_test} ${_f15_test}.cpp)
  target_link_libraries(${_f15_test} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(${_f15_test} PRIVATE jsoncpp)
  endif()
  target_include_directories(${_f15_test} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(${_f15_test} TEST_PREFIX "${_f15_test}::")
endforeach()

# F15: rs:quality_mosaic registry-path wiring test.
add_executable(test_quality_mosaic_registration test_quality_mosaic_registration.cpp)
target_link_libraries(test_quality_mosaic_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_quality_mosaic_registration PRIVATE jsoncpp)
endif()
target_include_directories(test_quality_mosaic_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_quality_mosaic_registration TEST_PREFIX "test_quality_mosaic_registration::")

# F15: rs:quality_mosaic operator E2E (GDAL fixtures, provenance, report).
add_executable(test_quality_mosaic_operator test_quality_mosaic_operator.cpp)
target_link_libraries(test_quality_mosaic_operator PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_quality_mosaic_operator PRIVATE jsoncpp)
endif()
target_include_directories(test_quality_mosaic_operator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_quality_mosaic_operator PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_quality_mosaic_operator TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_quality_mosaic_operator::")
# ─── D13 · Radiometric Spectral Workbench ──────────────────────────────────
# Radiometric unit FSM (ADR 0158): transition law against the hand-written
# ADR truth table, preflight exception blocking, custom-property/GDAL
# metadata round-trip, fail-safe DN default.
qt_add_executable(test_radiometric_state
  test_radiometric_state.cpp
)
target_link_libraries(test_radiometric_state PRIVATE
  Catch2::Catch2
  Qt6::Core
  qgis_core
  sicnu_core
)
target_include_directories(test_radiometric_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_state)

# R8 #1450: cross-module radiometric vocabulary contract — every
# operator-written SICNU_RADIOMETRIC_STATE token pins against the single
# platform vocabulary (EO + SAR + derived + manifest spellings). Links
# sicnu_core (RadiometricState methods) and sicnu_processing (the writer
# constants the contract pins).
qt_add_executable(test_radiometric_vocabulary_contract
  test_radiometric_vocabulary_contract.cpp
)
target_link_libraries(test_radiometric_vocabulary_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_core
  sicnu_processing
)
target_include_directories(test_radiometric_vocabulary_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_vocabulary_contract)

# 6S-style LUT atmospheric correction: closed-form inversion truth, physics
# invariants, DOS2 hand-worked arithmetic, sentinel discipline.
qt_add_executable(test_fast_6s_atmospheric
  test_fast_6s_atmospheric.cpp
)
target_link_libraries(test_fast_6s_atmospheric PRIVATE
  Catch2::Catch2WithMain
  sicnu_spectral_analysis
)
target_include_directories(test_fast_6s_atmospheric PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_fast_6s_atmospheric)

# Hyperspectral continuum removal: Gaussian closed-form truths (depth, FWHM,
# area), hull-vertex normalization, multi-trough isolation, invalid-grid guards.
qt_add_executable(test_continuum_removal
  test_continuum_removal.cpp
)
target_link_libraries(test_continuum_removal PRIVATE
  Catch2::Catch2WithMain
  sicnu_spectral_analysis
)
target_include_directories(test_continuum_removal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_continuum_removal)

# FCLS unmixing + endmember extraction (D13): synthetic mixture ground truth,
# simplex feasibility, degenerate refusals, PPI/VCA set recovery.
qt_add_executable(test_spectral_unmixing_fcls
  test_spectral_unmixing_fcls.cpp
)
target_link_libraries(test_spectral_unmixing_fcls PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_spectral_unmixing_fcls PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_unmixing_fcls)

# Agent spectral tools (D13): BOA physics audit laws, wavelength-driven band
# selection refusal, spectral inspect extraction + library match.
qt_add_executable(test_spectral_agent_tools
  test_spectral_agent_tools.cpp
)
target_link_libraries(test_spectral_agent_tools PRIVATE
  Catch2::Catch2
  Qt6::Core
  qgis_core
  sicnu_agent
  sicnu_processing
)
if(TARGET jsoncpp)
  target_link_libraries(test_spectral_agent_tools PRIVATE jsoncpp)
endif()
target_include_directories(test_spectral_agent_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_spectral_agent_tools PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_spectral_agent_tools)

# D13 end-to-end integration: DN→calibration→6S→BOA→indices→continuum→FCLS→
# library, plus the Lab02/Lab08 100-point rubric grading and the uncalibrated
# DN injection penalty contract (exactly −30).
qt_add_executable(test_d13_radiometric_spectral_e2e
  test_d13_radiometric_spectral_e2e.cpp
)
target_link_libraries(test_d13_radiometric_spectral_e2e PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  qgis_core
  sicnu_core
  sicnu_processing
  sicnu_spectral_analysis
  GDAL::GDAL
)
target_include_directories(test_d13_radiometric_spectral_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_d13_radiometric_spectral_e2e PROPERTIES AUTOMOC ON)
target_compile_definitions(test_d13_radiometric_spectral_e2e PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_d13_radiometric_spectral_e2e)
# F11 qgis-editing-annotation-11: editing platform tests. App TUs under test
# are compiled into the binaries (test_view_link / D15 pattern); only core is
# linked for the session suite, gui for the canvas-driven suites.
add_executable(test_edit_session
  test_edit_session.cpp
)
target_link_libraries(test_edit_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)

target_link_libraries(test_edit_session PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_session PROPERTIES AUTOMOC ON)
# D16 acceptance-gate registration: whole binary under its target name
# (ctest -R "^test_edit_session$" matches verbatim, -j1, headless).
add_test(NAME test_edit_session COMMAND test_edit_session)
set_tests_properties(test_edit_session PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

# F11 Phase 2: snapping / validity / sample tools / annotation.
add_executable(test_edit_snapping
  test_edit_snapping.cpp
)
target_link_libraries(test_edit_snapping PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)

target_link_libraries(test_edit_snapping PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_snapping PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_snapping PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_snapping COMMAND test_edit_snapping)
set_tests_properties(test_edit_snapping PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_validity
  test_edit_validity.cpp
)
target_link_libraries(test_edit_validity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)

target_link_libraries(test_edit_validity PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_validity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_validity PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_validity COMMAND test_edit_validity)
set_tests_properties(test_edit_validity PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_sample_tools
  test_edit_sample_tools.cpp
)
target_link_libraries(test_edit_sample_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Qt6::Test
)

target_link_libraries(test_edit_sample_tools PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_sample_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_sample_tools PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_sample_tools COMMAND test_edit_sample_tools)
set_tests_properties(test_edit_sample_tools PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_annotation
  test_edit_annotation.cpp
)
target_link_libraries(test_edit_annotation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)

target_link_libraries(test_edit_annotation PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_annotation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/gui
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_annotation PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_annotation COMMAND test_edit_annotation)
set_tests_properties(test_edit_annotation PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

# F11 Phase 3: ROI semantics (windowed footprint/stats via qgis_analysis
# RsPixelRasterizer) + maintained spatial index.
add_executable(test_edit_roi_semantics
  test_edit_roi_semantics.cpp
)
target_link_libraries(test_edit_roi_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_roi_semantics)
target_include_directories(test_edit_roi_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_roi_semantics PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_roi_semantics COMMAND test_edit_roi_semantics)
set_tests_properties(test_edit_roi_semantics PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 300
  LABELS SLOW
)

add_executable(test_edit_index
  test_edit_index.cpp
)
target_link_libraries(test_edit_index PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
)

target_link_libraries(test_edit_index PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_index PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_index PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_index COMMAND test_edit_index)
set_tests_properties(test_edit_index PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)

# F11 Phase 4: agent facts surface + persistence/interchange.
add_executable(test_edit_agent_state
  test_edit_agent_state.cpp
)
target_link_libraries(test_edit_agent_state PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_agent
)

target_link_libraries(test_edit_agent_state PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_agent_state)
target_include_directories(test_edit_agent_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_agent_state PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_agent_state COMMAND test_edit_agent_state)
set_tests_properties(test_edit_agent_state PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_persistence
  test_edit_persistence.cpp
)
target_link_libraries(test_edit_persistence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
)

target_link_libraries(test_edit_persistence PRIVATE
  test_fixture_atomic_fs
)

target_link_libraries(test_edit_persistence PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_persistence)
target_include_directories(test_edit_persistence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_persistence PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_persistence COMMAND test_edit_persistence)
set_tests_properties(test_edit_persistence PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 300
  LABELS SLOW
)

# F11 Phase 6: offscreen interaction E2E over the composed editing platform.
add_executable(test_editing_e2e
  test_editing_e2e.cpp
)
target_link_libraries(test_editing_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Qt6::Test
  qgis_analysis
  GDAL::GDAL
  sicnu_agent
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_atomic_fs
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_editing_e2e)
target_include_directories(test_editing_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_editing_e2e PROPERTIES AUTOMOC ON)
add_test(NAME test_editing_e2e COMMAND test_editing_e2e)
set_tests_properties(test_editing_e2e PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)
# deployment-packaging-11 (F19): bundle manifest conformance. Drives the
# canonical verifier (scripts/verify_bundle_manifest.py) as a subprocess
# against independently synthesized golden bundles — valid /1 and /2, tamper,
# missing, extra, unsafe path, empty required prefix, ceiling breach, future
# major refusal, min_reader_schema, symlink escape — plus the PS twin lane
# when pwsh exists. Python-only on purpose: no C++ tree rebuild is needed to
# hold the packaging contract, and the verifier is a standalone artifact.
if(Python_EXECUTABLE)
  add_test(NAME bundle_manifest_conformance
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/tests/fixtures/bundle_manifest/conformance.py"
            "--script" "${CMAKE_SOURCE_DIR}/scripts/verify_bundle_manifest.py")
endif()

# lab platform 12.0: classroom batch driver conformance. Python-only on
# purpose: scripts/run_classroom_batch.py is a standalone artifact, and the
# stub grader covers every isolation path (timeout kill, signal crash,
# corrupt artifact, usage errors, submission cap, concurrency cap,
# Unicode/space paths, byte-identical reruns). When the real CLI target
# exists one corrupt-artifact lane additionally runs through the genuine
# grading seam (typed exit-3 row).
if(Python_EXECUTABLE)
  if(TARGET sicnu_geo_rs_cli)
    add_test(NAME classroom_batch_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/classroom_batch/conformance.py"
              "--real-cli" "$<TARGET_FILE:sicnu_geo_rs_cli>")
  else()
    add_test(NAME classroom_batch_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/classroom_batch/conformance.py")
  endif()
  set_tests_properties(classroom_batch_conformance PROPERTIES TIMEOUT 300 LABELS SLOW)
endif()

# lab platform 12.0: launcher parity fixtures. Executes the POSIX launchers
# and locks the cross-platform contract (argument spellings, exit-code
# propagation, offline env wiring). The real foundry binary lane runs when
# the target exists; the Windows .cmd twins hold the same contract by
# construction and are reviewed statically (no Windows host here).
if(Python_EXECUTABLE)
  if(TARGET sicnu_generate_samples)
    add_test(NAME launcher_parity_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/launcher_parity/conformance.py"
              "--gen-bin" "$<TARGET_FILE:sicnu_generate_samples>"
              "--repo" "${CMAKE_SOURCE_DIR}")
  else()
    add_test(NAME launcher_parity_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/launcher_parity/conformance.py"
              "--repo" "${CMAKE_SOURCE_DIR}")
  endif()
  set_tests_properties(launcher_parity_conformance PROPERTIES TIMEOUT 600 LABELS SLOW)
endif()

# Deployment 11.0 (F19): environment self-check suite. Qt-free (geospatial
# doctor layer + offline gate) — the io-test link set, not the fat one.
sicnu_add_io_test(test_env_doctor)
target_compile_definitions(test_env_doctor PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# ds41-build-portability: configure-time feature-probe contract (compile-check
# results in ${CMAKE_BINARY_DIR}/sicnu_feature_probes.h, every macro defined
# 0/1, GDAL quieting / std::format cross-checked at runtime). Does not compile
# without cmake/SicnuFeatureProbes.cmake — that is the intended potency.
sicnu_add_io_test(test_feature_probes)
# Verification Platform 11.0 (F09 determinism truth): cross-family replay
# corpus — identical input twice must be byte-identical; corpus claims must
# be triple-published (class scan / schema stamp / sidecar), never
# self-certified (append-only block).
sicnu_add_test(test_contract_determinism_11)
target_link_libraries(test_contract_determinism_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_determinism_11)

# Verification Platform 11.0 (F09 packages C/D/E): metamorphic oracle
# relations with sensitivity controls, independent numeric references,
# oracle mutation-kill discrimination, and the failure/cancel/atomic lane
# (append-only block).
sicnu_add_test(test_verification_metamorphic_11 TEST_PREFIX "test_verification_metamorphic_11::")
target_link_libraries(test_verification_metamorphic_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_metamorphic_11)

sicnu_add_test(test_verification_numeric_reference_11 TEST_PREFIX "test_verification_numeric_reference_11::")
target_link_libraries(test_verification_numeric_reference_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_numeric_reference_11)

sicnu_add_test(test_mutation_kill_11)
target_link_libraries(test_mutation_kill_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_mutation_kill_11)

sicnu_add_test(test_verification_failure_11 TEST_PREFIX "test_verification_failure_11::")
target_link_libraries(test_verification_failure_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_failure_11)

sicnu_add_test(test_contract_cross_surface_11)
target_link_libraries(test_contract_cross_surface_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_cross_surface_11)


# ── Platform 12.0 · Scientific Verification 12 ────────────────────────────
# Append-only block (track glm53-scientific-verification-12). Do not reorder
# the blocks above; add new lanes at the end.
#
# These lanes close the loop on ERROR LISTS the platform already produces but
# never asserted were empty. The defects they gate were all live on master:
#   E-5   data/agent/capabilities/preprocess.json unparseable since #1024;
#         CapabilityKnowledge::loadProblems() had zero consumers.
#   E-8a  data/help/diagnostics.json duplicated two ids, one with an invalid
#         retry enum that caused the whole page to be dropped.
#   E-8b  the `env` diagnostic family is declared by env_doctor.h and emitted
#         by env_doctor.cpp but absent from DiagnosticFamily (out-of-scope fix;
#         the gate still reports it).
#   E-0   an unprovisioned PROJ_DATA made 5 healthy suites report RED with
#         product-defect-shaped exceptions.
sicnu_add_test(test_platform_integrity_12)
target_link_libraries(test_platform_integrity_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_platform_integrity_12)

sicnu_add_test(test_verification_env_12 TEST_PREFIX "test_verification_env_12::")
target_link_libraries(test_verification_env_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_env_12)

# O-11 (help/diagnostic corpus integrity). The lane touches only Sicnu::help
# + jsoncpp + Qt Core: it reads data/help/** from the source tree through
# HelpContentStore and asserts on the load result. It used to ride the heavy
# sicnu_add_test link set (qgis_gui / sicnu_operators / sicnu_agent /
# sicnu_workflow_runtime), which is pure build cost for a corpus gate and
# made it one of the slowest executables in the suite. Same assertions,
# same tags — only the link inputs changed.
sicnu_add_help_test(test_help_integrity_12)
target_compile_definitions(test_help_integrity_12 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_help_integrity_12)

# E-13: a byte comparison cannot tell "content moved" from "the graph no longer
# holds together". This lane asserts the STRUCTURAL invariant (no dangling edge
# endpoint) on both the committed snapshot and a fresh live assembly, so a
# regeneration can never silently bless broken references into the baseline.
sicnu_add_test(test_snapshot_drift_12)
target_link_libraries(test_snapshot_drift_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_snapshot_drift_12)

# R4 processing-meta track: the byte gate itself as a Catch2 assertion.
# test_snapshot_drift_12 answers "is the graph sound / how does drift render?";
# this lane adds what it deliberately omits — committed-vs-live byte freshness
# for BOTH snapshots, double-run generator stability, and drift attribution —
# so a stale snapshot ("算子/元数据改了、快照没跟") is red locally without the
# CLI tool. Read-only: regeneration stays a reviewed commit, never a test
# side effect (see tests/test_snapshot_gate_r4.cpp header).
sicnu_add_test(test_snapshot_gate_r4)
target_link_libraries(test_snapshot_gate_r4 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_snapshot_gate_r4)

# R4 processing-meta track (hardening/r4-processing-meta): #1335 has landed.
# sicnu_agent's public edge now carries sicnu_agent_loop with WHOLE_ARCHIVE
# exactly once, together with sicnu_agent_ops (src/agent/CMakeLists.txt). Do
# not reapply a directory-wide test patch here: it forced the archive even
# into light lanes that do not consume sicnu_agent and can collide with the
# repaired central edge on CMake >= 3.24.

# E-16: `origin/master` ships 25 unparseable `data/**/*.json` files, landed by
# two EVIL MERGES (43dcf19cd truncated-capability-block x19, 4713528ef
# zero-byte x4). E-15 was the same defect in one file; E-16 is the census.
# Existing gates each miss it for a structural reason -- one inspects a
# different directory (test_capability_drift.cpp:63), one reads a failure list
# nothing asserts empty, one compares a snapshot against itself. This lane
# asserts the property every consumer assumes: every shipped data file parses.
sicnu_add_test(test_data_parse_integrity_12)
target_link_libraries(test_data_parse_integrity_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_data_parse_integrity_12)

# =============================================================================
# Track ds41-fuzz-boundaries — boundary fuzz/property lanes (append-only).
#
# Follows the 7.0/8.0 "bounded contract fuzz" convention: deterministic seeds,
# hard input caps (≤512 B, ≤300 iterations/seed), CI-safe total-function
# oracles. Mutators, the ddmin minimizer and the optional corpus recorder live
# in support/fuzz_corpus.h (this track adds them; support/bounded_fuzz.h stays
# untouched because it is shared with other tracks).
#
#   test_contract_fuzz_frame   — exprs::IpcFrame framing + exprs::Ipc envelope
#                                (known-answer legs: test_exprs_ipc.cpp)
#   test_contract_fuzz_payload — workflow schema, plugin UI schema + ui events,
#                                manifest ports, diagnostics, dependency version
#                                ranges, plugin index pins
#                                (known-answer legs: test_exprs_workflow_schema,
#                                test_plugin_ui_schema, test_exprs_plugin_system)
#   test_contract_fuzz_paths   — exprs::PathPolicy lexical/containment cage,
#                                asserted against an INDEPENDENT resolution
#
# All three link only Catch2 + sicnu_sdk (jsoncpp-only static library) — no Qt,
# no QGIS, no GDAL — so they build in seconds and run in well under a minute.
# The path lane creates its fixtures under std::filesystem::temp_directory_path.
sicnu_add_sdk_test(test_contract_fuzz_frame)
sicnu_link_jsoncpp(test_contract_fuzz_frame)
target_include_directories(test_contract_fuzz_frame PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

sicnu_add_sdk_test(test_contract_fuzz_payload)
sicnu_link_jsoncpp(test_contract_fuzz_payload)
target_include_directories(test_contract_fuzz_payload PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

sicnu_add_sdk_test(test_contract_fuzz_paths)
sicnu_link_jsoncpp(test_contract_fuzz_paths)
target_include_directories(test_contract_fuzz_paths PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ds41-performance-observatory: cross-module performance & memory observatory
# (append-only block). Two targets sharing tests/perf/perf_observatory.h:
#   * test_perf_io_observatory — Qt-free raster I/O + atomic-writer workloads
#     (links only Sicnu::Geospatial, matching the io test family).
#   * test_perf_observatory    — dataset catalog scaling, governance-store
#     paging, TaskCenter dispatch/DAG, temporal tile streaming, tiled
#     inference (execution-plane link set plus the workspace-browser panel
#     translation unit for the paging model).
# SICNU_OBS_SCALE=small|mid|scale selects the fixture ladder; ctest runs small.
# Records land in SICNU_OBS_OUT or a private temp directory, never the repo.
# All gates are structural (counts, complexity exponents, memory bounds,
# semantic equivalence) — no absolute millisecond budgets, so the suite stays
# low-flake on shared CI.
sicnu_add_io_test(test_perf_io_observatory)
target_include_directories(test_perf_io_observatory PRIVATE ${CMAKE_SOURCE_DIR}/tests)

sicnu_add_test(test_perf_observatory TIMEOUT 900 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_perf_observatory PRIVATE Qt6::Test)
target_include_directories(test_perf_observatory PRIVATE
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_link_jsoncpp(test_perf_observatory)
if(TARGET Sicnu::session_map)
  target_link_libraries(test_perf_observatory PRIVATE Sicnu::session_map)
endif()
# Outside the guard: the fixture replaces the workspace_browser_panel.cpp source.
target_link_libraries(test_perf_observatory PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Link-set note, recorded because it was measured rather than assumed: the
# observatory uses no agent API, but sicnu_data / sicnu_task_center /
# sicnu_operators all PUBLIC-reference sicnu_agent, and sicnu_agent links
# qgis_gui. Dropping qgis_gui from THIS target's own link list therefore does
# not remove it from the link (verified in build-obs/build.ninja), so the
# standard sicnu_add_test registration is kept and the vendored gui is built
# anyway. Anyone who wants to make the observatory gui-free has to break that
# transitive edge in production CMake, not here.

# Operator-path wing of the observatory (same harness, tests/perf/
# perf_observatory.h): real operator workloads (spectral index, qa_mask,
# recode, majority filter, temporal composite, change detection) as "obs op"
# baseline records, plus the "memory guard" O(tile) RSS guards for the
# documented streaming promises (ADR 0073 / USER_GUIDE temporal window /
# ADR 0089). RUN_SERIAL keeps the RSS measurements uncontended; the guards pin
# GDAL_CACHEMAX locally so the block cache is a constant, not a confounder.
sicnu_add_test(test_perf_operator_observatory TIMEOUT 900 LABELS SLOW RUN_SERIAL TRUE)
target_include_directories(test_perf_operator_observatory PRIVATE
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_link_jsoncpp(test_perf_operator_observatory)

# ---------------------------------------------------------------------------
# Data Scale 13.0 (Track C) — structural scale oracles for the DataManager
# catalog (O(1) snapshot publication, generation-scoped path index) and the
# GovernanceStore keyset pagination. Gates are structural counts and
# equivalence checks against a verbatim copy of the pre-change lookup
# algorithm; no absolute millisecond budgets. The 100k rungs are hermetic
# (in-memory provider) and complete in seconds, so they run in the standard
# lane; RUN_SERIAL keeps the shared build host quiet during the ladder.
# ---------------------------------------------------------------------------
qt_add_executable(test_data_scale
  test_data_scale.cpp
)
target_link_libraries(test_data_scale PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  # The governance plan oracle asserts SQLite's own query plan for the paged
  # SELECT, so the suite needs the SQLite C API directly (sicnu_data links it
  # PRIVATE, which does not propagate to consumers).
  SQLite::SQLite3
)
target_include_directories(test_data_scale PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_scale TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE)

# Platform 13.0: EO Model Runtime 13.0 ensemble execution (this track).
# All three suites share the model-runtime closure; appended at the tail so
# parallel tracks' append-only hunks stay conflict-free.
# ---------------------------------------------------------------------------
sicnu_add_test(test_ensemble_detection TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_ensemble_detection PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_detection)
target_include_directories(test_ensemble_detection PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

sicnu_add_test(test_ensemble_scene TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_ensemble_scene PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_scene)
target_include_directories(test_ensemble_scene PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

sicnu_add_test(test_ensemble_parallel TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_ensemble_parallel PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_parallel)
target_include_directories(test_ensemble_parallel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# R35-T02 WP18: parent cancellation reaches ensemble member session
# acquisition (blocked in-flight waiter, fixed barriers).
sicnu_add_test(test_r35_t02_ensemble_acquire_cancel TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
target_link_libraries(test_r35_t02_ensemble_acquire_cancel PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r35_t02_ensemble_acquire_cancel)
target_include_directories(test_r35_t02_ensemble_acquire_cancel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# Mission Runtime 13.0 — single-authority persistence, real mission:* tools,
# surface parity and scale gates.
#
# These targets compile the REAL mission domain sources (the same files the
# desktop shell and sicnu_agent compile) so the gates exercise production
# code. The Qt-Core-only task-space lanes above (test_mission_stage,
# test_mission_surface_parity, test_mission_scale_benchmark) stay untouched;
# these four add the persistence chain (which reaches QGIS through
# object_identity / selection_context, exactly like test_mission_context) and
# the agent tool objects (spatial_tool_registry + contracts + mission_tools,
# which are QGIS-free by construction).
# ---------------------------------------------------------------------------
# #1186: shared with mission-runtime-gate (cmake/SicnuMissionRuntimeSources.cmake)
# test-build-debt: SICNU_MISSION_RUNTIME_SOURCES_FULL (the 17-source gate list)
# decomposes into test_fixture_workbench_shell + test_fixture_agent_tools below;
# the tests-side set() line is gone because no tests target compiles the list
# directly anymore (mission-runtime-gate's own CMakeLists still includes this
# file and drives its own targets).
set(SICNU_MISSION_SRC_ROOT "${CMAKE_SOURCE_DIR}")
include("${CMAKE_SOURCE_DIR}/cmake/SicnuMissionRuntimeSources.cmake")
# Test fixture libraries (test-build-debt track): the workbench shell cluster
# (21 app-shell/mission TUs) and the agent tool objects (mission tools,
# spatial tool registry, contracts, harness actions) that the workbench
# family and the mission-runtime gates each compiled for themselves. The
# gate list SICNU_MISSION_RUNTIME_SOURCES (from
# cmake/SicnuMissionRuntimeSources.cmake, shared with mission-runtime-gate's
# own build) decomposes exactly into these two fixtures.
# MOC: per-header objects via qt6_wrap_cpp for the Q_OBJECT headers whose
# implementation TU lives in this fixture (D-017); headers implemented in
# production libraries keep their mocs there.
set(TEST_FIXTURE_WORKBENCH_SHELL_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/workbench/adapters.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/classification_studio_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/command_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/inspector_host.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_model.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/selection_context.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_host.h
)

qt6_wrap_cpp(TEST_FIXTURE_WORKBENCH_SHELL_MOC_SRCS
  ${TEST_FIXTURE_WORKBENCH_SHELL_MOC_HEADERS}
  TARGET test_fixture_workbench_shell
)

add_library(test_fixture_workbench_shell STATIC
  ${CMAKE_SOURCE_DIR}/src/app/workbench/adapters.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/agent_context_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/classification_studio_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/command_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/inspector_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_context_store.cpp
  ${SICNU_MISSION_TASK_SPACE_SOURCES}
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_run_authority.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_runtime_store.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_store.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_tool_authority.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/object_identity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/selection_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_host.cpp
  ${TEST_FIXTURE_WORKBENCH_SHELL_MOC_SRCS}
)

set_target_properties(test_fixture_workbench_shell PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workbench_shell PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_jobs
  sicnu_task_center
  sicnu_processing
  sicnu_operators
  sicnu_agent
  Sicnu::Platform
)

target_include_directories(test_fixture_workbench_shell PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_workbench_shell PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

add_library(test_fixture_agent_tools STATIC
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/mission_tools.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/spatial_tool_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/contracts/spatial_contracts.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/harness/harness_actions.cpp
)

set_target_properties(test_fixture_agent_tools PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_agent_tools PRIVATE
  Qt6::Core
  Qt6::Xml
  Sicnu::Platform
  sicnu_agent
  test_fixture_workbench_shell
)

sicnu_link_jsoncpp(test_fixture_agent_tools)
target_include_directories(test_fixture_agent_tools PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_agent_tools PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Test fixture library (test-build-debt track): test_fixture_workflow_narrow cluster.
add_library(test_fixture_workflow_narrow STATIC
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_ir_v2.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_dag_analyzer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/plan_optimizer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_cost_estimator.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_run_lock.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_composer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/pipeline_run_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_provenance.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/placeholder_grammar.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/contract_checker.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_checkpoint.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_definition.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_repair_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_run.cpp
)

set_target_properties(test_fixture_workflow_narrow PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workflow_narrow PRIVATE
  Qt6::Core
  Qt6::Network
  sicnu_workflow_runtime
  Sicnu::Platform
)

target_include_directories(test_fixture_workflow_narrow PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_workflow_narrow PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_WF_NARROW_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/workflow/pipeline_run_coordinator.h
)

qt6_wrap_cpp(TEST_FIXTURE_WF_NARROW_MOC_HEADERS_SRCS ${TEST_FIXTURE_WF_NARROW_MOC_HEADERS} TARGET test_fixture_workflow_narrow)
target_sources(test_fixture_workflow_narrow PRIVATE ${TEST_FIXTURE_WF_NARROW_MOC_HEADERS_SRCS})
# Test fixture library (test-build-debt track): test_fixture_workflow_canvas cluster.
add_library(test_fixture_workflow_canvas STATIC
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_canvas_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_connection_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_node_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_port_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_scene.cpp
)

set_target_properties(test_fixture_workflow_canvas PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workflow_canvas PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_workflow
  sicnu_workflow_runtime
  Sicnu::Platform
)

target_include_directories(test_fixture_workflow_canvas PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_workflow_canvas PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_WF_CANVAS_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_canvas_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_node_item.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_port_item.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_scene.h
)
qt6_wrap_cpp(TEST_FIXTURE_WF_CANVAS_MOC_HEADERS_SRCS ${TEST_FIXTURE_WF_CANVAS_MOC_HEADERS} TARGET test_fixture_workflow_canvas)
target_sources(test_fixture_workflow_canvas PRIVATE ${TEST_FIXTURE_WF_CANVAS_MOC_HEADERS_SRCS})

add_library(test_fixture_experiment_studio STATIC
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.cpp
)

set_target_properties(test_fixture_experiment_studio PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_experiment_studio PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio
  sicnu_experiment_studio_live
)

target_include_directories(test_fixture_experiment_studio PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_experiment_studio PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)

qt6_wrap_cpp(TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS_SRCS ${TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS} TARGET test_fixture_experiment_studio)
target_sources(test_fixture_experiment_studio PRIVATE ${TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS_SRCS})

add_library(test_fixture_display_stretch STATIC
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_apply.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_resolve.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_types.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/piecewise_linear_enhancement.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/qgs_display_stretch.cpp
)

set_target_properties(test_fixture_display_stretch PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_display_stretch PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  Sicnu::qgis_display
  sicnu_processing
)

target_include_directories(test_fixture_display_stretch PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_display_stretch PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# Test fixture library (test-build-debt track): the GDAL dataset wrapper that
# the widget / ROI / editing / dialog lanes each compiled for themselves.
add_library(test_fixture_gdal_dataset_wrapper STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/gdal/gdal_dataset_wrapper.cpp
)
set_target_properties(test_fixture_gdal_dataset_wrapper PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_gdal_dataset_wrapper PRIVATE
  Qt6::Core
  GDAL::GDAL
  qgis_core
  Sicnu::Platform
)
# The w4-44 narrow lane compiles its units with section GC so that unused
# sibling functions (e.g. the fault-point close path) do not drag in the
# runtime fault registry; the shared TU keeps that compile surface.
if(UNIX AND NOT APPLE)
  target_compile_options(test_fixture_gdal_dataset_wrapper PRIVATE -ffunction-sections -fdata-sections)
endif()
target_include_directories(test_fixture_gdal_dataset_wrapper PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the Qt-free fault-point leaf
# registry that the light workflow / editing lanes compiled directly so they
# stay independent of sicnu_runtime (same isolation, now one archive).
add_library(test_fixture_fault_registry STATIC
  ${CMAKE_SOURCE_DIR}/src/runtime/observability/fault_registry.cpp
)
set_target_properties(test_fixture_fault_registry PROPERTIES AUTOMOC OFF)
target_include_directories(test_fixture_fault_registry PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): atomic file replacement used
# by the edit-persistence and workflow durability light lanes.
add_library(test_fixture_atomic_fs STATIC
  ${CMAKE_SOURCE_DIR}/src/geospatial/util/atomic_fs.cpp
)
set_target_properties(test_fixture_atomic_fs PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_atomic_fs PRIVATE
  Sicnu::Platform
)
target_include_directories(test_fixture_atomic_fs PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
sicnu_link_jsoncpp(test_fixture_atomic_fs)

# Test fixture library (test-build-debt track): the processing-framework
# algorithm descriptor compiled by the meta-store and schema-validator tests.
add_library(test_fixture_algorithm_descriptor STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/framework/algorithm_descriptor.cpp
)
set_target_properties(test_fixture_algorithm_descriptor PROPERTIES AUTOMOC OFF)
target_include_directories(test_fixture_algorithm_descriptor PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
sicnu_link_jsoncpp(test_fixture_algorithm_descriptor)

# Test fixture library (test-build-debt track): the D17 designer canvas
# (src/app/pipeline) that the d17 targets received through D17_CANVAS_SOURCES.
# Per-header mocs for the Q_OBJECT headers whose implementation TU is a member.
add_library(test_fixture_app_pipeline STATIC
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_canvas_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_scene.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_node_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_port_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_connection_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/labspec_workflow_lift.cpp
)
set_target_properties(test_fixture_app_pipeline PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_app_pipeline PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_workflow
)
sicnu_link_jsoncpp(test_fixture_app_pipeline)
target_include_directories(test_fixture_app_pipeline PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
set(TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_canvas_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_connection_item.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_node_item.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_scene.h
)
qt6_wrap_cpp(TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS_SRCS ${TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS} TARGET test_fixture_app_pipeline)
target_sources(test_fixture_app_pipeline PRIVATE ${TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS_SRCS})


# Test fixture library (test-build-debt track): the concrete algorithm dialog
# forms (radiometric / filter / band-math / mosaic / classification / georeferencer
# dialogs, their shared CRS presets and the async runners) that the m2 dialog
# stress/batch suites and the per-dialog tests each compiled for themselves.
# Per-header mocs for the Q_OBJECT headers whose implementation TU is a member.
# sicnu_algorithm_dialog.cpp deliberately stays out: its bare
# `#include "main_window.h"` makes the build-wiring drift gate require the
# embedding target to link sicnu_geo_rs_shell (the only target compiling
# main_window.cpp), which a 25-consumer fixture must not drag in — its two
# consumers keep compiling it themselves.
add_library(test_fixture_dialog_forms STATIC
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_accuracy_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_merge_classes_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_task.cpp
  ${CMAKE_SOURCE_DIR}/src/app/crs_presets.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/apply_mask_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_algorithm_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_gdal_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/atmospheric_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_math_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_ratio_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/batch_processing_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/change_detection_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/contrast_stretch_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/crs_preset_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/extract_band_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/fusion_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/help_viewer_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/mosaic_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/orthorectification_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/pca_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/post_classification_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/product_import_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/qa_mask_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/radiometric_calibration_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spatial_filter_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/speckle_filter_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_index_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_library_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/stac_browser_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/terrain_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_sift_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_template_match_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_stretch_widget.cpp
)

set_target_properties(test_fixture_dialog_forms PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_dialog_forms PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
)
# product_import_dialog.cpp calls QtConcurrent::run. Static-lib PRIVATE
# usage does not reach the test executables that pull that object in.
target_link_libraries(test_fixture_dialog_forms PUBLIC
  Qt6::Concurrent
  GDAL::GDAL
  qgis_core
  qgis_gui
  qgis_analysis
  Sicnu::qgis_display
  Sicnu::Geospatial
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
  sicnu_ui_language
  # members reference app_shell (BandRoleCombo / StacClient / AsyncRunnerBase)
  # and dialog (SicnuUi / RsScanPool / RasterLayerCombo) symbols; both
  # archives are re-emitted after this one (rule 6).
  test_fixture_app_shell
  test_fixture_dialog
)

target_include_directories(test_fixture_dialog_forms PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_dialog_forms PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_DIALOG_FORMS_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_accuracy_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_merge_classes_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_task.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/apply_mask_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_algorithm_runner.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_gdal_runner.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/atmospheric_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_math_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_ratio_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/batch_processing_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/change_detection_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/contrast_stretch_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/crs_preset_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/extract_band_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/fusion_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/help_viewer_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/mosaic_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/orthorectification_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/pca_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/post_classification_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/product_import_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/qa_mask_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/radiometric_calibration_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spatial_filter_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/speckle_filter_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_index_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_library_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/stac_browser_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/terrain_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_sift_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_template_match_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_stretch_widget.h
)
qt6_wrap_cpp(TEST_FIXTURE_DIALOG_FORMS_MOC_SRCS ${TEST_FIXTURE_DIALOG_FORMS_MOC_HEADERS} TARGET test_fixture_dialog_forms)
target_sources(test_fixture_dialog_forms PRIVATE ${TEST_FIXTURE_DIALOG_FORMS_MOC_SRCS})

# Test fixture library (test-build-debt track): the vector-editing session
# cluster (session / snapping / ROI semantics / annotation / validity /
# persistence / sample tools) shared by the edit lanes. rs_edit_persistence
# writes through atomic_fs, so the archive is linked ahead of it.
add_library(test_fixture_editing STATIC
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_snapping_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_agent_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_roi_semantics.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_annotation_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_index.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_persistence.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_geometry_validity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_brush_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_erase_tool.cpp
)
set_target_properties(test_fixture_editing PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_editing PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
  test_fixture_atomic_fs
  sicnu_agent
)

target_include_directories(test_fixture_editing PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_editing PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_EDITING_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_snapping_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_agent_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_annotation_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_index.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_brush_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_erase_tool.h
)
qt6_wrap_cpp(TEST_FIXTURE_EDITING_MOC_SRCS ${TEST_FIXTURE_EDITING_MOC_HEADERS} TARGET test_fixture_editing)
target_sources(test_fixture_editing PRIVATE ${TEST_FIXTURE_EDITING_MOC_SRCS})
# The sample-tool headers hold a QPointer to the forward-declared RsEditSession;
# in the consumers' bundled AUTOMOC TU the sibling moc_rs_edit_session included
# ahead of them completed the type — each per-header moc TU must be given it.
set_source_files_properties(
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/editing/moc_rs_sample_brush_tool.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/editing/moc_rs_sample_erase_tool.cpp
  PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.h")

# Test fixture library (test-build-debt track): the app-side teaching widgets
# and helpers (lab workspace, cockpit dock, course home page, operator launch,
# validation service) compiled by the teaching lanes and the jsonio sites.
add_library(test_fixture_teaching STATIC
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_operator_launch.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_validate_service.cpp
)
set_target_properties(test_fixture_teaching PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_teaching PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  Sicnu::teaching
  Sicnu::teaching_admin
  Sicnu::experiment
  Sicnu::experiment_capsule
  Sicnu::dataset
  Sicnu::Geospatial
  sicnu_processing
  sicnu_operators
  sicnu_agent
  sicnu_sample_foundry
)
sicnu_link_jsoncpp(test_fixture_teaching)

target_include_directories(test_fixture_teaching PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_BINARY_DIR})
set(TEST_FIXTURE_TEACHING_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.h
)
qt6_wrap_cpp(TEST_FIXTURE_TEACHING_MOC_SRCS ${TEST_FIXTURE_TEACHING_MOC_HEADERS} TARGET test_fixture_teaching)
target_sources(test_fixture_teaching PRIVATE ${TEST_FIXTURE_TEACHING_MOC_SRCS})

# Test fixture library (test-build-debt track): the map-spec condition evaluator
# shared by the contract-fuzz lane and the quality benchmark.
add_library(test_fixture_mapspec STATIC
  ${CMAKE_SOURCE_DIR}/src/agent/mapspec/mapspec_conditions.cpp
)
set_target_properties(test_fixture_mapspec PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_mapspec PRIVATE
  Qt6::Core
)
sicnu_link_jsoncpp(test_fixture_mapspec)
target_include_directories(test_fixture_mapspec PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the CLI history commands compiled
# by the run-record export test and its seeding fixture executable.
add_library(test_fixture_cli_history STATIC
  ${CMAKE_SOURCE_DIR}/src/cli/history_commands.cpp
)
set_target_properties(test_fixture_cli_history PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_cli_history PRIVATE
  Qt6::Core
  Sicnu::run_history_core
  sicnu_data
  sicnu_processing
  sicnu_sdk
)
sicnu_link_jsoncpp(test_fixture_cli_history)
target_include_directories(test_fixture_cli_history PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the layer-tree context menu
# provider. It sits on top of the workbench command registry, so the three
# archives it references are re-emitted after it (rule 6).
add_library(test_fixture_layer_tree_menu STATIC
  ${CMAKE_SOURCE_DIR}/src/app/layer_tree_menu.cpp
)
set_target_properties(test_fixture_layer_tree_menu PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_layer_tree_menu PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  test_fixture_workbench_shell
  test_fixture_app_shell
  test_fixture_dialog
)
target_include_directories(test_fixture_layer_tree_menu PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the app-shell surface
# cluster (widgets / shell adapters / dialogs / panels / preview / STAC
# browser / MCP server + bridge) that the dialog-family stragglers and the
# mcp lanes compiled each for themselves. Per-header mocs for the Q_OBJECT
# headers whose implementation TU is a member (D-017); cross-cutting headers
# implemented in production libraries (data_manager.h) are NOT moc'd here.
add_library(test_fixture_app_shell STATIC
  ${CMAKE_SOURCE_DIR}/src/app/shell/operator_preflight.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_empty_state_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/crs_selector.cpp
  ${CMAKE_SOURCE_DIR}/src/app/active_view_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/schema_form_builder.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_result_summary.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/lab_spec_loader.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/comparison_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/stac_client.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_role_combo.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/workbench_enum_provider.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/data_manager_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/asset_catalog_index.cpp
  ${CMAKE_SOURCE_DIR}/src/app/log_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/temporal_analysis_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/preferences_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/comparison_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_runner_base.cpp
  ${CMAKE_SOURCE_DIR}/src/app/preview/asset_preview_service.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_server.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_auth.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/swipe_map_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/task_panel_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/workflow_session_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/roi_statistics_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/data_doctor_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/layout/qgslayoutdesignerdialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/workspace_browser_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_dual_viewport_sync_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/guided_workflow_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_toolbar_flow_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_workflow_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_composite_palette.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/cross_section_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_profile_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_workbench_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/timeline_scrubber_widget.cpp
)
set(TEST_FIXTURE_APP_SHELL_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/active_view_host.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_runner_base.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/comparison_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/preferences_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/temporal_analysis_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/log_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/panels/data_manager_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/schema_form_builder.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/workbench_enum_provider.h
  ${CMAKE_SOURCE_DIR}/src/app/stac_client.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_role_combo.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/comparison_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/crs_selector.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_empty_state_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_result_summary.h
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_server.h
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.h
  ${CMAKE_SOURCE_DIR}/src/app/preview/asset_preview_service.h
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/swipe_map_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/task_panel_host.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/workflow_session_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/roi_statistics_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/data_doctor_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/layout/qgslayoutdesignerdialog.h
  ${CMAKE_SOURCE_DIR}/src/app/panels/workspace_browser_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_dual_viewport_sync_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/guided_workflow_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_toolbar_flow_host.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_workflow_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_composite_palette.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/cross_section_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_profile_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_workbench_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/timeline_scrubber_widget.h
)

qt6_wrap_cpp(TEST_FIXTURE_APP_SHELL_MOC_SRCS
  ${TEST_FIXTURE_APP_SHELL_MOC_HEADERS}
  TARGET test_fixture_app_shell
)

target_sources(test_fixture_app_shell PRIVATE
  ${TEST_FIXTURE_APP_SHELL_MOC_SRCS}
)

set_target_properties(test_fixture_app_shell PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_app_shell PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_jobs
  sicnu_task_center
  sicnu_processing
  sicnu_operators
  sicnu_agent
  Sicnu::Platform
  # app_shell members reference dialog members (AsyncRunnerBase callers,
  # raster_processing_dialog_base); the dialog archive must follow this one.
  test_fixture_dialog
  sicnu_workflow_runtime
  test_fixture_workflow_canvas
)

sicnu_link_jsoncpp(test_fixture_app_shell)
target_include_directories(test_fixture_app_shell PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# qt6_wrap_cpp mirrors the source tree under tests/__/src/... — async_runner_base.cpp's
# old-style `#include "moc_async_runner_base.cpp"` needs that output directory.
target_include_directories(test_fixture_app_shell PRIVATE
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/dialogs
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/panels
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/preview
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/shell
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/widgets
)

target_compile_definitions(test_fixture_app_shell PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

function(sicnu_add_mission_runtime_test NAME)
  # The mission-runtime test sources live in mission-runtime-gate/tests/ (not
  # tests/): a bare ${NAME}.cpp fails to configure. Pre-existing master
  # breakage (mission-runtime 13.0, PR #1139); repaired minimally here because
  # this branch's union tree must configure.
  # test-build-debt: the SICNU_MISSION_RUNTIME_SOURCES list now rides
  # test_fixture_workbench_shell + test_fixture_agent_tools; the variable and
  # its include stay for mission-runtime-gate's own CMakeLists.
  add_executable(${NAME} ${CMAKE_SOURCE_DIR}/mission-runtime-gate/tests/${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    test_fixture_workbench_shell
    test_fixture_agent_tools
    Qt6::Core
    Qt6::Xml
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_data
    # R6: the shared mission sources write sidecars through the platform authority.
    Sicnu::Platform
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # The parity gate parses the real MCP dispatch / provider / Pi bridge /
  # CMake registrations from the source tree, so a forgotten surface wiring
  # fails the test.
  target_compile_definitions(${NAME} PRIVATE
    SICNU_MISSION_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_link_jsoncpp(${NAME})
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_mission_runtime_test(test_mission_runtime_persistence)
sicnu_add_mission_runtime_test(test_mission_tools)
sicnu_add_mission_runtime_test(test_mission_runtime_parity)
sicnu_add_mission_runtime_test(test_mission_runtime_scale)

# Spectral Intelligence 13.0 work package A: TCIMF / OSP detector kernels.
add_executable(test_spectral_tcimf test_spectral_tcimf.cpp)
target_link_libraries(test_spectral_tcimf PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_tcimf)
target_include_directories(test_spectral_tcimf PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_tcimf)

add_executable(test_spectral_osp test_spectral_osp.cpp)
target_link_libraries(test_spectral_osp PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_osp)
target_include_directories(test_spectral_osp PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_osp)

# Spectral Intelligence 13.0 work package A: TCIMF / OSP operator contracts.
add_executable(test_spectral_detection_13 test_spectral_detection_13.cpp)
target_link_libraries(test_spectral_detection_13 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_detection_13)
target_include_directories(test_spectral_detection_13 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_spectral_detection_13)

# Spectral Intelligence 13.0 work package B: independent background raster.
add_executable(test_spectral_background_raster test_spectral_background_raster.cpp)
target_link_libraries(test_spectral_background_raster PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_background_raster)
target_include_directories(test_spectral_background_raster PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_spectral_background_raster)

# RS14 suitability assessor tests (pure science-core leaf; no qgis/gdal).
qt_add_executable(test_suitability_core
  test_suitability_core.cpp
)
target_link_libraries(test_suitability_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_core TEST_PREFIX "test_suitability_core::")

qt_add_executable(test_suitability_spatial
  test_suitability_spatial.cpp
)
target_link_libraries(test_suitability_spatial PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_spatial PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_spatial TEST_PREFIX "test_suitability_spatial::")

qt_add_executable(test_suitability_spectral
  test_suitability_spectral.cpp
)
target_link_libraries(test_suitability_spectral PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_spectral PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_spectral TEST_PREFIX "test_suitability_spectral::")

qt_add_executable(test_suitability_temporal
  test_suitability_temporal.cpp
)
target_link_libraries(test_suitability_temporal PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_temporal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_temporal TEST_PREFIX "test_suitability_temporal::")

qt_add_executable(test_suitability_labels
  test_suitability_labels.cpp
)
target_link_libraries(test_suitability_labels PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_labels PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_labels TEST_PREFIX "test_suitability_labels::")

qt_add_executable(test_suitability_store_provider
  test_suitability_store_provider.cpp
)
target_link_libraries(test_suitability_store_provider PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_suitability_store_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_store_provider TEST_PREFIX "test_suitability_store_provider::")

qt_add_executable(test_suitability_profiles
  test_suitability_profiles.cpp
)
target_link_libraries(test_suitability_profiles PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_profiles PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_profiles TEST_PREFIX "test_suitability_profiles::")

qt_add_executable(test_suitability_adversarial
  test_suitability_adversarial.cpp
)
target_link_libraries(test_suitability_adversarial PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_suitability_adversarial PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_adversarial TEST_PREFIX "test_suitability_adversarial::")

qt_add_executable(test_suitability_uncertainty
  test_suitability_uncertainty.cpp
)
target_link_libraries(test_suitability_uncertainty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_uncertainty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_uncertainty TEST_PREFIX "test_suitability_uncertainty::")

qt_add_executable(test_suitability_teaching
  test_suitability_teaching.cpp
)
target_link_libraries(test_suitability_teaching PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_teaching PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_teaching TEST_PREFIX "test_suitability_teaching::")

# RS14 Slice H3: the suitability agent adapter lives INSIDE sicnu_suitability
# precisely so this suite needs no qgis/agent link; the agent-side dispatch
# shell in data_platform_tools.cpp forwards here (surface parity is covered by
# the existing test_surface_parity suite; capability-drift files are
# deliberately untouched — #1151 avoidance).
qt_add_executable(test_suitability_agent_tools
  test_suitability_agent_tools.cpp
)
target_link_libraries(test_suitability_agent_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_agent_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_agent_tools TEST_PREFIX "test_suitability_agent_tools::")
# =============================================================================
# RS14-01 Scientific Data Passport: unified scientific asset state layer.
# Core contracts run in the jsoncpp-only lane (no Qt, no QGIS, no GDAL);
# the GDAL facts collector gets its own io-lane target once it lands.
# =============================================================================
sicnu_add_sdk_test(test_scientific_state_core)
target_link_libraries(test_scientific_state_core PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_resolver)
target_link_libraries(test_scientific_state_resolver PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_geo)
target_link_libraries(test_scientific_state_geo PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_provenance)
target_link_libraries(test_scientific_state_provenance PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_diff)
target_link_libraries(test_scientific_state_diff PRIVATE Sicnu::ScientificState)

sicnu_add_sdk_test(test_scientific_state_teaching)
target_link_libraries(test_scientific_state_teaching PRIVATE Sicnu::ScientificState)

sicnu_add_io_test(test_scientific_state_gdal)
target_link_libraries(test_scientific_state_gdal PRIVATE Sicnu::ScientificStateGdal)

# RS14-01 Slice F4: catalog adapter — Qt lane (real DataManager + GDAL).
sicnu_add_test(test_scientific_state_catalog)
target_link_libraries(test_scientific_state_catalog PRIVATE
  Sicnu::ScientificState
  Sicnu::ScientificStateCatalog
  Sicnu::ScientificStateGdal
)
set_target_properties(test_scientific_state_catalog PROPERTIES AUTOMOC ON)
sicnu_add_sdk_test(test_scientific_state_fixtures)
target_link_libraries(test_scientific_state_fixtures PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_review)
target_link_libraries(test_scientific_state_review PRIVATE Sicnu::ScientificState)

# R8 (#1465): enum token parsers must refuse NUL-carrying tokens (the 3-arg
# std::equal matcher read past C-string literal ends).
sicnu_add_sdk_test(test_scientific_state_nul_tokens_r8)
target_link_libraries(test_scientific_state_nul_tokens_r8 PRIVATE Sicnu::ScientificState)

# Science Context Broker & Skill Router (Qt-free; Sicnu::ScienceContext).
sicnu_add_sdk_test(test_science_context_broker TEST_PREFIX "test_science_context_broker::")
target_link_libraries(test_science_context_broker PRIVATE Sicnu::ScienceContext)

# 3. Science Context Concurrency & Cache Thread Safety
add_executable(test_science_context_concurrency
  test_science_context_concurrency.cpp
)
target_link_libraries(test_science_context_concurrency PRIVATE
  Sicnu::ScienceContext
  Catch2::Catch2WithMain
)
target_include_directories(test_science_context_concurrency PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_science_context_concurrency
  TEST_PREFIX "test_science_context_concurrency::"
  PROPERTIES TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE
)

# Wave-5 (SP-07-F02 #2313): the broker lock must not span resolver disk IO.
add_executable(test_science_context_wave5_broker_lock test_science_context_wave5_broker_lock.cpp)
target_link_libraries(test_science_context_wave5_broker_lock PRIVATE
  Sicnu::ScienceContext
  Catch2::Catch2WithMain
)
target_include_directories(test_science_context_wave5_broker_lock PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_science_context_wave5_broker_lock
  TEST_PREFIX "test_science_context_wave5_broker_lock::"
  PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
)

# Science context live-authority probes: broker + real ScientificRecipeRegistry
# (in-repo pack via CMAKE_SOURCE_DIR) + real GDAL facts collector (io lane).
add_executable(test_science_context_live_authorities test_science_context_live_authorities.cpp)
target_link_libraries(test_science_context_live_authorities PRIVATE
  Catch2::Catch2WithMain
  Sicnu::ScienceContext
  sicnu_recipes
  Sicnu::ScientificStateGdal
  Sicnu::PreflightStateAdapter
)
target_include_directories(test_science_context_live_authorities PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_science_context_live_authorities PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_science_context_live_authorities PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_science_context_live_authorities TEST_PREFIX "test_science_context_live_authorities::")

# R3 track 14 seam 2: science_context bundle → planner goal/context
# projection (Qt-free: ScienceContext + planner + planner_live read path);
# pins unknown-intent refusal, loud foreign-unit degradation, validated
# enrichment and byte-stable projection over the live capability authority.
add_executable(test_science_context_goal_projection test_science_context_goal_projection.cpp)
target_link_libraries(test_science_context_goal_projection PRIVATE
  Catch2::Catch2WithMain
  Sicnu::ScienceContext
  sicnu_planner_live
)
target_include_directories(test_science_context_goal_projection PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_science_context_goal_projection PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_science_context_goal_projection TEST_PREFIX "test_science_context_goal_projection::")
# RS14 agent-benchmark harness: pure-C++ trajectory benchmark lane
# (sicnu_agentbench; no Qt, no GDAL, no engine — see src/agentbench/CMakeLists.txt).
add_executable(test_agentbench_core test_agentbench_core.cpp)
target_link_libraries(test_agentbench_core PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_core)
target_include_directories(test_agentbench_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_core PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_core TEST_PREFIX "test_agentbench_core::")

# RS14 agent-benchmark Slice A: case schema contract.
add_executable(test_agentbench_case test_agentbench_case.cpp)
target_link_libraries(test_agentbench_case PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_case)
target_include_directories(test_agentbench_case PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_case PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_case TEST_PREFIX "test_agentbench_case::")

# RS14 agent-benchmark Slice B: trace schema + replay validation.
add_executable(test_agentbench_trace test_agentbench_trace.cpp)
target_link_libraries(test_agentbench_trace PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_trace)
target_include_directories(test_agentbench_trace PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_trace PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_trace TEST_PREFIX "test_agentbench_trace::")

# RS14 agent-benchmark Slice C: deterministic fake agent.
add_executable(test_agentbench_fake test_agentbench_fake.cpp)
target_link_libraries(test_agentbench_fake PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_fake)
target_include_directories(test_agentbench_fake PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_fake PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_fake TEST_PREFIX "test_agentbench_fake::")

# RS14 agent-benchmark Slice D: hidden-invariant oracle.
add_executable(test_agentbench_invariants test_agentbench_invariants.cpp)
target_link_libraries(test_agentbench_invariants PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_invariants)
target_include_directories(test_agentbench_invariants PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_invariants PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_invariants TEST_PREFIX "test_agentbench_invariants::")

# RS14 agent-benchmark Slice E: 8-metric evaluator + failure taxonomy.
add_executable(test_agentbench_evaluator test_agentbench_evaluator.cpp)
target_link_libraries(test_agentbench_evaluator PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_evaluator)
target_include_directories(test_agentbench_evaluator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_evaluator PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_evaluator TEST_PREFIX "test_agentbench_evaluator::")

# RS14 agent-benchmark Slice G: JSON + Markdown reports.
add_executable(test_agentbench_report test_agentbench_report.cpp)
target_link_libraries(test_agentbench_report PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_report)
target_include_directories(test_agentbench_report PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_report PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_report TEST_PREFIX "test_agentbench_report::")

# RS14 agent-benchmark Slice H: suite runner.
add_executable(test_agentbench_suite test_agentbench_suite.cpp)
target_link_libraries(test_agentbench_suite PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_suite)
target_include_directories(test_agentbench_suite PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_suite PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_suite TEST_PREFIX "test_agentbench_suite::")

# RS14 agent-benchmark Slice H: corpus validation (reads data/agent/bench).
add_executable(test_agentbench_corpus test_agentbench_corpus.cpp)
target_link_libraries(test_agentbench_corpus PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
  sicnu_operators
)
sicnu_link_jsoncpp(test_agentbench_corpus)
target_include_directories(test_agentbench_corpus PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_agentbench_corpus PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_agentbench_corpus PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_corpus TEST_PREFIX "test_agentbench_corpus::")

# Provider error-path regression lane (processing-provider-atomic-errors
# track): fail-closed contracts for external tool wrappers, short writes and
# flush failures. Append-only per the shared-tests-file convention.
add_executable(test_processing_error_paths test_processing_error_paths.cpp)
target_link_libraries(test_processing_error_paths PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_processing_error_paths PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_error_paths)

# Evidence-semantics seam (hardening/verifier-grader-explain-evidence):
# composes the verifier and grader leaves ABOVE themselves — a real
# verifier report projected into a grader verifier_verdict evidence
# item. The leaf libraries stay unlinked from each other (layer guards in
# src/grader + src/explain); this is the only place they meet. Test-lane
# registration for the three schema files arrives via PR #1246.
add_executable(test_evidence_seam test_evidence_seam.cpp)
target_link_libraries(test_evidence_seam PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
  sicnu_verification
)
sicnu_link_jsoncpp(test_evidence_seam)
target_include_directories(test_evidence_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_evidence_seam TEST_PREFIX "test_evidence_seam::")

# ── Undergraduate Lab Cockpit projections (Catch2 + Sicnu::teaching) ──────
# Qt-free leaf suite: course/timeline/readiness/autonomy/feedback/session.
function(sicnu_add_teaching_test NAME)
  cmake_parse_arguments(SAT "" "TEST_PREFIX;TEST_SPEC" "" ${ARGN})
  if(SAT_UNPARSED_ARGUMENTS OR SAT_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR
      "sicnu_add_teaching_test(${NAME}): unrecognized or incomplete arguments "
      "${SAT_UNPARSED_ARGUMENTS} ${SAT_KEYWORDS_MISSING_VALUES}; only TEST_PREFIX and TEST_SPEC are supported")
  endif()
  set(_sat_discovery_args "")
  if(SAT_TEST_PREFIX)
    list(APPEND _sat_discovery_args TEST_PREFIX "${SAT_TEST_PREFIX}")
  endif()
  if(SAT_TEST_SPEC)
    list(APPEND _sat_discovery_args TEST_SPEC "${SAT_TEST_SPEC}")
  endif()
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(${NAME} ${_sat_discovery_args})
endfunction()

sicnu_add_teaching_test(test_teaching_lab_cockpit)

# Undergraduate Lab Cockpit offscreen widget smoke (completion
# teaching-cockpit-live-integration): drives the REAL dock widgets over the
# REAL authorities — runtime registry probe, OutputVerifier grading engine
# (real GTiff + shipped rules), ExperimentStore + CapsuleBuilder + CapsuleIO
# export, and the session file across a restart. Compiles the dock TUs;
# heavy deps (qgis/processing/operators) arrive transitively via sicnu_agent.
add_executable(test_teaching_cockpit_smoke
  test_teaching_cockpit_smoke.cpp
)
target_link_libraries(test_teaching_cockpit_smoke PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  sicnu_agent
  Sicnu::experiment
  Sicnu::dataset
  Sicnu::experiment_capsule
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_sample_foundry
)

target_link_libraries(test_teaching_cockpit_smoke PRIVATE
  test_fixture_teaching
)
target_include_directories(test_teaching_cockpit_smoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_teaching_cockpit_smoke PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_teaching_cockpit_smoke PROPERTIES
  AUTOMOC ON
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
set(_smoke_dl_paths "")
if(SICNU_TEST_DL_PATHS)
  set(_smoke_dl_paths DL_PATHS ${SICNU_TEST_DL_PATHS})
endif()
catch_discover_tests(test_teaching_cockpit_smoke
  DISCOVERY_MODE PRE_TEST
  TEST_PREFIX "teaching_cockpit_smoke: "
  ${_smoke_dl_paths}
  # Tier label (R6 WP-E): bypasses sicnu_discover_tests — label explicitly.
  PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS FAST
)
# ── Teacher Authoring & Assessment Console (Catch2 + Sicnu::teaching_admin) ──
function(sicnu_add_teaching_admin_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching_admin
    Qt6::Core
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()
# Fake grading CLI (plain C++, no Qt): same exit/transcript contract as
# `sicnu_geo_rs_cli lab --grade` — lets test_teaching_admin_core drive the
# real-shaped grader path hermetically (see helper file header).
add_executable(test_teaching_fake_grader_cli helper_teaching_fake_grader_cli.cpp)
set_target_properties(test_teaching_fake_grader_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_add_teaching_admin_test(test_teaching_admin_core)
target_compile_definitions(test_teaching_admin_core PRIVATE
  FAKE_GRADER_CLI_DIR="${CMAKE_BINARY_DIR}"
)
# The core suite spawns the fake grader CLI by path: make a target-scoped
# build (no `all`) produce it too.
add_dependencies(test_teaching_admin_core test_teaching_fake_grader_cli)

# R8 (#1466): script adapter hardening — interpreter resolution must name a
# real executable (Windows python fallback) and runScript must bound captured
# output. New file (test_teaching_admin_core is concurrently modified by
# PR #1469; keep the diff disjoint).
sicnu_add_teaching_admin_test(test_teaching_admin_script_adapters_r8)

# R8 (WP02): GuidedLabWorkspace fail-closed affordances, standalone twin of
# the cockpit-smoke case — compiles only the workspace TU (Qt Widgets +
# Sicnu::teaching), no qgis, so the contract is verifiable on light lanes.
add_executable(test_guided_lab_workspace_r8
  test_guided_lab_workspace_r8.cpp
)
target_link_libraries(test_guided_lab_workspace_r8 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
)
target_include_directories(test_guided_lab_workspace_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app/teaching
)
set_target_properties(test_guided_lab_workspace_r8 PROPERTIES
  AUTOMOC ON
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_guided_lab_workspace_r8)

target_link_libraries(test_guided_lab_workspace_r8 PRIVATE
  test_fixture_teaching
)

# R8 (WP02/WP06): UI state-honesty source contracts (scan style, like
# test_classification_window) — guided-workflow Next gating and the teaching
# menu's registry projection.
add_executable(test_ui_state_honesty_r8 test_ui_state_honesty_r8.cpp)
target_link_libraries(test_ui_state_honesty_r8 PRIVATE
  Catch2::Catch2WithMain
)
target_compile_definitions(test_ui_state_honesty_r8 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_ui_state_honesty_r8)

# Offscreen widget smoke for the Teacher Authoring dock: compiles the dock TU
# into the test (no QGIS, no app binary) and drives one real batch-grade
# round trip through the fake grader CLI.
add_executable(test_teaching_admin_dock_smoke
  test_teaching_admin_dock_smoke.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin/teaching_admin_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin/teaching_admin_dock.h
)
target_link_libraries(test_teaching_admin_dock_smoke PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  Qt6::Widgets
)
target_include_directories(test_teaching_admin_dock_smoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin
)
target_compile_definitions(test_teaching_admin_dock_smoke PRIVATE
  FAKE_GRADER_CLI_DIR="${CMAKE_BINARY_DIR}"
)
add_dependencies(test_teaching_admin_dock_smoke test_teaching_fake_grader_cli)
set_target_properties(test_teaching_admin_dock_smoke PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_admin_dock_smoke TEST_PREFIX "test_teaching_admin_dock_smoke::")

# Teaching foundation E2E (hardening/curriculum-lab-recipes-foundry): foundry
# → lab documents → v3 runtime/checkpoint → recipe compile → pack/grading
# refs, over the existing authorities only. Qt-free; GDAL arrives through
# sicnu_sample_foundry, so discovery carries the same DL_PATHS / LSAN
# treatment as test_sample_fixtures (#730, sanitizer lanes).
add_executable(test_teaching_foundation_e2e test_teaching_foundation_e2e.cpp)
target_link_libraries(test_teaching_foundation_e2e PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
  sicnu_recipes
  sicnu_sample_foundry
)
target_include_directories(test_teaching_foundation_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_teaching_foundation_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_teaching_foundation_e2e PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
set(_e2e_dl_paths "")
if(SICNU_TEST_DL_PATHS)
  set(_e2e_dl_paths DL_PATHS ${SICNU_TEST_DL_PATHS})
endif()
set(_e2e_discovery_props "")
if(ENABLE_SANITIZERS)
  list(APPEND _e2e_discovery_props "ENVIRONMENT_MODIFICATION" "LSAN_OPTIONS=set:detect_leaks=0")
endif()
catch_discover_tests(test_teaching_foundation_e2e
  DISCOVERY_MODE PRE_TEST
  TEST_PREFIX "teaching_foundation_e2e: "
  ${_e2e_dl_paths}
  # Tier label (R6 WP-E): bypasses sicnu_discover_tests — label explicitly.
  PROPERTIES ${_e2e_discovery_props} LABELS FAST
)

# ── Workbench/Project lifecycle shell track (completion/workbench-project-lifecycle-shell-fixtures) ──
# The openProject transaction (probe → clear → story boundary → store → read
# + failure rollback), testable headless via ProjectContext::createHeadless.
add_executable(test_project_session_boundary
  test_project_session_boundary.cpp
)
target_link_libraries(test_project_session_boundary PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
  qgis_core
)
target_include_directories(test_project_session_boundary PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_project_session_boundary)
set_target_properties(test_project_session_boundary PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_project_session_boundary)

# B4: the layout designer must retire itself when its layout dies (project
# clear, layout removal, direct destruction) instead of rendering a dead
# scene.
add_executable(test_layout_designer_lifecycle
  test_layout_designer_lifecycle.cpp
)
target_link_libraries(test_layout_designer_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_agent
)
target_include_directories(test_layout_designer_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_layout_designer_lifecycle)
set_target_properties(test_layout_designer_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_layout_designer_lifecycle)

target_link_libraries(test_layout_designer_lifecycle PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# B2: the secondary view session (widget + engine view + pixel sync) —
# close→reopen must re-create the sync controller and land on a fresh
# engine view without duplicated connections.
add_executable(test_secondary_map_view_session
  test_secondary_map_view_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/secondary_map_view_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/secondary_map_view_widget.cpp
)
target_link_libraries(test_secondary_map_view_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::qgis_display
  qgis_core
  qgis_gui
)
target_include_directories(test_secondary_map_view_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_secondary_map_view_session)
set_target_properties(test_secondary_map_view_session PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_secondary_map_view_session)

target_link_libraries(test_secondary_map_view_session PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# R3 full-shell recovery: the workflow run-state mirror must be connected
# exactly once per ProjectContext (it used to stack a connection per
# openWorkspaceStore call — open + Save As ⇒ N deliveries per transition).
add_executable(test_project_context_run_mirror
  test_project_context_run_mirror.cpp
)
target_link_libraries(test_project_context_run_mirror PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow_runtime
  qgis_core
)
target_include_directories(test_project_context_run_mirror PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_project_context_run_mirror)
sicnu_discover_tests(test_project_context_run_mirror)

# R3 full-shell recovery: the full QgisDesktopWindow lifecycle fixture —
# open/open-fail/save/new/close, Save As store+watcher rebind, secondary
# view reopen, designer retirement and the shutdown policy, driven offscreen
# through the real window's dialog-free entry points. Links the SAME shell
# library the product executable links (sicnu_geo_rs_shell) — no embedded
# TU copy, so central-file drift breaks this suite loudly.
add_executable(test_workbench_full_shell_lifecycle
  test_workbench_full_shell_lifecycle.cpp
)
target_link_libraries(test_workbench_full_shell_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  # qgis usage requirements (include dirs for moc + TU) must come from a
  # direct link: the shell library's PRIVATE deps propagate symbols only.
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  # PR #1335 (pending): resolve sicnu_agent's agent_loop/OpsDriver undefineds
  # at final link — the parity-r4 track carries the same explicit links as
  # its own suites until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_workbench_full_shell_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_workbench_full_shell_lifecycle)
set_target_properties(test_workbench_full_shell_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_workbench_full_shell_lifecycle)

# Scoped SpatialTool registrations: the process-wide registry gains
# unregister/token semantics so session hosts release their tools.
add_executable(test_spatial_tool_registration
  test_spatial_tool_registration.cpp
)

target_link_libraries(test_spatial_tool_registration PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_spatial_tool_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_spatial_tool_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_spatial_tool_registration)
set_target_properties(test_spatial_tool_registration PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_spatial_tool_registration)
# ── Explainable Workflow (RS14-15): live adapters + guidance corpus ───────
# The explain core (sicnu_explain) stays Qt/engine/operator free; these tests
# cover the adapter layer that attaches authoritative sources to it, the
# authored guidance corpus on disk, and the consumers (builder/validator/
# view model/agent tool) that were designed in
# .planning/rs14-explainable-workflow/slices.md (Slices B–G).
function(sicnu_add_explain_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::explain
  )
  sicnu_link_jsoncpp(${NAME})
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# Core semantics over fakes: builder composition, validator matrix, guidance
# store loader, deterministic view model.
sicnu_add_explain_test(test_explain_builder)
sicnu_add_explain_test(test_explain_validator)
sicnu_add_explain_test(test_explain_guidance_store)
sicnu_add_explain_test(test_explain_view_model)

# Live adapters: real RSOperatorRegistry, real WorkflowDocument/StepDef IR,
# real provenance_<runId>.json envelopes.
add_executable(test_explain_registry_adapter test_explain_registry_adapter.cpp)
target_link_libraries(test_explain_registry_adapter PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
)
sicnu_link_jsoncpp(test_explain_registry_adapter)
target_include_directories(test_explain_registry_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_explain_registry_adapter PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_registry_adapter TEST_PREFIX "test_explain_registry_adapter::")

add_executable(test_explain_projection test_explain_projection.cpp)
target_link_libraries(test_explain_projection PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
  Qt6::Core
)
sicnu_link_jsoncpp(test_explain_projection)
target_include_directories(test_explain_projection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_explain_projection PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_projection TEST_PREFIX "test_explain_projection::")

# Coverage oracle: the authored guidance corpus must stay in lockstep with
# the live registry (operator ids resolve, rationale parameters exist in the
# live schema).
add_executable(test_explain_guidance_coverage test_explain_guidance_coverage.cpp)
target_link_libraries(test_explain_guidance_coverage PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
)
sicnu_link_jsoncpp(test_explain_guidance_coverage)
target_include_directories(test_explain_guidance_coverage PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_explain_guidance_coverage PRIVATE
  SICNU_EXPLAIN_GUIDANCE_DIR="${CMAKE_SOURCE_DIR}/data/explain/guidance"
)
set_target_properties(test_explain_guidance_coverage PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_guidance_coverage TEST_PREFIX "test_explain_guidance_coverage::")

# explain:step tool logic: the tool TU is compiled directly (it holds no
# SpatialToolRegistry symbols by design); registry registration and catalog
# visibility are exercised by the heavy agent tool lane (test_agent_tools_3).
add_executable(test_explain_agent_tool
  test_explain_agent_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/explain_step_tool.cpp
)
target_link_libraries(test_explain_agent_tool PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
  Qt6::Core
  sicnu_agent
  sicnu_operators_core
)
sicnu_link_jsoncpp(test_explain_agent_tool)
target_include_directories(test_explain_agent_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_explain_agent_tool PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_explain_agent_tool PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_agent_tool TEST_PREFIX "test_explain_agent_tool::")
# Completion 13/15: the in-process plugin model runtime bridge — first
# direct coverage of the IModelRuntime forward-serialization contract at
# the plugin adapter gate (model_runtime.h: implementations serialize).
# Narrow target: links only the bridge + operators seams, never the app.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
  add_executable(test_plugin_model_bridge test_plugin_model_bridge.cpp)
  target_link_libraries(test_plugin_model_bridge PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_plugins_framework
    sicnu_operators
    ${OpenCV_LIBS}
  )
  sicnu_link_jsoncpp(test_plugin_model_bridge)
  target_include_directories(test_plugin_model_bridge PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_plugin_model_bridge)
endif()
# RS14-09 Scientific Task Planner recovery (PR #1193 implementation never
# landed; this restores it on the current contracts/capability API).
# Qt-free leaves: Catch2 + sicnu_planner (jsoncpp + sicnu_contracts only) —
# no Qt, no QGIS — so planner suites build and run in seconds.
add_executable(test_scientific_planner_vocab test_scientific_planner_vocab.cpp)
target_link_libraries(test_scientific_planner_vocab PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_vocab PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_vocab TEST_PREFIX "test_scientific_planner_vocab::")

add_executable(test_scientific_planner_schema test_scientific_planner_schema.cpp)
target_link_libraries(test_scientific_planner_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_schema PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_schema TEST_PREFIX "test_scientific_planner_schema::")

add_executable(test_scientific_planner_core test_scientific_planner_core.cpp)
target_link_libraries(test_scientific_planner_core PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_core PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_core TEST_PREFIX "test_scientific_planner_core::")

add_executable(test_scientific_planner_constraints test_scientific_planner_constraints.cpp)
target_link_libraries(test_scientific_planner_constraints PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_constraints PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_constraints PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_constraints TEST_PREFIX "test_scientific_planner_constraints::")

add_executable(test_scientific_planner_teaching test_scientific_planner_teaching.cpp)
target_link_libraries(test_scientific_planner_teaching PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_teaching PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_teaching PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_teaching TEST_PREFIX "test_scientific_planner_teaching::")

add_executable(test_scientific_planner_proposal test_scientific_planner_proposal.cpp)
target_link_libraries(test_scientific_planner_proposal PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_proposal PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_proposal PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_proposal TEST_PREFIX "test_scientific_planner_proposal::")

add_executable(test_scientific_planner_ir test_scientific_planner_ir.cpp)
target_link_libraries(test_scientific_planner_ir PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_ir PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_ir PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_ir TEST_PREFIX "test_scientific_planner_ir::")

add_executable(test_scientific_planner_golden test_scientific_planner_golden.cpp)
target_link_libraries(test_scientific_planner_golden PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_golden PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_golden PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_golden TEST_PREFIX "test_scientific_planner_golden::")

add_executable(test_scientific_planner_drift test_scientific_planner_drift.cpp)
target_link_libraries(test_scientific_planner_drift PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
  sicnu_scientific_state
)
target_include_directories(test_scientific_planner_drift PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_drift TEST_PREFIX "test_scientific_planner_drift::")

add_executable(test_scientific_planner_review test_scientific_planner_review.cpp)
target_link_libraries(test_scientific_planner_review PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_review PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_review TEST_PREFIX "test_scientific_planner_review::")

# R3 track 14: the live capability seam for the planner. Qt-free leaf test
# over sicnu_planner_live (planner + preflight mirror read path); pins the
# REAL data/agent/capabilities documents, authority deletion/replan and
# byte-stable replanning.
add_executable(test_planner_live_capability test_planner_live_capability.cpp)
target_link_libraries(test_planner_live_capability PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner_live
)
target_include_directories(test_planner_live_capability PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_planner_live_capability PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_planner_live_capability TEST_PREFIX "test_planner_live_capability::")

# R3 track 14: the handoff chain up to the WorkflowIR document boundary —
# bundle → planner inputs → plan (live capability authority) → projectPlanToIr
# → preflight (real rules/mirror) → repair planning → proposal/teaching/
# identity round-trips. Qt-free (planner leaves + ScienceContext + repair);
# the steps beyond the document boundary (readWorkflowIr → AgentPlan v2 →
# engine JSON) need the harness link and live in test_workflow_planner.
add_executable(test_planner_handoff_e2e test_planner_handoff_e2e.cpp)
target_link_libraries(test_planner_handoff_e2e PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner_live
  Sicnu::ScienceContext
  sicnu_repair_planner
)
target_include_directories(test_planner_handoff_e2e PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_planner_handoff_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_planner_handoff_e2e TEST_PREFIX "test_planner_handoff_e2e::")
# RS14-02 Scientific Preflight Engine slice B: deterministic rule engine,
# builtin rule families, provider seam and teaching/agent projections —
# Qt/GDAL-free leaf tests over sicnu_preflight; the provider test adds the
# sicnu_preflight_state_adapter (passport projection) over sicnu_scientific_state.
add_executable(test_preflight_engine test_preflight_engine.cpp)
target_link_libraries(test_preflight_engine PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_engine TEST_PREFIX "test_preflight_engine::")

add_executable(test_preflight_rules test_preflight_rules.cpp)
target_link_libraries(test_preflight_rules PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_rules TEST_PREFIX "test_preflight_rules::")

add_executable(test_preflight_render test_preflight_render.cpp)
target_link_libraries(test_preflight_render PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_render TEST_PREFIX "test_preflight_render::")

add_executable(test_preflight_provider test_preflight_provider.cpp)
target_compile_definitions(test_preflight_provider PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_preflight_provider PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight_state_adapter
  sicnu_scientific_state
)
sicnu_discover_tests(test_preflight_provider TEST_PREFIX "test_preflight_provider::")

add_executable(test_preflight_golden test_preflight_golden.cpp)
target_link_libraries(test_preflight_golden PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_golden TEST_PREFIX "test_preflight_golden::")

# Track 04 preflight live integration: the Qt-free runtime adapter oracle —
# real passports (canonical scientific_state reader), an injected capability
# authority, and the temporal collection provider driving ONE engine run.
add_executable(test_preflight_runtime_adapter test_preflight_runtime_adapter.cpp)
target_link_libraries(test_preflight_runtime_adapter PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight_state_adapter
  sicnu_scientific_state
)
sicnu_discover_tests(test_preflight_runtime_adapter TEST_PREFIX "test_preflight_runtime_adapter::")

# Track 04 preflight live integration: the preflight:check data-platform
# tool dispatched through handleDataPlatformTool with the live harness
# CapabilityKnowledge (variant/extends parity) and the workspace temporal
# catalog (series facts).
add_executable(test_preflight_check_tool test_preflight_check_tool.cpp)
target_link_libraries(test_preflight_check_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  Sicnu::data
  sicnu_processing
  sicnu_agent
  sicnu_preflight_state_adapter
)
target_include_directories(test_preflight_check_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_preflight_check_tool)
sicnu_discover_tests(test_preflight_check_tool TEST_PREFIX "test_preflight_check_tool::")
# ── AUTOMOC for embed targets whose production TUs touch a Q_OBJECT metaobject ──
# (build_wiring_drift rule 13: the moc definitions must exist in the target that
# compiles the emitting code; borrowing from a linked AUTOMOC-on target is fine,
# silence is not).
if(TARGET surface_mcp_host)
  set_target_properties(surface_mcp_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_accuracy_panel_wiring)
  set_target_properties(test_accuracy_panel_wiring PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_adversarial_m4)
  set_target_properties(test_adversarial_m4 PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_algorithm_search)
  set_target_properties(test_algorithm_search PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_async_algorithm_runner)
  set_target_properties(test_async_algorithm_runner PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_capability_surface_parity)
  set_target_properties(test_capability_surface_parity PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_command_palette)
  set_target_properties(test_command_palette PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_command_registry)
  set_target_properties(test_command_registry PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_comparison_widget)
  set_target_properties(test_comparison_widget PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_crs_selector)
  set_target_properties(test_crs_selector PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_gui_job_adapter)
  set_target_properties(test_gui_job_adapter PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_inspector_host)
  set_target_properties(test_inspector_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_interaction_tools)
  set_target_properties(test_interaction_tools PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_layer_sync_contract)
  set_target_properties(test_layer_sync_contract PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_mcp_server)
  set_target_properties(test_mcp_server PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_measure_tool)
  set_target_properties(test_measure_tool PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_pipeline_runner)
  set_target_properties(test_pipeline_runner PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_processing_history_model)
  set_target_properties(test_processing_history_model PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_progress_dialog)
  set_target_properties(test_progress_dialog PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_provenance_section)
  set_target_properties(test_provenance_section PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_raster_display_tools)
  set_target_properties(test_raster_display_tools PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_raster_layer_combo)
  set_target_properties(test_raster_layer_combo PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_selection_context)
  set_target_properties(test_selection_context PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_shortcut_hosting)
  set_target_properties(test_shortcut_hosting PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_spectral_profile_widget)
  set_target_properties(test_spectral_profile_widget PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_spectral_workbench_panel)
  set_target_properties(test_spectral_workbench_panel PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_surface_parity)
  set_target_properties(test_surface_parity PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_surface_protocol)
  set_target_properties(test_surface_protocol PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_swipe_map_tool)
  set_target_properties(test_swipe_map_tool PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_render_job_settlement_r6)
  set_target_properties(test_render_job_settlement_r6 PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_temporal_scene_model)
  set_target_properties(test_temporal_scene_model PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_ui_scale_benchmark)
  set_target_properties(test_ui_scale_benchmark PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_ui_task_center_contract)
  set_target_properties(test_ui_task_center_contract PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workbench_host)
  set_target_properties(test_workbench_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workbench_shutdown_policy)
  set_target_properties(test_workbench_shutdown_policy PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workflow_resume_provenance)
  set_target_properties(test_workflow_resume_provenance PROPERTIES AUTOMOC ON)
endif()

# ---- Track 15: model runtime & python integration hardening R4 -------------
# Boundary suites for the four src/runtime subdomains (worker/gpu/chunk/exec),
# the bounded session pool stress lane, the P1-8 manifest validation contract,
# and the python worker channel. Append-only block (shared-file convention).
sicnu_add_test(test_runtime_worker_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_worker_boundaries_r4::")
target_link_libraries(test_runtime_worker_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_gpu_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_gpu_boundaries_r4::")
target_link_libraries(test_runtime_gpu_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_exec_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_exec_boundaries_r4::")
target_link_libraries(test_runtime_exec_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_chunk_boundaries_r4 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_runtime_chunk_boundaries_r4::")
target_link_libraries(test_runtime_chunk_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_pool_stress_r4 TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE TEST_PREFIX "test_runtime_pool_stress_r4::")
target_link_libraries(test_runtime_pool_stress_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_model_manifest_r4 TIMEOUT 120 TEST_PREFIX "test_model_manifest_r4::")
target_link_libraries(test_model_manifest_r4 PRIVATE sicnu_operators)
sicnu_add_test(test_runtime_publish_orphan_r4 TIMEOUT 180 RUN_SERIAL TRUE TEST_PREFIX "test_runtime_publish_orphan_r4::")
target_link_libraries(test_runtime_publish_orphan_r4 PRIVATE sicnu_operators)
if(TARGET jsoncpp)
  target_link_libraries(test_runtime_publish_orphan_r4 PRIVATE jsoncpp)
endif()
qt_add_executable(test_runtime_python_channel_r4
  test_runtime_python_channel_r4.cpp
)
target_link_libraries(test_runtime_python_channel_r4 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  # sicnu_python_isolated references app-side symbols (ProjectContext,
  # JobEngine) that resolve through these targets — same link set every
  # other consumer of the isolated lib uses.
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_runtime_python_channel_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_runtime_python_channel_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_runtime_python_channel_r4 TEST_PREFIX "test_runtime_python_channel_r4::" TIMEOUT 180 RUN_SERIAL TRUE)
sicnu_add_test(test_runtime_oom_ladder_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_oom_ladder_r4::")
target_link_libraries(test_runtime_oom_ladder_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_provider_guard_r4 TIMEOUT 120 TEST_PREFIX "test_provider_guard_r4::")
target_link_libraries(test_provider_guard_r4 PRIVATE sicnu_operators)
# hardening/r4-teaching-lab (Track 12): teaching-chain boundary matrix.
# Light links (teaching_admin + lab_pack + Qt Core). See file header for the
# B01..B22 boundary classes and the independent canonical-bytes oracle.
sicnu_add_teaching_admin_test(test_lab_pack_boundaries_r4)

# hardening/r4-teaching-lab (Track 12): batch failure semantics (empty run,
# all-fail typing, throw isolation, duplicate discovery, corrupt/foreign
# checkpoint degradation, cancel-then-resume, atomic publish + BOM).
sicnu_add_teaching_admin_test(test_teaching_batch_r4)

# hardening/r10-ui-teaching (#1466 tail): discovery skip accounting — every
# file the discovery heuristics refuse must surface in the published
# report/CSV instead of vanishing without a trace.
sicnu_add_teaching_admin_test(test_teaching_batch_discovery_r10)

# hardening/r4-teaching-lab (Track 12): authoring-family failure paths +
# fixture/pack asset consistency through the SAME inventory entry.
sicnu_add_teaching_admin_test(test_teaching_authoring_failures_r4)

# #1387 digest-authority convergence — the cross-path parity lock: the ONE
# canonical serializer reached through the Qt authority (A), the
# teaching-admin fork (B, now a delegate), the jsoncpp-family adapter (C)
# and the plan-optimizer lineage digest (D, now a delegate) must hash one
# fixed document to one golden hex. Links sicnu_data directly (the
# authority) on top of the teaching-admin profile, plus jsoncpp for the
# C-side tree. The D path compiles plan_optimizer.cpp + workflow_ir_v2.cpp
# directly (the D17 pattern) so the lock exercises the real lineage code
# without linking the sicnu_workflow shared library.
add_executable(test_canonical_digest_parity test_canonical_digest_parity.cpp
)
target_link_libraries(test_canonical_digest_parity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  sicnu_data
  Qt6::Core
)
target_include_directories(test_canonical_digest_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_link_jsoncpp(test_canonical_digest_parity)
set_target_properties(test_canonical_digest_parity PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_canonical_digest_parity TEST_PREFIX "test_canonical_digest_parity::")

target_link_libraries(test_canonical_digest_parity PRIVATE
  test_fixture_workflow_narrow
)

# hardening/r4-teaching-lab (Track 12): transcript parity residuals +
# session-family failure paths (restore byte-stability, order invariance,
# partial-failure integrity, concurrency == sequential replay).
sicnu_add_teaching_test(test_teaching_parity_r4)

# hardening/r4-teaching-lab (Track 12) WP-E: cockpit authority under
# registry drift — compiles the app-side launcher TU (the
# test_teaching_cockpit_smoke pattern); heavy deps arrive via sicnu_agent.
add_executable(test_teaching_cockpit_authority_r4
  test_teaching_cockpit_authority_r4.cpp
)
target_link_libraries(test_teaching_cockpit_authority_r4 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Sicnu::teaching_admin
  sicnu_agent
  # sicnu_agent.so does not carry its agent_loop dependency on this base
  # (#1335 P0-3); the harness seams reference its types — link directly.
  # Redundant (harmless) once #1335 lands.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
target_include_directories(test_teaching_cockpit_authority_r4 PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(test_teaching_cockpit_authority_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_cockpit_authority_r4)

target_link_libraries(test_teaching_cockpit_authority_r4 PRIVATE
  test_fixture_teaching
)

# hardening/r4-teaching-lab (Track 12) WP-D: teacher-credential fail-closed
# CONSISTENCY across the three harness seams (lab_ask / autonomy_status /
# lab_reference) — Catch2 + sicnu_agent + jsoncpp, the pattern of the
# token-credential suites.
add_executable(test_teaching_credential_paths_r4 test_teaching_credential_paths_r4.cpp)
target_link_libraries(test_teaching_credential_paths_r4 PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent
  # Same agent_loop gap as above (#1335 P0-3) — see the comment there.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Qt6::Core
)
sicnu_link_jsoncpp(test_teaching_credential_paths_r4)
target_include_directories(test_teaching_credential_paths_r4 PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(test_teaching_credential_paths_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_credential_paths_r4)
# ---------------------------------------------------------------------------
# Track 10 band-aid removed (R5 core/platform): the workflow-durability R4
# whole-archive band-aid that lived here forced sicnu_agent_loop into 22
# workflow lane targets because libsicnu_agent.so did not link its
# VerificationReport seam. #1335 landed that library-level fix, so the
# executables resolve it transitively again and the band-aid is reverted per
# its own REVERT note.
# ---------------------------------------------------------------------------

###############################################################################
# Track R4 (plugin lifecycle & exprs registry rollback)
add_library(broken_plugin MODULE fixtures/broken_plugin/broken_plugin.cpp)
target_include_directories(broken_plugin PRIVATE
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(broken_plugin PRIVATE sicnu_operators sicnu_operators_core jsoncpp)
set_target_properties(broken_plugin PROPERTIES
  LIBRARY_OUTPUT_NAME broken_plugin
  PREFIX "lib"
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugin_fixtures/broken_plugin
)

sicnu_add_sdk_test(test_plugin_lifecycle_halffail_r4)
target_link_libraries(test_plugin_lifecycle_halffail_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_lifecycle_halffail_r4 PRIVATE
  SICNU_TEST_BROKEN_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/broken_plugin"
)
# #1186 rule: target-scoped builds must build runtime-loaded fixtures first.
add_dependencies(test_plugin_lifecycle_halffail_r4 broken_plugin)

sicnu_add_sdk_test(test_plugin_lifecycle_unload_order_r4)
target_link_libraries(test_plugin_lifecycle_unload_order_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_lifecycle_unload_order_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_lifecycle_unload_order_r4 hello_plugin)

sicnu_add_sdk_test(test_plugin_host_boundary_r4)
target_link_libraries(test_plugin_host_boundary_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_host_boundary_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_host_boundary_r4 hello_plugin)

sicnu_add_sdk_test(test_plugin_channel_parity_r4)
target_link_libraries(test_plugin_channel_parity_r4 PRIVATE
  sicnu_plugins_hostprocess sicnu_operators_core)
target_compile_definitions(test_plugin_channel_parity_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
  SICNU_TEST_PARITY_WORKER="$<TARGET_FILE:exprs_plugin_host_worker>"
)
add_dependencies(test_plugin_channel_parity_r4 hello_plugin exprs_plugin_host_worker)

sicnu_add_sdk_test(test_plugin_pollution_gate_r4)
target_link_libraries(test_plugin_pollution_gate_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_pollution_gate_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_pollution_gate_r4 hello_plugin)
# === ui-backend-state-parity-r4 (Track 3 R4): parity oracle suites ==========
# Each suite drives the real shell library (#1312 full-shell precedent — no
# embedded TU copies) against landing-policy / mirror contracts. The pairs,
# drift registry and race classes live in
# .planning/ui-backend-state-parity-r4/PARITY_MAP.md.
add_executable(test_parity_async_late_arrival_r4
  test_parity_async_late_arrival_r4.cpp
)
target_link_libraries(test_parity_async_late_arrival_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  # qgis usage requirements must come from a direct link: the shell library's
  # PRIVATE deps propagate symbols only (same reasoning as the full-shell suite).
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_async_late_arrival_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_async_late_arrival_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_async_late_arrival_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_async_late_arrival_r4 TEST_PREFIX test_parity_async_late_arrival_r4:: TIMEOUT 300 LABELS SLOW)

add_executable(test_parity_selection_authority_r4
  test_parity_selection_authority_r4.cpp
)

target_link_libraries(test_parity_selection_authority_r4 PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_parity_selection_authority_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
set_target_properties(test_parity_selection_authority_r4 PROPERTIES AUTOMOC ON)
target_include_directories(test_parity_selection_authority_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_selection_authority_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_selection_authority_r4 TEST_PREFIX test_parity_selection_authority_r4:: TIMEOUT 300 LABELS SLOW)

add_executable(test_parity_state_mirror_r4
  test_parity_state_mirror_r4.cpp
)
target_link_libraries(test_parity_state_mirror_r4 PRIVATE
  Catch2::Catch2WithMain
  test_fixture_dialog
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
  # guided_workflow_widget.cpp (embedded) uses spatial_tool.h, whose body
  # lives in sicnu_agent (build wiring drift: companion bodies).
  sicnu_agent
)
target_include_directories(test_parity_state_mirror_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_state_mirror_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_state_mirror_r4)
set_target_properties(test_parity_state_mirror_r4 PROPERTIES AUTOMOC ON)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_state_mirror_r4 TEST_PREFIX test_parity_state_mirror_r4:: TIMEOUT 300 LABELS SLOW)

target_link_libraries(test_parity_state_mirror_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_parity_restore_failsafe_r4
  test_parity_restore_failsafe_r4.cpp
)
target_link_libraries(test_parity_restore_failsafe_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_restore_failsafe_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_restore_failsafe_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_restore_failsafe_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_restore_failsafe_r4 TEST_PREFIX test_parity_restore_failsafe_r4:: TIMEOUT 300 LABELS SLOW)

add_executable(test_parity_stress_r4
  test_parity_stress_r4.cpp
)
target_link_libraries(test_parity_stress_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_stress_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_stress_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_stress_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_stress_r4 TEST_PREFIX test_parity_stress_r4:: TIMEOUT 300 LABELS SLOW)

# Living-documentation gate: PARITY_MAP.md rows must resolve to real oracle
# tags in the parity suites (WP-G). No Qt needed.
add_executable(test_parity_map_gate_r4
  test_parity_map_gate_r4.cpp
)
target_link_libraries(test_parity_map_gate_r4 PRIVATE
  Catch2::Catch2WithMain
)
target_compile_definitions(test_parity_map_gate_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_parity_map_gate_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_parity_map_gate_r4 TEST_PREFIX test_parity_map_gate_r4::)

# ---------------------------------------------------------------------------
# track-16 verify-chain closure (hardening/r4-verify-chain) — new test targets
# Append-only; each block is independent so sibling-track rebase conflicts
# stay line-local.
# ---------------------------------------------------------------------------

# WP-B: dual-locale byte-stability matrix over every chain digest production
# point (verify / grader / preflight / science_context / suitability).
add_executable(test_verify_chain_locale_matrix test_verify_chain_locale_matrix.cpp)
target_link_libraries(test_verify_chain_locale_matrix PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
  sicnu_grader
  sicnu_preflight
  sicnu_faultlab
  Sicnu::ScienceContext
  sicnu_recipes
  Sicnu::ScientificState
  sicnu_suitability
  Qt6::Core
)
sicnu_link_jsoncpp(test_verify_chain_locale_matrix)
target_include_directories(test_verify_chain_locale_matrix PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_verify_chain_locale_matrix TEST_PREFIX "test_verify_chain_locale_matrix::")

# WP-D: preflight <-> science_context invalidation linkage matrix (shared
# authority, fail-closed transitions, no stale facts).
add_executable(test_preflight_authority_invalidation test_preflight_authority_invalidation.cpp)
target_link_libraries(test_preflight_authority_invalidation PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
  sicnu_preflight_state_adapter
  sicnu_scientific_state
  Sicnu::ScienceContext
  sicnu_recipes
)
sicnu_link_jsoncpp(test_preflight_authority_invalidation)
target_include_directories(test_preflight_authority_invalidation PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_preflight_authority_invalidation TEST_PREFIX "test_preflight_authority_invalidation::")
# ── Track 2 (R4 Deep, cluster A): teardown lifecycle fixtures (WP-C) ──────
# Every binary here registers the shared ordered-teardown listener
# (tests/support/qt_lifecycle.h) and must survive glibc exit() with no
# std::_Exit defense. TEST_CASE names carry "teardown" for the ctest gate.

add_executable(test_canvas_teardown_r4 test_canvas_teardown_r4.cpp)
target_link_libraries(test_canvas_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_canvas_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
set_target_properties(test_canvas_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_canvas_teardown_r4)

add_executable(test_dual_viewport_teardown_r4 test_dual_viewport_teardown_r4.cpp
   )
target_link_libraries(test_dual_viewport_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_dual_viewport_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_dual_viewport_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_dual_viewport_teardown_r4)

target_link_libraries(test_dual_viewport_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_timeline_scrubber_teardown_r4 test_timeline_scrubber_teardown_r4.cpp
   )
target_link_libraries(test_timeline_scrubber_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_timeline_scrubber_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_timeline_scrubber_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_timeline_scrubber_teardown_r4)

target_link_libraries(test_timeline_scrubber_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_roi_statistics_teardown_r4 test_roi_statistics_teardown_r4.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/algorithms/math_utils.cpp)
target_link_libraries(test_roi_statistics_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_roi_statistics_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_roi_statistics_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_roi_statistics_teardown_r4)

target_link_libraries(test_roi_statistics_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_maptool_teardown_r4 test_maptool_teardown_r4.cpp)
target_link_libraries(test_maptool_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_maptool_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_maptool_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_maptool_teardown_r4)

add_executable(test_exit_path_contracts_r4 test_exit_path_contracts_r4.cpp)
target_link_libraries(test_exit_path_contracts_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Test
  sicnu_task_center sicnu_jobs
  qgis_core
)
target_include_directories(test_exit_path_contracts_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
target_compile_definitions(test_exit_path_contracts_r4 PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_exit_path_contracts_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_exit_path_contracts_r4)

add_executable(test_teardown_retirement_gate_r4 test_teardown_retirement_gate_r4.cpp)
target_link_libraries(test_teardown_retirement_gate_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Test
  qgis_core
)
target_include_directories(test_teardown_retirement_gate_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
target_compile_definitions(test_teardown_retirement_gate_r4 PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_teardown_retirement_gate_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_teardown_retirement_gate_r4)
# ---------------------------------------------------------------------------
# Track 7 R4 (rs-operator-oracles): NoData/mask semantics, tolerance chains,
# determinism digests, preflight refusals, known-answer gap-filling.
# ---------------------------------------------------------------------------
# R4 operator-oracle suites run on the LIGHT lane (Catch2 + Qt6::Core +
# sicnu_operators -> sicnu_processing): they exercise the registry/run seam
# directly and need no qgis_gui chain.
foreach(_r4_test
    test_operator_nodata_semantics
    test_operator_chain_tolerance
    test_operator_determinism_digest
    test_operator_preflight_refusals
    test_known_answer_corpus_r4)
  add_executable(${_r4_test} ${_r4_test}.cpp)
  target_link_libraries(${_r4_test} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_operators
    sicnu_processing
  )
  target_include_directories(${_r4_test} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${_r4_test} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
endforeach()
# TEST_PREFIX r4:: lets track gates select the R4 operator-oracle cases
# with `ctest -R "^r4::"` (D15 selection convention).
sicnu_discover_tests(test_operator_nodata_semantics TEST_PREFIX r4:: TIMEOUT 300 LABELS SLOW)
sicnu_discover_tests(test_operator_chain_tolerance TEST_PREFIX r4:: TIMEOUT 300 LABELS SLOW)
sicnu_discover_tests(test_operator_determinism_digest TEST_PREFIX r4:: TIMEOUT 600 LABELS SLOW)
sicnu_discover_tests(test_operator_preflight_refusals TEST_PREFIX r4:: TIMEOUT 300 LABELS SLOW)
sicnu_discover_tests(test_known_answer_corpus_r4 TEST_PREFIX r4:: TIMEOUT 300 LABELS SLOW)

# ---------------------------------------------------------------------------
# Track 02 R5 (rs-gdal-fused-correctness): NoData/lifecycle contract oracles
# for the R5 audit fixes (enhancement windows, warp void contract,
# register/similarity/OBIA per-band sentinels, SAR void declarations).
# Light lane like the r4 suites: registry/run seam, no qgis_gui chain.
# ---------------------------------------------------------------------------
add_executable(test_r5_nodata_contracts test_r5_nodata_contracts.cpp)
target_link_libraries(test_r5_nodata_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  sicnu_processing
  Sicnu::Geospatial
)
target_include_directories(test_r5_nodata_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r5_nodata_contracts PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# TEST_PREFIX r5:: lets track gates select these with `ctest -R "^r5::"`.
sicnu_discover_tests(test_r5_nodata_contracts TEST_PREFIX r5:: TIMEOUT 300 LABELS SLOW)

# Track 17 R4 (WP-D): commands.json schema / entry-floor / EOL gate. Light —
# Catch2 + Qt6::Core only (QJsonDocument); the registry bidirectional diff
# stays in test_help_coverage, the corpus shape gate in test_help_integrity_12.
add_executable(test_help_commands_schema test_help_commands_schema.cpp)
target_link_libraries(test_help_commands_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_help_commands_schema PRIVATE
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_help_commands_schema PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_help_commands_schema PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
# Static registration: 3 fast cases, no need for per-case discovery.
add_test(NAME test_help_commands_schema
  COMMAND test_help_commands_schema
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# Track 17 R4 (WP-F): extraction/no-regression gate. Runs the single-source
# string audit scanner over the frozen Phase 0 file list and asserts the
# frozen baseline (tests/fixtures/i18n_string_baseline.json — the time anchor;
# do not recompute at close): hard classes at 0 steady state, non-UI Chinese
# ceiling, tr()-extraction floor. Selftest-gated scanner (constructive pos/neg).
if(Python_EXECUTABLE)
  add_test(NAME test_i18n_string_audit
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/scripts/audit_i18n_strings.py"
            "--files" "${CMAKE_SOURCE_DIR}/tests/fixtures/i18n_audit_files.txt"
            "--gate" "${CMAKE_SOURCE_DIR}/tests/fixtures/i18n_string_baseline.json"
            "--selftest")
  # X-UI-02 follow-up: no SLOW label — the scan finishes in well under a
  # minute, and the SLOW label is exactly what kept the gate out of CI
  # (ctest -LE SLOW) while caps and hard classes silently rotted. A gate
  # that never runs protects nothing.
  # TIMEOUT stays < 300 so test_buildci_swarm_w6b_55 (minute-scale direct
  # add_test gates need LABELS SLOW) leaves this fast gate in the FAST tier.
  set_tests_properties(test_i18n_string_audit PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  )
endif()

# Track 17 R4 (WP-F guard): the WP-B zh_CN backfill entries live under moc
# short-name contexts, which today's lupdate attributes to namespace-qualified
# names — a sicnu_i18n_update run would -no-obsolete them away silently.
# Pin a representative (context, source, translation) sample. Light target.
add_executable(test_i18n_migrated_translations test_i18n_migrated_translations.cpp)
target_link_libraries(test_i18n_migrated_translations PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_compile_definitions(test_i18n_migrated_translations PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_i18n_migrated_translations PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_i18n_migrated_translations
  COMMAND test_i18n_migrated_translations
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# R5 track 07 (hardening/r5-model-runtime-workers) — REAL worker/pool restart
# recovery oracles for the python worker channel, publish-fence path identity,
# and the provider wire error contract. Append-only block; TEST_PREFIX keeps
# every case selectable by `ctest -R`.
# ---------------------------------------------------------------------------
# POSIX-only: the fake-worker fixture and the recovery oracles drive process
# control directly (unistd.h, pid_t, kill(..., SIGKILL)) — gate them out of
# the Windows lane instead of porting the crash physics.
if(NOT WIN32)
add_executable(sicnu_fake_python_worker
  fixtures/fake_python_worker.cpp
)
target_link_libraries(sicnu_fake_python_worker PRIVATE
  Qt6::Core
  Qt6::Network
)
set_target_properties(sicnu_fake_python_worker PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

qt_add_executable(test_runtime_pool_recovery_r5
  test_runtime_pool_recovery_r5.cpp
)
target_link_libraries(test_runtime_pool_recovery_r5 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  # sicnu_python_isolated references app-side symbols (ProjectContext,
  # JobEngine) that resolve through these targets — same link set every
  # other consumer of the isolated lib uses.
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_runtime_pool_recovery_r5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_runtime_pool_recovery_r5 PRIVATE
  FAKE_WORKER_BIN="${CMAKE_BINARY_DIR}/sicnu_fake_python_worker"
)
add_dependencies(test_runtime_pool_recovery_r5 sicnu_fake_python_worker)
set_target_properties(test_runtime_pool_recovery_r5 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_runtime_pool_recovery_r5 TEST_PREFIX "test_runtime_pool_recovery_r5::" TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
endif()

# R5 track 07: publish-fence path identity + detection-guard occupancy.
sicnu_add_test(test_model_publish_fence_r5 TIMEOUT 180 RUN_SERIAL TRUE TEST_PREFIX "test_model_publish_fence_r5::")
target_link_libraries(test_model_publish_fence_r5 PRIVATE sicnu_operators)
if(TARGET jsoncpp)
  target_link_libraries(test_model_publish_fence_r5 PRIVATE jsoncpp)
endif()

# R6 model-manifest generator parity gate: the committed manifests under
# models/*/model.json must stay byte-identical to scripts/gen_model_library.py
# output (the SPEC is the stale side historically — disk-newer manifests were
# lost to a regenerate once already). Skipped where no interpreter exists.
# Interpreter policy (TEST_INFRA.md #730): use the build-pinned Python_EXECUTABLE,
# NOT a FindPython3 rediscovery. CTestCustom.cmake pins PYTHONHOME/PYTHONPATH to
# the interpreter sicnu_configure_test_harness_env discovered; running a
# different FindPython3 interpreter under that pin fails with
# "AssertionError: SRE module mismatch" (hostedtoolcache python vs system).
if(Python_EXECUTABLE)
  add_test(NAME test_model_library_generator_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_model_library.py --check)
  sicnu_set_test_env(test_model_library_generator_parity)
  # R13-I WP-04 / #1494: orphan-test census gate — every tests/test_*.cpp must
  # be registered in CMake. Static text scan (no build tree needed, so it runs
  # everywhere ctest runs); foreach-computed families resolve through
  # template_registrations() in the script, expanded from live CMake text.
  add_test(NAME test_registration_census
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_test_registration.py
            --tests-dir ${CMAKE_SOURCE_DIR}/tests)
  set_tests_properties(test_registration_census PROPERTIES TIMEOUT 60)
  # #2321 X-UI-01/X-UI-02: icon resource consistency + theme/scaling bypass
  # drift gates. Static text scans — no build tree needed, seconds to run.
  add_test(NAME test_xui01_icons_consistency
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/X-UI-01/check_icons_consistency.py)
  set_tests_properties(test_xui01_icons_consistency PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_xui01_icons_consistency)
  add_test(NAME test_xui02_theme_scaling_bypass
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/X-UI-02/check_theme_scaling_bypass.py)
  set_tests_properties(test_xui02_theme_scaling_bypass PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_xui02_theme_scaling_bypass)
  # #1751: sleep-then-assert ratchet gate — ceiling only goes down, never up.
  # Static text scan (no build tree needed, seconds to run).
  add_test(NAME test_sleep_assert_ratchet
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/test_hygiene/scan_sleep_assert.py
            --root ${CMAKE_SOURCE_DIR}/tests
            --max-sleep-assert 59)
  set_tests_properties(test_sleep_assert_ratchet PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_sleep_assert_ratchet)
  sicnu_set_test_env(test_registration_census)
endif()
# ===========================================================================
# Unified Scientific Verifier (RS14-10, ADR 0172)
#
# These lanes link sicnu_verification rather than recompiling the module's
# sources per test. The library is Qt-free and QGIS-free, so unlike most lanes
# in this file these need neither Qt6::Core nor qgis_core -- which is the point
# of the module and worth keeping true by construction.
#
# The suite is split by concern so a failure names a layer:
#   core         the lattice, the closed code table, canonical bytes, digests
#   checks       the seven check families, one TEST_CASE group each
#   provenance   provenance / reproducibility / cross-output, two-level roll-up
#   packs        pack composition: conflicts, overrides, empty compositions
#   render       the teaching and agent renderers
#   drift        the mirrored kFactKeys vocabulary still matches the harness
#   adversarial  the fail-open battery: a Pass must be impossible without evidence
# ===========================================================================

# Explicit target names (not lane suffixes): the build-wiring drift gate
# matches test file stems textually against this file, and a name produced
# only by string interpolation inside the loop is invisible to it — the six
# interpolated lanes were reported "not registered" while being registered.
set( SICNU_VERIFIER_LANE_TARGETS
    test_verifier_core_14
    test_verifier_checks_14
    test_verifier_provenance_14
    test_verifier_packs_14
    test_verifier_render_14
    test_verifier_drift_14
    test_verifier_adversarial_14
)

foreach( LANE_TARGET ${SICNU_VERIFIER_LANE_TARGETS} )
    add_executable( ${LANE_TARGET} ${LANE_TARGET}.cpp )
    target_link_libraries( ${LANE_TARGET} PRIVATE
        Catch2::Catch2WithMain
        sicnu_verification
    )
    target_include_directories( ${LANE_TARGET} PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
        ${CMAKE_SOURCE_DIR}/tests
    )
    # TEST_PREFIX is the repo's D15 convention (see sicnu_discover_tests above):
    # without it, track gating cannot select these cases by binary name --
    # `ctest -R "test_verifier_core_14::"` matches nothing and a gate that
    # selects nothing reports success. Every other lane in this file passes it.
    sicnu_discover_tests( ${LANE_TARGET} TEST_PREFIX "${LANE_TARGET}::" )
endforeach()

# R16-A-T01: #1488/#1447 follow-up hardening lane (canonical budgets, jsoncpp
# untyped-access escapes, digest determinism, locale independence). Source file
# name follows the r16-a convention, so it is registered explicitly beside the
# lane loop rather than by extending SICNU_VERIFIER_LANES (whose entries derive
# the file name from the lane name).
add_executable( test_verifier_r16a_14 test_r16_a_verifier.cpp )
target_link_libraries( test_verifier_r16a_14 PRIVATE
    Catch2::Catch2WithMain
    sicnu_verification
)
target_include_directories( test_verifier_r16a_14 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
    ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests( test_verifier_r16a_14 TEST_PREFIX "test_verifier_r16a_14::" )

# The drift guard reads src/agent/harness/workflow_ir.cpp at run time and
# compares its kFactKeys table against the mirror in the verifier, so it needs
# to know where the source tree is. CMAKE_SOURCE_DIR is baked in as a define
# because the guard must read the REAL file: the whole point is to notice that
# another file changed, which a fixture could never do.
target_compile_definitions( test_verifier_drift_14 PRIVATE
    "CMAKE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
)

# R14-D (Qt/QGIS workbench hardening): vector-editing honesty + durable writes.
# Recipes mirror test_workbench_full_shell_lifecycle (direct qgis link so the
# shell library's PRIVATE usage requirements reach these TUs; whole-archive
# sicnu_agent_loop per the pending #1335 central fix).
add_executable(test_r14_D_vector_edit_honesty
  test_r14_D_vector_edit_honesty.cpp
)
target_link_libraries(test_r14_D_vector_edit_honesty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r14_D_vector_edit_honesty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r14_D_vector_edit_honesty)
set_target_properties(test_r14_D_vector_edit_honesty PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r14_D_vector_edit_honesty TEST_PREFIX "test_r14_D_vector_edit_honesty::")

add_executable(test_r14_D_durable_writes test_r14_D_durable_writes.cpp)
target_link_libraries(test_r14_D_durable_writes PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r14_D_durable_writes PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/workflow
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r14_D_durable_writes)
set_target_properties(test_r14_D_durable_writes PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r14_D_durable_writes TEST_PREFIX "test_r14_D_durable_writes::")

# ---------------------------------------------------------------------------
# R16-E T09 (hardening/r16-e-t09-help-i18n) — Help knowledge hints + i18n
# consistency lane. Append-only block; every target is light: Catch2 +
# Qt6::Core + Sicnu::help (same link set as test_i18n) so the gates run
# without the GUI shell or the operator runtime.
# ---------------------------------------------------------------------------
# WP1: data/help cross-file audit (unique ids, resolvable references in the
# composed universe, title/summary floor, diagnostics code<->catalog/bridge
# mapping, doc refs).
add_executable(test_r16_E_help_data_integrity test_r16_E_help_data_integrity.cpp)
target_link_libraries(test_r16_E_help_data_integrity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_compile_definitions(test_r16_E_help_data_integrity PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r16_E_help_data_integrity PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_data_integrity
  COMMAND test_r16_E_help_data_integrity
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_data_integrity PROPERTIES TIMEOUT 300 LABELS SLOW)

# WP3: parsing robustness oracles (deep nesting, BOMs, invalid UTF-8, huge
# fields, hostile regex input). The deep-nesting terminology case is RED on
# master (uncaught Json::LogicError) — fixed in this track.
add_executable(test_r16_E_help_parsing_robustness test_r16_E_help_parsing_robustness.cpp)
target_link_libraries(test_r16_E_help_parsing_robustness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_compile_definitions(test_r16_E_help_parsing_robustness PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r16_E_help_parsing_robustness PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_parsing_robustness
  COMMAND test_r16_E_help_parsing_robustness
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_parsing_robustness PROPERTIES TIMEOUT 300 LABELS SLOW)

# WP4: search index performance + scoring determinism oracle (fixed synthetic
# corpus, CJK+EN mixed; generous ceilings, exact measurements printed to
# stderr and recorded in .planning/r16-e-t09/PERFORMANCE.md).
add_executable(test_r16_E_help_search_perf test_r16_E_help_search_perf.cpp)
target_link_libraries(test_r16_E_help_search_perf PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
# Review R1 P0-1: ASan+UBSan (CI tier2, ENABLE_SANITIZERS=ON) slows the
# wall-clock loops ~3.5x (measured 40445 ms vs 11580 ms) — scale the budgets
# the same way instead of letting the tier fail deterministically. The
# determinism and correctness assertions are unscaled on every lane.
if(ENABLE_SANITIZERS)
  target_compile_definitions(test_r16_E_help_search_perf PRIVATE
    SICNU_PERF_QUERY_BUDGET_MS=52000
    SICNU_PERF_TOKENIZE_BUDGET_MS=35000
  )
endif()
set_target_properties(test_r16_E_help_search_perf PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_search_perf
  COMMAND test_r16_E_help_search_perf
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_search_perf PROPERTIES TIMEOUT 600 LABELS SLOW)

# WP5: #1465 terminology dedup regression pins.
add_executable(test_r16_E_help_terminology_regression
  test_r16_E_help_terminology_regression.cpp)
target_link_libraries(test_r16_E_help_terminology_regression PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
set_target_properties(test_r16_E_help_terminology_regression PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_terminology_regression
  COMMAND test_r16_E_help_terminology_regression
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_terminology_regression PROPERTIES TIMEOUT 120)

# WP2: #1489 residual — .ts freshness gate. Re-runs the exact lupdate
# invocation from the sicnu_i18n_update target into a temp file and fails on
# new untranslated messages / unfinished entries beyond the baseline (0).
if(Python_EXECUTABLE)
  add_test(NAME test_r16_E_i18n_translation_freshness
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/scripts/check_translation_freshness.py"
            "--repo-root" "${CMAKE_SOURCE_DIR}")
  set_tests_properties(test_r16_E_i18n_translation_freshness PROPERTIES
    TIMEOUT 900
    LABELS SLOW
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
# ── r16-c-t05: student lab session & learning-state hardening (append-only) ─
# New suites for this track register ONLY here (repo issue #1494: orphan
# unregistered tests). Patterns copied from test_lab_runtime (line ~11007)
# and sicnu_add_teaching_test (line ~14273).
add_executable(test_lab_session_store_r16_c_t05 test_lab_session_store_r16_c_t05.cpp)
target_link_libraries(test_lab_session_store_r16_c_t05 PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
target_include_directories(test_lab_session_store_r16_c_t05 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_lab_session_store_r16_c_t05 TEST_PREFIX "test_lab_session_store_r16_c_t05::")
set_target_properties(test_lab_session_store_r16_c_t05 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)


add_executable(test_teaching_restore_r16_c_t05 test_teaching_restore_r16_c_t05.cpp)
target_link_libraries(test_teaching_restore_r16_c_t05 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
)
target_include_directories(test_teaching_restore_r16_c_t05 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_teaching_restore_r16_c_t05 TEST_PREFIX "test_teaching_restore_r16_c_t05::")
set_target_properties(test_teaching_restore_r16_c_t05 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# ── R16-C/T06: teacher batch assessment & classroom management hardening ──
# Append-only registration block for this hardening track's new suites; one
# line per work package, added in RED→GREEN order (docs: .planning/r16-c-t06).
sicnu_add_teaching_admin_test(test_teaching_admin_checkpoint_stamp_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_grader_cli_budget_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_rubric_weights_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_student_id_authority_r16_c_t06)

# ── R18-E: teaching/verification state truth & evidence feedback loop ──
# Append-only registration block for the R18-E track's suites (docs:
# .planning/r18-e-teaching). Added in RED→GREEN order per work package.
function(sicnu_add_r18_e_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching
    sicnu_lab_runtime
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()
sicnu_add_r18_e_test(test_r18_e_teaching_state)

add_executable(test_r18_e_verifier_rules test_r18_e_verifier_rules.cpp)
target_link_libraries(test_r18_e_verifier_rules PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r18_e_verifier_rules PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_verifier_rules PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_verifier_rules TEST_PREFIX "test_r18_e_verifier_rules::")

sicnu_add_r18_e_test(test_r18_e_recovery)

sicnu_add_experiment_studio_test(test_r18_e_studio_session)

# R18-E E03: CLI batch discovery parity + rubric/grader authority parity.
add_executable(test_r18_e_batch_cli test_r18_e_batch_cli.cpp)
target_link_libraries(test_r18_e_batch_cli PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  sicnu_lab_batch
)
target_include_directories(test_r18_e_batch_cli PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_batch_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_batch_cli TEST_PREFIX "test_r18_e_batch_cli::")

sicnu_add_teaching_admin_test(test_r18_e_rubric_parity)

# R18-E E04/E06: grader AtMost window, faultlab baseline/verifier/identity.
add_executable(test_r18_e_grader_faultlab test_r18_e_grader_faultlab.cpp)
target_link_libraries(test_r18_e_grader_faultlab PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
  sicnu_faultlab
)
target_include_directories(test_r18_e_grader_faultlab PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_grader_faultlab PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_grader_faultlab TEST_PREFIX "test_r18_e_grader_faultlab::")

# R18-E E07: help severity fail-closed + presenter JSON/astral contracts.
# Same helper/link shape as the r16-E help lane (Qt6::Core + Sicnu::help,
# AUTOMOC ON, embedded help content) — the presenter and content store are
# exercised exactly the way production loads them.
add_executable(test_r18_e_help_contracts test_r18_e_help_contracts.cpp
  ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
)
target_link_libraries(test_r18_e_help_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_include_directories(test_r18_e_help_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_help_contracts PROPERTIES
  AUTOMOC ON
)
sicnu_discover_tests(test_r18_e_help_contracts TEST_PREFIX "test_r18_e_help_contracts::")

# R18-E E05: sensitivity projection association + replicate-evidence flag.
sicnu_add_experiment_studio_test(test_r18_e_studio_projections)

# R18-E E03: checkpoint TOCTOU degradation + adopted-row visibility.
sicnu_add_teaching_admin_test(test_r18_e_batch_checkpoint)

# R18-E E01: teaching-side completion authority (D1 teaching half).
sicnu_add_r18_e_test(test_r18_e_completion_ledger)

# R18-E E10: the closed feedback loop (artifact → verdict → restart → ledger
# → re-submission downgrade → re-validation) on the light closure.
sicnu_add_r18_e_test(test_r18_e_golden_loop)
# ── R19-02: Pi/MCP harness, workflow and plugin contract closure ──
# Append-only registration block for this track's new suites (docs:
# .planning/r19-02). One line per work package, added in RED→GREEN order.
add_executable(test_r19_02_workflow_cancel_order test_r19_02_workflow_cancel_order.cpp)
target_link_libraries(test_r19_02_workflow_cancel_order PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    Sicnu::data
    Qt6::Core
    qgis_core
    GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r19_02_workflow_cancel_order PRIVATE jsoncpp)
endif()
target_include_directories(test_r19_02_workflow_cancel_order PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_r19_02_workflow_cancel_order)

# --- R20-05 (zcode-r20-05) restored merge-loss tests (merge c8f5e0805422) ---
# Append-only registration; see tests/test_r15_E_teaching_stats_honesty.cpp
# and tests/test_r15_E_batch_refusal_accounting.cpp headers for provenance.
sicnu_add_teaching_test(test_r15_E_teaching_stats_honesty)
sicnu_add_teaching_admin_test(test_r15_E_batch_refusal_accounting)
# --- end R20-05 restored registrations ---

# --- R21-E (zcode-r21-E): verifier evidence + faultlab verifier wiring ---
# W1 (#1601): the ADR 0172 authority reaches the production grade report.
sicnu_add_test(test_r21_e_verifier_evidence TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_r21_e_verifier_evidence)
target_link_libraries(test_r21_e_verifier_evidence PRIVATE sicnu_agent)

# W2 (#1613): the schema-documented expected.verifier becomes a loadable,
# enforced contract (loader acceptance + typed refusals; runner folding tests
# join with the W2 runner change).
add_executable(test_r21_e_faultlab_verifier test_r21_e_faultlab_verifier.cpp)
target_link_libraries(test_r21_e_faultlab_verifier PRIVATE
  Catch2::Catch2WithMain
  sicnu_faultlab
  Qt6::Core # QTemporaryDir blocker fixture for the aborted-run case
)
sicnu_discover_tests(test_r21_e_faultlab_verifier)
# --- end R21-E registrations ---

# R21-E W5 (O-E2): course-scale batch invariants with time/RSS evidence.
sicnu_add_test(test_r21_e_batch_stress TIMEOUT 600 LABELS SLOW)
sicnu_link_jsoncpp(test_r21_e_batch_stress)
target_link_libraries(test_r21_e_batch_stress PRIVATE sicnu_lab_batch)

# R21-E W2 (#1613): the PRODUCTION verifier hook end-to-end through the
# studio composition layer (rules really run over the faulted artifact).
sicnu_add_test(test_r21_e_studio_verifier_hook TIMEOUT 300 LABELS SLOW)
sicnu_link_jsoncpp(test_r21_e_studio_verifier_hook)
target_link_libraries(test_r21_e_studio_verifier_hook PRIVATE Sicnu::experiment_studio_live)

# --- R21-B track (append-only block) -----------------------------------------
sicnu_add_test(test_r21_b_end_to_end TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r21_b_end_to_end PRIVATE
    Sicnu::experiment Sicnu::dataset Sicnu::data SQLite::SQLite3)

# --- R22-05 (r22-workbench) async runner lifecycle contract (#1695 item 1) ---
# Append-only registration. The runner implementations are compiled directly
# into the test (deprecated legacy types not built into any library), mirroring
# test_async_algorithm_runner / test_ui_task_center_contract.
add_executable(test_r22_workbench_async_runner
  test_r22_workbench_async_runner.cpp
)
target_link_libraries(test_r22_workbench_async_runner PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  sicnu_jobs
  sicnu_task_center
)
target_include_directories(test_r22_workbench_async_runner PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r22_workbench_async_runner PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r22_workbench_async_runner)
target_link_libraries(test_r22_workbench_async_runner PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r22_workbench_async_runner PRIVATE
  test_fixture_dialog_forms
)
# --- end R22-05 registration ---

# --- R22-05 (r22-workbench) W2/W3/W4/W5 + source contracts -------------------
# Append-only registrations. W3/W4 drive ActiveViewHost + LayerTreeMenuProvider
# against a real QgisDisplayManager fixture (mirrors test_qgis_display_manager).
qt_add_executable(test_r22_workbench_view_tree
  test_r22_workbench_view_tree.cpp
)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r22_workbench_view_tree PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  GDAL::GDAL
)
target_include_directories(test_r22_workbench_view_tree PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_workbench_view_tree)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_layer_tree_menu
)
# W2: temporal dialog parameter-page routing (Temporal Intelligence 11.0 gap).
# NO_DEFAULT_MAIN: the test file carries its own QgsApplication-aware main.
sicnu_add_dialog_test(test_r22_workbench_temporal_pages NO_DEFAULT_MAIN
  EXTRA_LIBS Sicnu::qgis_display GDAL::GDAL
)
target_link_libraries(test_r22_workbench_temporal_pages PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)


# W5: log panel typed-tag filter (shares the QgsApplication-aware main).
add_executable(test_r22_workbench_log_tagfilter
  test_r22_workbench_log_tagfilter.cpp
  ${CMAKE_SOURCE_DIR}/tests/test_log_panel_main.cpp
)
# Embeds rs_empty_state_widget.cpp (its header has Q_OBJECT and the TU emits
# actionClicked). qt_standard_project_setup already turns AUTOMOC ON by
# default; state it explicitly so the build-wiring drift gate's per-target
# model (set_target_properties AUTOMOC ON) sees the moc output provider.
set_target_properties(test_r22_workbench_log_tagfilter PROPERTIES AUTOMOC ON)
target_link_libraries(test_r22_workbench_log_tagfilter PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_r22_workbench_log_tagfilter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_workbench_log_tagfilter)

target_link_libraries(test_r22_workbench_log_tagfilter PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# W4/W6/W7/W8/W9/extras: source-level UI contracts (readSource pattern).
add_executable(test_r22_workbench_ui_contract
  test_r22_workbench_ui_contract.cpp
)
target_link_libraries(test_r22_workbench_ui_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r22_workbench_ui_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r22_workbench_ui_contract PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r22_workbench_ui_contract)
# --- end R22-05 registrations ---

# --- R22-01 science track (r22-science): append-only registration ---
# Numerical-correctness anchors for #1707 (distance transform) and #1684
# (accumulator stats), portable-random golden sequences for #1685, and
# resampler footprint semantics for #1686.
qt_add_executable(test_r22_science_numerics test_r22_science_numerics.cpp)
target_link_libraries(test_r22_science_numerics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_numerics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_numerics)

qt_add_executable(test_r22_science_random test_r22_science_random.cpp)
target_link_libraries(test_r22_science_random PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_random PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_random)

qt_add_executable(test_r22_science_resampler test_r22_science_resampler.cpp)
target_link_libraries(test_r22_science_resampler PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_resampler PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_resampler)
# --- end R22-01 science track registrations ---

# --- R22-06 teaching track (r22-teaching): batch regrade identity + guard ---
# Append-only registration block; docs: .planning/r22-teaching.
sicnu_add_teaching_admin_test(test_r22_teaching_batch_regrade)

# R33-T04: batch resume progress monotonicity (WP15/#1953)
sicnu_add_teaching_admin_test(test_r33_t04_batch_progress TEST_PREFIX "test_r33_t04_batch_progress::")

# R33-T04: sidecar stem naming authority (WP03/#2124)
sicnu_add_test(test_r33_t04_sidecar_naming TEST_PREFIX "test_r33_t04_sidecar_naming::" TIMEOUT 120)
target_link_libraries(test_r33_t04_sidecar_naming PRIVATE sicnu_workflow)

add_executable(test_r22_teaching_guard_hygiene test_r22_teaching_guard_hygiene.cpp)
target_link_libraries(test_r22_teaching_guard_hygiene PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  sicnu_lab_runtime
)
target_include_directories(test_r22_teaching_guard_hygiene PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
set_target_properties(test_r22_teaching_guard_hygiene PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r22_teaching_guard_hygiene)
# --- end R22-06 registrations ---

# ── R22-02 (r22-data): data-access security, remote COG cache identity,
# atomic publish consistency and dataset provenance closure (#1679/#1700/
# #1701/#1680/#1702/#1703). Append-only registration block for this track;
# docs: .planning/r22-data. ──
sicnu_add_test(test_r22_data_security_consistency TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r22_data_security_consistency PRIVATE
    Sicnu::Geospatial
    Sicnu::dataset
    Sicnu::data
    SQLite::SQLite3
)
# ── end R22-02 registrations ──

# ── R22-07 (r22-infra): build/install/test-credibility hardening ──
# Append-only registration block for this track's suites (docs:
# .planning/r22-infra). #1697: pins build_offline_bundle.sh's --version
# guard (traversal battery + legal/space/symlink/incremental legs). Pure
# POSIX shell invoked through the interpreter (repo precedent for script
# tests; no exec-bit dependency), POSIX-only hosts only — the Windows twin
# (.cmd) is smoke-checked in the tier3 CI job instead.
if(UNIX)
  add_test(NAME test_r22_infra_bundle_guard
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_r22_infra_bundle_guard.sh" --repo-root "${CMAKE_SOURCE_DIR}")
  set_tests_properties(test_r22_infra_bundle_guard PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

# Build two tiny linked libraries in the same nested layout as project DSOs.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME test_offline_bundle_libraries
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_offline_bundle_libraries.sh")
  set_tests_properties(test_offline_bundle_libraries PROPERTIES
    TIMEOUT 180 RUN_SERIAL TRUE LABELS FAST)
endif()

# Verify CPack on a small install tree without rebuilding the desktop app.
add_test(NAME test_release_packaging
  COMMAND "${CMAKE_COMMAND}"
    "-DPACKAGE_MODULE=${CMAKE_SOURCE_DIR}/cmake/Bundle.cmake"
    "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/release-package-probe"
    -P "${CMAKE_SOURCE_DIR}/tests/cmake/test_release_packaging.cmake")
set_tests_properties(test_release_packaging PROPERTIES
  TIMEOUT 60 RUN_SERIAL TRUE LABELS FAST)

# local-gate-green-202612 WP A: exit-code semantics self-test for
# scripts/local-gate.sh (pass / failure / tool-missing not-executed /
# empty selection, plus the lifecycle skip-vs-fail accounting). Sandbox
# copies + --skip isolation; the only real-repo invocations are ctest -N
# registry queries and an lupdate-less checker call — nothing builds.
# TIMEOUT 600 is minute-scale, so the tier is SLOW (the w6b_55 rule:
# every direct add_test with TIMEOUT in [300, 900] carries an explicit
# slow label; the fast suite selects with -LE SLOW|LONG_RUN|tier=platform).
if(UNIX)
  add_test(NAME test_local_gate_semantics
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_local_gate_semantics.sh")
  set_tests_properties(test_local_gate_semantics PROPERTIES
    TIMEOUT 600
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS SLOW)
endif()

# landing-verify-uncompiled-merges-202701 L3: unit tests for
# scripts/dev/affected_targets.py (the gate's build-step derivation).
# Hermetic — throwaway git fixtures + a fake ninja on PATH, no build tree,
# no network. PYTHONHOME/PYTHONPATH are stripped because the ctest harness
# pins the managed CPython prefix, which breaks a distro python3 (same
# reason test_local_gate_semantics strips them inside its gate calls).
if(UNIX)
  add_test(NAME test_affected_targets
    COMMAND env -u PYTHONHOME -u PYTHONPATH python3
            -m unittest tests/test_affected_targets.py --verbose
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
  set_tests_properties(test_affected_targets PROPERTIES
    TIMEOUT 300
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS SLOW)
endif()

# GOAL-02 I1 (#3002 §6): PRE_TEST discovery writes the shared per-binary
# registries inside every ctest process; concurrent ctests on one tree raced
# writers/readers and burned two full-suite baselines. SicnuCatchAddTests now
# serializes generation behind a lock and publishes atomically; this harness
# takes a serial baseline, then races two full `ctest -N` processes for 20
# rounds and requires both lists to equal that baseline byte for byte.
# SLOW tier: it must never overlap another ctest on the same build tree
# (single-ctest rule), and it performs 21 full discovery passes — its TIMEOUT
# is budgeted for a fully built tree.
if(UNIX)
  add_test(NAME test_catch_discovery_concurrency
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_catch_discovery_concurrency.sh" "${CMAKE_BINARY_DIR}")
  set_tests_properties(test_catch_discovery_concurrency PROPERTIES
    TIMEOUT 14400
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    LABELS SLOW)
endif()

# --- R22-04 (r22-agent, #1704): GDAL driver-prefix connection strings vs the
# workspace sandbox. Light binary: the containment policy is header-only, so
# Catch2 + Qt Core suffice (no qgis/GDAL chain) — mirrors the CLI pipeline
# runner's use of the same header.
qt_add_executable(test_r22_agent_containment test_r22_agent_containment.cpp)
target_link_libraries(test_r22_agent_containment PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r22_agent_containment PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_containment)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1690): env-key splice validation + manifest-time
# env-name charset gate. Light SDK binary (Catch2 + sicnu_sdk).
sicnu_add_sdk_test(test_r22_agent_env_keys)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1692): oversized IPC response lines must fail their
# pending request immediately instead of hanging to the caller timeout.
# Own main (QCoreApplication + Catch::Session), same link set as the python
# channel tests (test_runtime_python_channel_r4).
qt_add_executable(test_r22_agent_ipc test_r22_agent_ipc.cpp)
target_link_libraries(test_r22_agent_ipc PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  sicnu_python_isolated
  sicnu_jobs
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_r22_agent_ipc PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_ipc)
# R1-F6 note: test_r22_agent_ghost_algo spawns the REAL worker daemon
# (subprocess python via PythonWorkerProcessPool) and needs a python with
# numpy — set SICNU_PYTHON_EXECUTABLE when the system python lacks it.
# test_r22_agent_ipc drives PythonIpcServer through an in-process fake
# QLocalSocket worker (no daemon). Neither uses the embedded interpreter, so
# both stay outside the if(SICNU_EMBED_PYTHON) gate; on a lane without any
# numpy-capable python, expect ghost_algo to fail on daemon startup rather
# than be skipped.
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1705): bounded JobEngine log retention. Same link
# shape as test_job_engine (jobs + operators registry chain).
add_executable(test_r22_agent_job_logs test_r22_agent_job_logs.cpp)
target_link_libraries(test_r22_agent_job_logs PRIVATE Catch2::Catch2WithMain sicnu_jobs)
if(TARGET sicnu_operators)
  target_link_libraries(test_r22_agent_job_logs PRIVATE sicnu_operators)
endif()
target_include_directories(test_r22_agent_job_logs PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_r22_agent_job_logs)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1691): timed-out plugin loads must revoke their
# py: registrations. Spawns the real worker daemon (RUN_SERIAL, mirrors
# test_python_plugin_host).
qt_add_executable(test_r22_agent_ghost_algo test_r22_agent_ghost_algo.cpp)
target_link_libraries(test_r22_agent_ghost_algo PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  Sicnu::data
  qgis_core
  GDAL::GDAL
)
target_include_directories(test_r22_agent_ghost_algo PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_ghost_algo RUN_SERIAL TRUE)
# --- end R22-04 registration ---

# --- r23-C (C05): TaskCenter cumulative/delta absolute-index-space contract
# (R22-agent REVIEW_R2 R2-F3/R2-F6 closure). Same link shape as
# test_task_center (TaskCenter + JobEngine + operator context).
sicnu_add_test(test_r23_c_task_center_log_spaces)
# --- end r23-C registration ---

# --- r23-C (C10): gradebook pair publish atomicity (#1695-17e) ---
sicnu_add_teaching_admin_test(test_r23_c_teaching_pair_publish)
# --- end r23-C registration ---
# --- R23-D (r23-d, CT-6 closure): the repo-documented lab-1 student flow
# (foundry scene -> rs:spectral_index -> grade) regression. Links the
# in-process foundry + the production spectral-index core + the teaching
# grader (OutputVerifier). Rules authority: data/labs/grading/ndvi_landsat.
# rules.json (foundry-calibrated) alongside the untouched fixture authority
# ndvi_basics.rules.json.
qt_add_executable(test_r23_d_ct6_lab_flow test_r23_d_ct6_lab_flow.cpp)
target_link_libraries(test_r23_d_ct6_lab_flow PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  GDAL::GDAL
  sicnu_agent
  sicnu_operators
  sicnu_sample_foundry
)
sicnu_link_jsoncpp(test_r23_d_ct6_lab_flow)
target_include_directories(test_r23_d_ct6_lab_flow PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r23_d_ct6_lab_flow PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r23_d_ct6_lab_flow TEST_PREFIX test_r23_d_ct6_lab_flow:: TIMEOUT 300 LABELS SLOW)
# --- end R23-D registration ---

# --- R23-D (r23-d, hardening pair): src/lab fail-closed contracts —
# session-store depth bombs degrade to the typed lab.session.corrupt refusal
# (jsoncpp's stackLimit contract is an exception), and expected_numeric
# bounds must be finite (jsoncpp maps 1e999 literals to ±inf).
add_executable(test_r23_d_lab_hardening test_r23_d_lab_hardening.cpp)
target_link_libraries(test_r23_d_lab_hardening PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
target_include_directories(test_r23_d_lab_hardening PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r23_d_lab_hardening TEST_PREFIX test_r23_d_lab_hardening::)
# --- end R23-D hardening registration ---
# --- R23-E WP2: optional Python worker compat-layer regression guards
# (#1608/#1609 + daemon typed-error contracts). Pure-python unittest that
# spawns the REAL worker daemon over a private unix socket; skips loudly on
# hosts without numpy or AF_UNIX (the daemon is POSIX-only by design).
if(Python_EXECUTABLE)
  add_test(NAME r23_e_python_worker_typed
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r23_e_python_worker_typed.py)
  set_tests_properties(r23_e_python_worker_typed PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r23_e_python_worker_typed)
endif()
# --- end R23-E WP2 registration ---

# --- R23-E WP3: merge-integrity gate — registration subset vs origin/master,
# conflict markers in the shared merge surface, duplicate test registrations
# (the #1715-class pre-push defense; static fallback when refs are missing).
if(Python_EXECUTABLE)
  add_test(NAME r23_e_merge_registration_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_merge_registration_integrity.py
            --repo-root ${CMAKE_SOURCE_DIR} --base origin/master --head HEAD --require-refs
            --allow-removed cli_outputs_crypto_shim)
  set_tests_properties(r23_e_merge_registration_integrity PROPERTIES TIMEOUT 120)
  sicnu_set_test_env(r23_e_merge_registration_integrity)
endif()
# --- end R23-E WP3 registration ---

# --- R23-E registration (r23-e-platform-plugin-release): typed-contract
# regression guards for the #1662 sweep fixes (#1551/#1592) — hostile-typed
# plugin.load/execution frames must be refused typed by the REAL
# out-of-process worker, which must survive them (no std::terminate, no
# unanswered-request timeout, no burned restart).
sicnu_add_sdk_test(test_r23_e_plugin_typed_gates TEST_PREFIX "test_r23_e_plugin_typed_gates::")
target_link_libraries(test_r23_e_plugin_typed_gates PRIVATE sicnu_plugins_hostprocess)
target_compile_definitions(test_r23_e_plugin_typed_gates PRIVATE
  SICNU_TEST_ISOLATION_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/isolation_plugin"
  SICNU_TEST_PLUGIN_HOST_WORKER="$<TARGET_FILE:exprs_plugin_host_worker>"
)
add_dependencies(test_r23_e_plugin_typed_gates isolation_plugin exprs_plugin_host_worker)
# --- end R23-E registration ---

# --- swarm-review 2026-11-04 SDK-series registration (SWARM_REVIEW.md
# SDK-1/SDK-2/SDK-3): an out-of-int-domain manifest_version must be refused
# TYPED (never a Json::LogicError escaping discovery/startup), a forged
# host-process registration report must fail the load typed (never kill the
# host through the isolation boundary), and a SIGCHLD=SIG_IGN embedder must
# never see a failed external tool reported as exit code 0. The SDK-2 cases
# drive a python3 forged worker written into a scratch dir at run time (the
# REAL worker never forges its own report), so they SKIP on lanes without
# python3 rather than pass vacuously.
sicnu_add_sdk_test(test_swarm_fix_sdk TEST_PREFIX "test_swarm_fix_sdk::")
target_link_libraries(test_swarm_fix_sdk PRIVATE sicnu_plugins_hostprocess)
# --- end swarm-review SDK-series registration ---

# --- R23-E WP5: native terminal lifecycle contract (#1618 guard) — Linux
# only (QgsLinuxNative compiles nowhere else). Probe terminals on PATH
# record argv + cwd; startDetached is async, hence RUN_SERIAL.
if(UNIX AND NOT APPLE)
  qt_add_executable(test_r23_e_native_terminal test_r23_e_native_terminal.cpp)
  target_link_libraries(test_r23_e_native_terminal PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    qgis_native
  )
  target_include_directories(test_r23_e_native_terminal PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r23_e_native_terminal RUN_SERIAL TRUE
    TEST_PREFIX "test_r23_e_native_terminal::")
endif()
# --- end R23-E WP5 registration ---

# BEGIN R24-C (agent/r24_c-20261027T022556Z): harness/workbench closed-loop
# WP1 — workspace-state contract projects the live ChartRegistry (stable
# entity ids, bounded 25) instead of a hardcoded empty "charts" array.
qt_add_executable(test_r24_c_workspace_charts
  test_r24_c_workspace_charts.cpp
)
target_link_libraries(test_r24_c_workspace_charts PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_data
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_r24_c_workspace_charts PRIVATE jsoncpp)
endif()
target_include_directories(test_r24_c_workspace_charts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_c_workspace_charts TEST_PREFIX "test_r24_c_workspace_charts::")
# END R24-C

# ===========================================================================
# BEGIN R24-B (r24_b data/model/experiment track) — append-only block.
# Every target in this block is prefixed test_r24_b_ and registered with an
# explicit TEST_PREFIX so ctest -R 'r24_b' selects the whole track.
# ===========================================================================

# --- R24-B WP-B6 (P1): detection lane must not feed declared NoData
# sentinels raw (raster-lane parity: sentinel → NaN → 0). ---
sicnu_add_test(test_r24_b_detection_nodata TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_detection_nodata::")
target_link_libraries(test_r24_b_detection_nodata PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_detection_nodata)
target_include_directories(test_r24_b_detection_nodata PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B detection-nodata registration ---

# --- R24-B WP-B3 (P1): dataset store draft gates run inside the write
# transaction (#811 playbook extended to samples/annotations/stage/commit/
# addSourceAssetsToDraft). Barrier racer over two connections on one file. ---
sicnu_add_test(test_r24_b_dataset_txn_gate TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_dataset_txn_gate::")
target_link_libraries(test_r24_b_dataset_txn_gate PRIVATE
    Catch2::Catch2WithMain
    Sicnu::dataset
    Sicnu::data
    Qt6::Core
    SQLite::SQLite3
)
target_include_directories(test_r24_b_dataset_txn_gate PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B dataset-txn-gate registration ---

# --- R24-B WP-B7/B8 (#1581 residual): direction-preserving lineage slice
# export + import re-attachment (run-id rewrite, legacy compat, hostile
# items, dataset-side edges). ---
sicnu_add_test(test_r24_b_lineage_reattach TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_lineage_reattach::")
target_link_libraries(test_r24_b_lineage_reattach PRIVATE
    Sicnu::experiment
    Sicnu::dataset
    SQLite::SQLite3
)
target_include_directories(test_r24_b_lineage_reattach PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B lineage-reattach registration ---

# --- R24-B WP-B5: eo_preflight honesty (window-without-roles advisory,
# WAVELENGTH_UNITS normalization) + detection-lane NoData parity is in
# test_r24_b_detection_nodata. ---
sicnu_add_test(test_r24_b_eo_preflight TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_eo_preflight::")
target_link_libraries(test_r24_b_eo_preflight PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_eo_preflight)
target_include_directories(test_r24_b_eo_preflight PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B1 (GAP-G1): literal-'%' filename resolution positives. ---
sicnu_add_test(test_r24_b_uri_percent TIMEOUT 120 TEST_PREFIX "r24_b_uri_percent::")
target_link_libraries(test_r24_b_uri_percent PRIVATE
    Catch2::Catch2WithMain
    Sicnu::Geospatial
)
target_include_directories(test_r24_b_uri_percent PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r24_b_uri_percent PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# --- R24-B WP-B7: publish occupancy (cross-process QLockFile fence),
# unique stage paths + age-gated sweep, stage cleanup on fence refusal. ---
sicnu_add_test(test_r24_b_publish_fence TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_publish_fence::")
target_link_libraries(test_r24_b_publish_fence PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_processing
    sicnu_operators
)
target_include_directories(test_r24_b_publish_fence PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B4: leakage grid bucket-cast guard + open() schema-gate
# tri-state. ---
sicnu_add_test(test_r24_b_leakage_bucket TIMEOUT 300 LABELS SLOW TEST_PREFIX "r24_b_leakage_bucket::")
target_link_libraries(test_r24_b_leakage_bucket PRIVATE
    Catch2::Catch2WithMain
    Sicnu::dataset
    Sicnu::data
    Qt6::Core
    SQLite::SQLite3
)
target_include_directories(test_r24_b_leakage_bucket PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B6 (oracle O-B3): tile-size / feather / re-run invariance
# oracles for the raster classification lane. ---
sicnu_add_test(test_r24_b_metamorphic TIMEOUT 600 LABELS SLOW TEST_PREFIX "r24_b_metamorphic::")
target_link_libraries(test_r24_b_metamorphic PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_metamorphic)
target_include_directories(test_r24_b_metamorphic PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B block tail ---

# --- BEGIN R24-A (zcode-r24-A-science) registration ---
# R24-A science track: #1687 nodata/negative-reflectance semantics for the
# shared normalized-difference kernel family.
qt_add_executable(test_r24_a_nodata_semantics test_r24_a_nodata_semantics.cpp)
target_link_libraries(test_r24_a_nodata_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_nodata_semantics)
target_include_directories(test_r24_a_nodata_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_nodata_semantics)

# R24-A WP-A2: Whittaker n==3/n==4 golden pins (audit mis-flag disproven;
# the pins document the verified-correct aliased-diagonal values).
qt_add_executable(test_r24_a_temporal_pins test_r24_a_temporal_pins.cpp)
target_link_libraries(test_r24_a_temporal_pins PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_temporal_pins PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_temporal_pins)

# R24-A WP-A4: viewshed ring bucketing vs cell size (sub-metre + degree grids).
qt_add_executable(test_r24_a_terrain_viewshed test_r24_a_terrain_viewshed.cpp)
target_link_libraries(test_r24_a_terrain_viewshed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_terrain_viewshed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_terrain_viewshed)

# R24-A WP-A4: D8 chain resolves filled flats (crater oracle, operator E2E).
qt_add_executable(test_r24_a_terrain_flow_flats test_r24_a_terrain_flow_flats.cpp)
target_link_libraries(test_r24_a_terrain_flow_flats PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_terrain_flow_flats)
target_include_directories(test_r24_a_terrain_flow_flats PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_terrain_flow_flats)

# R24-A WP-A2: rs:temporal_phenology_multi duplicate-instant typed guard.
qt_add_executable(test_r24_a_temporal_guards test_r24_a_temporal_guards.cpp)
target_link_libraries(test_r24_a_temporal_guards PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_temporal_guards)
target_include_directories(test_r24_a_temporal_guards PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_temporal_guards)

# R24-A WP-A3: SAR terrain flatten/correction incidence-angle domain gate.
qt_add_executable(test_r24_a_sar_incidence test_r24_a_sar_incidence.cpp)
target_link_libraries(test_r24_a_sar_incidence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_sar_incidence)
target_include_directories(test_r24_a_sar_incidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_sar_incidence)

# R24-A WP-A7: help-catalog key <-> registered-name drift gate (#1646-5
# second half: the rot guard the issue asked for).
qt_add_executable(test_r24_a_help_drift test_r24_a_help_drift.cpp)
target_link_libraries(test_r24_a_help_drift PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
)
target_include_directories(test_r24_a_help_drift PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_help_drift)

# R24-A WP-A8: temporal-chain E2E (dated stack -> rs:temporal_smooth ->
# reopenable stacked raster; reproducibility oracle).
qt_add_executable(test_r24_a_e2e_temporal test_r24_a_e2e_temporal.cpp)
target_link_libraries(test_r24_a_e2e_temporal PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_e2e_temporal)
target_include_directories(test_r24_a_e2e_temporal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_e2e_temporal)

# R24-A WP-A6: performance evidence harness (timings printed, no gate).
qt_add_executable(test_r24_a_perf_viewshed test_r24_a_perf_viewshed.cpp)
target_link_libraries(test_r24_a_perf_viewshed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_perf_viewshed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_perf_viewshed)
# --- END R24-A registration ---

# ── R23-B (zcode r23-b) registration blocks (union-merged with r23-D/E and r24_a) ──
# ── R23-B (zcode r23-b) registration blocks (union-merged with r23-D/E) ──
# ── R23-B (zcode r23-b): provider TU stub-compile gate (#1576/#1577) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# The optional TensorRT/OpenVINO provider TUs compile nowhere by default
# (both options default OFF in every lane), so union-merge code loss in them
# ships silently — this happened in 9988aa15a9 (dangling selectDevice()
# call, undeclared m_artifactPath, const method locking a non-mutable
# mutex). Gate: -fsyntax-only both TUs against tests/fixtures/provider_stubs.
if(UNIX AND OpenCV_FOUND)
  get_target_property(_r23b_qt_core_incs Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
  # This standalone syntax check does not inherit the production target's
  # transitive jsoncpp include path (e.g. /usr/include/jsoncpp on Ubuntu).
  find_path(_r23b_jsoncpp_include json/json.h HINTS ${JSONCPP_INCLUDE_DIRS} PATH_SUFFIXES jsoncpp REQUIRED)
  set(_r23b_stub_inc_args)
  foreach(_r23b_dir IN ITEMS ${OpenCV_INCLUDE_DIRS} ${_r23b_qt_core_incs} ${_r23b_jsoncpp_include})
    if(_r23b_dir AND NOT _r23b_dir MATCHES "\\$<" AND EXISTS "${_r23b_dir}")
      list(APPEND _r23b_stub_inc_args -I "${_r23b_dir}")
    endif()
  endforeach()
  add_test(NAME test_r23_b_provider_stub_compile
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_r23_b_provider_stub_compile.sh"
            --repo-root "${CMAKE_SOURCE_DIR}"
            --cxx "${CMAKE_CXX_COMPILER}"
            ${_r23b_stub_inc_args})
  set_tests_properties(test_r23_b_provider_stub_compile PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
# --- end R23-B provider stub-compile registration ---

# ── R23-B: derived output.format head-role/confidence gate (B5 residual) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# Preflight refusal suite for the derived collapse consuming a typed head
# whose role/confidence contract it violates; same link surface as
# test_model_runtime (engine + registry live in sicnu_operators).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r23_b_derived_output_roles test_r23_b_derived_output_roles.cpp)
    target_link_libraries(test_r23_b_derived_output_roles PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r23_b_derived_output_roles)
    target_include_directories(test_r23_b_derived_output_roles PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r23_b_derived_output_roles TEST_PREFIX test_r23_b_derived_output_roles::)
endif()
# --- end R23-B derived-output-roles registration ---

# ── R23-B: run+metric single-transaction oracle (risk A5 closure) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# Atomicity of upsertRunWithMetric under injected run-write failure, conflict/
# mismatch refusals, and the pre-fix crash-window A/B (forked child, UNIX
# only). Same light link surface as test_experiment_consistency_r4.
qt_add_executable(test_r23_b_run_metric_transaction test_r23_b_run_metric_transaction.cpp)
target_link_libraries(test_r23_b_run_metric_transaction PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r23_b_run_metric_transaction PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r23_b_run_metric_transaction TEST_PREFIX test_r23_b_run_metric_transaction:: TIMEOUT 180)
# --- end R23-B run-metric-transaction registration ---

# BEGIN R25-B (r25-B data/model/experiment track) — append-only block.
# --- R25-B feature 1: import preflight explanation report --------------------
qt_add_executable(test_r25_b_import_preflight test_r25_b_import_preflight.cpp)
target_link_libraries(test_r25_b_import_preflight PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r25_b_import_preflight PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_b_import_preflight TEST_PREFIX test_r25_b_import_preflight::)
# --- end R25-B import-preflight registration ---
# --- R25-B feature 2: explainable inference plan + quality summary -----------
# OpenCV-gated (same condition as src/operators compiles the runtime TUs and
# the test_model_runtime precedent): the plan/engine headers pull opencv2.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
sicnu_add_test(test_r25_b_inference_plan TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r25_b_inference_plan::")
target_link_libraries(test_r25_b_inference_plan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r25_b_inference_plan)
target_include_directories(test_r25_b_inference_plan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
endif()
# --- end R25-B inference-plan registration ---
# --- R25-B feature 3: typed replay deviation entries (schema v2) ------------
sicnu_add_test(test_r25_b_replay_deviation_v2 TEST_PREFIX "test_r25_b_replay_deviation_v2::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r25_b_replay_deviation_v2 PRIVATE
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r25_b_replay_deviation_v2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
# --- end R25-B replay-deviation-v2 registration ---
# --- R25-B W7: cross-seam end-to-end (preflight → register → plan → run →
# quality → experiment record → deviation v2) over production code paths. ---
# OpenCV-gated (engine headers; same condition as the inference-plan test).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
sicnu_add_test(test_r25_b_end_to_end TEST_PREFIX "test_r25_b_end_to_end::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r25_b_end_to_end PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_data
  sicnu_geospatial
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r25_b_end_to_end)
target_include_directories(test_r25_b_end_to_end PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
endif()
# --- end R25-B end-to-end registration ---
# END R25-B
# ── R25-E: free-text answer hygiene at both session boundaries (#1695-17d) ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
# Same Qt-free link surface as test_lab_runtime: Catch2 + sicnu_lab_runtime
# (jsoncpp transitively); the layer guard is the link graph.
add_executable(test_r25_e_answer_hygiene test_r25_e_answer_hygiene.cpp)
target_link_libraries(test_r25_e_answer_hygiene PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
sicnu_discover_tests(test_r25_e_answer_hygiene TEST_PREFIX "test_r25_e_answer_hygiene::")
# --- end R25-E answer-hygiene registration ---

# ── R25-E: cooperative discovery cancellation + CT-C6 single-walk seam ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_discovery_cancel)
# --- end R25-E discovery-cancel registration ---

# ── R25-E: repo student-flow script ↔ grading authority coherence (CT-D1) ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
add_executable(test_r25_e_repo_flow_contract test_r25_e_repo_flow_contract.cpp)
target_link_libraries(test_r25_e_repo_flow_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r25_e_repo_flow_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
target_compile_definitions(test_r25_e_repo_flow_contract PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r25_e_repo_flow_contract PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r25_e_repo_flow_contract TEST_PREFIX "test_r25_e_repo_flow_contract::")
# --- end R25-E repo-flow-contract registration ---

# ── R25-E: feedback pack grading evidence + class summary run integrity ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_feedback_evidence)
# --- end R25-E feedback-evidence registration ---

# ── R25-E: teacher whole-class E2E on the production seams ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_teacher_e2e)

# ── R25-E: batch durable state under hostile input (fail-closed matrix) ──
sicnu_add_teaching_admin_test(test_r25_e_adversarial_checkpoint)
# --- end R25-E e2e+adversarial registration ---
# ── R25-D (zcode r25-D qt/qgis workbench cartography track) ──────────────────
# Append-only registration block. Union rule: never reorder/dedupe/delete
# other tracks' blocks (scripts/check_merge_registration_integrity.py guards).
# END R25-D
# BEGIN R25-D
# Light surface: pure ContextRules for the cartography.* availability family
# + source scans of the production wiring (same direct-TU embed shape as
# test_command_registry).
add_executable(test_r25_d_cartography_ux
  test_r25_d_cartography_ux.cpp
)

target_link_libraries(test_r25_d_cartography_ux PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r25_d_cartography_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_r25_d_cartography_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_cartography_ux PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r25_d_cartography_ux PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_d_cartography_ux TEST_PREFIX test_r25_d_cartography_ux::)

# Full-shell surface: the REAL CartographyDock (template registry, TaskCenter
# connections) against the button-gating contract — #1312 full-shell link
# precedent (same explicit links as test_workbench_full_shell_lifecycle).
add_executable(test_r25_d_cartography_dock
  test_r25_d_cartography_dock.cpp
)
target_compile_definitions(test_r25_d_cartography_dock PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r25_d_cartography_dock PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r25_d_cartography_dock PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r25_d_cartography_dock)
set_target_properties(test_r25_d_cartography_dock PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_d_cartography_dock TEST_PREFIX test_r25_d_cartography_dock::)
# R25-D Loop 2: pre-run preflight derivation (AlgorithmMetaStore sidecars →
# the task panel's estimate seam) + wiring source scan. Direct-TU embed.
add_executable(test_r25_d_operator_preflight
  test_r25_d_operator_preflight.cpp
)
target_link_libraries(test_r25_d_operator_preflight PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  sicnu_processing
)
target_include_directories(test_r25_d_operator_preflight PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_operator_preflight PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_r25_d_operator_preflight)
sicnu_discover_tests(test_r25_d_operator_preflight TEST_PREFIX test_r25_d_operator_preflight::)
target_link_libraries(test_r25_d_operator_preflight PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R25-D Loop 6: result→layer linkage source pin (vector artifacts must open
# through the kind-inferring seam on every manual result surface).
add_executable(test_r25_d_result_open_link
  test_r25_d_result_open_link.cpp
)
target_link_libraries(test_r25_d_result_open_link PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r25_d_result_open_link PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_result_open_link PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r25_d_result_open_link TEST_PREFIX test_r25_d_result_open_link::)
# R25-D W7: end-to-end display/cartography contract test — every step rides
# the production seam the shell uses (DataManager → QgisDisplayManager →
# TaskCenter/JobEngine → cartography operators → QgsProject roundtrip).
add_executable(test_r25_d_e2e_display_cartography
  test_r25_d_e2e_display_cartography.cpp
)
target_compile_definitions(test_r25_d_e2e_display_cartography PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r25_d_e2e_display_cartography PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
  sicnu_task_center
  sicnu_operators
  sicnu_agent
)
target_include_directories(test_r25_d_e2e_display_cartography PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r25_d_e2e_display_cartography)
sicnu_discover_tests(test_r25_d_e2e_display_cartography TEST_PREFIX test_r25_d_e2e_display_cartography:: TIMEOUT 300 LABELS SLOW)
# R25-D W3: canvas invalidation discipline pin — counts, not wall time.
add_executable(test_r25_d_canvas_invalidation
  test_r25_d_canvas_invalidation.cpp
)
target_link_libraries(test_r25_d_canvas_invalidation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_r25_d_canvas_invalidation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_d_canvas_invalidation TEST_PREFIX test_r25_d_canvas_invalidation::)
# BEGIN R25-C
# R25-C (Pi/MCP harness, workflow execution & plugin tool contracts):
# capability-honesty entry projection (prerequisites/limitations/guarantees).
  add_executable(test_r25_c_capability_honesty test_r25_c_capability_honesty.cpp )
target_link_libraries(test_r25_c_capability_honesty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r25_c_capability_honesty PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r25_c_capability_honesty PRIVATE jsoncpp)
endif()
target_include_directories(test_r25_c_capability_honesty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r25_c_capability_honesty PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_c_capability_honesty TEST_PREFIX test_r25_c_capability_honesty:: TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r25_c_capability_honesty PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R25-C W3: workflow resume diagnostics over the real tools/call dispatch.
  add_executable(test_r25_c_workflow_resume_diagnostics test_r25_c_workflow_resume_diagnostics.cpp )
target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  sicnu_workflow
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE jsoncpp)
endif()
target_include_directories(test_r25_c_workflow_resume_diagnostics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r25_c_workflow_resume_diagnostics PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_c_workflow_resume_diagnostics TEST_PREFIX test_r25_c_workflow_resume_diagnostics:: TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# END R25-C

# ── R25-A: science algorithms & processing chains (this track) ──
# Append-only registration block (.planning/zcode-r25-A). DEF-1: terrain_solar
# latitude provenance (CRS-derived / explicit / fail-closed).
add_executable(test_r25_a_terrain_solar_latitude test_r25_a_terrain_solar_latitude.cpp)
target_link_libraries(test_r25_a_terrain_solar_latitude PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_terrain_solar_latitude)
target_include_directories(test_r25_a_terrain_solar_latitude PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_terrain_solar_latitude TEST_PREFIX test_r25_a_terrain_solar_latitude::)
# --- end R25-A terrain-solar-latitude registration ---
# ── R25-A DEF-2: exact D8 flow accumulation counts (Float64 product) ──
add_executable(test_r25_a_terrain_flow_precision test_r25_a_terrain_flow_precision.cpp)
target_link_libraries(test_r25_a_terrain_flow_precision PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_terrain_flow_precision)
target_include_directories(test_r25_a_terrain_flow_precision PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_terrain_flow_precision TEST_PREFIX test_r25_a_terrain_flow_precision::)
# --- end R25-A terrain-flow-precision registration ---
# ── R25-A DEF-4/DEF-5: wavelength-unit honouring + SID disjoint supports ──
add_executable(test_r25_a_spectral_guards test_r25_a_spectral_guards.cpp)
target_link_libraries(test_r25_a_spectral_guards PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_spectral_guards)
target_include_directories(test_r25_a_spectral_guards PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_spectral_guards TEST_PREFIX test_r25_a_spectral_guards::)
# --- end R25-A spectral-guards registration ---
# ── R25-A FEAT-1: SAR terrain geometry param > metadata > default chain ──
add_executable(test_r25_a_sar_geometry_fallback test_r25_a_sar_geometry_fallback.cpp)
target_link_libraries(test_r25_a_sar_geometry_fallback PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_sar_geometry_fallback)
target_include_directories(test_r25_a_sar_geometry_fallback PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_sar_geometry_fallback TEST_PREFIX test_r25_a_sar_geometry_fallback::)
# --- end R25-A sar-geometry-fallback registration ---
# ── R25-A FEAT-2: qa_mask cloud_confidence + SCL class histogram ──
add_executable(test_r25_a_qa_confidence test_r25_a_qa_confidence.cpp)
target_link_libraries(test_r25_a_qa_confidence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_qa_confidence)
target_include_directories(test_r25_a_qa_confidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_qa_confidence TEST_PREFIX test_r25_a_qa_confidence::)
# --- end R25-A qa-confidence registration ---
# ── R25-A FEAT-3: post-classification change class-area table ──
add_executable(test_r25_a_change_area_table test_r25_a_change_area_table.cpp)
target_link_libraries(test_r25_a_change_area_table PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_change_area_table)
target_include_directories(test_r25_a_change_area_table PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_change_area_table TEST_PREFIX test_r25_a_change_area_table::)
# --- end R25-A change-area-table registration ---
# ── R25-A W7: optical preprocessing chain E2E (qa_mask -> apply_mask -> NDVI) ──
add_executable(test_r25_a_optical_chain_e2e test_r25_a_optical_chain_e2e.cpp)
target_link_libraries(test_r25_a_optical_chain_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_optical_chain_e2e)
target_include_directories(test_r25_a_optical_chain_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_optical_chain_e2e TEST_PREFIX test_r25_a_optical_chain_e2e::)
# --- end R25-A optical-chain-e2e registration ---
# ── R25-A W5: performance baselines (report-only, no wall-clock gate) ──
add_executable(test_r25_a_perf_baseline test_r25_a_perf_baseline.cpp)
target_link_libraries(test_r25_a_perf_baseline PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_perf_baseline)
target_include_directories(test_r25_a_perf_baseline PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_perf_baseline TEST_PREFIX test_r25_a_perf_baseline:: TIMEOUT 900 LABELS SLOW)
# --- end R25-A perf-baseline registration ---

# ── BEGIN R26-harness: evidence integrity / planner fact gates / family drift ──
# Append-only registration block for this track (docs: .planning/zcode-r26-harness).
sicnu_add_test(test_r26_harness_evidence_integrity)
sicnu_link_jsoncpp(test_r26_harness_evidence_integrity)
add_executable(test_r26_planner_fact_gates test_r26_planner_fact_gates.cpp)
target_link_libraries(test_r26_planner_fact_gates PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_r26_planner_fact_gates PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_r26_planner_fact_gates TEST_PREFIX "test_r26_planner_fact_gates::")
sicnu_add_test(test_r26_capability_family_drift)
sicnu_link_jsoncpp(test_r26_capability_family_drift)
# ── END R26-harness ──

# ── BEGIN R26-workbench (R26-02): workbench UX regression tests ─────────────
# Append-only block for the R26-02 workbench track. Sources are compiled
# directly (existing widget-test pattern) to keep the link surface small.
# WP5: spectral profile NoData honesty
add_executable(test_r26_workbench_spectral_ux
  test_r26_workbench_spectral_ux.cpp
)
target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
  sicnu_runtime
)
target_include_directories(test_r26_workbench_spectral_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_spectral_ux PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_spectral_ux)

target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP6/WP7: ROI statistics state recovery + histogram stretch re-anchoring
add_executable(test_r26_workbench_roi_histogram
  test_r26_workbench_roi_histogram.cpp
)
target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
  sicnu_runtime
)
target_include_directories(test_r26_workbench_roi_histogram PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_roi_histogram PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_roi_histogram)
target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_display_stretch
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_dialog_forms
)

# WP1–WP4: classification studio interaction honesty (full window)
add_executable(test_r26_workbench_classification_ux
  test_r26_workbench_classification_ux.cpp
)
target_link_libraries(test_r26_workbench_classification_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r26_workbench_classification_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_classification_ux PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r26_workbench_classification_ux PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r26_workbench_classification_ux)
target_link_libraries(test_r26_workbench_classification_ux PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP8: change-detection dialog terminal-state honesty (+ real operator E2E)
sicnu_add_dialog_test(test_r26_workbench_dialogs
)

target_link_libraries(test_r26_workbench_dialogs PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r26_workbench_dialogs PRIVATE
  test_fixture_dialog_forms
)
# WP9: guided workflow completion honesty
add_executable(test_r26_workbench_guided
  test_r26_workbench_guided.cpp
)
target_link_libraries(test_r26_workbench_guided PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  jsoncpp
  sicnu_agent
)
target_include_directories(test_r26_workbench_guided PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r26_workbench_guided PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r26_workbench_guided PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_guided)
target_link_libraries(test_r26_workbench_guided PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP10: HelpCompact extreme-budget regression (#1614 residual)
sicnu_add_help_test(test_r26_workbench_help)
# ── END R26-workbench ────────────────────────────────────────────────────────

# ── R26-science: correctness oracle suite (RED→GREEN per work package) ──
# Append-only registration block for this track (docs: .planning/zcode-r26-science).
# Covers classification sampling/evaluation, segmentation tie-break/
# polygonize, change log-ratio/area units, temporal trend statistics and
# enhancement degenerate-input contracts on master's production kernels.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r26_science_oracles test_r26_science_oracles.cpp)
    target_link_libraries(test_r26_science_oracles PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        sicnu_processing
        sicnu_operators
        sicnu_temporal_timeline
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r26_science_oracles)
    target_include_directories(test_r26_science_oracles PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r26_science_oracles COMMAND test_r26_science_oracles)
    set_tests_properties(test_r26_science_oracles PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300
        LABELS SLOW
    )
endif()
# --- end R26-science oracle registration ---


# ── BEGIN R27-T01 (zcode-r27-t01) science numeric-quality oracles ────────────
# Append-only registration block for this track (docs: .planning/r27-t01).
# Covers #1738/#1739/#1740/#1752-#1759/#1801: terrain Inf parity, DEM unit
# fail-closed, SICNU_NUMERIC_OFFSET calibration chain, changeMask/stretch/
# fusion Inf, DOS DN0 fill, gdal:reproject NoData+categorical, thermal DN0.
add_executable(test_r27_t01_science_quality test_r27_t01_science_quality.cpp)
target_link_libraries(test_r27_t01_science_quality PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r27_t01_science_quality)
target_include_directories(test_r27_t01_science_quality PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
add_test(NAME test_r27_t01_science_quality COMMAND test_r27_t01_science_quality)
set_tests_properties(test_r27_t01_science_quality PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)
# ── END R27-T01 ──────────────────────────────────────────────────────────────

# ── BEGIN R28-T01 (zcode-r28-t01) sampling memory + re-publish oracles ───────
# Append-only registration block for this track (docs: .planning/r28-t01-science).
# A: training-sample extraction contracts after the two-pass restructure
# (kept-set/order/values/group ids, AnyBand vs AllBands, NoData-heavy cap,
# read-phase cancellation). B: rs:change_detection(makeMask) registry
# re-publish from the execution cache + persisted mask stat record.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r28_t01_science test_r28_t01_science.cpp)
    target_link_libraries(test_r28_t01_science PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        sicnu_processing
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r28_t01_science)
    target_include_directories(test_r28_t01_science PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r28_t01_science COMMAND test_r28_t01_science)
    set_tests_properties(test_r28_t01_science PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300
        LABELS SLOW
    )
    # WP02/WP11 sampling memory curve: report-only (VmHWM), SLOW lane.
    add_executable(test_r28_t01_memory_bench test_r28_t01_memory_bench.cpp)
    target_link_libraries(test_r28_t01_memory_bench PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        GDAL::GDAL
        ${OpenCV_LIBS}
    )
    target_include_directories(test_r28_t01_memory_bench PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r28_t01_memory_bench COMMAND test_r28_t01_memory_bench)
    set_tests_properties(test_r28_t01_memory_bench PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        RUN_SERIAL TRUE
        LABELS SLOW
        TIMEOUT 900)
endif()
# ── END R28-T01 ──────────────────────────────────────────────────────────────

# ── BEGIN R27-T3: agent approval/sandbox/SDK-plugin hardening (this track) ──
# Append-only registration block (.planning/r27-t03). P0 #1733 approval gate,
# P1 #1741/#1742 containment & dock lifecycle, P2 #1760-1763/#1796-1799 hardening.
add_executable(test_r27_t03_approval_gate test_r27_t03_approval_gate.cpp)
target_link_libraries(test_r27_t03_approval_gate PRIVATE
  Catch2::Catch2WithMain
  Sicnu::agent_ops
  jsoncpp
)
target_include_directories(test_r27_t03_approval_gate PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r27_t03_approval_gate TEST_PREFIX "test_r27_t03_approval_gate::")

add_executable(test_r27_t03_dock_lifecycle test_r27_t03_dock_lifecycle.cpp
  ${CMAKE_SOURCE_DIR}/src/app/agent_ops/agent_ops_control_center_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/agent_ops/agent_ops_control_center_panel.cpp
)
target_link_libraries(test_r27_t03_dock_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::agent_ops
)
target_include_directories(test_r27_t03_dock_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
)
set_target_properties(test_r27_t03_dock_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t03_dock_lifecycle TEST_PREFIX "test_r27_t03_dock_lifecycle::" TIMEOUT 180)

add_executable(test_r27_t03_containment_gdal_prefix test_r27_t03_containment_gdal_prefix.cpp)
target_link_libraries(test_r27_t03_containment_gdal_prefix PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r27_t03_containment_gdal_prefix PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t03_containment_gdal_prefix TEST_PREFIX "test_r27_t03_containment_gdal_prefix::")

add_executable(test_r27_t03_secret_redaction test_r27_t03_secret_redaction.cpp)
target_link_libraries(test_r27_t03_secret_redaction PRIVATE
  Catch2::Catch2WithMain
  Sicnu::agent_ops
  jsoncpp
)
target_include_directories(test_r27_t03_secret_redaction PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_r27_t03_secret_redaction TEST_PREFIX "test_r27_t03_secret_redaction::")

sicnu_add_sdk_test(test_r27_t03_external_env_guard TEST_PREFIX "test_r27_t03_external_env_guard::")

add_executable(test_r27_t03_copilot_gate test_r27_t03_copilot_gate.cpp)
target_link_libraries(test_r27_t03_copilot_gate PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  jsoncpp
)
target_include_directories(test_r27_t03_copilot_gate PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t03_copilot_gate TEST_PREFIX "test_r27_t03_copilot_gate::")

add_test(NAME r27_t03_cli_invalid_input
  COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:sicnu_geo_rs_cli>
          -P ${CMAKE_CURRENT_SOURCE_DIR}/r27_t03_cli_invalid_input.cmake)
set_tests_properties(r27_t03_cli_invalid_input PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(r27_t03_cli_invalid_input)

if(Python_EXECUTABLE)
  add_test(NAME r27_t03_python_worker
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r27_t03_python_worker.py)
  set_tests_properties(r27_t03_python_worker PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r27_t03_python_worker)
endif()
# ── END R27-T3 ──

# ── BEGIN R27-T05 ────────────────────────────────────────────────────────────
# R27-T05 append-only block (workflow/experiment/teaching-grading track).
# Grader window semantics (#1744) + requiredStages verdict gate (#1773):
# light lane — Catch2 + sicnu_grader only (same as test_grader_schema).
add_executable(test_r27_t05_grader_window test_r27_t05_grader_window.cpp)
target_link_libraries(test_r27_t05_grader_window PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_r27_t05_grader_window TEST_PREFIX "test_r27_t05_grader_window::")

# R27-T05: placeholder policy (#1775/#1776/#1780 detector) — light lane,
# same link surface as test_placeholder_grammar.
add_executable(test_r27_t05_workflow_placeholders test_r27_t05_workflow_placeholders.cpp)
target_link_libraries(test_r27_t05_workflow_placeholders PRIVATE
  Catch2::Catch2WithMain
  sicnu_workflow
  sicnu_workflow_runtime
)
target_include_directories(test_r27_t05_workflow_placeholders PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t05_workflow_placeholders TEST_PREFIX "test_r27_t05_workflow_placeholders::")

# R27-T05: experiment integrity oracles (#1768/#1781/#1782/#1785/#1786/#1787/#1770)
# — same link surface as test_experiment_evaluation.
add_executable(test_r27_t05_experiment_integrity test_r27_t05_experiment_integrity.cpp)
target_link_libraries(test_r27_t05_experiment_integrity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  # cmake/FindSqlite3.cmake defines SQLite::SQLite3; the deprecated
  # SQLite3::SQLite3 alias is not provided by every CMake the CI matrix
  # uses, and its absence failed the generate step on master (Tier 1/2).
  SQLite::SQLite3
)
target_include_directories(test_r27_t05_experiment_integrity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t05_experiment_integrity TEST_PREFIX "test_r27_t05_experiment_integrity::")
# ── END R27-T05 ──────────────────────────────────────────────────────────────

# ── BEGIN R27-T2 (data assets / RS I/O / chunk-model runtime reliability) ──
# Append-only registration block for this track (docs: .planning/r27-t02).
sicnu_add_test(test_r27_t02_chunk_graph TIMEOUT 120)
target_link_libraries(test_r27_t02_chunk_graph PRIVATE sicnu_runtime)

sicnu_add_test(test_r27_t02_resume_lock TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r27_t02_resume_lock PRIVATE sicnu_runtime)

sicnu_add_test(test_r27_t02_job_engine TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r27_t02_job_engine PRIVATE sicnu_jobs)

# R33-T04: JobEngine deadline scheduling (#2122)
sicnu_add_test(test_r33_t04_job_deadline TEST_PREFIX "test_r33_t04_job_deadline::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r33_t04_job_deadline PRIVATE sicnu_jobs)

# R33-T04: retry identity binding (#2123) — sicnu_add_test's default link set
# already carries sicnu_task_center/sicnu_workflow_runtime/sicnu_jobs.
sicnu_add_test(test_r33_t04_retry_identity TEST_PREFIX "test_r33_t04_retry_identity::" TIMEOUT 300 LABELS SLOW)

# R33-T04: ScienceContext cache key framing (WP17) — mirrors the
# test_science_context_broker registration (sdk-test link shape).
sicnu_add_sdk_test(test_r33_t04_context_cache_key TEST_PREFIX "test_r33_t04_context_cache_key::")
target_link_libraries(test_r33_t04_context_cache_key PRIVATE Sicnu::ScienceContext)

# R33-T04: ScienceContext bundle admission typing (WP18)
sicnu_add_sdk_test(test_r33_t04_bundle_admission TEST_PREFIX "test_r33_t04_bundle_admission::")
target_link_libraries(test_r33_t04_bundle_admission PRIVATE Sicnu::ScienceContext)

# R33-T04: teaching readiness passport typing + percent bounds (WP12/#1953)
sicnu_add_teaching_test(test_r33_t04_teaching_readiness_types TEST_PREFIX "test_r33_t04_teaching_readiness_types::")

# R33-T04: teaching feedback projection reason row (WP14/#1953)
sicnu_add_teaching_test(test_r33_t04_teaching_feedback TEST_PREFIX "test_r33_t04_teaching_feedback::")

# R33-T04: verdict stamp single-pass streaming digest (WP13/#1953);
# the test uses QTemporaryDir, so Qt6::Core joins the teaching link set.
sicnu_add_teaching_test(test_r33_t04_verdict_stamp TEST_PREFIX "test_r33_t04_verdict_stamp::")
target_link_libraries(test_r33_t04_verdict_stamp PRIVATE Qt6::Core)

# R33-T04: experiment metric admission + equivalent-run query typing (WP16)
sicnu_add_test(test_r33_t04_experiment_admission TEST_PREFIX "test_r33_t04_experiment_admission::" TIMEOUT 180)
target_link_libraries(test_r33_t04_experiment_admission PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# R33-T04: verify canonical evidence round-trip (WP07/#2115) — mirrors the
# test_verifier_engine registration (direct sicnu_verification link).
# R33-T04: workflow document typing across schema + engine (#2110/WP06)
add_executable(test_r33_t04_workflow_typing test_r33_t04_workflow_typing.cpp)
target_link_libraries(test_r33_t04_workflow_typing PRIVATE
  Catch2::Catch2WithMain
  sicnu_sdk
  sicnu_workflow
)
target_include_directories(test_r33_t04_workflow_typing PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t04_workflow_typing PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r33_t04_workflow_typing TEST_PREFIX "test_r33_t04_workflow_typing::")

add_executable(test_r33_t04_verify_roundtrip test_r33_t04_verify_roundtrip.cpp)
target_link_libraries(test_r33_t04_verify_roundtrip PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r33_t04_verify_roundtrip PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t04_verify_roundtrip PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r33_t04_verify_roundtrip TEST_PREFIX "test_r33_t04_verify_roundtrip::")

# R35-T04 (t04-chunk-evidence): Phase B verifier regressions — exact integer
# equality/ordering above 2^53 in the state evaluator and the composition
# spec budget enforced at the accumulation point.
add_executable(test_r35_t04_verifier_evidence test_r35_t04_verifier_evidence.cpp)
target_link_libraries(test_r35_t04_verifier_evidence PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r35_t04_verifier_evidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r35_t04_verifier_evidence PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r35_t04_verifier_evidence TEST_PREFIX "test_r35_t04_verifier_evidence::")

sicnu_add_test(test_r27_t02_safe_remote TIMEOUT 120)
target_link_libraries(test_r27_t02_safe_remote PRIVATE sicnu_geospatial sicnu_data)

# Milestone D: four-state import session over ImportPreflight + DataManager
# (same link surface as the r25_b import-preflight test).
add_executable(test_r27_t02_import_session test_r27_t02_import_session.cpp)
target_link_libraries(test_r27_t02_import_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r27_t02_import_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t02_import_session TEST_PREFIX "test_r27_t02_import_session::")

# P3 hardening oracles (WHERE guard / audit retention / CRS no-net / mirror
# downgrade refusal); same link surface as the io/governance suites.
sicnu_add_test(test_r27_t02_p3_hardening TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r27_t02_p3_hardening PRIVATE SQLite::SQLite3)

# Milestone E: tail-batch exactness + injected journal/cancel recovery.
sicnu_add_test(test_r27_t02_tail_fault TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r27_t02_tail_fault PRIVATE sicnu_runtime)

# Real worker processes (SICNU_WORKER_EXE), same harness as test_worker_host.
sicnu_add_test(test_r27_t02_worker_lease TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE)
target_compile_definitions(test_r27_t02_worker_lease PRIVATE
    SICNU_WORKER_EXE="$<TARGET_FILE:sicnu_worker>"
)
add_dependencies(test_r27_t02_worker_lease sicnu_worker)
# ── END R27-T2 ──

# ── R27-T04 (Qt/QGIS workbench: ROI/spectral/classification safety, STAC
#    pagination honesty, GUI-thread IO, atomic persistence) ───────────────
add_executable(test_r27_t04_roi_spectrum_reinvoke
  test_r27_t04_roi_spectrum_reinvoke.cpp
)
target_link_libraries(test_r27_t04_roi_spectrum_reinvoke PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_roi_spectrum_reinvoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_roi_spectrum_reinvoke)
set_target_properties(test_r27_t04_roi_spectrum_reinvoke PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_roi_spectrum_reinvoke)

add_executable(test_r27_t04_classification_orphan
  test_r27_t04_classification_orphan.cpp
)
target_link_libraries(test_r27_t04_classification_orphan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_classification_orphan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_classification_orphan PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r27_t04_classification_orphan PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r27_t04_classification_orphan)

target_link_libraries(test_r27_t04_classification_orphan PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_recompute_async
  test_r27_t04_recompute_async.cpp
)
target_link_libraries(test_r27_t04_recompute_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_recompute_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_recompute_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_recompute_async)

target_link_libraries(test_r27_t04_recompute_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_export_atomic
  test_r27_t04_export_atomic.cpp
)
target_link_libraries(test_r27_t04_export_atomic PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_export_atomic PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_export_atomic PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_export_atomic)

target_link_libraries(test_r27_t04_export_atomic PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_project_downgrade
  test_r27_t04_project_downgrade.cpp
)
target_link_libraries(test_r27_t04_project_downgrade PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_project_downgrade PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_project_downgrade)
set_target_properties(test_r27_t04_project_downgrade PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_project_downgrade)

add_executable(test_r27_t04_stac_pagination
  test_r27_t04_stac_pagination.cpp
)
target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  Sicnu::Geospatial
)
target_include_directories(test_r27_t04_stac_pagination PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_stac_pagination)
set_target_properties(test_r27_t04_stac_pagination PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_stac_pagination)

target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_r27_t04_cross_section_async
  test_r27_t04_cross_section_async.cpp
)
target_link_libraries(test_r27_t04_cross_section_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_r27_t04_cross_section_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_cross_section_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_cross_section_async)

target_link_libraries(test_r27_t04_cross_section_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_magicwand_async
  test_r27_t04_magicwand_async.cpp
)
target_link_libraries(test_r27_t04_magicwand_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
)
target_include_directories(test_r27_t04_magicwand_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_magicwand_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_magicwand_async)

target_link_libraries(test_r27_t04_magicwand_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_pipeline_json
  test_r27_t04_pipeline_json.cpp
)
target_link_libraries(test_r27_t04_pipeline_json PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_pipeline_json PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_pipeline_json)
set_target_properties(test_r27_t04_pipeline_json PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_pipeline_json)

add_executable(test_r27_t04_mission_sidecar
  test_r27_t04_mission_sidecar.cpp
)

target_link_libraries(test_r27_t04_mission_sidecar PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r27_t04_mission_sidecar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_r27_t04_mission_sidecar PRIVATE jsoncpp)
endif()
target_include_directories(test_r27_t04_mission_sidecar PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_mission_sidecar PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_mission_sidecar)

add_executable(test_r27_t04_network_policy_gui
  test_r27_t04_network_policy_gui.cpp
)
target_link_libraries(test_r27_t04_network_policy_gui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::Geospatial
)
target_include_directories(test_r27_t04_network_policy_gui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r27_t04_network_policy_gui PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r27_t04_network_policy_gui PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_network_policy_gui)
add_executable(test_r27_t04_async_bench
  test_r27_t04_async_bench.cpp
)
target_link_libraries(test_r27_t04_async_bench PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_async_bench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_async_bench PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_async_bench)
target_link_libraries(test_r27_t04_async_bench PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── END R27-T04 ────────────────────────────────────────────────────────────

# ─────────────────────────────────────────────────────────────────────────────
# swarm-review 2026-11-04 (SWARM_REVIEW.md) — regression suites for the 131
# fixed findings. One suite per finding family; every case is authored to FAIL
# against the pre-fix tree (see each file's header for the red/green evidence).
# ─────────────────────────────────────────────────────────────────────────────

# operators/rs — OPS-R1/R2 series (incl. the P0 sar_network_inversion guard).
add_executable(test_swarm_fix_ops_rs test_swarm_fix_ops_rs.cpp)
target_link_libraries(test_swarm_fix_ops_rs PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_ops_rs)
target_include_directories(test_swarm_fix_ops_rs PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_ops_rs TIMEOUT 300 LABELS SLOW)

# operators/runtime+framework+io — OPS-RT series (incl. the P1 ensemble member
# derived-contract gate). Model runtime suites need the OpenCV providers.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
  add_executable(test_swarm_fix_ops_rt test_swarm_fix_ops_rt.cpp)
  target_link_libraries(test_swarm_fix_ops_rt PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_swarm_fix_ops_rt)
  target_include_directories(test_swarm_fix_ops_rt PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_swarm_fix_ops_rt TIMEOUT 300 LABELS SLOW)
endif()

# processing algorithms — PROC-F/A1/A2 series (incl. the P1 hillshade
# degrees→metres conversion and the P1 resolveFlats float32 epsilon).
add_executable(test_swarm_fix_processing test_swarm_fix_processing.cpp)
target_link_libraries(test_swarm_fix_processing PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_processing)
target_include_directories(test_swarm_fix_processing PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_processing TIMEOUT 300 LABELS SLOW)

# agent harness — AG-H series (incl. the P1 confirmMapOutput repair loop).
# Compiles the stdio MCP server + shell job adapter into the suite (own main).
qt_add_executable(test_swarm_fix_agent_harness
  test_swarm_fix_agent_harness.cpp
)
target_link_libraries(test_swarm_fix_agent_harness PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_swarm_fix_agent_harness PRIVATE jsoncpp)
endif()
target_include_directories(test_swarm_fix_agent_harness PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_swarm_fix_agent_harness PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
sicnu_discover_tests(test_swarm_fix_agent_harness TIMEOUT 300 LABELS SLOW)

target_link_libraries(test_swarm_fix_agent_harness PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# agent cartography/mapspec/layout — AG-M series (ramp/point/colorbar/atlas).
qt_add_executable(test_swarm_fix_agent_cartography test_swarm_fix_agent_cartography.cpp)
target_link_libraries(test_swarm_fix_agent_cartography PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_swarm_fix_agent_cartography PRIVATE jsoncpp)
endif()
target_include_directories(test_swarm_fix_agent_cartography PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_agent_cartography TIMEOUT 300 LABELS SLOW)

# geospatial I/O foundation — GEO series (incl. the P1 OGR geometry-type
# dialect mismatch that made vectorConvert fail for every non-Point/Polygon
# layer). Light Qt-free target (sicnu_add_io_test).
sicnu_add_io_test(test_swarm_fix_geospatial)

# core first-party (plugin_host / temporal_cube / spatial_split) — CORE series
# (incl. the geotransform-mismatch refusal and the NaN-cloud BestPixel gate).
add_executable(test_swarm_fix_core test_swarm_fix_core.cpp)
target_link_libraries(test_swarm_fix_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_core
  sicnu_processing
  sicnu_temporal_timeline
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_swarm_fix_core PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_core TIMEOUT 300 LABELS SLOW)

# app shell/dialogs/workflow — APP series (incl. the preferences-CRS silent
# rewrite and the canvas↔runtime desync on Run).
qt_add_executable(test_swarm_fix_app
  test_swarm_fix_app.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_georef_params_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_rms_scatter_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/obia/rs_segment_select_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classifier_setup_bar.cpp
)
target_link_libraries(test_swarm_fix_app PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  Sicnu::help
)
target_include_directories(test_swarm_fix_app PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/app/obia
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_swarm_fix_app PROPERTIES AUTOMOC ON)
sicnu_link_jsoncpp(test_swarm_fix_app)
sicnu_discover_tests(test_swarm_fix_app TIMEOUT 300 LABELS SLOW)

target_link_libraries(test_swarm_fix_app PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_swarm_fix_app PRIVATE
  test_fixture_workflow_canvas
)

# data/dataset foundations — DAT series (incl. the leakage-audit audited_checks
# overclaim and the VRT single-write-authority migration).
sicnu_add_test(test_swarm_fix_data TIMEOUT 180)
target_link_libraries(test_swarm_fix_data PRIVATE
  Sicnu::dataset
  SQLite::SQLite3
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_data)

# experiment/analysis — EXP series (incl. the reproduction-bundle
# software_revision loss and the benchmark protocol write/read asymmetry).
qt_add_executable(test_swarm_fix_experiment test_swarm_fix_experiment.cpp)
target_link_libraries(test_swarm_fix_experiment PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
sicnu_link_jsoncpp(test_swarm_fix_experiment)
target_include_directories(test_swarm_fix_experiment PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_experiment TIMEOUT 300 LABELS SLOW)

# workflow/cli/contracts — WFC series (incl. the fail-open non-object params
# and the hardcoded 30-minute pipeline timeout).
if(NOT WIN32)
  sicnu_add_test(test_swarm_fix_workflow_cli TIMEOUT 300 LABELS SLOW)
  target_link_libraries(test_swarm_fix_workflow_cli PRIVATE
    sicnu_workflow
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_swarm_fix_workflow_cli)
  target_include_directories(test_swarm_fix_workflow_cli PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
  )
  target_compile_definitions(test_swarm_fix_workflow_cli PRIVATE
    SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
  )
  add_dependencies(test_swarm_fix_workflow_cli sicnu_geo_rs_cli)
endif()

# tail modules (planner/scientific_state/faultlab/agent_loop/teaching/…)
# — LT1/LT2 series (incl. the planner multi-domain data-flow break and the
# empty-artifact verification fail-open).
qt_add_executable(test_swarm_fix_tail test_swarm_fix_tail.cpp)
target_link_libraries(test_swarm_fix_tail PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_planner
  sicnu_scientific_state
  sicnu_faultlab
  sicnu_explain
  Sicnu::teaching
  sicnu_lab_runtime
  Sicnu::teaching_admin
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_tail)
target_include_directories(test_swarm_fix_tail PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_swarm_fix_tail PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
sicnu_discover_tests(test_swarm_fix_tail TEST_PREFIX "test_swarm_fix_tail::" TIMEOUT 300 LABELS SLOW)

# vendored QGIS local modifications — VD series (zip bomb ceiling, stat
# guards, render-job registry disconnect, settle semantics).
qt_add_executable(test_swarm_fix_vendored test_swarm_fix_vendored.cpp)
target_link_libraries(test_swarm_fix_vendored PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_swarm_fix_vendored PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_vendored TIMEOUT 300 LABELS SLOW)
# --- end swarm-review 2026-11-04 registration ---

# ── R28-T04: Qt/QGIS workbench & cartography ─────────────────────────────
# Dock lifetimes (#1805 F14 cartography watchdog / F18 studio teardown),
# layout template load safety (#1805 F12), batch import preflight UX (WP03),
# workflow canvas↔panel consistency (WP04/05). F7 rides the existing
# test_orthorectification_dialog target (cases appended in place).
add_executable(test_r28_t04_cartography_watchdog
  test_r28_t04_cartography_watchdog.cpp
)
target_compile_definitions(test_r28_t04_cartography_watchdog PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r28_t04_cartography_watchdog PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r28_t04_cartography_watchdog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_cartography_watchdog)
set_target_properties(test_r28_t04_cartography_watchdog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_cartography_watchdog TIMEOUT 300 LABELS SLOW)

add_executable(test_r28_t04_experiment_teardown
  test_r28_t04_experiment_teardown.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r28_t04_experiment_teardown PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r28_t04_experiment_teardown PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_experiment_teardown)
set_target_properties(test_r28_t04_experiment_teardown PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_experiment_teardown TIMEOUT 900 LABELS SLOW TEST_PREFIX "test_r28_t04_experiment_teardown::")

target_link_libraries(test_r28_t04_experiment_teardown PRIVATE
  test_fixture_experiment_studio
)

add_executable(test_r28_t04_layout_template_safety
  test_r28_t04_layout_template_safety.cpp
   )
target_link_libraries(test_r28_t04_layout_template_safety PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  sicnu_processing
  sicnu_agent
  qgis_core
  qgis_gui
)
target_include_directories(test_r28_t04_layout_template_safety PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r28_t04_layout_template_safety PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_layout_template_safety TIMEOUT 300 LABELS SLOW)

target_link_libraries(test_r28_t04_layout_template_safety PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_r28_t04_import_batch
  test_r28_t04_import_batch.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/import_batch_dialog.cpp)
target_link_libraries(test_r28_t04_import_batch PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r28_t04_import_batch PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r28_t04_import_batch PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_import_batch TIMEOUT 300 LABELS SLOW)

add_executable(test_r28_t04_workflow_panel_consistency
  test_r28_t04_workflow_panel_consistency.cpp
   )

target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_core
)
target_include_directories(test_r28_t04_workflow_panel_consistency PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_workflow_panel_consistency)
set_target_properties(test_r28_t04_workflow_panel_consistency PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_workflow_panel_consistency TIMEOUT 600 LABELS SLOW TEST_PREFIX "test_r28_t04_workflow_panel::")
target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  test_fixture_workflow_canvas
)

# ── end R28-T04 registration ─────────────────────────────────────────────
# --- begin R28-T05 (t05-workflow-teaching-delivery) registrations ---
# Placeholder integrity + metric semantics + planner context guards
# (#1804 WE-18/24/25/26, #1772-adjacent). Light lanes on the owning libs.
add_executable(test_r28_t05_placeholder_metrics test_r28_t05_placeholder_metrics.cpp)
target_link_libraries(test_r28_t05_placeholder_metrics PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  sicnu_planner
  sicnu_workflow
)
target_include_directories(test_r28_t05_placeholder_metrics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_placeholder_metrics TEST_PREFIX "test_r28_t05_placeholder_metrics::")

# Grader conflict semantics (#1804 WE-19: band-epsilon conflict compare +
# index-owned evidence items).
add_executable(test_r28_t05_grader_semantics test_r28_t05_grader_semantics.cpp)
target_link_libraries(test_r28_t05_grader_semantics PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
target_include_directories(test_r28_t05_grader_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_grader_semantics TEST_PREFIX "test_r28_t05_grader_semantics::")

# Reproduction-bundle import safety (#1804 WE-29/30 + WP07 dry-run mode).
add_executable(test_r28_t05_bundle_import_safety test_r28_t05_bundle_import_safety.cpp)
target_link_libraries(test_r28_t05_bundle_import_safety PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  # cmake/FindSqlite3.cmake defines SQLite::SQLite3 (see the R27-T05 note
  # above: the deprecated alias broke the generate step on master once).
  SQLite::SQLite3
)
target_include_directories(test_r28_t05_bundle_import_safety PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_bundle_import_safety TEST_PREFIX "test_r28_t05_bundle_import_safety::" TIMEOUT 120)

# Replay deviation: environment is an identity pin only under mutual
# Strict determinism (#1772 / WE-09).
add_executable(test_r28_t05_replay_env_identity test_r28_t05_replay_env_identity.cpp)
target_link_libraries(test_r28_t05_replay_env_identity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r28_t05_replay_env_identity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_replay_env_identity TEST_PREFIX "test_r28_t05_replay_env_identity::")
# --- end R28-T05 registrations ---
# --- r28-t02 data-runtime registration (append-only track block) ---
# WP03: stepwise cooperative import session driving + journal fault matrix +
# resume fact-check (replaced/moved sources). Event-loop test needs AUTOMOC
# for the in-file Q_OBJECT cancel poster.
add_executable(test_r28_t02_import_session_runtime test_r28_t02_import_session_runtime.cpp)
set_target_properties(test_r28_t02_import_session_runtime PROPERTIES AUTOMOC ON)
target_link_libraries(test_r28_t02_import_session_runtime PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r28_t02_import_session_runtime PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t02_import_session_runtime TEST_PREFIX "test_r28_t02_import_session_runtime::" TIMEOUT 300 LABELS SLOW)
# --- end r28-t02 registration ---

# R28-T02 WP07: geospatial interop facts round trip (NoData/scale/offset/role,
# #1579 literal-percent pin, typed CRS refusals). Light link surface: the
# geospatial foundation only.
add_executable(test_r28_t02_geospatial_interop test_r28_t02_geospatial_interop.cpp)
target_link_libraries(test_r28_t02_geospatial_interop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_geospatial
)
target_include_directories(test_r28_t02_geospatial_interop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t02_geospatial_interop TEST_PREFIX "test_r28_t02_geospatial_interop::" TIMEOUT 300 LABELS SLOW)
# --- end r28-t02 registration ---

# R28-T02 WP10: REAL CPU inference closed loop (committed identity ONNX
# fixture through the OpenCV DNN provider). The whole file is gated on
# SICNU_HAS_OPENCV — without OpenCV the target still builds (empty TU
# contract) and the lane records NOT_EXECUTED, never a faked provider.
add_executable(test_r28_t02_infer_cpu_loop test_r28_t02_infer_cpu_loop.cpp)
target_link_libraries(test_r28_t02_infer_cpu_loop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r28_t02_infer_cpu_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t02_infer_cpu_loop PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r28_t02_infer_cpu_loop TEST_PREFIX "test_r28_t02_infer_cpu_loop::" TIMEOUT 600 LABELS SLOW)
# --- end r28-t02 registration ---

# R28-T02 WP12 scenario A: production-shaped closed loop over batch preflight,
# stepwise import (queued cancel), resume, REAL CPU inference (OpenCV DNN on
# the committed identity ONNX fixture), artifact reopen, and the journal-fault
# variant. Gated on SICNU_HAS_OPENCV like the WP10 loop (no faked providers).
add_executable(test_r28_t02_closed_loop test_r28_t02_closed_loop.cpp)
set_target_properties(test_r28_t02_closed_loop PROPERTIES AUTOMOC ON)
target_link_libraries(test_r28_t02_closed_loop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r28_t02_closed_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t02_closed_loop PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r28_t02_closed_loop TEST_PREFIX "test_r28_t02_closed_loop::" TIMEOUT 600 LABELS SLOW)
# --- end r28-t02 registration ---

# R28-T02 WP12 scenario B: mixed-batch lifecycle interleave over TaskCenter +
# JobEngine — queued/running cancel, watchdog-finalized hang, late cancel
# after success (RIO-10 at the TaskCenter layer), bounded shutdown with an
# OBSERVABLE stuck count. Uses the shared TestGate helper (bounded_wait.h).
sicnu_add_test(test_r28_t02_task_lifecycle_batch TIMEOUT 300 LABELS SLOW)
# --- end r28-t02 registration ---

# --- r29-t02 registration (append-only) ---
# R29-T02 WP02/WP03: the chunked-run PUBLISHED claim must be backed by a
# current, verifiable artifact (D-T05-CHAIN1) — a marker hit with a deleted/
# replaced output demotes to a rebuild; the spectral-index identity stamp
# (SICNU_SPECTRAL_IDENTITY) and the input size/mtime revision token anchor
# the claim. Also covers ResumableTileRun R8 (demote keeps committed tiles).
sicnu_add_test(test_r29_t02_published_claim TEST_PREFIX "test_r29_t02_published_claim::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r29_t02_published_claim PRIVATE sicnu_runtime)

# R33-T04: spectral published-claim full data contract (WP10)
sicnu_add_test(test_r33_t04_spectral_claim_contract TEST_PREFIX "test_r33_t04_spectral_claim_contract::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r33_t04_spectral_claim_contract PRIVATE sicnu_runtime)
target_sources(test_r33_t04_spectral_claim_contract PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_r33_t04_spectral_claim_contract PRIVATE ws2_32)
endif()

# --- r30-t04 registration (append-only) ---
# R30-T04 WP04/WP05 (D3): a PUBLISHED-marker cache hit must restore the FULL
# delivery state — the asset reference reconciles with the catalog (same
# catalog → same ID untouched; new catalog → fresh registration from the
# standing file), and the result summary reports its stats COVERAGE instead
# of fabricating zero counters over an unmeasured artifact.
sicnu_add_test(test_r30_t04_cache_delivery TEST_PREFIX "test_r30_t04_cache_delivery::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r30_t04_cache_delivery PRIVATE sicnu_runtime)

# R30-T04 WP03 (D2): waitForTask boundary contracts — worker-originated
# waits return immediate truthful snapshots (#862), unknown ids are not
# fabricated, timeout expiry on a running task reports "still running",
# zero/negative timeouts return current state, and an app-thread wait
# services the host lane to completion.
sicnu_add_test(test_r30_t04_wait_boundaries TEST_PREFIX "test_r30_t04_wait_boundaries::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r30_t04_wait_boundaries PRIVATE sicnu_runtime)

# R30-T04 WP07 (D4): resume-safety guards — out-of-range checkpoint attempt
# refused typed (#1955 P2-3), relative run-directory spellings anchor the
# checkpoint absolutely (#1955 P2-2).
sicnu_add_test(test_r30_t04_workflow_resume_guards TEST_PREFIX "test_r30_t04_workflow_resume_guards::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r30_t04_workflow_resume_guards PRIVATE sicnu_runtime Qt6::Test)
# --- end r30-t04 registration ---

# R29-T02 WP05/WP06: virtual raster target-grid behavior — preflight flags a
# differing explicit target CRS; the provider WARPS rotated/CRS-differing
# inputs onto the target grid with independent pixel/extent oracles (the
# pre-WP06 path re-tagged the SRS label and left the input grid layout).
sicnu_add_test(test_r29_t02_virtual_warp TEST_PREFIX "test_r29_t02_virtual_warp::" TIMEOUT 300 LABELS SLOW)

# R30-T03 WP02/WP03/WP05: the warp-backed VRT generation contract — a failed
# final publish keeps the previous generation's dependencies readable;
# same-second/same-size input replacement is separated by content-proven
# identity; unchanged inputs reuse the prepared intermediate and one asset
# with several BandRefs warps once. Base-compilable (RED-capable) surface.
sicnu_add_test(test_r30_t03_generations TEST_PREFIX "test_r30_t03_generations::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r30_t03_generations PRIVATE sicnu_runtime)

# R30-T03 WP06: warp void/grid oracle — union coverage holes read declared
# NoData, FillValue realizes holes as the declared fill, valid zeros survive,
# and the preflight warns when a warp has no declared void contract.
sicnu_add_test(test_r30_t03_warp_oracle TEST_PREFIX "test_r30_t03_warp_oracle::" TIMEOUT 300 LABELS SLOW)

# R30-T03 WP07: explicit container-member selection through the existing
# preflight/registration/journal chain (real netCDF fixture).
sicnu_add_test(test_r30_t03_import_selection TEST_PREFIX "test_r30_t03_import_selection::" TIMEOUT 300 LABELS SLOW)

# R30-T03 WP04: VRT preparation progress/cancel (new ConvertProgress surface —
# staged progress, typed cancellation, previous generation preserved).
sicnu_add_test(test_r30_t03_vrt_prepare_control TEST_PREFIX "test_r30_t03_vrt_prepare_control::" TIMEOUT 300 LABELS SLOW)

# R29-T02 WP11 chains ② and ③: import cancel→restart resume→virtual target
# grid→recipe reopen; TaskCenter cartography produce with real content and
# failure isolation. Custom main (QgsApplication host, like cp11).
qt_add_executable(test_r29_t02_chains test_r29_t02_chains.cpp)
target_compile_definitions(test_r29_t02_chains PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r29_t02_chains PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_task_center
  sicnu_jobs
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r29_t02_chains PRIVATE jsoncpp)
endif()
target_include_directories(test_r29_t02_chains PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t02_chains TEST_PREFIX "test_r29_t02_chains::" TIMEOUT 600 LABELS SLOW)
# --- end r29-t02 registration ---

# --- r28-t03 production seams registration (append-only) ---
# R28-T03: the production session seam bundle over the real engines —
# science_context broker → planScientificWork → compileWorkflow →
# WorkflowRunCoordinator (real rs: operators) → harness verification.
add_executable(test_r28_t03_production_seams test_r28_t03_production_seams.cpp)
target_link_libraries(test_r28_t03_production_seams PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_agent
  sicnu_agent_ops
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_production_seams PRIVATE jsoncpp)
endif()
target_include_directories(test_r28_t03_production_seams PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t03_production_seams PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r28_t03_production_seams TIMEOUT 600 LABELS SLOW)
# --- end r28-t03 production seams registration ---

# R28-T03 M2 (WP06): verification aggregation fail-closed matrix.
add_executable(test_r28_t03_verification_matrix test_r28_t03_verification_matrix.cpp)
target_link_libraries(test_r28_t03_verification_matrix PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_verification_matrix PRIVATE jsoncpp)
endif()
sicnu_discover_tests(test_r28_t03_verification_matrix)

# R28-T03 M6 (WP09/WP10): untrusted-input gates (SHM header validation,
# manifest external-tool numeric fields).
add_executable(test_r28_t03_shm_manifest_gates test_r28_t03_shm_manifest_gates.cpp)
target_link_libraries(test_r28_t03_shm_manifest_gates PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_python_isolated
  sicnu_sdk
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_shm_manifest_gates PRIVATE jsoncpp)
endif()
target_include_directories(test_r28_t03_shm_manifest_gates PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t03_shm_manifest_gates)

# ---------------------------------------------------------------------------
# R29-T03: production driver assembly (WP08 live repair provider) and
# scientific:agent_session explicit typed refs (WP05). Same compile-in-
# process pattern as test_mcp_server (mcp_server.cpp is app-side).
# ---------------------------------------------------------------------------
add_executable(test_r29_t03_production_driver
  test_r29_t03_production_driver.cpp
)
target_link_libraries(test_r29_t03_production_driver PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  Sicnu::agent_ops_ui
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r29_t03_production_driver PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
elseif(PkgConfig_FOUND)
  pkg_check_modules(JSONCPP QUIET jsoncpp)
  if(JSONCPP_FOUND)
    target_include_directories(test_r29_t03_production_driver PRIVATE ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(test_r29_t03_production_driver PRIVATE ${JSONCPP_LIBRARIES})
  else()
    target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
  endif()
else()
  target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
endif()
target_include_directories(test_r29_t03_production_driver PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t03_production_driver PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t03_production_driver)
target_link_libraries(test_r29_t03_production_driver PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# --- R29-T01 registration block (science/evaluation/training/inference) ---

# --- R30-T01 registration block (science/evaluation/sampling/postprocess) ---

# R30-T01 WP01/WP02/WP03: representable confusion-matrix totals, strict
# evaluation input shapes + entries budget, stable regression metrics.
add_executable(test_r30_t01_evaluation_limits test_r30_t01_evaluation_limits.cpp)
target_link_libraries(test_r30_t01_evaluation_limits PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
)
target_include_directories(test_r30_t01_evaluation_limits PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_evaluation_limits TEST_PREFIX "test_r30_t01_evaluation_limits::")

# R30-T01 WP04/WP05/WP06: cancellable bounded-window rasterization,
# candidate-budget admission, span reads, failure-state closure.
add_executable(test_r30_t01_sampling_budget test_r30_t01_sampling_budget.cpp)
target_link_libraries(test_r30_t01_sampling_budget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_r30_t01_sampling_budget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_sampling_budget TEST_PREFIX "test_r30_t01_sampling_budget::")

# R30-T01 WP08/WP09: cancel-aware clump + guard, global-labeling sieve
# equivalence vs the in-test legacy oracle.
add_executable(test_r30_t01_postprocess_windows test_r30_t01_postprocess_windows.cpp)
target_link_libraries(test_r30_t01_postprocess_windows PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_analysis
  ${OpenCV_LIBS}
)
target_include_directories(test_r30_t01_postprocess_windows PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_postprocess_windows TEST_PREFIX "test_r30_t01_postprocess_windows::")

# R30-T01 WP12: the three mandated E2E chains (A sampling/training/eval,
# B post-process operators + kernels + GDAL reopen, C evaluation documents).
add_executable(test_r30_t01_science_e2e test_r30_t01_science_e2e.cpp)
target_link_libraries(test_r30_t01_science_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  sicnu_operators
  Sicnu::experiment
  GDAL::GDAL
  ${OpenCV_LIBS}
  ${JSONCPP_LIBRARIES}
)
target_include_directories(test_r30_t01_science_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_science_e2e TEST_PREFIX "test_r30_t01_science_e2e::")

# --- end R30-T01 block ---

# R29-T01 WP02/WP03: sparse ConfusionMatrix read/mutation contracts +
# single-pass aggregation oracle.
add_executable(test_r29_t01_evaluation_boundaries test_r29_t01_evaluation_boundaries.cpp)
target_link_libraries(test_r29_t01_evaluation_boundaries PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
)
target_include_directories(test_r29_t01_evaluation_boundaries PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_evaluation_boundaries TEST_PREFIX "test_r29_t01_evaluation_boundaries::")

# R29-T01 WP07: multi-input feather blending — M5-mirrored known answers,
# A4 NoData contract, blended uncertainty band, typed refusals.
add_executable(test_r29_t01_multi_feather test_r29_t01_multi_feather.cpp)
target_link_libraries(test_r29_t01_multi_feather PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r29_t01_multi_feather)
target_include_directories(test_r29_t01_multi_feather PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_multi_feather TEST_PREFIX "test_r29_t01_multi_feather::")

# R29-T01 WP03: evaluation aggregation cost curve — report-only, SLOW lane.
add_executable(test_r29_t01_evaluation_bench test_r29_t01_evaluation_bench.cpp)
target_link_libraries(test_r29_t01_evaluation_bench PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
)
target_include_directories(test_r29_t01_evaluation_bench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
add_test(NAME test_r29_t01_evaluation_bench COMMAND test_r29_t01_evaluation_bench)
set_tests_properties(test_r29_t01_evaluation_bench PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    RUN_SERIAL TRUE
    LABELS SLOW
    TIMEOUT 600)

# R29-T01 WP06: typed runtime readiness verdicts (refusal kinds + chain).
add_executable(test_r29_t01_typed_readiness test_r29_t01_typed_readiness.cpp)
target_link_libraries(test_r29_t01_typed_readiness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r29_t01_typed_readiness)
target_include_directories(test_r29_t01_typed_readiness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_typed_readiness TEST_PREFIX "test_r29_t01_typed_readiness::")

# R29-T01 WP08: REAL multi-input CPU lane — named feeds + feather blending on
# the committed two-input ONNX fixture via OpenCV DNN. Whole file gated on
# SICNU_HAS_OPENCV (absent lane = NOT_EXECUTED, never a faked provider).
add_executable(test_r29_t01_real_multi_infer test_r29_t01_real_multi_infer.cpp)
target_link_libraries(test_r29_t01_real_multi_infer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r29_t01_real_multi_infer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r29_t01_real_multi_infer PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r29_t01_real_multi_infer TEST_PREFIX "test_r29_t01_real_multi_infer::" TIMEOUT 600 LABELS SLOW)

# R30-T02: model inference & session lifecycle — unified execution contracts
# (plan/run matrix), session identity (provider load contract + digest memo
# content probe), per-invocation forward cancellation, working-set/tile-count
# budgets, and the real E2E chains (A: two-input add + mask/morphology).
add_executable(test_r30_t02_plan_run_contracts test_r30_t02_plan_run_contracts.cpp)
target_link_libraries(test_r30_t02_plan_run_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r30_t02_plan_run_contracts)
target_include_directories(test_r30_t02_plan_run_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_plan_run_contracts TEST_PREFIX "test_r30_t02_plan_run_contracts::")

add_executable(test_r30_t02_cancel_isolation test_r30_t02_cancel_isolation.cpp)
target_link_libraries(test_r30_t02_cancel_isolation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_operators
  ${OpenCV_LIBS}
)
target_include_directories(test_r30_t02_cancel_isolation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_cancel_isolation TEST_PREFIX "test_r30_t02_cancel_isolation::" TIMEOUT 120)

add_executable(test_r30_t02_working_set test_r30_t02_working_set.cpp)
target_link_libraries(test_r30_t02_working_set PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_operators
  GDAL::GDAL
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r30_t02_working_set)
target_include_directories(test_r30_t02_working_set PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_working_set TEST_PREFIX "test_r30_t02_working_set::")

add_executable(test_r30_t02_real_e2e test_r30_t02_real_e2e.cpp)
target_link_libraries(test_r30_t02_real_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r30_t02_real_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r30_t02_real_e2e PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r30_t02_real_e2e TEST_PREFIX "test_r30_t02_real_e2e::" TIMEOUT 600 LABELS SLOW)

if(TARGET Qt6::Network)
  add_executable(test_r30_t02_session_identity test_r30_t02_session_identity.cpp)
  target_link_libraries(test_r30_t02_session_identity PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Network
    sicnu_operators
    ${OpenCV_LIBS}
  )
  target_include_directories(test_r30_t02_session_identity PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r30_t02_session_identity TEST_PREFIX "test_r30_t02_session_identity::" TIMEOUT 180)
endif()

# R29-T01 WP10: the three science scenarios (scenario 2 lives in
# test_r29_t01_real_multi_infer / test_r29_t01_multi_feather).
add_executable(test_r29_t01_science_scenarios test_r29_t01_science_scenarios.cpp)
target_link_libraries(test_r29_t01_science_scenarios PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Sicnu::experiment
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_r29_t01_science_scenarios PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_science_scenarios TEST_PREFIX "test_r29_t01_science_scenarios::")

add_executable(test_p1_core_regressions test_p1_core_regressions.cpp)
target_link_libraries(test_p1_core_regressions PRIVATE Catch2::Catch2WithMain qgis_core)
if(WITH_EPT)
  target_compile_definitions(test_p1_core_regressions PRIVATE P1_TEST_EPT)
endif()
target_include_directories(test_p1_core_regressions PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_p1_core_regressions)

add_test(NAME test_catch_forwarding
  COMMAND ${CMAKE_COMMAND}
    -DWRAPPER=${CMAKE_SOURCE_DIR}/cmake/SicnuCatchAddTests.cmake
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/catch_forwarding
    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_catch_forwarding.cmake)
# X-BUILD-01-F05: the script test ran without any timeout — a wedged
# execute_process inside it held the whole ctest queue forever.
set_tests_properties(test_catch_forwarding PROPERTIES TIMEOUT 120)

# ── R30-T07 (experiment reproduction / Studio / teaching) registration block ─
# Core leaf regressions: atomic bounded session IO, typed metric cells and
# bounded paging, submitted-design identity, ledger object/course checks,
# durable teaching drafts and guarded local feedback delivery. Qt Core only —
# no QGIS GUI host, no shell target needed.
add_executable(test_r30_t07_core
  test_r30_t07_core.cpp
)
target_link_libraries(test_r30_t07_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment_studio
  Sicnu::study
  Sicnu::teaching
  Sicnu::teaching_admin
  Sicnu::Platform
  Sicnu::experiment
)
target_include_directories(test_r30_t07_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r30_t07_core)
set_target_properties(test_r30_t07_core PROPERTIES AUTOMOC OFF)
sicnu_discover_tests(test_r30_t07_core TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r30_t07_core::")

# GUI wiring regressions: real dock controls, real stores and real label
# schemas. Only the two T07-owned UI translation units are compiled in.
add_executable(test_r30_t07_gui
  test_r30_t07_gui.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
)
target_link_libraries(test_r30_t07_gui PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r30_t07_gui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  Sicnu::experiment_studio
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r30_t07_gui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r30_t07_gui)
set_target_properties(test_r30_t07_gui PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r30_t07_gui TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r30_t07_gui::")
target_link_libraries(test_r30_t07_gui PRIVATE
  test_fixture_experiment_studio
)

# ── end R30-T07 registration block ─────────────────────────────────────────

# ── R31-T01 compute/data/execution result-contract registration block ──
add_executable(test_r31_t01_result_semantics test_r31_t01_result_semantics.cpp)
target_link_libraries(test_r31_t01_result_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_r31_t01_result_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r31_t01_result_semantics)
sicnu_discover_tests(test_r31_t01_result_semantics TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r31_t01_result_semantics::")
sicnu_add_test(test_r31_t01_workflow_resume TEST_PREFIX "test_r31_t01_workflow_resume::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r31_t01_workflow_resume PRIVATE sicnu_runtime Qt6::Test)
if(TARGET Qt6::Network)
  add_executable(test_r31_t01_model_identity test_r31_t01_model_identity.cpp)
  target_link_libraries(test_r31_t01_model_identity PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Network
    sicnu_operators
    ${OpenCV_LIBS}
  )
  target_include_directories(test_r31_t01_model_identity PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r31_t01_model_identity TEST_PREFIX "test_r31_t01_model_identity::" TIMEOUT 180)
endif()
sicnu_add_test(test_r31_t01_vrt_reuse TEST_PREFIX "test_r31_t01_vrt_reuse::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r31_t01_vrt_reuse PRIVATE sicnu_data qgis_core GDAL::GDAL)
sicnu_add_test(test_r31_t01_vrt_nodata TEST_PREFIX "test_r31_t01_vrt_nodata::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r31_t01_vrt_nodata PRIVATE sicnu_data qgis_core GDAL::GDAL)
sicnu_add_test(test_r31_t01_sampling_admission TEST_PREFIX "test_r31_t01_sampling_admission::" TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_r31_t01_sampling_admission PRIVATE qgis_analysis GDAL::GDAL Qt6::Core)
# R31-T01 WP04: output identity across commit / cache-hit — reconcile
# convergence for externally-broken records, unchanged-hit stability, kind
# refusal, and the finalize-manifest content gate on marker hits.
add_executable(test_r31_t01_output_recovery test_r31_t01_output_recovery.cpp)
target_link_libraries(test_r31_t01_output_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_r31_t01_output_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r31_t01_output_recovery)
sicnu_discover_tests(test_r31_t01_output_recovery TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_r31_t01_output_recovery::")
# ── end R31-T01 registration block ──

# ── R30-T06: Qt/QGIS workbench + cartography (F1 group zoom, F2 history parity) ──
# Track-owned targets only; no existing target is renamed or reformatted.
add_executable(test_r30_t06_history_action_parity
  test_r30_t06_history_action_parity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
)
target_link_libraries(test_r30_t06_history_action_parity PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r30_t06_history_action_parity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  sicnu_workflow
  sicnu_data
)
target_include_directories(test_r30_t06_history_action_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r30_t06_history_action_parity PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r30_t06_history_action_parity TIMEOUT 120 TEST_PREFIX "test_r30_t06_history::")

qt_add_executable(test_r30_t06_group_zoom
  test_r30_t06_group_zoom.cpp
)

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r30_t06_group_zoom PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  GDAL::GDAL
)
target_include_directories(test_r30_t06_group_zoom PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t06_group_zoom TIMEOUT 120 TEST_PREFIX "test_r30_t06_group::")

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_layer_tree_menu
)
# Managed Python tasks through the real product MCP/TaskCenter/asset seam.
add_executable(test_python_agent_mvp
  test_python_agent_mvp.cpp
)
target_link_libraries(test_python_agent_mvp PRIVATE
  Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets
  qgis_core qgis_gui sicnu_processing sicnu_task_center sicnu_data
  sicnu_agent sicnu_operators Sicnu::experiment Sicnu::experiment_bridge
  Sicnu::agent_ops GDAL::GDAL
)
target_include_directories(test_python_agent_mvp PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_agent_mvp PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# #2106: CI executes this binary directly as build/test_python_agent_mvp;
# without an explicit output directory it lands in <build>/tests/ and the
# step cannot find it. The 15-minute TIMEOUT is minutes-scale coverage, so
# its discovered cases carry the SLOW tier label instead of default FAST.
set_target_properties(test_python_agent_mvp PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
set_target_properties(test_python_agent_mvp PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_python_agent_mvp TIMEOUT 900 LABELS SLOW TEST_PREFIX "test_python_agent_mvp::")

target_link_libraries(test_python_agent_mvp PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# #2106: 2200 s is a full-scale session — LONG_RUN tier per TEST_INFRA.md.
sicnu_add_test(test_python_agent_gui_delivery TIMEOUT 2200 LABELS LONG_RUN RUN_SERIAL TRUE TEST_PREFIX "python_gui::")
target_link_libraries(test_python_agent_gui_delivery PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language)
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
# pi-p4-p5-acceptance-default: the staged host-Node Pi acceptance fixture needs
# the same staged-prefix inputs as test_r31_t02_gui (source dir, recipe digest,
# host node path).
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}")
# pi-sdk-1-10-and-fixture-sync: the acceptance fixture reads the pinned Pi
# versions from their single sources at configure time (pi/product-runtime/
# version.mjs exports; vendor/node/runtime.lock.json) instead of drifted
# literals. An unparsable pin fails the configure, and CMAKE_CONFIGURE_DEPENDS
# re-runs it when either source moves.
file(READ "${CMAKE_SOURCE_DIR}/pi/product-runtime/version.mjs" _sicnu_pi_fixture_version_mjs)
string(REGEX MATCH "PI_VERSION = \"([0-9]+\\.[0-9]+\\.[0-9]+)\"" _sicnu_pi_fixture_version_match "${_sicnu_pi_fixture_version_mjs}")
if(NOT _sicnu_pi_fixture_version_match)
  message(FATAL_ERROR "Cannot read the pinned Pi version from pi/product-runtime/version.mjs")
endif()
file(READ "${CMAKE_SOURCE_DIR}/vendor/node/runtime.lock.json" _sicnu_pi_fixture_node_lock)
string(JSON _sicnu_pi_fixture_node_version GET "${_sicnu_pi_fixture_node_lock}" node_version)
if(NOT _sicnu_pi_fixture_node_version)
  message(FATAL_ERROR "Cannot read the pinned Node version from vendor/node/runtime.lock.json")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/pi/product-runtime/version.mjs"
  "${CMAKE_SOURCE_DIR}/vendor/node/runtime.lock.json")
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  # REGEX MATCH stores the whole match; the pinned literal is group 1.
  SICNU_PI_SDK_VERSION="${CMAKE_MATCH_1}"
  SICNU_PI_NODE_VERSION="${_sicnu_pi_fixture_node_version}")
find_program(_p4_acceptance_host_node NAMES node)
if(_p4_acceptance_host_node)
  file(TO_CMAKE_PATH "${_p4_acceptance_host_node}" _p4_acceptance_host_node_path)
  target_compile_definitions(test_python_agent_gui_delivery PRIVATE
    SICNU_TEST_HOST_NODE_EXECUTABLE="${_p4_acceptance_host_node_path}")
endif()
add_dependencies(test_python_agent_gui_delivery sicnu_i18n)

# pi-sdk-1-12-and-acceptance-closure-202612: the P5 visible-row harness
# (result-card show-on-map click, application-level exit/reopen, bilingual
# error dialog and Python task titles) is phase-selected per process via
# SICNU_PI_P5_VISIBLE_* env vars; the release probe drives it as the extra
# per-language delivery processes and enforces its screenshot inventory.
# Same staged-prefix and pinned-version inputs as the four-way harness above.
sicnu_add_test(test_pi_p5_visible_rows TIMEOUT 2200 LABELS LONG_RUN RUN_SERIAL TRUE TEST_PREFIX "visible_rows::")
# The show-on-map proof constructs a real ActiveViewHost and the task-title
# proof the real Task Center (RsJobPanel). Both live in the app shell static
# library the product executable links (sicnu_geo_rs_shell) — the SAME link
# test_workbench_full_shell_lifecycle uses, no embedded TU copy; the project
# data/display authorities come from Sicnu::qgis_display.
target_link_libraries(test_pi_p5_visible_rows PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language Sicnu::qgis_display sicnu_geo_rs_shell)
target_compile_definitions(test_pi_p5_visible_rows PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations"
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}"
  SICNU_PI_SDK_VERSION="${CMAKE_MATCH_1}"
  SICNU_PI_NODE_VERSION="${_sicnu_pi_fixture_node_version}")
add_dependencies(test_pi_p5_visible_rows sicnu_i18n)

add_executable(test_python_runtime_selection test_python_runtime_selection.cpp)
target_link_libraries(test_python_runtime_selection PRIVATE
  Catch2::Catch2WithMain sicnu_operators Qt6::Core)
sicnu_discover_tests(test_python_runtime_selection TIMEOUT 30 TEST_PREFIX "python_runtime::")

add_test(NAME test_python_runtime_packaging
  COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_python_runtime_packaging.py")
set_tests_properties(test_python_runtime_packaging PROPERTIES TIMEOUT 30 LABELS FAST)

# pi-p4-p5-acceptance-default: real-model P4 gate. Default-skip (exit 0 with a
# skip message) unless SICNU_PI_P4_REAL=1; a gated run drives one real-model
# acceptance pass through scripts/pi_p4_acceptance.py.
add_test(NAME test_pi_p4_real_model
  COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_pi_p4_real_model.py")
set_tests_properties(test_pi_p4_real_model PROPERTIES TIMEOUT 3600 LABELS LONG_RUN RUN_SERIAL TRUE)

if(Python_EXECUTABLE)
  add_executable(test_python_process_limits test_python_process_limits.cpp)
  target_link_libraries(test_python_process_limits PRIVATE Catch2::Catch2WithMain sicnu_sdk)
  file(TO_CMAKE_PATH "${Python_EXECUTABLE}" _python_mvp_interpreter)
  target_compile_definitions(test_python_process_limits PRIVATE SICNU_TEST_PYTHON_EXECUTABLE="${_python_mvp_interpreter}")
  sicnu_discover_tests(test_python_process_limits TIMEOUT 60 TEST_PREFIX "test_python_process_limits::")
endif()

# R31-T03 WP02/WP16/WP18 — desktop workbench, post-process cancellation and
# bilingual guide. Independent target block; no existing block is modified.
add_executable(test_r31_t03_desktop_delivery
  test_r31_t03_desktop_delivery.cpp
)
target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  Sicnu::qgis_display
  Sicnu::Geospatial
  GDAL::GDAL
  sicnu_ui_language
)
target_include_directories(test_r31_t03_desktop_delivery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r31_t03_desktop_delivery PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
set_target_properties(test_r31_t03_desktop_delivery PROPERTIES AUTOMOC ON)
sicnu_link_jsoncpp(test_r31_t03_desktop_delivery)
add_dependencies(test_r31_t03_desktop_delivery sicnu_i18n)
sicnu_discover_tests(test_r31_t03_desktop_delivery
  TIMEOUT 300 LABELS SLOW RUN_SERIAL TRUE
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r31_t03_desktop_delivery::")

target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_r31_t03_post_process_cancel
  test_r31_t03_post_process_cancel.cpp
  test_r31_t03_post_process_cancel_main.cpp
)
target_link_libraries(test_r31_t03_post_process_cancel PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_r31_t03_post_process_cancel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r31_t03_post_process_cancel PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r31_t03_post_process_cancel
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r31_t03_post_process_cancel::")

target_link_libraries(test_r31_t03_post_process_cancel PRIVATE
  test_fixture_dialog_forms
)

add_test(NAME test_r31_t03_guide_packaging
  COMMAND "${Python_EXECUTABLE}"
          "${CMAKE_SOURCE_DIR}/tests/test_r31_t03_guide_packaging.py"
          --source-dir "${CMAKE_SOURCE_DIR}"
          --binary-dir "${CMAKE_BINARY_DIR}"
          --manifest "${CMAKE_BINARY_DIR}/r31_t03_guide_manifest.json")
set_tests_properties(test_r31_t03_guide_packaging PROPERTIES
  TIMEOUT 60 LABELS FAST)

# R32-T06 WP05/WP06: chart-spec shape validation and non-spatial symbology
# refusal, exercised through the real registry, the real renderer and real PNG
# output.
qt_add_executable(test_r32_t06_chart_and_symbology
  test_r32_t06_chart_and_symbology.cpp
)
target_link_libraries(test_r32_t06_chart_and_symbology PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_r32_t06_chart_and_symbology PRIVATE jsoncpp)
endif()
target_include_directories(test_r32_t06_chart_and_symbology PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r32_t06_chart_and_symbology
  TIMEOUT 180
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r32_t06_")

# R32-T06 WP03 (#2083): the disabled-command reason must resolve through the
# context lupdate emitted, checked against the catalog the product builds.
# Compiles the pure availability layer directly (same recipe as
# test_selection_context) so the case stays cheap and self-contained.
add_executable(test_r32_t06_selection_context_i18n
  test_r32_t06_selection_context_i18n.cpp
)

target_link_libraries(test_r32_t06_selection_context_i18n PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r32_t06_selection_context_i18n PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_r32_t06_selection_context_i18n PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r32_t06_selection_context_i18n PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations"
)
set_target_properties(test_r32_t06_selection_context_i18n PROPERTIES AUTOMOC ON)
add_dependencies(test_r32_t06_selection_context_i18n sicnu_i18n)
sicnu_discover_tests(test_r32_t06_selection_context_i18n
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r32_t06_i18n::")

# R31-T02 Pi, managed Python & agent product closure verification tests.
sicnu_add_test(test_r31_t02_core TEST_PREFIX "r31_t02::")
target_link_libraries(test_r31_t02_core PRIVATE sicnu_sdk GDAL::GDAL Qt6::Network)
if(Python_EXECUTABLE)
  file(TO_CMAKE_PATH "${Python_EXECUTABLE}" _r31_t02_python_exe)
  target_compile_definitions(test_r31_t02_core PRIVATE SICNU_TEST_PYTHON_EXECUTABLE="${_r31_t02_python_exe}")
endif()

find_program(_r31_t02_host_node NAMES node)
sicnu_add_test(test_r31_t02_gui TIMEOUT 600 LABELS SLOW RUN_SERIAL TRUE TEST_PREFIX "r31_t02_gui::")
target_link_libraries(test_r31_t02_gui PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language)
target_compile_definitions(test_r31_t02_gui PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}"
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
if(_r31_t02_host_node)
  file(TO_CMAKE_PATH "${_r31_t02_host_node}" _r31_t02_host_node_path)
  target_compile_definitions(test_r31_t02_gui PRIVATE SICNU_TEST_HOST_NODE_EXECUTABLE="${_r31_t02_host_node_path}")
endif()
add_dependencies(test_r31_t02_gui sicnu_i18n)
# ── R32-T05: Agent/Pi/managed-Python/SDK-plugin runtime regressions ──
sicnu_add_test(test_r32_t05_agent_dock TEST_PREFIX "r32_t05_dock::")
target_link_libraries(test_r32_t05_agent_dock PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)

# pi-p4-p5-acceptance-default: backend default/switchability oracle (D10/D12).
sicnu_add_test(test_agent_backend_default TIMEOUT 300 LABELS SLOW TEST_PREFIX "agent_backend::")
target_link_libraries(test_agent_backend_default PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)

# P5 release probe report contract: the Linux (.sh) and Windows (.ps1) probe
# forms must share one report schema, field set, step names and exit-code
# semantics (pi-acceptance-host-agnostic-202612 WP-C). Reads the two scripts
# as text; links no production library.
sicnu_add_source_contract_test(test_pi_p5_probe_schema)


add_executable(test_r32_t05_ops_sdk test_r32_t05_ops_sdk.cpp)
target_link_libraries(test_r32_t05_ops_sdk PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
  sicnu_sdk
  Sicnu::Geospatial
)
sicnu_discover_tests(test_r32_t05_ops_sdk TEST_PREFIX "r32_t05_ops::")

# R33-T06 WP02/WP03/WP04/WP05: preview generation identity (a file replaced
# mid-render is never cached, or answered, under the new identity), the
# non-finite display rule (±Inf/NaN are display misses, never range inputs)
# and the bounded pending-request contract under a selection burst.
# Compiles the service directly — same pattern as test_asset_preview_service —
# so the target does not pull the whole application.
add_executable(test_r33_t06_preview_identity
  test_r33_t06_preview_identity.cpp
)
target_link_libraries(test_r33_t06_preview_identity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Concurrent
  qgis_core
  qgis_gui
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_r33_t06_preview_identity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t06_preview_identity PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t06_preview_identity)

target_link_libraries(test_r33_t06_preview_identity PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── R33-T02: model runtime admission & wire typing boundaries ──
# WP01: GPU session pool checked admission (Qt-free leaf, fake backend).
sicnu_add_test(test_r33_t02_gpu_pool_budget TEST_PREFIX "r33_t02_gpu::" TIMEOUT 120)
target_link_libraries(test_r33_t02_gpu_pool_budget PRIVATE sicnu_runtime)

# WP09/WP10: provider wire protocol typing + pre-decode admission, verified
# at the codec layer and through the real HTTP loopback / Python worker
# consumers (same registry seam as test_provider_http/python).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r33_t02_wire_admission test_r33_t02_wire_admission.cpp)
    target_link_libraries(test_r33_t02_wire_admission PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        Qt6::Network
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r33_t02_wire_admission)
    target_include_directories(test_r33_t02_wire_admission PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r33_t02_wire_admission TEST_PREFIX "r33_t02_wire::" SKIP_RETURN_CODE 77)
endif()

# ── R33-T05: AgentOps/Mission persistence, recovery and delivery gates ──
# Four self-contained targets; each pins one first-batch work package
# (WP02 paging contract, WP05/WP06 journal seq + compaction evidence,
# WP08/WP09 bounded sidecar reads + same-byte last-good, WP11/WP13 fault
# redaction + claim trust gates).

# WP02: Qt model contract under QAbstractItemModelTester (Qt Core + Test).
add_executable(test_r33_t05_mission_paging
  test_r33_t05_mission_paging.cpp
)
target_link_libraries(test_r33_t05_mission_paging PRIVATE
  Catch2::Catch2WithMain
  test_fixture_workbench_shell
  Qt6::Core
  Qt6::Test
)
target_include_directories(test_r33_t05_mission_paging PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t05_mission_paging PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t05_mission_paging TEST_PREFIX "r33_t05_paging::")

# Standalone Qt-tester reproduction also lives at
# tests/probes/r33_t05_modeltester (out-of-tree cmake). Building the same
# TU here puts it in compile_commands.json so the changed-file clang-tidy
# lane can resolve <QAbstractItemModelTester>. Not registered with ctest:
# the probe is a manual repro and some modes intentionally abort.
add_executable(r33_t05_modeltester_probe
  probes/r33_t05_modeltester/main.cpp)
target_link_libraries(r33_t05_modeltester_probe PRIVATE
  Qt6::Core
  Qt6::Test
)

# WP05/WP06: journal seq-space edges and compaction evidence (pure C++).
add_executable(test_r33_t05_journal_bounds test_r33_t05_journal_bounds.cpp)
target_link_libraries(test_r33_t05_journal_bounds PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_r33_t05_journal_bounds TEST_PREFIX "r33_t05_journal::")

# WP08/WP09: bounded sidecar reads + last-good same-byte rotation (same
# source pairing as test_mission_runtime_store).
add_executable(test_r33_t05_sidecar_recovery
  test_r33_t05_sidecar_recovery.cpp
)

target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE jsoncpp)
endif()
target_include_directories(test_r33_t05_sidecar_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t05_sidecar_recovery PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t05_sidecar_recovery TEST_PREFIX "r33_t05_sidecar::")

# WP11/WP13: fault-slot redaction + delivery claim trust gates.
add_executable(test_r33_t05_redaction_delivery test_r33_t05_redaction_delivery.cpp)
target_link_libraries(test_r33_t05_redaction_delivery PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
)
sicnu_discover_tests(test_r33_t05_redaction_delivery TEST_PREFIX "r33_t05_redact::")

# ── BEGIN R35-T05 ────────────────────────────────────────────────────────────
# R35-T05 (agent runtime) append-only block: request identity and input bounds
# on the worker daemon / SHM channel (per-call proxy ids, strict complete-line
# UTF-8, header-authoritative shm mount, JSON reply budget) and the SSE
# transport tail bound. The C++ bounds test mirrors the r28-t03 SHM gates.
add_executable(test_r35_t05_agent_runtime_bounds test_r35_t05_agent_runtime_bounds.cpp)
target_link_libraries(test_r35_t05_agent_runtime_bounds PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_python_isolated
)
target_include_directories(test_r35_t05_agent_runtime_bounds PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t05_agent_runtime_bounds TEST_PREFIX "r35_t05_bounds::")

if(Python_EXECUTABLE)
  add_test(NAME r35_t05_worker_daemon_identity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r35_t05_worker_daemon_identity.py)
  set_tests_properties(r35_t05_worker_daemon_identity PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r35_t05_worker_daemon_identity)
endif()
# ── END R35-T05 ──────────────────────────────────────────────────────────────
# R35-T01 WP02–WP06: PCA/MNF parameter domains, MAD uninformative states,
# VCA valid-spectrum set, PPI exactly-requested contract, FCLS finite QA rows.
add_executable(test_r35_t01_science_validity test_r35_t01_science_validity.cpp)
target_link_libraries(test_r35_t01_science_validity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r35_t01_science_validity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t01_science_validity TEST_PREFIX "r35_t01_science::")

# R35-T01 WP01: Landsat C2L2 SR_Bn band identity binds MTL reflectance stamps.
add_executable(test_r35_t01_landsat_affine test_r35_t01_landsat_affine.cpp)
target_link_libraries(test_r35_t01_landsat_affine PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r35_t01_landsat_affine PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t01_landsat_affine TEST_PREFIX "r35_t01_landsat::")

# Presentation-only composer: intentionally independent of QGIS / execution.
add_executable(test_agent_prompt_edit test_agent_prompt_edit.cpp)
set_target_properties(test_agent_prompt_edit PROPERTIES AUTOMOC ON)
target_include_directories(test_agent_prompt_edit PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_agent_prompt_edit PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME test_agent_prompt_edit COMMAND test_agent_prompt_edit)
set_tests_properties(test_agent_prompt_edit PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "FAST" TIMEOUT 30)

# Tool feedback is read-only and independently testable without a model/host.
add_executable(test_agent_tool_call_card test_agent_tool_call_card.cpp)
set_target_properties(test_agent_tool_call_card PROPERTIES AUTOMOC ON)
target_include_directories(test_agent_tool_call_card PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_agent_tool_call_card PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME test_agent_tool_call_card COMMAND test_agent_tool_call_card)
set_tests_properties(test_agent_tool_call_card PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "FAST" TIMEOUT 30)

# =========================================================================
# tier=platform lane (#1682, goal-01 foundation-hardening R1).
#
# Selected by `ctest -L tier=platform` from the windows-test-tier job in
# ci.yml and the macos-test-tier job in platform-tests-optin.yml. Registered
# as MONOLITHIC aliases on purpose: catch_discover_tests' TEST_PROPERTIES
# channel splits an escaped multi-label value when it generates the per-case
# file (the additive label lands as a separate token — verified in R1), while
# add_test + set_tests_properties sets LABELS exactly. The per-case
# discovery above is untouched, so existing lanes and case-name regexes keep
# working; the aliases are additive and bounded to five cross-platform-
# sensitive binaries.
# =========================================================================
function(sicnu_add_platform_tier_alias NAME)
  add_test(NAME platform_tier_${NAME} COMMAND ${NAME})
  set_tests_properties(platform_tier_${NAME} PROPERTIES
    LABELS "SLOW;tier=platform"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600)
  # Parity with sicnu_discover_tests: sanitizer lanes suppress leak checks on
  # discovered cases; the aliases must not diverge (review P2-2).
  if(ENABLE_SANITIZERS)
    set_tests_properties(platform_tier_${NAME} PROPERTIES
      ENVIRONMENT_MODIFICATION "LSAN_OPTIONS=set:detect_leaks=0")
  endif()
endfunction()
sicnu_add_platform_tier_alias(test_platform_portability)
sicnu_add_platform_tier_alias(test_portability_source_contract)
sicnu_add_platform_tier_alias(test_plugin_host_process)
sicnu_add_platform_tier_alias(test_workflow_run_lock_r4)
target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_atomic_fs
)

sicnu_add_platform_tier_alias(test_agent_ops_ui_smoke)
# #2833: without this alias the macOS tier3 step never executed the 12
# cli_batch cases — the ctest regex matched a Catch2 TAG, not any test name.
sicnu_add_platform_tier_alias(test_cli_batch_manifest)

# =========================================================================
# goal-01 foundation-hardening (R2+): swarm P2 regression cases, issue #2163
# family. One binary per topic family; each case pins the master defect it
# contradicts (red) and the fixed contract (green). See
# .planning/foundation-hardening-202612/EVIDENCE.md for the round ledger.
# =========================================================================
add_executable(test_agent_swarm_p2_data_platform test_agent_swarm_p2_data_platform.cpp)
target_link_libraries(test_agent_swarm_p2_data_platform PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  Sicnu::dataset
  Sicnu::experiment
  SQLite::SQLite3
)
target_include_directories(test_agent_swarm_p2_data_platform PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_data_platform PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_data_platform TEST_PREFIX "test_agent_swarm_p2_data_platform::")

add_executable(test_agent_swarm_p2_harness test_agent_swarm_p2_harness.cpp)
target_link_libraries(test_agent_swarm_p2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
sicnu_link_jsoncpp(test_agent_swarm_p2_harness)
target_include_directories(test_agent_swarm_p2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_harness PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_harness TEST_PREFIX "test_agent_swarm_p2_harness::")

add_executable(test_agent_swarm_p2_spatial_tools test_agent_swarm_p2_spatial_tools.cpp)
target_link_libraries(test_agent_swarm_p2_spatial_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_agent_swarm_p2_spatial_tools)
target_include_directories(test_agent_swarm_p2_spatial_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_spatial_tools PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_spatial_tools TEST_PREFIX "test_agent_swarm_p2_spatial_tools::")

add_executable(test_agent_swarm_p2_agentbench test_agent_swarm_p2_agentbench.cpp)
target_link_libraries(test_agent_swarm_p2_agentbench PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agent_swarm_p2_agentbench)
target_include_directories(test_agent_swarm_p2_agentbench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_agentbench PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_agentbench TEST_PREFIX "test_agent_swarm_p2_agentbench::")

add_executable(test_agent_swarm_p2_tool_catalog test_agent_swarm_p2_tool_catalog.cpp)
target_link_libraries(test_agent_swarm_p2_tool_catalog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_agent_swarm_p2_tool_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_tool_catalog PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_tool_catalog TEST_PREFIX "test_agent_swarm_p2_tool_catalog::")

add_executable(test_processing_swarm_p2_registration test_processing_swarm_p2_registration.cpp)
target_link_libraries(test_processing_swarm_p2_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_processing_swarm_p2_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_registration PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_registration TEST_PREFIX "test_processing_swarm_p2_registration::")

add_executable(test_processing_swarm_p2_otb test_processing_swarm_p2_otb.cpp)
target_link_libraries(test_processing_swarm_p2_otb PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_otb PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_otb PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_otb TEST_PREFIX "test_processing_swarm_p2_otb::")

add_executable(test_processing_swarm_p2_cli test_processing_swarm_p2_cli.cpp)
target_link_libraries(test_processing_swarm_p2_cli PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_cli PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_cli TEST_PREFIX "test_processing_swarm_p2_cli::")

add_executable(test_operators_swarm_p2_model_catalog test_operators_swarm_p2_model_catalog.cpp)
target_link_libraries(test_operators_swarm_p2_model_catalog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_operators_swarm_p2_model_catalog)
target_include_directories(test_operators_swarm_p2_model_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_model_catalog PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_model_catalog TEST_PREFIX "test_operators_swarm_p2_model_catalog::")

add_executable(test_knowledge_schema_drift test_knowledge_schema_drift.cpp)
target_link_libraries(test_knowledge_schema_drift PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_knowledge_schema_drift)
target_include_directories(test_knowledge_schema_drift PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_knowledge_schema_drift PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_knowledge_schema_drift TEST_PREFIX "knowledge_drift::")

add_executable(test_operators_swarm_p2_schema test_operators_swarm_p2_schema.cpp)
target_link_libraries(test_operators_swarm_p2_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_operators_swarm_p2_schema)
target_include_directories(test_operators_swarm_p2_schema PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_schema PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_schema TEST_PREFIX "test_operators_swarm_p2_schema::")

add_executable(test_operators_swarm_p2_misc test_operators_swarm_p2_misc.cpp)
target_link_libraries(test_operators_swarm_p2_misc PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_operators_swarm_p2_misc)
target_include_directories(test_operators_swarm_p2_misc PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_misc PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_misc TEST_PREFIX "test_operators_swarm_p2_misc::")

add_executable(test_processing_swarm_p2_sar test_processing_swarm_p2_sar.cpp)
target_link_libraries(test_processing_swarm_p2_sar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_processing_swarm_p2_sar)
target_include_directories(test_processing_swarm_p2_sar PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_sar PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_sar TEST_PREFIX "test_processing_swarm_p2_sar::")

add_executable(test_agent_swarm_p2_tools test_agent_swarm_p2_tools.cpp)
target_link_libraries(test_agent_swarm_p2_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_agent_swarm_p2_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_tools PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_tools TEST_PREFIX "test_agent_swarm_p2_tools::")

add_executable(test_processing_swarm_p2_vector test_processing_swarm_p2_vector.cpp)
target_link_libraries(test_processing_swarm_p2_vector PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_vector PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_vector PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_vector TEST_PREFIX "test_processing_swarm_p2_vector::")

add_executable(test_agent_swarm_p2_mapspec test_agent_swarm_p2_mapspec.cpp)
target_link_libraries(test_agent_swarm_p2_mapspec PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
sicnu_link_jsoncpp(test_agent_swarm_p2_mapspec)
target_include_directories(test_agent_swarm_p2_mapspec PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_mapspec PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_mapspec TEST_PREFIX "test_agent_swarm_p2_mapspec::")

add_executable(test_app_swarm_p2_georef test_app_swarm_p2_georef.cpp)
target_link_libraries(test_app_swarm_p2_georef PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_p2_georef PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_app_swarm_p2_georef PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_app_swarm_p2_georef TEST_PREFIX "test_app_swarm_p2_georef::")

add_executable(test_processing_swarm_p2_r8 test_processing_swarm_p2_r8.cpp)
target_link_libraries(test_processing_swarm_p2_r8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_processing_swarm_p2_r8)
target_include_directories(test_processing_swarm_p2_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_r8 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_r8 TEST_PREFIX "test_processing_swarm_p2_r8::")

add_executable(test_geospatial_swarm_p2_probe test_geospatial_swarm_p2_probe.cpp)
target_link_libraries(test_geospatial_swarm_p2_probe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
)
sicnu_link_jsoncpp(test_geospatial_swarm_p2_probe)
target_include_directories(test_geospatial_swarm_p2_probe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_geospatial_swarm_p2_probe PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_geospatial_swarm_p2_probe TEST_PREFIX "test_geospatial_swarm_p2_probe::")

add_executable(test_geospatial_swarm_p2_products test_geospatial_swarm_p2_products.cpp)
target_link_libraries(test_geospatial_swarm_p2_products PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
)
sicnu_link_jsoncpp(test_geospatial_swarm_p2_products)
target_include_directories(test_geospatial_swarm_p2_products PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_geospatial_swarm_p2_products PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_geospatial_swarm_p2_products TEST_PREFIX "test_geospatial_swarm_p2_products::")

# Issue sweep 2026-12-07: analysis-cluster regression cases (cluster W1-07).
# Registration cloned from test_segment_features (same libraries/includes).
add_executable(test_analysis_swarm_w1_07 test_analysis_swarm_w1_07.cpp)
target_link_libraries(test_analysis_swarm_w1_07 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_analysis_swarm_w1_07 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
if(SICNU_HAS_OPENCV)
  target_link_libraries(test_analysis_swarm_w1_07 PRIVATE ${OpenCV_LIBS})
  target_include_directories(test_analysis_swarm_w1_07 PRIVATE ${OpenCV_INCLUDE_DIRS})
endif()
sicnu_discover_tests(test_analysis_swarm_w1_07)

# Issue sweep 2026-12-07: agent/cartography regression cases (cluster W1-04).
# Libraries mirror test_mapspec (its cartography fixture) with Catch2WithMain.
add_executable(test_agent_swarm_w1_04 test_agent_swarm_w1_04.cpp app_swarm_main.cpp)
set_target_properties(test_agent_swarm_w1_04 PROPERTIES AUTOMOC ON)
target_compile_definitions(test_agent_swarm_w1_04 PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_agent_swarm_w1_04 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
sicnu_link_jsoncpp(test_agent_swarm_w1_04)
target_include_directories(test_agent_swarm_w1_04 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/agent
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_agent_swarm_w1_04)

# Issue sweep 2026-12-07: app-cluster regression cases (cluster W1-08).
# Registration cloned from test_app_swarm_p2_georef plus the generated
# ${CMAKE_BINARY_DIR}/src/ui include that qgsmergeattributesdialog.h needs.
add_executable(test_app_swarm_w1_08 test_app_swarm_w1_08.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_08 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_08 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_08)
sicnu_discover_tests(test_app_swarm_w1_08)

# Issue sweep 2026-12-07: agent-harness regression cases (cluster W1-05).
# sicnu_add_test already links sicnu_processing / sicnu_workflow_runtime /
# qgis_core+gui and defines CMAKE_SOURCE_DIR, which the knowledge cases need.
sicnu_add_test(test_agent_swarm_w1_05)
sicnu_link_jsoncpp(test_agent_swarm_w1_05)

# Issue sweep 2026-12-07: agent recipe/capability/case data (cluster W2b-01).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_01)

# Issue sweep 2026-12-07: cartography/help/lab data (cluster W2b-02).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_02)

# Issue sweep 2026-12-07: capability and sensor profile data (cluster W2b-03).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_03)

# Issue sweep 2026-12-07: model manifest data (cluster W2b-04).
sicnu_add_source_contract_test(test_buildci_swarm_w2b_04)

# Issue sweep 2026-12-07: pi E2E/checkpoint data (cluster W2b-05).
sicnu_add_source_contract_test(test_buildci_swarm_w2b_05)

# Issue sweep 2026-12-07: gui/processing regressions (cluster W2b-06).
sicnu_add_test(test_mixed_swarm_w2b_06)

# Issue sweep 2026-12-07: app/georeferencer regression cases (cluster W1-10).
# Registration cloned from test_app_swarm_p2_georef.
add_executable(test_app_swarm_w1_10 test_app_swarm_w1_10.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_10 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_10 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_app_swarm_w1_10)
sicnu_discover_tests(test_app_swarm_w1_10)

# Issue sweep 2026-12-07: app/classification+display regression cases (W1-09).
# Registration cloned from test_r14_D_durable_writes.
add_executable(test_app_swarm_w1_09 test_app_swarm_w1_09.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_09 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_app_swarm_w1_09 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_app_swarm_w1_09)
sicnu_discover_tests(test_app_swarm_w1_09)

# Issue sweep 2026-12-07: app shell/vertextool/visual-analytics cases (W1-11).
# Registration cloned from test_app_swarm_w1_08.
add_executable(test_app_swarm_w1_11 test_app_swarm_w1_11.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_11 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_11)
sicnu_discover_tests(test_app_swarm_w1_11)

# Issue sweep 2026-12-07: app widgets/workbench/workflow cases (cluster W1-12).
# Registration cloned from test_app_swarm_w1_08 plus GDAL/SQLite (the cases use
# both directly).
add_executable(test_app_swarm_w1_12 test_app_swarm_w1_12.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_12 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_app_swarm_w1_12 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_12)
sicnu_discover_tests(test_app_swarm_w1_12)

# Issue sweep 2026-12-07: data-governance/cache cases (cluster W1-14).
# Registration mirrors test_governance_store/test_execution_fingerprint.
sicnu_add_test(test_data_swarm_w1_14 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_data_swarm_w1_14 PRIVATE
  SQLite::SQLite3
  GDAL::GDAL
)

# Issue sweep 2026-12-07: dataset/foundry/leakage/patch cases (cluster W1-15).
# Registration mirrors test_split_leakage plus SQLite (DatasetStore cases).
sicnu_add_test(test_data_swarm_w1_15 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_data_swarm_w1_15 PRIVATE
  Sicnu::dataset
  SQLite::SQLite3
  GDAL::GDAL
)

# Issue sweep 2026-12-07: experiment/explain cases (cluster W1-16).
# Registration mirrors test_swarm_fix_experiment plus the studio-export lib.
sicnu_add_test(test_mixed_swarm_w1_16 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_mixed_swarm_w1_16 PRIVATE
  Sicnu::experiment
  Sicnu::experiment_studio
  Sicnu::dataset
  SQLite::SQLite3
)

# Issue sweep 2026-12-07: faultlab/geospatial cases (cluster W1-17).
sicnu_add_test(test_mixed_swarm_w1_17 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_mixed_swarm_w1_17 PRIVATE
  Sicnu::faultlab
  Sicnu::Geospatial
)

# Issue sweep 2026-12-07: feature-cube sidecar/band-bound cases (cluster W1-32).
sicnu_add_test(test_processing_swarm_w1_32 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_processing_swarm_w1_32 PRIVATE
  GDAL::GDAL
)

# Issue sweep 2026-12-07: projected-cell-unit conversion case (cluster W1-34).
sicnu_add_test(test_processing_swarm_w1_34 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_processing_swarm_w1_34 PRIVATE
  GDAL::GDAL
)

# Issue sweep 2026-12-08: lightweight static build/CI contract regressions.
# These suites inspect repository text/config only; linking the full processing
# stack would waste the shared build host and obscure the contract they guard.
function(sicnu_add_buildci_static_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE Catch2::Catch2WithMain Qt6::Core)
  target_compile_definitions(${NAME} PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  sicnu_discover_tests(${NAME})
endfunction()

foreach(_sicnu_w2b_test IN ITEMS
    test_buildci_swarm_w2b_07
    test_buildci_swarm_w2b_08
    test_buildci_swarm_w2b_09
    test_buildci_swarm_w2b_10
    test_buildci_swarm_w2b_11
    test_buildci_swarm_w2b_12
    test_buildci_swarm_w2b_14
    test_buildci_swarm_w2b_15
    test_buildci_swarm_w2b_16
    test_buildci_swarm_w2b_17
    test_buildci_swarm_w2b_18
    test_buildci_swarm_w2b_19
    test_buildci_swarm_w2b_20
    test_buildci_swarm_w2b_21
    test_buildci_swarm_w2b_22
    test_buildci_swarm_w2b_23
    test_buildci_swarm_w2b_24
    test_buildci_swarm_w2b_25
    test_buildci_swarm_w2b_26
    test_buildci_swarm_w2b_27
    test_buildci_swarm_w2b_28
    test_buildci_swarm_w2b_29
    test_buildci_swarm_w2b_30
    test_buildci_swarm_w2b_31
    test_buildci_swarm_w2b_32
    test_buildci_swarm_w2b_33
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w2b_test}.cpp")
    sicnu_add_buildci_static_test(${_sicnu_w2b_test})
  endif()
endforeach()

# Issue sweep 2026-12-08: io-test registration contract case (cluster W3-23).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test_tests_swarm_w3_23.cpp")
  sicnu_add_buildci_static_test(test_tests_swarm_w3_23)
endif()

# Issue sweep 2026-12-08: longtail/Pi bridge static contract cases.
foreach(_sicnu_w4_static_test IN ITEMS
    test_mixed_swarm_w4_01
    test_data_swarm_w4_02
    test_longtail_swarm_w4_03
    test_longtail_swarm_w4_04
    test_longtail_swarm_w4_05
    test_longtail_swarm_w4_53
    test_scripts_swarm_w4_54
    test_scripts_swarm_w4_55
    test_scripts_swarm_w4_56
    test_scripts_swarm_w4_57
    test_scripts_swarm_w4_58
    test_scripts_swarm_w4_59
    test_scripts_swarm_w4_60
    test_scripts_swarm_w4_61
    test_scripts_swarm_w4_62
    test_scripts_swarm_w4_63
    test_scripts_swarm_w4_64
    test_scripts_swarm_w4_65
    test_scripts_swarm_w4_66
    test_scripts_swarm_w4_67
    test_scripts_swarm_w4_68
    test_scripts_swarm_w4_69
    test_scripts_swarm_w4_70
    test_scripts_swarm_w4_71
    test_scripts_swarm_w4_72
    test_scripts_swarm_w4_73
    test_scripts_swarm_w4_74
    test_scripts_swarm_w4_75
    test_scripts_swarm_w4_76
    test_scripts_swarm_w4_77
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w4_static_test}.cpp")
    sicnu_add_buildci_static_test(${_sicnu_w4_static_test})
  endif()
endforeach()

# #2796 executes the ELF dependency reporter against corrupt bundles: the
# script itself is the seam under test (fixture ELF files + real binary).
add_executable(test_scripts_ocr_p1_2796 test_scripts_ocr_p1_2796.cpp)
target_link_libraries(test_scripts_ocr_p1_2796 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_scripts_ocr_p1_2796 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_scripts_ocr_p1_2796 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scripts_ocr_p1_2796)

# W4-57 executes the generator binary rather than only scanning its source.
if(TARGET test_scripts_swarm_w4_57 AND TARGET capability_knowledge_tool)
  add_dependencies(test_scripts_swarm_w4_57 capability_knowledge_tool)
endif()

# Issue sweep 2026-12-08: production P3 regression suites. These are
# registered lazily because swarm agents create the cluster files while the
# wave is in flight; the full-stack helper matches the existing model targets
# for the affected agent/app/analysis/operator/processing/workflow units.
foreach(_sicnu_w4_production_test IN ITEMS
    test_agent_swarm_w4_06
    test_agent_swarm_w4_07
    test_agent_swarm_w4_08
    test_agent_swarm_w4_09
    test_agent_swarm_w4_10
    test_agent_swarm_w4_11
    test_agent_swarm_w4_12
    test_agent_swarm_w4_13
    test_analysis_swarm_w4_14
    test_app_swarm_w4_15
    test_app_swarm_w4_16
    test_app_swarm_w4_17
    test_app_swarm_w4_18
    test_app_swarm_w4_19
    test_app_swarm_w4_20
    test_app_swarm_w4_21
    test_app_swarm_w4_22
    test_mixed_swarm_w4_23
    test_mixed_swarm_w4_24
    test_mixed_swarm_w4_25
    test_data_swarm_w4_26
    test_data_swarm_w4_27
    test_data_swarm_w4_28
    test_experiment_swarm_w4_29
    test_mixed_swarm_w4_30
    test_geospatial_swarm_w4_31
    test_geospatial_swarm_w4_32
    test_geospatial_swarm_w4_33
    test_mixed_swarm_w4_34
    test_operators_swarm_w4_35
    test_operators_swarm_w4_36
    test_operators_swarm_w4_37
    test_mixed_swarm_w4_38
    test_operators_swarm_w4_39
    test_mixed_swarm_w4_40
    test_mixed_swarm_w4_41
    test_processing_swarm_w4_42
    test_processing_swarm_w4_43
    test_processing_swarm_w4_44
    test_processing_swarm_w4_45
    test_processing_swarm_w4_46
    test_processing_swarm_w4_47
    test_mixed_swarm_w4_48
    test_mixed_swarm_w4_49
    test_mixed_swarm_w4_50
    test_mixed_swarm_w4_51
    test_mixed_swarm_w4_52
    test_mixed_swarm_w4_78
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w4_production_test}.cpp")
    if(_sicnu_w4_production_test STREQUAL "test_agent_swarm_w4_07")
      sicnu_add_autonomy_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test MATCHES "^(test_geospatial_swarm_w4_31|test_geospatial_swarm_w4_32|test_geospatial_swarm_w4_33|test_app_swarm_w4_17|test_app_swarm_w4_21|test_data_swarm_w4_27|test_data_swarm_w4_28)$")
      sicnu_add_io_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test MATCHES "^(test_mixed_swarm_w4_23|test_mixed_swarm_w4_24|test_mixed_swarm_w4_38|test_operators_swarm_w4_39|test_mixed_swarm_w4_40|test_processing_swarm_w4_42|test_mixed_swarm_w4_34|test_mixed_swarm_w4_41|test_processing_swarm_w4_43|test_processing_swarm_w4_47|test_mixed_swarm_w4_48|test_mixed_swarm_w4_50|test_mixed_swarm_w4_51)$")
      sicnu_add_source_contract_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_processing_swarm_w4_44")
      sicnu_add_w4_44_algorithm_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_78")
      sicnu_add_qgis_core_contract_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_49")
      sicnu_add_w4_49_mixed_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_30")
      sicnu_add_science_contract_test(${_sicnu_w4_production_test})
    else()
      sicnu_add_test(${_sicnu_w4_production_test} TIMEOUT 300 LABELS SLOW)
    endif()
  endif()
endforeach()

# Issue sweep 2026-12-08: W5 vendored core/gui P3 regression suites. These
# lanes intentionally avoid the full application/processing monolith; agents
# own production evidence while the orchestrator owns this narrow link seam.
foreach(_sicnu_w5_core_test IN ITEMS
    test_core_swarm_w5_01
    test_core_swarm_w5_02
    test_core_swarm_w5_03
    test_core_swarm_w5_04
    test_core_swarm_w5_05
    test_core_swarm_w5_06
    test_core_swarm_w5_07
    test_core_swarm_w5_08
    test_core_swarm_w5_09
    test_core_swarm_w5_10
    test_core_swarm_w5_11
    test_core_swarm_w5_12
    test_core_swarm_w5_13
    test_core_swarm_w5_14
    test_core_swarm_w5_15
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w5_core_test}.cpp")
    if(_sicnu_w5_core_test MATCHES "^(test_core_swarm_w5_02|test_core_swarm_w5_12|test_core_swarm_w5_14|test_core_swarm_w5_15)$")
      sicnu_add_source_contract_test(${_sicnu_w5_core_test})
    else()
      sicnu_add_qgis_core_contract_test(${_sicnu_w5_core_test})
    endif()
    if(_sicnu_w5_core_test STREQUAL "test_core_swarm_w5_04")
      target_link_libraries(${_sicnu_w5_core_test} PRIVATE sicnu_core)
    endif()
  endif()
endforeach()

foreach(_sicnu_w5_gui_test IN ITEMS
    test_gui_swarm_w5_16
    test_gui_swarm_w5_17
    test_gui_swarm_w5_18
    test_gui_swarm_w5_19
    test_gui_swarm_w5_20
    test_gui_swarm_w5_21
    test_gui_swarm_w5_22
    test_gui_swarm_w5_23
    test_gui_swarm_w5_24
    test_gui_swarm_w5_25
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w5_gui_test}.cpp")
    if(_sicnu_w5_gui_test MATCHES "^(test_gui_swarm_w5_17|test_gui_swarm_w5_18|test_gui_swarm_w5_19|test_gui_swarm_w5_20|test_gui_swarm_w5_22|test_gui_swarm_w5_23|test_gui_swarm_w5_24|test_gui_swarm_w5_25)$")
      sicnu_add_source_contract_test(${_sicnu_w5_gui_test})
    else()
      sicnu_add_qgis_gui_contract_test(${_sicnu_w5_gui_test})
    endif()
  endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test_mixed_swarm_w5_26.cpp")
  sicnu_add_source_contract_test(test_mixed_swarm_w5_26)
endif()

# Issue sweep 2026-12-08: W6b build-ci/script regression suites. These are
# intentionally Qt-only source-contract lanes: most findings pin deterministic
# script/CMake/data text contracts and must not link the application monolith.
# Explicit literal test names (behaviour identical to the former RANGE
# loop, with if(EXISTS) kept) so text scanners also see literal stems.
foreach(_sicnu_w6b_test IN ITEMS
    test_buildci_swarm_w6b_01 test_buildci_swarm_w6b_02 test_buildci_swarm_w6b_03 test_buildci_swarm_w6b_04
    test_buildci_swarm_w6b_06 test_buildci_swarm_w6b_07 test_buildci_swarm_w6b_08 test_buildci_swarm_w6b_12
    test_buildci_swarm_w6b_16 test_buildci_swarm_w6b_21 test_buildci_swarm_w6b_22 test_buildci_swarm_w6b_23
    test_buildci_swarm_w6b_24 test_buildci_swarm_w6b_25 test_buildci_swarm_w6b_26 test_buildci_swarm_w6b_27
    test_buildci_swarm_w6b_28 test_buildci_swarm_w6b_29 test_buildci_swarm_w6b_30 test_buildci_swarm_w6b_31
    test_buildci_swarm_w6b_32 test_buildci_swarm_w6b_33 test_buildci_swarm_w6b_34 test_buildci_swarm_w6b_35
    test_buildci_swarm_w6b_36 test_buildci_swarm_w6b_37 test_buildci_swarm_w6b_38 test_buildci_swarm_w6b_39
    test_buildci_swarm_w6b_40 test_buildci_swarm_w6b_41 test_buildci_swarm_w6b_42 test_buildci_swarm_w6b_43
    test_buildci_swarm_w6b_44 test_buildci_swarm_w6b_45 test_buildci_swarm_w6b_46 test_buildci_swarm_w6b_47
    test_buildci_swarm_w6b_48 test_buildci_swarm_w6b_49 test_buildci_swarm_w6b_50 test_buildci_swarm_w6b_51
    test_buildci_swarm_w6b_52 test_buildci_swarm_w6b_53 test_buildci_swarm_w6b_54 test_buildci_swarm_w6b_55
    test_mixed_swarm_w6b_09 test_mixed_swarm_w6b_18 test_mixed_swarm_w6b_56 test_buildcitests_swarm_w6b_10
    test_buildcitests_swarm_w6b_13 test_buildcitests_swarm_w6b_14 test_buildcitests_swarm_w6b_15 test_buildcitests_swarm_w6b_17
    test_buildcitests_swarm_w6b_19 test_buildcitests_swarm_w6b_20 test_vendored_swarm_w6b_05 test_vendored_swarm_w6b_11
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w6b_test}.cpp")
    sicnu_add_source_contract_test(${_sicnu_w6b_test})
  endif()
endforeach()

# W4 cluster-specific link augmentations. The lazy registration above uses the
# broad full-stack helper so agents do not race on central CMake; completed
# clusters with narrower or extra library requirements are patched here after
# target creation.
foreach(_sicnu_w4_agent_json_test IN ITEMS
    test_agent_swarm_w4_06
    test_agent_swarm_w4_08
    test_agent_swarm_w4_10
    test_agent_swarm_w4_11
    test_agent_swarm_w4_12
)
  if(TARGET ${_sicnu_w4_agent_json_test})
    sicnu_link_jsoncpp(${_sicnu_w4_agent_json_test})
  endif()
endforeach()

if(TARGET test_agent_swarm_w4_06)
  target_link_libraries(test_agent_swarm_w4_06 PRIVATE
    Sicnu::dataset
    Sicnu::experiment
    SQLite::SQLite3
  )
endif()

if(TARGET test_agent_swarm_w4_13)
  sicnu_link_jsoncpp(test_agent_swarm_w4_13)
  target_link_libraries(test_agent_swarm_w4_13 PRIVATE sicnu_agentbench)
endif()

if(TARGET test_analysis_swarm_w4_14)
  target_link_libraries(test_analysis_swarm_w4_14 PRIVATE
    qgis_analysis
    GDAL::GDAL
  )
  if(SICNU_HAS_OPENCV)
    target_compile_definitions(test_analysis_swarm_w4_14 PRIVATE SICNU_HAS_OPENCV=1)
    target_link_libraries(test_analysis_swarm_w4_14 PRIVATE ${OpenCV_LIBS})
    target_include_directories(test_analysis_swarm_w4_14 PRIVATE ${OpenCV_INCLUDE_DIRS})
  endif()
endif()

if(TARGET test_app_swarm_w4_15)
  target_link_libraries(test_app_swarm_w4_15 PRIVATE
    qgis_analysis
    sicnu_geo_rs_shell
  )
  target_include_directories(test_app_swarm_w4_15 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_15)
endif()

if(TARGET test_data_swarm_w4_26)
  target_link_libraries(test_data_swarm_w4_26 PRIVATE SQLite::SQLite3)
endif()

if(TARGET test_app_swarm_w4_17)
  target_link_libraries(test_app_swarm_w4_17 PRIVATE Qt6::Core)
endif()

if(TARGET test_app_swarm_w4_21)
  target_link_libraries(test_app_swarm_w4_21 PRIVATE Qt6::Core)
endif()

if(TARGET test_data_swarm_w4_27)
  target_link_libraries(test_data_swarm_w4_27 PRIVATE Sicnu::data Qt6::Core)
endif()

if(TARGET test_data_swarm_w4_28)
  target_link_libraries(test_data_swarm_w4_28 PRIVATE
    Sicnu::dataset
    SQLite::SQLite3
    Qt6::Core
  )
endif()

if(TARGET test_app_swarm_w4_16)
  target_sources(test_app_swarm_w4_16 PRIVATE
  )
  target_link_libraries(test_app_swarm_w4_16 PRIVATE qgis_analysis)
  if(TARGET qgis_app_classify)
    target_link_libraries(test_app_swarm_w4_16 PRIVATE qgis_app_classify)
  endif()
  target_link_libraries(test_app_swarm_w4_16 PRIVATE
    test_fixture_app_shell
    test_fixture_dialog
  )
  target_include_directories(test_app_swarm_w4_16 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
endif()

if(TARGET test_app_swarm_w4_19)
  target_link_libraries(test_app_swarm_w4_19 PRIVATE
    qgis_analysis
    qgis_app_georef
    GDAL::GDAL
  )
endif()

if(TARGET test_app_swarm_w4_20)
  target_link_libraries(test_app_swarm_w4_20 PRIVATE
    qgis_analysis
    sicnu_geo_rs_shell
    GDAL::GDAL
  )
  target_include_directories(test_app_swarm_w4_20 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_20)
endif()

if(TARGET test_app_swarm_w4_22)
  target_link_libraries(test_app_swarm_w4_22 PRIVATE
    sicnu_geo_rs_shell
    sicnu_temporal_timeline
    GDAL::GDAL
    Qt6::Concurrent
  )
  target_include_directories(test_app_swarm_w4_22 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_22)
endif()

if(TARGET test_mixed_swarm_w4_52)
  target_link_libraries(test_mixed_swarm_w4_52 PRIVATE sicnu_verify_adapters)
  sicnu_link_jsoncpp(test_mixed_swarm_w4_52)
endif()

if(TARGET test_app_swarm_w4_18)
  # The narrow editing units come from test_fixture_editing. Never link the
  # monolithic shell archive here: it makes ld.lld crash while decompressing
  # unrelated debug info.
  target_link_libraries(test_app_swarm_w4_18 PRIVATE
    qgis_analysis
    GDAL::GDAL
    test_fixture_editing
  )
  target_include_directories(test_app_swarm_w4_18 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_18)
endif()

if(TARGET test_geospatial_swarm_w4_31)
  target_link_libraries(test_geospatial_swarm_w4_31 PRIVATE Sicnu::Geospatial)
endif()

if(TARGET test_operators_swarm_w4_36)
  target_link_libraries(test_operators_swarm_w4_36 PRIVATE GDAL::GDAL)
  sicnu_link_jsoncpp(test_operators_swarm_w4_36)
endif()

if(TARGET test_processing_swarm_w4_45)
  target_link_libraries(test_processing_swarm_w4_45 PRIVATE
    sicnu_core
    Sicnu::Geospatial
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_processing_swarm_w4_45)
endif()

# Issue sweep 2026-12-08: script gate wiring (clusters W2b-21/W2b-22/W2b-27).
# These entries are intentionally ctest lanes rather than workflow-only steps:
# they are deterministic, local, and run in the same build-pinned Python as the
# other repository contract gates.
if(Python_EXECUTABLE)
  add_test(NAME test_curriculum_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_curriculum.py)
  set_tests_properties(test_curriculum_integrity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_curriculum_integrity)

  add_test(NAME test_lab_registry_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_lab_registry.py --strict-data)
  set_tests_properties(test_lab_registry_integrity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_lab_registry_integrity)


  add_test(NAME test_launcher_static_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_launcher_parity.py --check)
  set_tests_properties(test_launcher_static_parity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_launcher_static_parity)

  add_test(NAME test_csv_golden_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_csv_golden.py --check)
  set_tests_properties(test_csv_golden_parity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_csv_golden_parity)

  add_test(NAME test_capability_enrichment
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/capability_enrichment.py --check)
  set_tests_properties(test_capability_enrichment PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_capability_enrichment)

  if(TARGET sicnu_geo_rs)
    add_test(NAME test_mcp_stdio_contract
      COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_mcp_stdio.py
              --exe $<TARGET_FILE:sicnu_geo_rs> --timeout 90)
    set_tests_properties(test_mcp_stdio_contract PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS FAST)
    sicnu_set_test_env(test_mcp_stdio_contract)
  endif()
endif()

# Issue sweep 2026-12-08: determinism-census vocabulary gate (cluster W2b-13).
sicnu_add_test(test_buildci_swarm_w2b_13)
target_link_libraries(test_buildci_swarm_w2b_13 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_buildci_swarm_w2b_13)


# Last TEST_INCLUDE_FILES entry: stamp PYTHONHOME / LD_LIBRARY_PATH / QT_IM_MODULE
# onto every test after Catch PRE_TEST discovery has registered them (#730).
# The test-env applier was retired here (#2361): include-time stamping cannot
# reach PRE_TEST-discovered cases; the shared mods now stamp at birth inside
# the discovery wrapper's post-pass.



# Outputs management phase-2 (GOAL 05 二期 / WP-A): resources/subscribe +
# notifications/resources/* — subscription table/cap/merge-window core and
# the in-process JSON-RPC adapter. Same in-process mcp_server.cpp pattern as
# test_surface_protocol.
  add_executable(test_mcp_resources_subscribe test_mcp_resources_subscribe.cpp )
target_link_libraries(test_mcp_resources_subscribe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_resources_subscribe PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_resources_subscribe PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_resources_subscribe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_resources_subscribe PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mcp_resources_subscribe TEST_PREFIX "test_mcp_resources_subscribe::")

target_link_libraries(test_mcp_resources_subscribe PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs management phase-3 (GOAL 05 三期 / WP-B): subscription session-key
# isolation — dual instances generate distinct stdio-<pid>-<seq> keys and
# never cross-notify, one session's unsubscribe/drop leaves the other
# intact, the 64-cap is per session. Same compile recipe as
# test_mcp_resources_subscribe (the McpServer adapter TU compiled in).
  add_executable(test_mcp_resources_sessions test_mcp_resources_sessions.cpp )
target_link_libraries(test_mcp_resources_sessions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_resources_sessions PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_resources_sessions PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_resources_sessions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_resources_sessions PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mcp_resources_sessions TEST_PREFIX "test_mcp_resources_sessions::")

target_link_libraries(test_mcp_resources_sessions PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs management phase-2 (GOAL 05 二期 / WP-B): persistent reverse index
# (sicnu.output-index/1) over OutputCatalog — O(1) execution lookup,
# invalidation on mutation, stale fallback with same-frame rebuild,
# on-disk round trip. Qt Core for the JSON assertions only (same recipe as
# test_output_catalog: framework TUs compiled directly).
add_executable(test_output_catalog_index
  test_output_catalog_index.cpp
  # phase-4 (WP A): output_export now verifies archived sources via the retention core
)
target_link_libraries(test_output_catalog_index PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_catalog_index PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_catalog_index PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_catalog_index TEST_PREFIX "test_output_catalog_index::")

# Outputs management phase-2 (GOAL 05 二期 / WP-C): split-volume export
# (<name>.partNN + <name>.manifest.json) and resume from validated bytes.
# Same Qt-free recipe as test_output_catalog.
add_executable(test_output_export_split_resume
  test_output_export_split_resume.cpp
  # phase-4 (WP A): output_export now verifies archived sources via the retention core
)
target_link_libraries(test_output_export_split_resume PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_export_split_resume PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_export_split_resume PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_export_split_resume TEST_PREFIX "test_output_export_split_resume::")

# GOAL 05 WP D (#2834): split + non-native format is a typed refusal
# (EXPORT_SPLIT_FORMAT_CONFLICT) at the export seam — same Qt-free recipe.
add_executable(test_output_export_ocr_p1_2834
  test_output_export_ocr_p1_2834.cpp
)
target_link_libraries(test_output_export_ocr_p1_2834 PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_export_ocr_p1_2834 PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_export_ocr_p1_2834 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_export_ocr_p1_2834 TEST_PREFIX "test_output_export_ocr_p1_2834::")

# GOAL 05 WP D (#2795): behavioral regression for the verification-ladder
# resume identity — a stub ctest + fake build tree prove that an
# edit-and-rebuild invalidates the recorded pass. POSIX-only (shell stub;
# BASELINE §9).
add_executable(test_buildci_ocr_p1_2795
  test_buildci_ocr_p1_2795.cpp
)
target_compile_definitions(test_buildci_ocr_p1_2795 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_buildci_ocr_p1_2795 PRIVATE Catch2::Catch2WithMain Qt6::Core)
target_include_directories(test_buildci_ocr_p1_2795 PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_buildci_ocr_p1_2795 TEST_PREFIX "test_buildci_ocr_p1_2795::")

# Outputs management phase-2 (GOAL 05 二期 / WP-D): Dock outputs panel
# preview (raster thumbnail + read-only text view), row drag payload and the
# drop-to-export flow (governed-tree refusal, cooperative cancel, progress
# list). Offscreen; same recipe as test_results_panel.
qt_add_executable(test_results_panel_preview_dnd test_results_panel_preview_dnd.cpp)
target_link_libraries(test_results_panel_preview_dnd PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_results_panel_preview_dnd PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_results_panel_preview_dnd TEST_PREFIX "test_results_panel_preview_dnd::" TIMEOUT 300 LABELS SLOW)

# #2319 wave4: shared result-lattice adoption corpus — the algebra seams
# (status_lattice delegation, agent_loop aggregate, lab vacuous-grade refusal)
# plus the lattice header's own properties. Plain C++ core, no GUI paths.
sicnu_add_test(test_verification_wave4_lattice TEST_PREFIX "test_verification_wave4_lattice::")
target_link_libraries(test_verification_wave4_lattice PRIVATE sicnu_verification)
sicnu_link_jsoncpp(test_verification_wave4_lattice)


# Geospatial I/O Foundation 4.0: Qt's deferred finalizer runs qmlimportscanner at
# configure time for every executable. The test suite embeds no QML, and on the
# Windows dev/CI hosts the scanner tool can fail to initialize (0xc0000139)
# depending on DLL search-order pollution, breaking configure. No test imports
# QML, so skip the scan for every test executable (property must be set before
# the directory's deferred finalizer runs; this file's end is that point).
# JSON I/O defense-in-depth (#2862): per-site parse equivalence + depth-bomb
# typed rejection for the migrated CharReaderBuilder sites; one Catch2 TU per
# module, all selectable via `ctest -R _jsonio_sites`.
sicnu_add_test(test_agent_jsonio_sites TEST_PREFIX "test_agent_jsonio_sites::")
sicnu_link_jsoncpp(test_agent_jsonio_sites)
sicnu_add_test(test_contracts_jsonio_sites TEST_PREFIX "test_contracts_jsonio_sites::")
target_link_libraries(test_contracts_jsonio_sites PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contracts_jsonio_sites)
target_compile_definitions(test_contracts_jsonio_sites PRIVATE
  SICNU_CONTRACT_INVENTORY_BINARY="$<TARGET_FILE:contract_inventory>")
add_dependencies(test_contracts_jsonio_sites contract_inventory)
sicnu_add_io_test(test_geospatial_jsonio_sites)
sicnu_add_test(test_processing_jsonio_sites TEST_PREFIX "test_processing_jsonio_sites::")
sicnu_link_jsoncpp(test_processing_jsonio_sites)
sicnu_add_source_contract_test(test_operators_jsonio_sites)
sicnu_add_test(test_agentbench_jsonio_sites TEST_PREFIX "test_agentbench_jsonio_sites::")
target_link_libraries(test_agentbench_jsonio_sites PRIVATE Sicnu::agentbench)
sicnu_link_jsoncpp(test_agentbench_jsonio_sites)
# JSON I/O defense-in-depth R5 batch: lab / scientific_state / recipes /
# lab_pack / preflight per-site tests.
sicnu_add_test(test_lab_jsonio_sites TEST_PREFIX "test_lab_jsonio_sites::")
target_link_libraries(test_lab_jsonio_sites PRIVATE sicnu_lab_runtime)
sicnu_link_jsoncpp(test_lab_jsonio_sites)
sicnu_add_test(test_scientific_state_jsonio_sites TEST_PREFIX "test_scientific_state_jsonio_sites::")
target_link_libraries(test_scientific_state_jsonio_sites PRIVATE sicnu_scientific_state)
sicnu_link_jsoncpp(test_scientific_state_jsonio_sites)
sicnu_add_test(test_recipes_jsonio_sites TEST_PREFIX "test_recipes_jsonio_sites::")
target_link_libraries(test_recipes_jsonio_sites PRIVATE sicnu_recipes)
sicnu_link_jsoncpp(test_recipes_jsonio_sites)
sicnu_add_test(test_lab_pack_jsonio_sites TEST_PREFIX "test_lab_pack_jsonio_sites::")
target_link_libraries(test_lab_pack_jsonio_sites PRIVATE sicnu_lab_pack)
sicnu_link_jsoncpp(test_lab_pack_jsonio_sites)
sicnu_add_test(test_preflight_jsonio_sites TEST_PREFIX "test_preflight_jsonio_sites::")
target_link_libraries(test_preflight_jsonio_sites PRIVATE sicnu_preflight)
sicnu_link_jsoncpp(test_preflight_jsonio_sites)
sicnu_add_test(test_help_jsonio_sites TEST_PREFIX "test_help_jsonio_sites::")
target_link_libraries(test_help_jsonio_sites PRIVATE sicnu_help)
sicnu_link_jsoncpp(test_help_jsonio_sites)
sicnu_add_sdk_test(test_sdk_jsonio_sites TEST_PREFIX "test_sdk_jsonio_sites::")
sicnu_add_test(test_runtime_jsonio_sites TEST_PREFIX "test_runtime_jsonio_sites::")
sicnu_link_jsoncpp(test_runtime_jsonio_sites)
add_executable(test_cli_jsonio_sites test_cli_jsonio_sites.cpp)
target_link_libraries(test_cli_jsonio_sites PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_cli_agent_ops
  sicnu_agent_ops
)
target_include_directories(test_cli_jsonio_sites PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_cli_jsonio_sites TEST_PREFIX "test_cli_jsonio_sites::")
# app-layer stac_client.cpp has a Q_OBJECT wrapper class — same recipe as
# test_stac_client.cpp (compile the one source, no sicnu_app link).
add_executable(test_app_jsonio_sites
  test_app_jsonio_sites.cpp
)
target_link_libraries(test_app_jsonio_sites PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
  sicnu_processing
  sicnu_operators
  jsoncpp
)
target_include_directories(test_app_jsonio_sites PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_app_jsonio_sites PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_app_jsonio_sites TEST_PREFIX "test_app_jsonio_sites::")

target_link_libraries(test_app_jsonio_sites PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_app_jsonio_sites PRIVATE
  test_fixture_teaching
)

# Module registry gate: validates cmake/modules.json against the configured
# build graph (coverage of src/** library targets, layered acyclic depends_on,
# actual link edges ⊆ declared edges; see cmake/SicnuModules.cmake).
set(_sicnu_py_module_registry ${Python_EXECUTABLE})
if(NOT _sicnu_py_module_registry)
  set(_sicnu_py_module_registry python3)
endif()
add_test(
  NAME module_registry
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/scripts/dev/modules.py check
          --build-dir ${CMAKE_BINARY_DIR} --json
)
set_tests_properties(module_registry PROPERTIES TIMEOUT 120 LABELS FAST)
sicnu_set_test_env(module_registry)

# Include-root policy gate (ADR 0218): a module may only #include another
# module's header when that module declared it public in cmake/modules.json
# (per-module `public_headers`). scripts/dev/check_includes.py is the gate;
# the test file unit-tests the checker's rules first, then runs it on the tree.
add_test(
  NAME include_root_policy
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_include_root_policy.py
)
set_tests_properties(include_root_policy PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(include_root_policy)

# Standing phase-split gates (Phase 2-7 componentization + domain targets +
# module includes): tests/test_phase_gates.py drives the seven scripts in
# scripts/dev/ (check_phase3_assembly, check_phase4_domains,
# check_phase5_domains, check_phase6_heavy_domains, check_phase7_display_cli,
# check_domain_targets, check_module_includes), one static row each plus a
# build-graph row where supported, and fails if any row fails. The build rows
# only need the configured tree (build.ninja / compile_commands.json), not a
# completed build. Known-red rows on master are inventoried in the track's
# BASELINE.md "主干真实违规" table and owned by the include-direction track;
# run a single gate via --only <script-stem>.
add_test(
  NAME phase_gates
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_phase_gates.py
          --repo ${CMAKE_SOURCE_DIR} --build ${CMAKE_BINARY_DIR}
)
set_tests_properties(phase_gates PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(phase_gates)

# CI/gate runner trustworthiness regressions (#2955/#2956/#2957/#2967/#2975):
# fast-suite ctest index coverage, bare-add_test resume identity, POSIX scanner
# ownership, platform-tier target parity, and local-gate fail-closed behavior.
add_test(
  NAME ci_gate_scripts
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_ci_gate_scripts.py
)
set_tests_properties(ci_gate_scripts PROPERTIES TIMEOUT 120 LABELS FAST)
sicnu_set_test_env(ci_gate_scripts)

# Include-direction lane (arch-debt-layer2): reads the live module include
# report and fails when any operators -> processing/task_center include
# exists (the leaf operator layer must not reach up into the processing
# framework). Standalone: python3 -I -B tests/test_operators_processing_direction.py
add_test(
  NAME operators_processing_direction
  COMMAND ${_sicnu_py_module_registry} -I -B ${CMAKE_SOURCE_DIR}/tests/test_operators_processing_direction.py
)
set_tests_properties(operators_processing_direction PROPERTIES TIMEOUT 180 LABELS FAST)
sicnu_set_test_env(operators_processing_direction)
# GOAL 01 WP B (wiring follow-up): `history export|prune` routed through the
# REAL sicnu_geo_rs_cli dispatch; the store is seeded through the real store
# API via cli_history_export_fixture. POSIX-only (popen), like the r4 family.
if(NOT WIN32)
  sicnu_add_test(test_cli_history_dispatch TEST_PREFIX "test_cli_history_dispatch::")
  target_compile_definitions(test_cli_history_dispatch PRIVATE
    SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
    SICNU_TEST_HISTORY_FIXTURE="$<TARGET_FILE:cli_history_export_fixture>"
  )
  add_dependencies(test_cli_history_dispatch sicnu_geo_rs_cli cli_history_export_fixture)
endif()

# GOAL 01 WP C (wiring follow-up): the program entry `sicnu_geo_rs
# --mcp-http <port>` starts the loopback-only Streamable HTTP transport —
# child-process e2e (launch, initialize roundtrip, SIGTERM, port release).
# Loopback connections only. POSIX-only (fork/exec + sockets).
if(NOT WIN32)
  sicnu_add_test(test_mcp_http_entry TEST_PREFIX "test_mcp_http_entry::")
  target_compile_definitions(test_mcp_http_entry PRIVATE
    SICNU_TEST_APP="$<TARGET_FILE:sicnu_geo_rs>"
  )
  add_dependencies(test_mcp_http_entry sicnu_geo_rs)
endif()

# Derived-data freshness chain (GOAL 04): scripts/dev/check_derived_freshness.py
# answers "is the committed derived data fresh?" in one command (pre-PR tool;
# the per-category drift gates above stay the suite's enforcement). This test
# is the chain's hermetic self-test — verdict follows the data: fresh ⇒ 0,
# stale ⇒ 1, unknown/empty selection ⇒ 2 — against a throwaway repo root.
# Category generators and regeneration commands: docs/development/derived-data.md.
if(Python_EXECUTABLE)
  add_test(NAME test_derived_data_freshness
    COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_derived_data_freshness.py")
  # Seconds-scale and build-tree independent: stays a FAST-tier gate
  # (a TIMEOUT in [300, 900] would need LABELS SLOW — w6b_55).
  set_tests_properties(test_derived_data_freshness PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  )
endif()

# --- swarm scripts-build-w1 ---
# EN-33-F03: bounded Catch2 discovery probe (cmake/SicnuCatchAddTests.cmake).
add_test(NAME test_catch_discovery_timeout
  COMMAND ${CMAKE_COMMAND}
    -DWRAPPER=${CMAKE_SOURCE_DIR}/cmake/SicnuCatchAddTests.cmake
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/catch_discovery_timeout
    -P ${CMAKE_CURRENT_SOURCE_DIR}/test_p2p3_scripts_build_w1_discovery_timeout.cmake)
set_tests_properties(test_catch_discovery_timeout PROPERTIES TIMEOUT 120)

# --- swarm scripts-build-w1 (wordcount streaming regression, EN-41-F10) ---
add_test(NAME test_p2p3_scripts_build_w1_wordcount
  COMMAND ${Python_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/test_p2p3_scripts_build_w1_wordcount.py)

# OCR deep-audit P2/P3 wave-2 (swarm-p2p3-wave2-202612) regression lanes.
sicnu_add_test(test_data_w2_r2 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_data_w2_r2::")
target_link_libraries(test_data_w2_r2 PRIVATE SQLite::SQLite3)
sicnu_add_test(test_runtime_w2_r2 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_runtime_w2_r2::")
target_link_libraries(test_runtime_w2_r2 PRIVATE sicnu_runtime)
# wave-2 R6: dataset contract guards + raster read budget + source pins.
sicnu_add_io_test(test_w2_r6 TIMEOUT 300 LABELS SLOW)
target_link_libraries(test_w2_r6 PRIVATE Sicnu::dataset SQLite::SQLite3)
# wave-2 R7: leakage/split manifest guards + diff probe + corrupt-row naming.
sicnu_add_test(test_dataset_w2_r7 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_dataset_w2_r7::")
target_link_libraries(test_dataset_w2_r7 PRIVATE Sicnu::dataset SQLite::SQLite3)
# wave-2 R7: analysis typed guards + source-contract pins.
add_executable(test_analysis_w2_r7 test_analysis_w2_r7.cpp)
target_link_libraries(test_analysis_w2_r7 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_analysis_w2_r7 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_analysis_w2_r7 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_analysis_w2_r7 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_analysis_w2_r7 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_analysis_w2_r7::")
# wave-2 R8: benchmark comparability/seed/capsule guards + experiment pins.
sicnu_add_test(test_experiment_w2_r8 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_experiment_w2_r8::")
target_link_libraries(test_experiment_w2_r8 PRIVATE Sicnu::experiment Sicnu::experiment_capsule Sicnu::dataset SQLite::SQLite3)
# wave-2 R9: legacy-seed typing + export/import/replay/replay-store pins.
sicnu_add_test(test_experiment_w2_r9 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_experiment_w2_r9::")
target_link_libraries(test_experiment_w2_r9 PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)
# wave-2 R8: analysis numeric/JSON guards + source-contract pins.
add_executable(test_analysis_w2_r8 test_analysis_w2_r8.cpp)
target_link_libraries(test_analysis_w2_r8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_analysis_w2_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_analysis_w2_r8 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_analysis_w2_r8 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_analysis_w2_r8 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_analysis_w2_r8::")
# wave-2 R10: agent/app/core source-contract pins (UI lifecycle, vendored
# label engine, exit-time waits).
add_executable(test_app_w2_r10 test_app_w2_r10.cpp)
target_link_libraries(test_app_w2_r10 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_app_w2_r10 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_app_w2_r10 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_app_w2_r10 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_app_w2_r10 TIMEOUT 120 TEST_PREFIX "test_app_w2_r10::")
# wave-2 R11: processing/source-contract pins (parameter validation, report
# writes, OTB precision, export/archive guards, HTML-frame stub). Qt-free.
add_executable(test_processing_w2_r11 test_processing_w2_r11.cpp)
target_link_libraries(test_processing_w2_r11 PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_processing_w2_r11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_processing_w2_r11 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_processing_w2_r11 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_w2_r11 TIMEOUT 120 TEST_PREFIX "test_processing_w2_r11::")

# --- standing-gates-green-202612: seam behavior pins -----------------------
# task_resource_budget2 must stay std-only/self-contained (no include of its
# sicnu_task_center sibling → no processing → task_center module edge).
add_executable(test_task_center_seam
  test_task_center_seam.cpp
)
target_link_libraries(test_task_center_seam PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_task_center_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_task_center_seam PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_task_center_seam TEST_PREFIX "test_task_center_seam::")

# app_help command-surface seam: CommandRegistry implements
# CommandSurfaceSeam; the help layer's read API + availability callback ride
# the seam (replaces the app_help → app_shell include edge).
add_executable(test_command_surface_seam
  test_command_surface_seam.cpp
)
set_target_properties(test_command_surface_seam PROPERTIES AUTOMOC ON)
# Same shape as test_ux_guidance_corpus: help_gui carries the app-side
# CommandHelpSource the fact-mapping case exercises. Fixture LAST so
# single-pass archive resolution sees the help libraries' undefined
# workbench symbols before the archive that satisfies them.
target_link_libraries(test_command_surface_seam PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::help
  Sicnu::help_adapters
  Sicnu::help_gui
  test_fixture_workbench_shell
)
target_include_directories(test_command_surface_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_command_surface_seam TEST_PREFIX "test_command_surface_seam::")

# standing-gates-green-202612: the last three digest wrappers (planner /
# preflight / repair_planner) are gone — pin the absence and the surviving
# sicnu::digest + 16-char fingerprint behavior.
add_executable(test_digest_wrappers_removed
  test_digest_wrappers_removed.cpp
)
target_link_libraries(test_digest_wrappers_removed PRIVATE
  Catch2::Catch2WithMain
  sicnu_digest
)
target_include_directories(test_digest_wrappers_removed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_digest_wrappers_removed TEST_PREFIX "test_digest_wrappers_removed::")

# Goal-03 p2p3-inline-a (OCR deep-audit A1 remainder): pins/completions for
# AG3-* items; cases carry the checklist id in the TEST_CASE name. Fat-lane
# macro (sicnu_add_test) because the cases drive the tool catalog search and
# the spatial-tool registry; GDAL + jsoncpp ride separately as in the narrow
# lane.
sicnu_add_test(test_a1_w2 TIMEOUT 300 LABELS SLOW TEST_PREFIX "test_a1_w2::")
sicnu_link_jsoncpp(test_a1_w2)
target_link_libraries(test_a1_w2 PRIVATE GDAL::GDAL)
target_compile_definitions(test_a1_w2 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# --- end goal-03 p2p3-inline-a registration ---

# Goal-03 p2p3-inline-a (OCR deep-audit A2 remainder): session-lane cases
# link Sicnu::session_core only; app-shell cases get explicit targets below.
add_executable(test_a2_w2
  test_a2_w2.cpp
)
target_link_libraries(test_a2_w2 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::session_core
)
target_include_directories(test_a2_w2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_a2_w2 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_a2_w2)
sicnu_discover_tests(test_a2_w2 TEST_PREFIX "test_a2_w2::" TIMEOUT 120)
# --- end goal-03 p2p3-inline-a a2 registration ---

# Goal-03 p2p3-inline-a (OCR deep-audit A3 remainder, vendored local parts):
# qgis_core contract lane (behavioral where the API is public: reorderPolygon,
# QObjectUniquePtr, qgsDoubleToString; source contracts for the rest).
sicnu_add_qgis_core_contract_test(test_a3_w2)
# --- end goal-03 p2p3-inline-a a3 registration ---

# Goal-01 p2p3-inline-c wave 3 (OCR deep-audit C1 remainder): heavy lane for the
# output-committer reconcile heal (links the real DataManager registration path)
# plus the light Qt-free lane pinning the output-framework write-atomicity
# items. Every TEST_CASE name carries its list-item ID.
add_executable(test_c1_w3
  test_c1_w3.cpp
)
target_link_libraries(test_c1_w3 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_c1_w3 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_link_jsoncpp(test_c1_w3)
sicnu_discover_tests(test_c1_w3 TEST_PREFIX "test_c1_w3::" TIMEOUT 120)
# --- end goal-01 p2p3-inline-c c1 registration ---

# Goal-01 p2p3-inline-c wave 3 C1a light lane: Qt-free output-framework pins
# (export verify / catalog atomic save / source contracts), same recipe as
# test_output_catalog.
add_executable(test_c1a_w3
  test_c1a_w3.cpp
)
target_link_libraries(test_c1a_w3 PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial
)
target_include_directories(test_c1a_w3 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
target_compile_definitions(test_c1a_w3 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_c1a_w3)
target_link_libraries(test_c1a_w3 PRIVATE test_fixture_fault_registry)
sicnu_discover_tests(test_c1a_w3 TEST_PREFIX "test_c1a_w3::" TIMEOUT 120)
# --- end goal-01 p2p3-inline-c c1a registration ---

# Goal-01 p2p3-inline-c wave 3 C1b lane: operator-refusal pins on the light
# R4 recipe (registry/run seam + r4 fixtures, no qgis_gui chain).
add_executable(test_c1b_w3
  test_c1b_w3.cpp
)
target_link_libraries(test_c1b_w3 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  sicnu_processing
)
target_include_directories(test_c1b_w3 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_c1b_w3 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_c1b_w3 TEST_PREFIX "test_c1b_w3::" TIMEOUT 300 LABELS SLOW)
# --- end goal-01 p2p3-inline-c c1b registration ---

# Goal-01 p2p3-inline-c wave 3 C2 lane: full-stack helper (fused_chain rides
# sicnu_task_center; preflight + terrain ride sicnu_processing/sicnu_operators).
sicnu_add_test(test_c2_w3 TEST_PREFIX "test_c2_w3::" TIMEOUT 300 LABELS SLOW)
# --- end goal-01 p2p3-inline-c c2 registration ---

# Goal-01 p2p3-inline-c wave 3 C3 lane: operators runtime (device planner,
# detection postprocess) — same guarded recipe as test_detection_nms_10.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
  add_executable(test_c3_w3 test_c3_w3.cpp)
  target_link_libraries(test_c3_w3 PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
  )
  sicnu_link_jsoncpp(test_c3_w3)
  target_include_directories(test_c3_w3 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(test_c3_w3 PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_discover_tests(test_c3_w3 TEST_PREFIX "test_c3_w3::" TIMEOUT 300 LABELS SLOW)
endif()
# --- end goal-01 p2p3-inline-c c3 registration ---

# GOAL 05 (raster-histogram-page-revival-202701, VD-07-F03): QPainter raster
# histogram page — numeric correctness, lifecycle safety and theme seams.
# landing-verify-uncompiled-merges-202701 (P0 out-of-scope repair): the
# registration originally landed AFTER the finaliser sweeps below — a late
# registration escapes the QML-scan suppression and modal-watchdog injection
# (#2361 family) and turns test_buildci_swarm_w2b_32 red on master; moved
# before the sweeps, registration itself unchanged.
add_executable(test_raster_histogram_page test_raster_histogram_page.cpp)
target_link_libraries(test_raster_histogram_page PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
)
target_include_directories(test_raster_histogram_page PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/gui
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_raster_histogram_page TEST_PREFIX "test_raster_histogram_page::")

# Finaliser sweeps (#2361 / #2355) — kept after EVERY registration in this file.
get_property(_sicnu_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_sicnu_test_target IN LISTS _sicnu_test_targets)
  get_target_property(_sicnu_test_target_type ${_sicnu_test_target} TYPE)
  if(_sicnu_test_target_type STREQUAL "EXECUTABLE")
    set_target_properties(${_sicnu_test_target} PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
  endif()
endforeach()

# Modal-watchdog injection sweep (#2355): every test executable that links both
# Catch2 and Qt6::Widgets is a candidate for offscreen modal hangs, whichever
# registration flavor it used — several heavy shell tests (the worst offenders)
# register with raw add_executable and never pass through sicnu_add_test. Doing
# this as one sweep at the end of the file covers every flavor uniformly,
# including future registrations. Targets linking Widgets only transitively are
# out of scope: the objects need direct Catch2+Widgets symbols.
if(TARGET sicnu_test_modal_watchdog)
  get_property(_sicnu_modal_sweep_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_sicnu_modal_target IN LISTS _sicnu_modal_sweep_targets)
    get_target_property(_sicnu_modal_type ${_sicnu_modal_target} TYPE)
    if(NOT _sicnu_modal_type STREQUAL "EXECUTABLE")
      continue()
    endif()
    get_target_property(_sicnu_modal_libs ${_sicnu_modal_target} LINK_LIBRARIES)
    if(NOT _sicnu_modal_libs)
      continue()
    endif()
    if(_sicnu_modal_libs MATCHES "Qt6::Widgets" AND _sicnu_modal_libs MATCHES "Catch2")
      target_sources(${_sicnu_modal_target} PRIVATE $<TARGET_OBJECTS:sicnu_test_modal_watchdog>)
      add_dependencies(${_sicnu_modal_target} sicnu_test_modal_watchdog)
    endif()
  endforeach()
endif()

