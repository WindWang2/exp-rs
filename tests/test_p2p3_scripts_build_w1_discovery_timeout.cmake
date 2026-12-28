cmake_minimum_required(VERSION 3.20)
# test_p2p3_scripts_build_w1_discovery_timeout.cmake — EN-33-F03 regression.
#
# The wrapper's `--list-tests` probe used to run without a TIMEOUT, so a
# binary wedging in static init or the listing path held execute_process —
# and with it the whole ctest discovery, `ctest -N` included — forever. The
# probe is now bounded (SICNU_CATCH_DISCOVERY_TIMEOUT, default 30s) and the
# wedge lands in the existing DISCOVERY_FAILED placeholder path, whose test
# carries a finite TIMEOUT of its own so the re-run cannot re-wedge the
# queue.
#
# Mirrors tests/cmake/test_catch_forwarding.cmake: fake upstream impl,
# @ONLY-substituted wrapper, script-mode invocation. The hanging "test
# executable" is ${CMAKE_COMMAND} -P <probe> where the probe blocks on
# `cmake -E sleep` — portable, no busy wait.

if(NOT WRAPPER OR NOT TEST_DIR)
  message(FATAL_ERROR "usage: cmake -DWRAPPER=<SicnuCatchAddTests.cmake> "
    "-DTEST_DIR=<scratch dir> -P ${CMAKE_CURRENT_LIST_FILE}")
endif()
file(MAKE_DIRECTORY "${TEST_DIR}")
set(SICNU_CATCH_ADD_TESTS_UPSTREAM "${TEST_DIR}/upstream.cmake")
file(WRITE "${SICNU_CATCH_ADD_TESTS_UPSTREAM}" [====[
function(catch_discover_tests_impl)
  message(FATAL_ERROR "upstream discovery must not run for a timed-out probe")
endfunction()
]====])
configure_file("${WRAPPER}" "${TEST_DIR}/wrapper.cmake" @ONLY)
set(ENV{SICNU_CATCH_DISCOVERY_TIMEOUT} 2)
include("${TEST_DIR}/wrapper.cmake")

# 1. A wedged listing must come back in bounded time as DISCOVERY_FAILED,
#    never reach upstream, and register a placeholder with a finite TIMEOUT.
set(_hang_probe "${TEST_DIR}/hang_probe.cmake")
file(WRITE "${_hang_probe}" "execute_process(COMMAND \"${CMAKE_COMMAND}\" -E sleep 60)\n")
set(_hang_ctest "${TEST_DIR}/hang_tests.cmake")
catch_discover_tests_impl(
  TEST_EXECUTABLE "${CMAKE_COMMAND}"
  TEST_SUFFIX ""
  TEST_PREFIX "hang-"
  TEST_SPEC "-P;${_hang_probe}"
  CTEST_FILE "${_hang_ctest}")

file(READ "${_hang_ctest}" _hang_contents)
if(NOT _hang_contents MATCHES "add_test\\(\\[==\\[hang-cmake_DISCOVERY_FAILED\\]==\\]")
  message(FATAL_ERROR "Timed-out discovery did not register its placeholder test")
endif()
if(NOT _hang_contents MATCHES "TIMEOUT 6")
  message(FATAL_ERROR "Placeholder test carries no finite TIMEOUT (probe 2s -> expect 3x = 6s):\n${_hang_contents}")
endif()

# 2. A healthy listing must still forward to upstream unchanged — the bound
#    must not turn every discovery into the failure path. Re-including the
#    wrapper refreshes both layers (upstream first, then the wrapper), the
#    invariant the wrapper header documents.
file(WRITE "${SICNU_CATCH_ADD_TESTS_UPSTREAM}"
  "function(catch_discover_tests_impl)\n"
  "  file(WRITE \"${TEST_DIR}/upstream_ran.marker\" \"ran\\n\")\n"
  "endfunction()\n")
include("${TEST_DIR}/wrapper.cmake")
set(_ok_probe "${TEST_DIR}/ok_probe.cmake")
file(WRITE "${_ok_probe}" "message(STATUS \"tests listed\")\n")
set(_ok_ctest "${TEST_DIR}/ok_tests.cmake")
catch_discover_tests_impl(
  TEST_EXECUTABLE "${CMAKE_COMMAND}"
  TEST_SUFFIX ""
  TEST_PREFIX "ok-"
  TEST_SPEC "-P;${_ok_probe}"
  CTEST_FILE "${_ok_ctest}")

if(NOT EXISTS "${TEST_DIR}/upstream_ran.marker")
  message(FATAL_ERROR "Healthy listing did not reach upstream discovery")
endif()

message(STATUS "test_p2p3_scripts_build_w1_discovery_timeout: PASS")
