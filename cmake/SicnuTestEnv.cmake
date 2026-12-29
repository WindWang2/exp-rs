include_guard(GLOBAL)

# ENVIRONMENT_MODIFICATION was introduced in CMake 3.22. The project floor is
# lower, so every entry point which relies on that property must fail closed
# instead of letting an older CTest silently ignore the harness injection.
function(_sicnu_require_test_env_cmake_version)
  if(CMAKE_VERSION VERSION_LESS 3.22)
    message(FATAL_ERROR
      "SicnuTestEnv requires CMake 3.22 or newer because test environment "
      "injection uses ENVIRONMENT_MODIFICATION; upgrade CMake or disable tests")
  endif()
endfunction()

# Test-harness environment for CTest (#730).
#
# Pins interpreter home, system library search, and Qt IM/plugin isolation so
# the documented `ctest` command is not red for environment reasons:
#   - conda/miniconda RUNPATH shadows system libxml2 (xmlNanoHTTPCleanup)
#   - embedded Python cannot find encodings unless PYTHONHOME matches libpython
#   - fcitx5 platforminputcontext SIGSEGVs at __cxa_finalize after QSS tests
#
# Policy is documented in TEST_INFRA.md. Applied via CTestCustom.cmake (ctest
# process + Catch PRE_TEST discovery), Catch DL_PATHS, and per-test
# ENVIRONMENT_MODIFICATION (birth-stamped at discovery time, #2361).

function(_sicnu_escape_cmake_path out_var path)
  string(REPLACE "\\" "\\\\" _esc "${path}")
  string(REPLACE "\"" "\\\"" _esc "${_esc}")
  set(${out_var} "${_esc}" PARENT_SCOPE)
endfunction()

# Ctest-process CMake code that pins GDAL_DRIVER_PATH at <plugins_dir>, or an
# empty string when the pin must NOT happen (#1355):
#  - an empty <plugins_dir> pins nothing;
#  - a system prefix (/usr/lib*) pins nothing — on distro-GDAL machines the
#    plugin dir comes from the package layout and the user's environment is
#    authoritative (same exclusion policy as the LD_LIBRARY_PATH pin above);
#  - otherwise the prefix-built GDAL's shipped plugin dir is pinned with
#    prepend-or-set semantics, so an explicit GDAL_DRIVER_PATH from the user
#    is carried along instead of being clobbered by a whole-value overwrite.
# POSIX-only: the prepend uses the `:` list separator, so call sites must be
# inside `if(UNIX AND NOT APPLE)` (GDAL_DRIVER_PATH is `;`-separated on
# Windows — parameterize the separator before adding a Windows caller).
# The pinned prefix dir is PREPENDED, so prefix plugins win over same-name
# drivers in a user dir (GDAL registers first-found); that precedence is the
# harness intent — tests exercise the GDAL build the project was configured
# against.
# <plugins_dir> must already be cmake-escaped (see _sicnu_escape_cmake_path).
function(sicnu_gdal_driver_path_snippet plugins_dir out)
  set(_snippet "")
  if(plugins_dir AND NOT plugins_dir MATCHES "^/usr/lib.*")
    string(APPEND _snippet
      "if(DEFINED ENV{GDAL_DRIVER_PATH} AND NOT \"\$ENV{GDAL_DRIVER_PATH}\" STREQUAL \"\")\n"
      "  set(ENV{GDAL_DRIVER_PATH} \"${plugins_dir}:\$ENV{GDAL_DRIVER_PATH}\")\n"
      "else()\n"
      "  set(ENV{GDAL_DRIVER_PATH} \"${plugins_dir}\")\n"
      "endif()\n")
  endif()
  set(${out} "${_snippet}" PARENT_SCOPE)
endfunction()

function(sicnu_configure_test_harness_env)
  _sicnu_require_test_env_cmake_version()
  # Packaged-runtime ctest verification entry (#730 follow-up): the pins below
  # describe the CMake-configured interpreter, which short-circuits every
  # attempt to exercise a packaged/staged CPython 3.12 runtime through ctest —
  # the managed bootstrap resolves SICNU_PYTHON_EXECUTABLE and the managed
  # profile rejects anything but 3.12 (python.runtime_version_unsupported).
  # Configure such a lane with
  # -DSICNU_TEST_PACKAGED_PYTHON=<absolute packaged interpreter> to point the
  # SICNU_PYTHON_EXECUTABLE/PYTHONEXECUTABLE pins at that runtime instead;
  # the walk-up bundle check then applies the same offline receipt/wheelhouse
  # validation an installed app gets. PYTHONHOME keeps describing the build
  # interpreter (embedded/CTest Python still links it; managed children run
  # with -I and never read the PYTHON* pins). Unset keeps the historical
  # behavior byte-for-byte.
  set(_python_pin "${Python_EXECUTABLE}")
  if(SICNU_TEST_PACKAGED_PYTHON)
    if(NOT EXISTS "${SICNU_TEST_PACKAGED_PYTHON}")
      message(FATAL_ERROR
        "SICNU_TEST_PACKAGED_PYTHON does not exist: ${SICNU_TEST_PACKAGED_PYTHON}")
    endif()
    set(_python_pin "${SICNU_TEST_PACKAGED_PYTHON}")
  endif()
  set(_pythonhome "")
  if(Python_EXECUTABLE)
    execute_process(
      COMMAND "${Python_EXECUTABLE}" -c "import sys; print(sys.base_prefix)"
      OUTPUT_VARIABLE _pythonhome
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      RESULT_VARIABLE _pyhome_rc)
    if(NOT _pyhome_rc EQUAL 0)
      set(_pythonhome "")
    endif()
  endif()
  if(NOT _pythonhome AND Python_STDLIB)
    get_filename_component(_py_libdir "${Python_STDLIB}" DIRECTORY)
    get_filename_component(_pythonhome "${_py_libdir}" DIRECTORY)
  endif()

  set(_pypath_parts "")
  foreach(_p IN ITEMS ${Python_STDLIB} ${Python_STDARCH} ${Python_SITELIB})
    if(_p AND NOT _p IN_LIST _pypath_parts)
      list(APPEND _pypath_parts "${_p}")
    endif()
  endforeach()
  if(WIN32)
    set(_pathsep ";")
  else()
    set(_pathsep ":")
  endif()
  string(JOIN "${_pathsep}" _pythonpath ${_pypath_parts})

  set(_qt_plugins "")
  set(_qmake "")
  if(TARGET Qt6::qmake)
    get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
  endif()
  if(NOT _qmake)
    find_program(SICNU_TEST_QMAKE NAMES qmake6 qmake-qt6 qmake
      HINTS "${Qt6_DIR}/../../../bin" "${QT6_INSTALL_PREFIX}/bin")
    set(_qmake "${SICNU_TEST_QMAKE}")
  endif()
  if(_qmake)
    execute_process(
      COMMAND "${_qmake}" -query QT_INSTALL_PLUGINS
      OUTPUT_VARIABLE _qt_plugins
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET)
  endif()
  if(NOT _qt_plugins)
    foreach(_cand IN ITEMS
        "/usr/lib/qt6/plugins"
        "/usr/lib/x86_64-linux-gnu/qt6/plugins"
        "/usr/lib64/qt6/plugins")
      if(EXISTS "${_cand}/platforms")
        set(_qt_plugins "${_cand}")
        break()
      endif()
    endforeach()
  endif()

  # Non-system GDAL/PROJ/GEOS prefixes ship transitive deps (libodbc, …) that
  # qgis_core loads at runtime; raw `add_test` registrations bypass the
  # per-test DL_PATHS the discover-based targets get, so pin the prefix into
  # the ctest-process LD_LIBRARY_PATH (same policy as the /usr/lib pin below).
  # No-op when GDAL comes from the system prefix.
  set(_gdal_libdir "")
  if(TARGET GDAL::GDAL)
    # Imported GDAL targets carry config-specific locations (DEBUG/RELEASE/
    # NOCONFIG, depending on how the prefix was configured) — probe them all.
    foreach(_gcfg IN ITEMS "" _NOCONFIG _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
      if(NOT _gdal_libdir)
        get_target_property(_gdal_imported_location GDAL::GDAL "IMPORTED_LOCATION${_gcfg}")
        if(_gdal_imported_location)
          get_filename_component(_gdal_libdir "${_gdal_imported_location}" DIRECTORY)
        endif()
      endif()
    endforeach()
    if(NOT _gdal_libdir)
      get_target_property(_gdal_imported_implib GDAL::GDAL IMPORTED_IMPLIB)
      if(_gdal_imported_implib)
        get_filename_component(_gdal_libdir "${_gdal_imported_implib}" DIRECTORY)
      endif()
    endif()
  endif()

  set(SICNU_TEST_PYTHONHOME "${_pythonhome}" PARENT_SCOPE)
  set(SICNU_TEST_PYTHONPATH "${_pythonpath}" PARENT_SCOPE)
  set(SICNU_TEST_QT_PLUGIN_PATH "${_qt_plugins}" PARENT_SCOPE)
  # Discloses the interpreter the SICNU_PYTHON_EXECUTABLE pin carries (the
  # packaged runtime on a packaged-runtime lane, the build interpreter else).
  set(SICNU_TEST_PYTHON_EXECUTABLE "${_python_pin}" PARENT_SCOPE)

  set(_dl_paths "")
  if(UNIX AND NOT APPLE)
    list(APPEND _dl_paths "/usr/lib")
  endif()
  set(SICNU_TEST_DL_PATHS "${_dl_paths}" PARENT_SCOPE)

  # Per-test ENVIRONMENT_MODIFICATION (CMake list of NAME=op:value).
  # SICNU_SOURCE_DIR: absolute source-tree root for tests that read checked-in
  # fixtures/source contracts. Replaces __FILE__-relative resolution, which
  # resolves to .build/tests under CTest's build-tree working directory.
  set(_mods
    "QT_QPA_PLATFORM=set:offscreen"
    "QT_IM_MODULE=set:compose"
    "XMODIFIERS=set:@im=none"
    "SICNU_SOURCE_DIR=set:${CMAKE_SOURCE_DIR}"
    # Tests that exec checked-in tools (e.g. data/spectral/tools/*.py via
    # importlib in test_data_swarm_w4_02) otherwise drop __pycache__/ next
    # to the script — INSIDE the source tree (GOAL-02 I2, #3002 §6). The
    # interpreter must keep its bytecode cache out of the checkout.
    "PYTHONDONTWRITEBYTECODE=set:1")
  if(UNIX AND NOT APPLE)
    list(APPEND _mods "LD_LIBRARY_PATH=path_list_prepend:/usr/lib")
  endif()
  if(_pythonhome)
    list(APPEND _mods "PYTHONHOME=set:${_pythonhome}")
  endif()
  if(Python_EXECUTABLE)
    # PythonWorkerProcess prefers /usr/bin/python3; that interpreter is 3.14 on
    # this host while CMake links conda 3.13. Pin the worker to the same
    # executable PYTHONHOME describes — or to the packaged runtime on a
    # packaged-runtime lane (SICNU_TEST_PACKAGED_PYTHON), where the pin IS the
    # interpreter under test.
    list(APPEND _mods "SICNU_PYTHON_EXECUTABLE=set:${_python_pin}")
    list(APPEND _mods "PYTHONEXECUTABLE=set:${_python_pin}")
  endif()
  # Prepend last-path first so the first stdlib entry wins.
  if(_pypath_parts)
    list(REVERSE _pypath_parts)
    foreach(_p IN LISTS _pypath_parts)
      list(APPEND _mods "PYTHONPATH=path_list_prepend:${_p}")
    endforeach()
  endif()
  if(_qt_plugins)
    list(APPEND _mods "QT_PLUGIN_PATH=set:${_qt_plugins}")
  endif()
  set(SICNU_TEST_ENV_MODS "${_mods}" PARENT_SCOPE)

  # Birth-stamp fragment (#2361): the retired post-hoc applier could never
  # reach PRE_TEST-discovered cases — include-time enumeration reads an
  # empty TESTS directory property and cross-include set_property(TEST)
  # errors out — and the flat PROPERTIES key/value serialization cannot
  # carry a multi-value ENVIRONMENT_MODIFICATION without corrupting the
  # pair alignment. The discovery wrapper (SicnuCatchAddTests.cmake)
  # therefore re-reads this fragment at discovery time and appends a
  # correctly serialized stamp to every generated tests file. The LSAN pin
  # rides along so the overwrite never drops it (sicnu_discover_tests
  # still passes it through PROPERTIES for non-wrapped discovery paths).
  set(_mods_at_birth ${_mods})
  if(ENABLE_SANITIZERS)
    list(APPEND _mods_at_birth "LSAN_OPTIONS=set:detect_leaks=0")
  endif()
  set(_env_fragment "# Generated by cmake/SicnuTestEnv.cmake — do not edit.\n")
  foreach(_m IN LISTS _mods_at_birth)
    # Bracket-quote every element with dynamic padding (same pattern as
    # SicnuCatchAddTests' argument forwarding) so no value can break the
    # serialization regardless of the characters it carries.
    set(_eq "=")
    string(FIND "${_m}" "]${_eq}]" _closing)
    while(NOT _closing EQUAL -1)
      string(APPEND _eq "=")
      string(FIND "${_m}" "]${_eq}]" _closing)
    endwhile()
    string(APPEND _env_fragment "list(APPEND SICNU_TEST_ENV_MODS_AT_BIRTH [${_eq}[${_m}]${_eq}])\n")
  endforeach()
  file(WRITE "${CMAKE_BINARY_DIR}/SicnuTestEnvMods.cmake" "${_env_fragment}")

  _sicnu_write_ctest_custom("${_pythonhome}" "${_pythonpath}" "${_qt_plugins}" "${_pathsep}" "${_python_pin}" "${_gdal_libdir}")

  message(STATUS
    "Test harness env (#730): PYTHONHOME=${_pythonhome} "
    "SICNU_PYTHON_EXECUTABLE pin=${_python_pin} "
    "LD_LIBRARY_PATH pin=/usr/lib GDAL-libdir=${_gdal_libdir} QT_IM_MODULE=compose")
endfunction()

function(_sicnu_write_ctest_custom pythonhome pythonpath qt_plugins pathsep python_executable gdal_libdir)
  _sicnu_escape_cmake_path(_home_esc "${pythonhome}")
  _sicnu_escape_cmake_path(_path_esc "${pythonpath}")
  _sicnu_escape_cmake_path(_qt_esc "${qt_plugins}")
  _sicnu_escape_cmake_path(_pyexe_esc "${python_executable}")
  _sicnu_escape_cmake_path(_gdal_esc "${gdal_libdir}")

  set(_out "")
  _sicnu_escape_cmake_path(_srcdir_esc "${CMAKE_SOURCE_DIR}")
  string(APPEND _out
    "# Generated by cmake/SicnuTestEnv.cmake — do not edit.\n"
    "# Policy: TEST_INFRA.md (issue #730).\n"
    "\n"
    "set(ENV{LSAN_OPTIONS} \"detect_leaks=0\")\n"
    "set(ENV{SICNU_SOURCE_DIR} \"${_srcdir_esc}\")\n"
    "\n"
    "# Offscreen + compose IM. Desktop QT_IM_MODULE=fcitx loads\n"
    "# libfcitx5platforminputcontextplugin.so, which SIGSEGVs in __cxa_finalize\n"
    "# after otherwise-green QSS tests.\n"
    "set(ENV{QT_QPA_PLATFORM} \"offscreen\")\n"
    "set(ENV{QT_IM_MODULE} \"compose\")\n"
    "set(ENV{XMODIFIERS} \"@im=none\")\n")

  if(UNIX AND NOT APPLE)
    string(APPEND _out
      "\n"
      "# System libs first so miniconda on RUNPATH/LD_LIBRARY_PATH cannot shadow\n"
      "# libxml2 (undefined symbol: xmlNanoHTTPCleanup from libspatialite).\n")
    if(gdal_libdir AND NOT gdal_libdir MATCHES "^/usr/lib.*")
      string(APPEND _out
        "# Non-system GDAL prefix: its transitive deps (libodbc, …) must load\n"
        "# for raw add_test targets that carry no DL_PATHS property.\n"
        "# Deliberately inserted AFTER /usr/lib so system libraries keep\n"
        "# priority (the #730 anti-shadowing policy below still wins).\n"
        "set(ENV{LD_LIBRARY_PATH} \"${_gdal_esc}:\$ENV{LD_LIBRARY_PATH}\")\n")
    endif()
    string(APPEND _out
      "if(DEFINED ENV{LD_LIBRARY_PATH} AND NOT \"\$ENV{LD_LIBRARY_PATH}\" STREQUAL \"\")\n"
      "  set(ENV{LD_LIBRARY_PATH} \"/usr/lib:\$ENV{LD_LIBRARY_PATH}\")\n"
      "else()\n"
      "  set(ENV{LD_LIBRARY_PATH} \"/usr/lib\")\n"
      "endif()\n")
    if(gdal_libdir AND EXISTS "${gdal_libdir}/gdalplugins")
      sicnu_gdal_driver_path_snippet("${_gdal_esc}/gdalplugins" _gdal_driver_snippet)
      if(_gdal_driver_snippet)
        string(APPEND _out
          "\n"
          "# GDAL driver plugins shipped beside a non-system libgdal (JP2OpenJPEG,\n"
          "# HDF5, netCDF, …). A prefix-built GDAL bakes its plugin search path\n"
          "# from its configure-time prefix, so point GDAL_DRIVER_PATH at the\n"
          "# shipped plugins explicitly. System-GDAL machines (plugin dir under\n"
          "# /usr/lib*) and an explicit user GDAL_DRIVER_PATH are left intact\n"
          "# (#1355 — same exclusion policy as the LD_LIBRARY_PATH pin above;\n"
          "# prepend instead of overwrite so the user's value is carried).\n"
          "${_gdal_driver_snippet}")
      endif()
    endif()
  endif()

  if(pythonhome)
    string(APPEND _out
      "\n"
      "# Pin embedded/CTest Python to the CMake-discovered interpreter so\n"
      "# encodings is found even under LD_PRELOAD=/usr/lib/libxml2.so or a\n"
      "# stale PYTHONHOME from the shell (e.g. /usr vs conda libpython).\n"
      "set(ENV{PYTHONHOME} \"${_home_esc}\")\n")
    if(python_executable)
      string(APPEND _out
        "set(ENV{SICNU_PYTHON_EXECUTABLE} \"${_pyexe_esc}\")\n"
        "set(ENV{PYTHONEXECUTABLE} \"${_pyexe_esc}\")\n")
    endif()
    if(pythonpath)
      string(APPEND _out
        "if(DEFINED ENV{PYTHONPATH} AND NOT \"\$ENV{PYTHONPATH}\" STREQUAL \"\")\n"
        "  set(ENV{PYTHONPATH} \"${_path_esc}${pathsep}\$ENV{PYTHONPATH}\")\n"
        "else()\n"
        "  set(ENV{PYTHONPATH} \"${_path_esc}\")\n"
        "endif()\n")
    endif()
  endif()

  if(qt_plugins)
    string(APPEND _out
      "\n"
      "# Replace a desktop QT_PLUGIN_PATH so extra IME plugin trees are not\n"
      "# injected. Distro Qt still ships fcitx next to compose; QT_IM_MODULE\n"
      "# selects compose.\n"
      "set(ENV{QT_PLUGIN_PATH} \"${_qt_esc}\")\n")
  endif()

  if(UNIX)
    # OpenCV DNN backend enumeration probes Vulkan by dlopening the runtime
    # (#2359): on hosts with a proprietary nvidia ICD the probe spins up driver
    # worker threads whose exit-time destructors dereference null — tests died
    # SIGSEGV at exit AFTER passing every assertion, converting green suites
    # red across the census. Nothing in src/ or tests/ selects a Vulkan target
    # (census: zero references), so hide the runtime — the documented knob
    # pointed at a nonexistent library makes the probe fail fast. This rides
    # the ctest-process environment (inherited by every test child) because
    # the per-test ENVIRONMENT_MODIFICATION applier never reaches PRE_TEST
    # discovered cases.
    string(APPEND _out
      "\n"
      "set(ENV{OPENCV_VULKAN_RUNTIME} \"/nonexistent\")\n")
  endif()

  file(WRITE "${CMAKE_BINARY_DIR}/CTestCustom.cmake" "${_out}")
endfunction()

# Direct add_test() targets (not Catch-discovered). Catch tests get the same
# mods at discovery time through the SicnuCatchAddTests birth stamp (#2361).
function(sicnu_set_test_env test_name)
  _sicnu_require_test_env_cmake_version()
  if(NOT SICNU_TEST_ENV_MODS)
    return()
  endif()
  set_property(TEST "${test_name}" APPEND PROPERTY
    ENVIRONMENT_MODIFICATION ${SICNU_TEST_ENV_MODS})
endfunction()

