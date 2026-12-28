# SicnuCatchAddTests — fault-tolerant wrapper around Catch2's PRE_TEST
# discovery (review P0-4).
#
# Catch2's CatchAddTests.cmake raises message(FATAL_ERROR) when a test
# executable crashes or exits non-zero while listing its tests. Under
# DISCOVERY_MODE PRE_TEST that runs inside ctest itself, so ONE broken
# binary (e.g. test_view_link segfaulting in static destruction) aborted the
# whole CTest run — even `ctest -N` could not list anything.
#
# This wrapper probes `<exe> --list-tests` first. On success it hands over to
# the stock Catch2 implementation unchanged. On failure it prints a warning
# and registers a single `<prefix><exe>_DISCOVERY_FAILED` test that re-runs
# the listing, so the breakage shows up as one failing test instead of an
# aborted run.
#
# Installed by tests/CMakeLists.txt by pointing Catch2's
# _CATCH_DISCOVER_TESTS_SCRIPT at this file; SICNU_CATCH_ADD_TESTS_UPSTREAM
# is substituted with the real CatchAddTests.cmake at configure time.

include("@SICNU_CATCH_ADD_TESTS_UPSTREAM@")

# Redefining a CMake command leaves the previous definition callable as
# `_<name>`, so after the include above `_catch_discover_tests_impl` is the
# stock Catch2 implementation (re-including this file per test binary keeps
# that invariant: upstream is re-defined first, then this wrapper).
# CMP0174 NEW: an empty keyword value (Catch2 passes many, e.g.
# `TEST_SUFFIX [==[]==]`) is an empty string, not a dev warning per binary.
# Policies are recorded when the function is defined.
cmake_policy(PUSH)
if(POLICY CMP0174)
  cmake_policy(SET CMP0174 NEW)
endif()
function(catch_discover_tests_impl)
  # PARSE_ARGV keeps empty values (e.g. `TEST_SUFFIX [==[]==]`) so they
  # cannot swallow the next keyword; the keyword list mirrors Catch2 v3.
  cmake_parse_arguments(
    PARSE_ARGV 0
    "_SICNU"
    ""
    "TEST_EXECUTABLE;TEST_WORKING_DIR;TEST_OUTPUT_DIR;TEST_OUTPUT_PREFIX;TEST_OUTPUT_SUFFIX;TEST_PREFIX;TEST_REPORTER;TEST_SPEC;TEST_SUFFIX;TEST_LIST;CTEST_FILE"
    "TEST_EXTRA_ARGS;TEST_PROPERTIES;TEST_EXECUTOR;TEST_DL_PATHS;TEST_DL_FRAMEWORK_PATHS"
  )

  if(EXISTS "${_SICNU_TEST_EXECUTABLE}")
    # A binary that wedges in static init or --list-tests would otherwise hold
    # execute_process (and therefore the whole ctest discovery, `ctest -N`
    # included) forever — the exact hang this wrapper exists to contain. Bound
    # the probe; a timeout surfaces as the same non-zero result the crash path
    # below already handles. The default is generous (listing is static
    # registration printing, healthy binaries finish well under a second);
    # tests shrink it via the environment instead of waiting out the default.
    set(_SICNU_probe_timeout 30)
    if(DEFINED ENV{SICNU_CATCH_DISCOVERY_TIMEOUT})
      set(_SICNU_probe_timeout "$ENV{SICNU_CATCH_DISCOVERY_TIMEOUT}")
    endif()
    if(NOT _SICNU_probe_timeout MATCHES "^[0-9]+$")
      set(_SICNU_probe_timeout 30)
    endif()
    set(_probe_env "")
    if(_SICNU_TEST_DL_PATHS)
      if(WIN32)
        set(_dl_var PATH)
      elseif(APPLE)
        set(_dl_var DYLD_LIBRARY_PATH)
      else()
        set(_dl_var LD_LIBRARY_PATH)
      endif()
      set(_saved_dl "$ENV{${_dl_var}}")
      cmake_path(CONVERT "$ENV{${_dl_var}}" TO_NATIVE_PATH_LIST _env_dl)
      list(PREPEND _env_dl ${_SICNU_TEST_DL_PATHS})
      cmake_path(CONVERT "${_env_dl}" TO_NATIVE_PATH_LIST _paths)
      set(ENV{${_dl_var}} "${_paths}")
    endif()
    execute_process(
      COMMAND ${_SICNU_TEST_EXECUTOR} "${_SICNU_TEST_EXECUTABLE}" ${_SICNU_TEST_SPEC}
              --list-tests --verbosity quiet
      OUTPUT_VARIABLE _probe_out
      ERROR_VARIABLE _probe_err
      RESULT_VARIABLE _probe_rc
      TIMEOUT "${_SICNU_probe_timeout}"
      WORKING_DIRECTORY "${_SICNU_TEST_WORKING_DIR}"
    )
    if(_SICNU_TEST_DL_PATHS)
      set(ENV{${_dl_var}} "${_saved_dl}")
    endif()

    if(NOT _probe_rc EQUAL 0)
      get_filename_component(_exe_name "${_SICNU_TEST_EXECUTABLE}" NAME_WE)
      set(_placeholder "${_SICNU_TEST_PREFIX}${_exe_name}_DISCOVERY_FAILED${_SICNU_TEST_SUFFIX}")
      message(WARNING
        "Catch2 test discovery failed for '${_SICNU_TEST_EXECUTABLE}' "
        "(result: ${_probe_rc}); registering '${_placeholder}' instead of "
        "aborting the CTest run.\n${_probe_err}")
      # The ctest file for this binary: CTEST_FILE may be passed twice by
      # Catch2 (the second one empty); the first non-empty value is the file.
      set(_ctest_file "")
      set(_next_is_file FALSE)
      foreach(_arg IN LISTS ARGN)
        if(_next_is_file)
          if(NOT _ctest_file AND NOT "${_arg}" STREQUAL "")
            set(_ctest_file "${_arg}")
          endif()
          set(_next_is_file FALSE)
        elseif("${_arg}" STREQUAL "CTEST_FILE")
          set(_next_is_file TRUE)
        endif()
      endforeach()
      if(NOT _ctest_file)
        message(FATAL_ERROR "SicnuCatchAddTests: no CTEST_FILE for ${_SICNU_TEST_EXECUTABLE}")
      endif()
      # string(CONCAT), not a multi-argument set(): set(var "a" "b" "c")
      # list-joins the fragments with ';' and corrupts the emitted fragment
      # with stray semicolons (";set_tests_properties...") — a parse error
      # when CTest includes it (test_catch_forwarding).
      # The placeholder re-runs the listing that just failed; when the failure
      # was a wedge (probe timeout) that re-run would hang the ctest queue the
      # same way the unbounded probe did, so bound it too (3x the probe —
      # crash-type failures list instantly, wedge-type are killed here).
      math(EXPR _SICNU_ph_timeout "${_SICNU_probe_timeout} * 3")
      string(CONCAT _placeholder_script
        "add_test([==[${_placeholder}]==] [==[${_SICNU_TEST_EXECUTABLE}]==] --list-tests)\n"
        "set_tests_properties([==[${_placeholder}]==] PROPERTIES WORKING_DIRECTORY "
        "[==[${_SICNU_TEST_WORKING_DIR}]==] TIMEOUT ${_SICNU_ph_timeout})\n")
      foreach(_p IN LISTS _SICNU_TEST_DL_PATHS)
        cmake_path(NATIVE_PATH _p _native)
        string(APPEND _placeholder_script
          "set_tests_properties([==[${_placeholder}]==] PROPERTIES ENVIRONMENT_MODIFICATION "
          "[==[${_dl_var}=path_list_prepend:${_native}]==])\n")
      endforeach()
      file(WRITE "${_ctest_file}" "${_placeholder_script}")
      return()
    endif()
  endif()

  # Expanding ARGV as a list drops empty arguments and splits literal
  # semicolons. Build a call with one bracket-quoted argument per original
  # argument, choosing a delimiter which cannot occur in that value.
  set(_forward "_catch_discover_tests_impl(")
  if(ARGC GREATER 0)
    math(EXPR _last "${ARGC} - 1")
    foreach(_index RANGE 0 ${_last})
      set(_value "${ARGV${_index}}")
      set(_equals "=")
      string(FIND "${_value}" "]${_equals}]" _closing)
      while(NOT _closing EQUAL -1)
        string(APPEND _equals "=")
        string(FIND "${_value}" "]${_equals}]" _closing)
      endwhile()
      string(APPEND _forward " [${_equals}[${_value}]${_equals}]")
    endforeach()
  endif()
  cmake_language(EVAL CODE "${_forward})")

  # Birth-stamp the shared test-env mods onto every discovered case (#2361).
  # The retired post-hoc applier never reached PRE_TEST-discovered cases
  # (include-time enumeration reads an empty TESTS directory property and
  # cross-include set_property(TEST) errors out), and the flat PROPERTIES
  # key/value channel cannot carry a multi-value ENVIRONMENT_MODIFICATION
  # without corrupting the pair alignment — so after upstream generates the
  # per-test file we append a correctly serialized stamp: one bracket-quoted
  # argument carrying the semicolon-joined mod list, iterated over the
  # upstream-generated TEST_LIST variable. The stamp OVERWRITES the property,
  # which is safe because the fragment already carries the LSAN pin when
  # sanitizers are on; a caller-supplied ENVIRONMENT_MODIFICATION in the
  # flat properties would be replaced, so the fragment is the single source
  # of truth for discovery-time env.
  if(EXISTS "@SICNU_TEST_ENV_MODS_FILE@")
    set(_ctest_file "")
    set(_test_list "")
    set(_next_is_file FALSE)
    set(_next_is_list FALSE)
    foreach(_arg IN LISTS ARGN)
      if(_next_is_file)
        if(NOT _ctest_file AND NOT "${_arg}" STREQUAL "")
          set(_ctest_file "${_arg}")
        endif()
        set(_next_is_file FALSE)
      elseif(_next_is_list)
        if(NOT _test_list AND NOT "${_arg}" STREQUAL "")
          set(_test_list "${_arg}")
        endif()
        set(_next_is_list FALSE)
      elseif("${_arg}" STREQUAL "CTEST_FILE")
        set(_next_is_file TRUE)
      elseif("${_arg}" STREQUAL "TEST_LIST")
        set(_next_is_list TRUE)
      endif()
    endforeach()
    if(_ctest_file AND _test_list AND EXISTS "${_ctest_file}")
      include("@SICNU_TEST_ENV_MODS_FILE@")
      if(SICNU_TEST_ENV_MODS_AT_BIRTH)
        set(_joined "")
        foreach(_m IN LISTS SICNU_TEST_ENV_MODS_AT_BIRTH)
          if(_joined STREQUAL "")
            set(_joined "${_m}")
          else()
            string(APPEND _joined ";${_m}")
          endif()
        endforeach()
        set(_eq "=")
        string(FIND "${_joined}" "]${_eq}]" _closing)
        while(NOT _closing EQUAL -1)
          string(APPEND _eq "=")
          string(FIND "${_joined}" "]${_eq}]" _closing)
        endwhile()
        file(APPEND "${_ctest_file}"
          "\nforeach(_sicnu_env_test IN LISTS ${_test_list})\n"
          "  set_tests_properties(\"\${_sicnu_env_test}\" PROPERTIES ENVIRONMENT_MODIFICATION [${_eq}[${_joined}]${_eq}])\n"
          "endforeach()\n")
      endif()
    endif()
  endif()
endfunction()
cmake_policy(POP)
