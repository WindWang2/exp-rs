cmake_minimum_required(VERSION 3.20)
file(MAKE_DIRECTORY "${TEST_DIR}")
set(SICNU_CATCH_ADD_TESTS_UPSTREAM "${TEST_DIR}/upstream.cmake")
file(WRITE "${SICNU_CATCH_ADD_TESTS_UPSTREAM}" [====[
function(catch_discover_tests_impl)
  if(NOT ARGC EQUAL 8)
    message(FATAL_ERROR "Argument count changed: ${ARGC}")
  endif()
  if(NOT "${ARGV0}" STREQUAL "TEST_EXECUTABLE" OR
     NOT "${ARGV1}" STREQUAL "/nonexistent/forwarding-probe" OR
     NOT "${ARGV2}" STREQUAL "TEST_SUFFIX" OR
     NOT "${ARGV3}" STREQUAL "" OR
     NOT "${ARGV4}" STREQUAL "TEST_PREFIX" OR
     NOT "${ARGV5}" STREQUAL "prefix;with;semicolons" OR
     NOT "${ARGV6}" STREQUAL "TEST_SPEC" OR
     NOT "${ARGV7}" STREQUAL "a]=]b]==]c")
    message(FATAL_ERROR "Forwarding changed an argument")
  endif()
endfunction()
]====])
configure_file("${WRAPPER}" "${TEST_DIR}/wrapper.cmake" @ONLY)
include("${TEST_DIR}/wrapper.cmake")
catch_discover_tests_impl(
  TEST_EXECUTABLE "/nonexistent/forwarding-probe"
  TEST_SUFFIX ""
  TEST_PREFIX "prefix;with;semicolons"
  TEST_SPEC "a]=]b]==]c")

# Exercise the wrapper's fault-tolerant discovery path as well.  The CMake
# executable is guaranteed to exist in this script-mode test; the -P probe
# exits non-zero before the real Catch2 discovery arguments matter.
set(_failure_probe "${TEST_DIR}/failure_probe.cmake")
file(WRITE "${_failure_probe}" "message(FATAL_ERROR \"forced discovery failure\")\n")
set(_failure_ctest "${TEST_DIR}/failure_tests.cmake")
catch_discover_tests_impl(
  TEST_EXECUTABLE "${CMAKE_COMMAND}"
  TEST_SUFFIX ""
  TEST_PREFIX "failure-"
  TEST_SPEC "-P;${_failure_probe}"
  CTEST_FILE "${_failure_ctest}")

file(READ "${_failure_ctest}" _failure_contents)
if(NOT _failure_contents MATCHES "add_test\\(\\[==\\[failure-cmake_DISCOVERY_FAILED\\]==\\]")
  message(FATAL_ERROR "Discovery failure did not register its placeholder test")
endif()
if(NOT _failure_contents MATCHES "set_tests_properties\\(\\[==\\[failure-cmake_DISCOVERY_FAILED\\]==\\]")
  message(FATAL_ERROR "Discovery failure placeholder has no properties")
endif()

# The generated fragment is meant to be included by CTest in discovery mode.
# Provide script-mode stubs for the two CTest-only commands so include() also
# validates that the emitted bracket quoting is syntactically complete.
function(add_test)
endfunction()
function(set_tests_properties)
endfunction()
include("${_failure_ctest}")
