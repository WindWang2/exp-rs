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

# Publish a registry in one step: move FROM over TO. The rename is what
# makes concurrent discovery safe (a reader sees the old or the new file,
# never a torn one), but it must never be the thing that kills a ctest run:
# this wrapper runs inside ctest's include processing, where a raised error
# aborts the whole run. Windows refuses to replace a file that a concurrent
# ctest reader has open (sharing violation), so a refused rename degrades
# loudly and without raising: keep the complete previous registry (never
# truncate it under the reader), or — on first publication, when there is no
# previous one — copy the staged bytes in place. RESULT/COPY_FILE need CMake
# >= 3.21 (the presets already demand 3.25); an older toolchain keeps the
# plain raising rename.
function(_sicnu_publish FROM TO)
  if(CMAKE_VERSION VERSION_LESS 3.21)
    file(RENAME "${FROM}" "${TO}")
    return()
  endif()
  file(RENAME "${FROM}" "${TO}" RESULT _sicnu_publish_rc)
  if(_sicnu_publish_rc STREQUAL "0")
    return()
  endif()
  if(IS_DIRECTORY "${TO}")
    # Never a registry of ours: touch nothing rather than fail inside ctest.
    message(WARNING
      "SicnuCatchAddTests: refusing to publish '${FROM}' onto the directory "
      "'${TO}'; the staging file was left in place.")
    return()
  endif()
  if(EXISTS "${TO}")
    # A refused replace means a concurrent reader holds the destination.
    # Its previous content is complete (same binary, same cases); the next
    # staleness check rediscovers when it is genuinely out of date.
    file(REMOVE "${FROM}")
    message(WARNING
      "SicnuCatchAddTests: atomic publish of '${TO}' was refused "
      "(${_sicnu_publish_rc}); the previous complete registry stays in place.")
    return()
  endif()
  # First publication: COPY_FILE reports instead of raising (missing source,
  # unwritable destination).
  file(COPY_FILE "${FROM}" "${TO}" RESULT _sicnu_copy_rc)
  file(REMOVE "${FROM}")
  if(_sicnu_copy_rc STREQUAL "0")
    message(WARNING
      "SicnuCatchAddTests: atomic publish of '${TO}' was refused "
      "(${_sicnu_publish_rc}); the registry was written in place instead.")
  else()
    message(WARNING
      "SicnuCatchAddTests: '${TO}' could not be published "
      "(${_sicnu_copy_rc}); no registry was written.")
  endif()
endfunction()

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
      # Publish atomically (GOAL-02 I1): a concurrent ctest may include this
      # registry file at any moment; rename(2) replaces it in one step so a
      # reader never sees a half-written fragment. This path runs BEFORE the
      # discovery lock, so the staging name must be unique per caller — a
      # fixed "<file>.tmp" lets two concurrent placeholders truncate each
      # other's staging file and fail the second rename (an error inside
      # ctest's include processing aborts the whole run).
      string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" _SICNU_stage_id)
      file(WRITE "${_ctest_file}.tmp.${_SICNU_stage_id}" "${_placeholder_script}")
      _sicnu_publish("${_ctest_file}.tmp.${_SICNU_stage_id}" "${_ctest_file}")
      return()
    endif()
  endif()

  # ── GOAL-02 I1: concurrent-discovery safety ─────────────────────────────
  # Under DISCOVERY_MODE PRE_TEST every ctest invocation re-runs this script
  # and upstream file(WRITE)s the per-binary registry. Two concurrent ctests
  # on one build tree race writer-vs-writer and writer-vs-reader on that
  # file (#3002 §6 measured the damage; #3019's baseline attempt-1/2 died of
  # it). Fix, in three parts:
  #   1. serialize the generation behind file(LOCK) on a sidecar lock —
  #      an fcntl-style OS lock the kernel releases when the holder dies,
  #      so a killed ctest cannot wedge the tree (the leftover lock FILE is
  #      inert; the next acquisition simply relocks it);
  #   2. redirect upstream's write to a scratch file no reader includes,
  #      append the env birth-stamp to that scratch, then publish it with a
  #      single rename — a concurrent reader of the real registry therefore
  #      sees either the previous complete file or the new complete stamped
  #      file, never a torn or unstamped intermediate;
  #   3. degrade to the stock direct write (with a loud warning) when the
  #      lock is not acquired within the budget — status-quo race surface
  #      instead of a wedged or emptied registry.
  set(_SICNU_ctest_file "")
  set(_SICNU_test_list "")
  set(_SICNU_next_file FALSE)
  set(_SICNU_next_list FALSE)
  # A registry path is never an all-caps keyword: an empty value dropped by
  # the list expansion can put the NEXT keyword in the value slot, and that
  # must not be mistaken for a file to lock and redirect.
  foreach(_arg IN LISTS ARGN)
    if(_SICNU_next_file)
      if(NOT _SICNU_ctest_file AND NOT "${_arg}" STREQUAL ""
         AND NOT "${_arg}" MATCHES "^[A-Z_]+$")
        set(_SICNU_ctest_file "${_arg}")
      endif()
      set(_SICNU_next_file FALSE)
    elseif(_SICNU_next_list)
      if(NOT _SICNU_test_list AND NOT "${_arg}" STREQUAL "")
        set(_SICNU_test_list "${_arg}")
      endif()
      set(_SICNU_next_list FALSE)
    elseif("${_arg}" STREQUAL "CTEST_FILE")
      set(_SICNU_next_file TRUE)
    elseif("${_arg}" STREQUAL "TEST_LIST")
      set(_SICNU_next_list TRUE)
    endif()
  endforeach()

  set(_SICNU_locked FALSE)
  if(_SICNU_ctest_file)
    set(_SICNU_lock_timeout 120)
    if(DEFINED ENV{SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT})
      if("$ENV{SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT}" MATCHES "^[0-9]+$")
        set(_SICNU_lock_timeout "$ENV{SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT}")
      endif()
    endif()
    set(_SICNU_lock_rc "not-attempted")
    # RESULT_VARIABLE only covers the timeout; a lock file that cannot be
    # created (registry directory missing or unwritable) still raises — the
    # same class as the upstream registry write in that state, which fails
    # identically, so no degraded path is added for it.
    file(LOCK "${_SICNU_ctest_file}.lock" TIMEOUT "${_SICNU_lock_timeout}"
      RESULT_VARIABLE _SICNU_lock_rc)
    if(_SICNU_lock_rc STREQUAL "0")
      set(_SICNU_locked TRUE)
    else()
      message(WARNING
        "SicnuCatchAddTests: discovery lock not acquired within "
        "${_SICNU_lock_timeout}s (${_SICNU_lock_rc}) for ${_SICNU_ctest_file} — "
        "falling back to an unlocked registry write (concurrent-discovery "
        "protection degraded for this file).")
    endif()
  endif()

  # Expanding ARGV as a list drops empty arguments and splits literal
  # semicolons. Build a call with one bracket-quoted argument per original
  # argument, choosing a delimiter which cannot occur in that value. Under
  # the lock, the argument carrying the registry path — the first non-empty
  # value after a CTEST_FILE keyword, which is exactly the value upstream
  # ends up using: its own `${ARGN}` expansion drops the empty trailing
  # `CTEST_FILE [==[]==]` Catch2 appends, leaving a dangling keyword that
  # keeps the earlier value (probed on this CMake) — is redirected to the
  # scratch path by VALUE, not by position, so no keyword/empty ordering can
  # divert it. The stamp stage below publishes the real registry atomically
  # from the scratch.
  set(_forward "_catch_discover_tests_impl(")
  if(ARGC GREATER 0)
    math(EXPR _last "${ARGC} - 1")
    set(_SICNU_redirected FALSE)
    foreach(_index RANGE 0 ${_last})
      set(_value "${ARGV${_index}}")
      if(_SICNU_locked AND NOT _SICNU_redirected AND NOT "${_value}" STREQUAL ""
         AND "${_value}" STREQUAL "${_SICNU_ctest_file}")
        set(_value "${_SICNU_ctest_file}.inflight")
        set(_SICNU_redirected TRUE)
      endif()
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
  #
  # Under the I1 lock the stamp is folded into the atomic publication: it
  # is appended to the scratch file upstream wrote, and the scratch is then
  # renamed over the registry in one step, so a concurrent reader never
  # observes the unstamped intermediate.
  set(_ctest_file "${_SICNU_ctest_file}")
  set(_test_list "${_SICNU_test_list}")
  set(_stamp "")
  if(EXISTS "@SICNU_TEST_ENV_MODS_FILE@" AND _ctest_file AND _test_list)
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
      string(CONCAT _stamp
        "\nforeach(_sicnu_env_test IN LISTS ${_test_list})\n"
        "  set_tests_properties(\"\${_sicnu_env_test}\" PROPERTIES ENVIRONMENT_MODIFICATION [${_eq}[${_joined}]${_eq}])\n"
        "endforeach()\n")
    endif()
  endif()

  if(_SICNU_locked)
    if(NOT EXISTS "${_SICNU_ctest_file}.inflight")
      message(WARNING
        "SicnuCatchAddTests: upstream discovery wrote no scratch registry "
        "(${_SICNU_ctest_file}.inflight); the previous registry stays in place.")
    else()
      # Stamp the scratch (only this lock holder touches it), then publish
      # with one rename: readers see the previous registry or the complete
      # stamped one, never the unstamped or half-written intermediate.
      file(APPEND "${_SICNU_ctest_file}.inflight" "${_stamp}")
      _sicnu_publish("${_SICNU_ctest_file}.inflight" "${_SICNU_ctest_file}")
    endif()
    file(LOCK "${_SICNU_ctest_file}.lock" RELEASE)
  else()
    if(NOT _stamp STREQUAL "" AND _ctest_file AND EXISTS "${_ctest_file}")
      file(APPEND "${_ctest_file}" "${_stamp}")
    endif()
  endif()
endfunction()
cmake_policy(POP)
