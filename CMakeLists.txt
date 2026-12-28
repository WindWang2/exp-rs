cmake_minimum_required(VERSION 3.20)

# Optional ccache launcher — must be decided before project() enables the
# languages. Non-forcing: when the user or CI already pinned a launcher
# (e.g. -DCMAKE_CXX_COMPILER_LAUNCHER=...), their choice wins; when ccache is
# absent we fall back to plain compiler invocation silently. On GCC >= 16 the
# raise-compiler-stack.sh block further below prepends itself in front of
# whatever launcher is set here, yielding the correct chain
# (stack wrapper outermost, ccache innermost next to the real compiler).
if(NOT CMAKE_CXX_COMPILER_LAUNCHER AND NOT CMAKE_C_COMPILER_LAUNCHER)
  find_program(SICNU_CCACHE_EXECUTABLE NAMES ccache)
  if(SICNU_CCACHE_EXECUTABLE)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${SICNU_CCACHE_EXECUTABLE}")
    set(CMAKE_C_COMPILER_LAUNCHER "${SICNU_CCACHE_EXECUTABLE}")
    message(STATUS "ccache found (${SICNU_CCACHE_EXECUTABLE}) — enabled as C/C++ compiler launcher")
  endif()
endif()

project(sicnu_geo VERSION 1.0 LANGUAGES CXX C)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(CheckFunctionExists)
include(CreateQgsVersion)
include(GenerateExportHeader)
# Configure-time dependency doctor: actionable find_package failures plus the
# end-of-configure dependency summary (cmake/SicnuDepDoctor.cmake). Diagnosis
# only — it never changes what is searched or found. Complements the runtime
# env-doctor from Deployment 11.0 (src/geospatial/doctor/env_doctor.*).
include(SicnuDepDoctor)

# Global cross-platform definitions
if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES JSON_DLL)
endif()

if(MSVC)
    add_compile_options(/utf-8 /bigobj /W4 /wd4251 /wd4275 /wd4100 /wd4127 /wd4244 /wd4267)
else()
    # GCC 16.x front-end recursion overflows the default 8 MiB stack on the
    # deepest Qt/QGIS template TUs and dies as an "internal compiler error:
    # segfault" (which TUs die varies with -O level and include depth). Launch
    # compiles through a wrapper that raises the soft stack limit — see
    # cmake/raise-compiler-stack.sh. No-op for other compilers.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
       AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16)
        if(CMAKE_CXX_COMPILER_LAUNCHER)
            set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_SOURCE_DIR}/cmake/raise-compiler-stack.sh;${CMAKE_CXX_COMPILER_LAUNCHER}")
        else()
            set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_SOURCE_DIR}/cmake/raise-compiler-stack.sh")
        endif()
    endif()
    option(ENABLE_LTO "Enable Link-Time Optimization for Release builds" OFF)

    # LTO policy (#629): the historical global -fno-lto silently defeated
    # CMAKE_INTERPROCEDURAL_OPTIMIZATION (Release/ENABLE_LTO). Keep LTO off for
    # debuggability by default, but honour explicit opt-in.
    if(ENABLE_LTO)
        add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
    else()
        add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-lto)
        add_link_options(-fno-lto)
    endif()
endif()

# compile_commands.json for clang tooling (#706): the changed-files lint lane
# (scripts/run_clang_tidy_changed.sh, wired as a non-blocking CI step) and
# clangd editors consume it. Silently ignored by IDE/VS generators.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Packaging version — declared ONCE here: COMPLETE_VERSION (next line) feeds
# the library SOVERSIONs (src/core, src/gui, src/native) and qgsversion, so a
# second declaration elsewhere is silently ignored by CMake and only drifts
# (review #1626 removed the verbatim duplicate in the qgsconfig.h block below).
set(CPACK_PACKAGE_VERSION_MAJOR 1)
set(CPACK_PACKAGE_VERSION_MINOR 0)
set(CPACK_PACKAGE_VERSION_PATCH 0)
set(COMPLETE_VERSION "${CPACK_PACKAGE_VERSION_MAJOR}.${CPACK_PACKAGE_VERSION_MINOR}.${CPACK_PACKAGE_VERSION_PATCH}")
option(SICNU_ENABLE_PACKAGING "Enable CPack install-tree archives" OFF)
option(ENABLE_LOCAL_BUILD_SHORTCUTS "Skip git version detection for faster local builds" OFF)
if(SICNU_ENABLE_PACKAGING AND ENABLE_LOCAL_BUILD_SHORTCUTS)
  set(ENABLE_LOCAL_BUILD_SHORTCUTS OFF CACHE BOOL "Skip git version detection for faster local builds" FORCE)
endif()
# RELEASE_NAME feeds qgsversion generation inside CREATE_QGSVERSION (the
# macro reads it at call time), so it must be defined before the call.
set(RELEASE_NAME "SICNU GEO RS")
CREATE_QGSVERSION()

# Teaching-lab build profile (D10): -DSICNU_LAB_PROFILE=ON drops optional
# heavy dependencies and the verification suite BEFORE any option()/target
# wiring below; a no-op (default OFF) for every existing build. Included
# early so its CACHE FORCE decisions win over the option() declarations
# further down.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/SicnuLabProfile.cmake")

set(QT_VERSION_BASE "Qt6")
set(QT_VERSION_BASE_LOWER "qt6")

# =============================================================================
# Vendored GDAL/PROJ/GEOS (ExternalProject-based, no system install needed)
# Default to OFF for now (requires first-time build of vendored deps)
# Set -DSICNU_VENDOR_GDAL=ON to build and use vendored GDAL/PROJ/GEOS
# =============================================================================
option(SICNU_VENDOR_GDAL "Build and use vendored GDAL/PROJ/GEOS from vendor/" OFF)
if(SICNU_VENDOR_GDAL)
    include(vendor_deps)
    sicnu_use_vendored_deps()
    message(STATUS "SICNU_VENDOR_GDAL=ON — building GDAL/PROJ/GEOS from vendor/")
endif()

# All Qt components required anywhere in the build are declared HERE, at the
# top level: importing them in subdirectory scopes (e.g. src/gui) is unreliable
# on some Qt 6.4 distro configs ("UiTools target mentioned as a dependency for
# qgis_gui, but not declared" — the umbrella config short-circuits on a cached
# Qt6_FOUND and the new component targets are never created).
# The minimum is 6.8: the code uses QtTypes (6.5+) and other post-6.4 APIs; CI
# provides Qt 6.8 via aqtinstall on every platform (Ubuntu's distro Qt 6.4.2 is
# too old for this codebase).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Svg Xml Sql Multimedia
                                       MultimediaWidgets Qml QuickWidgets SvgWidgets UiTools
                                       Core5Compat Test LinguistTools)
qt_standard_project_setup(REQUIRES 6.8)
sicnu_dep_note(Qt6 FOUND_VERSION "${Qt6_VERSION}" MODE config PATH "${Qt6_DIR}")

# When vendoring, directly include the config files to bypass Find module cache.
# On a fresh configure vendor_prefix is empty (ExternalProject builds at build time),
# so guard the includes and fall back to system libs with a warning.
if(SICNU_VENDOR_GDAL)
    if(EXISTS "${SICNU_VENDOR_PREFIX}/lib/cmake/gdal/GDALConfig.cmake"
       AND EXISTS "${SICNU_VENDOR_PREFIX}/lib/cmake/proj/proj-config.cmake"
       AND EXISTS "${SICNU_VENDOR_PREFIX}/lib/cmake/GEOS/geos-config.cmake")
        include("${SICNU_VENDOR_PREFIX}/lib/cmake/gdal/GDALConfig.cmake")
        include("${SICNU_VENDOR_PREFIX}/lib/cmake/proj/proj-config.cmake")
        include("${SICNU_VENDOR_PREFIX}/lib/cmake/GEOS/geos-config.cmake")
        set(GDAL_FOUND TRUE)
        set(PROJ_FOUND TRUE)
        set(GEOS_FOUND TRUE)
        message(STATUS "Found vendored GDAL ${GDAL_VERSION}")
        message(STATUS "Found vendored PROJ")
        message(STATUS "Found vendored GEOS")
    else()
        message(WARNING "SICNU_VENDOR_GDAL=ON but vendor_prefix not yet built (${SICNU_VENDOR_PREFIX} missing) — using system GDAL/PROJ/GEOS for this configure; run `cmake --build . --target vendor_gdal` then re-configure")
        sicnu_require_dependency(GDAL)
        sicnu_require_dependency(PROJ)
        sicnu_require_dependency(GEOS)
    endif()
else()
    sicnu_require_dependency(GDAL)
    sicnu_require_dependency(PROJ)
    sicnu_require_dependency(GEOS)
endif()
sicnu_require_dependency(BISON)
sicnu_require_dependency(FLEX)
sicnu_require_dependency(EXPAT)
sicnu_require_dependency(SQLite3)
sicnu_require_dependency(ZLIB)
sicnu_require_dependency(LibZip)
option(WITH_EPT "Build EPT point-cloud support" ON)
# ZSTD is only required for point cloud support (WITH_EPT)
if(WITH_EPT)
    sicnu_require_dependency(ZSTD)
endif()
# Protobuf — prefer the upstream CMake package (vcpkg / Homebrew ship
# protobuf-config.cmake with correct imported targets), but fall back to
# CMake's FindProtobuf module where no config exists: Ubuntu's libprotobuf-dev
# ships none, so CONFIG-only failed every Ubuntu CI configure. CONFIG mode
# does not define protobuf_generate_cpp, which src/core needs for the
# vector-tile proto, so load the module afterwards. FindProtobuf guards its
# imported targets with `if(NOT TARGET ...)`, so mixing modes is safe.
find_package(Protobuf QUIET CONFIG)
set(SICNU_PROTOBUF_MODE "module")
if(NOT Protobuf_FOUND)
    find_package(Protobuf MODULE REQUIRED)
elseif(NOT COMMAND protobuf_generate_cpp)
    find_package(Protobuf MODULE REQUIRED)
else()
    set(SICNU_PROTOBUF_MODE "config")
endif()
sicnu_dep_note(Protobuf FOUND_VERSION "${Protobuf_VERSION}" MODE "${SICNU_PROTOBUF_MODE}" PATH "${Protobuf_DIR}")
find_package(Qt6Keychain QUIET)
if(Qt6Keychain_FOUND)
    sicnu_dep_note(Qt6Keychain FOUND_VERSION "" MODE "config" PATH "${Qt6Keychain_DIR}")
else()
    sicnu_dep_note(Qt6Keychain MODE "absent" PATH "")
endif()
# PCRE2 and CURL are transitive dependencies (glib, Qt6, GDAL)
find_library(PCRE2_16 pcre2-16 REQUIRED)
find_library(PCRE2_8 pcre2-8 REQUIRED)
sicnu_require_dependency(CURL)
# macOS only: libtasn1 for the DER-encoded PKI ASN.1 workarounds in
# qgsauthcertutils (src/core links ${LIBTASN1_LIBRARY} under APPLE). Without
# the find_package the variables stay empty: compilation succeeds through
# the brew include path, then the link fails on every asn1_* symbol.
if(APPLE)
    sicnu_require_dependency(Libtasn1)
endif()
# Python: always required for build-time scripts; Development only when embedding
sicnu_require_dependency(Python COMPONENTS Interpreter)
if(SICNU_EMBED_PYTHON)
    sicnu_require_dependency(Python COMPONENTS Interpreter Development)
    message(STATUS "SICNU_EMBED_PYTHON=ON — linking embedded Python console")
else()
    message(STATUS "SICNU_EMBED_PYTHON=OFF — Python console disabled")
endif()

# OpenCV — OPTIONAL (SIFT georeferencing + supervised classification).
# Supports OpenCV 4.x (opencv4 cmake dir) and 5.x (opencv5 cmake dir).
if(NOT OpenCV_DIR OR OpenCV_DIR STREQUAL "OpenCV_DIR-NOTFOUND")
    if(EXISTS "/usr/lib/cmake/opencv5/OpenCVConfig.cmake")
        set(OpenCV_DIR "/usr/lib/cmake/opencv5" CACHE PATH "OpenCV config directory" FORCE)
    elseif(EXISTS "/usr/lib/cmake/opencv4/OpenCVConfig.cmake")
        set(OpenCV_DIR "/usr/lib/cmake/opencv4" CACHE PATH "OpenCV config directory" FORCE)
    endif()
endif()

# OpenCV 5 renamed cmake components: features2d→features, calib3d→calib.
# OpenCV 4/5 use different component names; do not pin a version here because
# OpenCV 5 rejects the historical 4.5 package-version constraint.
find_package(OpenCV QUIET COMPONENTS core imgproc ml features calib dnn)
if(NOT OpenCV_FOUND)
    find_package(OpenCV QUIET COMPONENTS core features2d imgproc calib3d ml dnn)
endif()
if(OpenCV_FOUND)
    message(STATUS "OpenCV ${OpenCV_VERSION} found — SIFT enabled")
    set(SICNU_HAS_OPENCV TRUE)
    sicnu_dep_note(OpenCV FOUND_VERSION "${OpenCV_VERSION}" MODE "config" PATH "${OpenCV_DIR}")
else()
    # NOTE (R28-T05): OpenCV is only "optional" for the SIFT/classification
    # operator families. sicnu_processing compiles cv::Mat change-detection
    # math unconditionally and refuses the configure without OpenCV (see
    # src/processing/CMakeLists.txt), so this branch is reached only when
    # that gate is about to fire.
    message(STATUS "OpenCV not found — sicnu_processing will fail the configure (set OpenCV_DIR)")
    set(SICNU_HAS_OPENCV FALSE)
    sicnu_dep_note(OpenCV MODE "absent" PATH "")
endif()

# Include FetchContent for dependency management (e.g. Catch2)
include(FetchContent)

# QCA — include directly from known install path or FindQCA result
include(${CMAKE_CURRENT_LIST_DIR}/cmake/FindQCA.cmake OPTIONAL)
if(QCA_FOUND)
  include_directories(SYSTEM ${QCA_INCLUDE_DIR} ${QCA_INCLUDE_DIR}/QtCrypto)
endif()

# Internal nlohmann_json: create interface target for vendored header
option(WITH_INTERNAL_NLOHMANN_JSON "Use the vendored nlohmann/json headers" ON)
if(WITH_INTERNAL_NLOHMANN_JSON)
  include_directories(SYSTEM ${CMAKE_SOURCE_DIR}/external/nlohmann)
  add_library(nlohmann_json INTERFACE)
  add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
else()
  find_package(nlohmann_json REQUIRED)
endif()

# Internal spatialindex
option(WITH_INTERNAL_SPATIALINDEX "Use the vendored spatialindex headers" ON)
if(WITH_INTERNAL_SPATIALINDEX)
  set(SPATIALINDEX_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/external/spatialindex/include)
  include_directories(SYSTEM ${SPATIALINDEX_INCLUDE_DIR})
endif()

# --- qgsconfig.h: all optional features OFF for P0 ---
# SICNU_GEO_RS: P3 — HAVE_GUI is set after WITH_GUI is declared below.
set(QGIS_VERSION_INT 10000)
set(QGIS_PLUGIN_SUBDIR "plugins")
set(QGIS_DATA_SUBDIR "share")
set(QGIS_LIBEXEC_SUBDIR "libexec")
set(QGIS_LIB_SUBDIR "lib")
set(QGIS_QML_SUBDIR "qml")
set(QGIS_SERVER_MODULE_SUBDIR "server")
set(QGIS_INCLUDE_DIR "include/qgis")
set(QGIS_BIN_DIR "bin")
set(QGIS_LIB_DIR "lib")
# Vendored subset: upstream QGIS defines QGIS_OUTPUT_DIRECTORY; we define it centrally
# so src/plugins and external/qspatialite map output to ${CMAKE_BINARY_DIR}/${QGIS_PLUGIN_SUBDIR}.
if(NOT DEFINED QGIS_OUTPUT_DIRECTORY OR QGIS_OUTPUT_DIRECTORY STREQUAL "")
  set(QGIS_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}" CACHE PATH "Output directory for QGIS-style plugins (vendored subset)")
endif()
if(QGIS_OUTPUT_DIRECTORY STREQUAL "")
  message(FATAL_ERROR "QGIS_OUTPUT_DIRECTORY must be non-empty")
endif()
set(QGISPOSTFIX "")
set(LIBRARY_TYPE SHARED)

# --- Install-tree RPATH (#1698) ---
# CMake strips the build RPATH at install time and this project never set an
# INSTALL_RPATH, so an installed bin/sicnu_geo_rs_cli could not locate the
# project's own lib/libsicnu_*.so without LD_LIBRARY_PATH/DYLD_* help. Make
# the install tree relocatable: executables in bin/ reach lib/ one level up,
# libraries in lib/ resolve sibling libraries in place. Declared before any
# add_subdirectory() so every target below inherits it. Windows has no RPATH
# by design — CMake already installs the DLL half of each SHARED target into
# bin/ next to the executables.
if(APPLE)
    set(CMAKE_INSTALL_RPATH "@loader_path/../lib;@loader_path")
elseif(UNIX)
    set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib;$ORIGIN")
endif()

# --- P0 options: disable optional features, use vendored deps ---
option(ENABLE_UNITY_BUILDS "Enable CMake unity builds" OFF)
option(WITH_INTERNAL_MESHOPTIMIZER "Use the vendored meshOptimizer library" ON)
option(WITH_VECTORTILE "Build vector-tile support" ON)
option(WITH_SFCGAL "Enable SFCGAL geometry backend" OFF)
if(WITH_SFCGAL)
    # EN-33-F01: src/core links SFCGAL::SFCGAL under this option but no
    # find_package(SFCGAL) ever ran, so WITH_SFCGAL=ON failed late at
    # generate time with a generic missing-imported-target error. Resolve the
    # dependency here (cmake/FindSFCGAL.cmake: config package first, module
    # fallback creates the SFCGAL::SFCGAL target) so a misconfigured ON fails
    # at configure time with the real reason.
    sicnu_require_dependency(SFCGAL)
endif()
option(USE_PRECOMPILED_HEADERS "Use precompiled headers where supported" ON)
option(WITH_PDAL "Enable PDAL point-cloud support" OFF)
option(WITH_COPC "Build COPC point-cloud support" ON)
option(WITH_POSTGRESQL "Enable PostgreSQL provider support" OFF)
option(WITH_SPATIALITE "Enable SpatiaLite provider support" OFF)
option(WITH_ORACLE "Enable Oracle provider support" OFF)
option(WITH_HANA "Enable SAP HANA provider support" OFF)
option(WITH_MESH_EXTRAS "Enable additional mesh processing features" OFF)
option(WITH_OPENCL "Enable OpenCL acceleration support" OFF)
option(WITH_3D "Build QGIS 3D support" OFF)
# Declared once here; the P3 GUI-options block below must not repeat it —
# CMake ignores a second option() and the duplicate only drifts (#1626).
option(WITH_QTWEBENGINE "Enable Qt WebEngine dependent features" OFF)
option(WITH_GRASS "Enable GRASS integration" OFF)
# The vendored QGIS subset omits provider plugins by default. Build the
# upstream QGIS 4.0.2 WMS provider core directly into qgis_core so WMS, WMTS,
# XYZ and TMS raster layers are available without a runtime plugin download.
# It uses only dependencies already required by qgis_core (Qt Network/Xml,
# GDAL and QGIS core); its GPL-2.0-or-later license matches QGIS core.
option(WITH_WMS "Build the QGIS WMS/WMTS/XYZ raster provider into qgis_core" ON)
option(WITH_SERVER "Build QGIS server components" OFF)
option(WITH_GUI "Build the Qt GUI library and desktop application" ON)
if(WITH_GUI)
  set(HAVE_GUI TRUE)
endif()
option(WITH_ANALYSIS "Build additional QGIS analysis components" OFF)
option(WITH_BINDINGS "Build language bindings" OFF)
option(WITH_AUTH "Build authentication framework support" ON)
if(WITH_AUTH AND NOT QCA_FOUND)
  message(FATAL_ERROR "WITH_AUTH requires QCA (Qt Cryptographic Architecture, libqca-qt6-dev). Install QCA or configure with -DWITH_AUTH=OFF; silently using a hard-coded include path hides the missing dependency until compile time.")
endif()
if(WITH_AUTH)
  set(HAVE_AUTH TRUE)
endif()
if(WITH_EPT)
  set(HAVE_EPT TRUE)
endif()
if(WITH_COPC)
  set(HAVE_COPC TRUE)
endif()
if(WITH_WMS)
  set(HAVE_WMS TRUE)
  message(STATUS "QGIS WMS provider enabled (WMS/WMTS/XYZ/TMS, static in qgis_core)")
endif()
option(ENABLE_TESTS "Build and register the test suite" ON)
if(ENABLE_TESTS AND NOT WITH_WMS)
  message(FATAL_ERROR "ENABLE_TESTS requires WITH_WMS: test_remote_map_display asserts that the wms provider is registered")
endif()
option(SICNU_EMBED_PYTHON "Embed optional Python console in desktop app" OFF)
option(ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(ENABLE_SANITIZERS)
    # Compile all source files with sanitizer instrumentation
    if(MSVC)
        # MSVC: only AddressSanitizer is supported
        add_compile_options(/fsanitize=address)
    else()
        # GCC/Clang: AddressSanitizer + UndefinedBehaviorSanitizer
        # Use -g1 (minimal debug info) to avoid GCC 16 ICE in dwarf2out.cc
        # -fno-sanitize=vptr: the vptr (typeinfo) check emits an undefined
        # reference to the typeinfo of every polymorphic static type at each
        # virtual call site. Our layering builds sicnu_data/sicnu_jobs as STATIC
        # libraries absorbed into several SHARED libraries (sicnu_processing,
        # sicnu_operators, ...), so a lib that USES RSOperator (defined in
        # libsicnu_operators) without linking it — e.g. atomic_algorithm_adapter
        # and job_engine — gets an unresolvable _ZTI reference and every test
        # binary aborts at load. vptr checks cannot function across this
        # boundary; heap/UB coverage (ASan + remaining UBSan) is unchanged.
        add_compile_options(-fsanitize=address,undefined -fno-sanitize=vptr -fno-omit-frame-pointer -g1)
        # Link sanitizer runtime into executables only (not shared libraries)
        # to avoid ld.so conflicts with non-instrumented system libraries (Qt6, GDAL, etc.)
        # --allow-shlib-undefined: our qgis_gui stubs have unresolved typeinfo for
        # header-only QScintilla stubs; the symbols are never called at runtime.
        # GNU-ld only: Apple ld rejects the flag (the sanitizer preset cannot
        # link on macOS without this guard) (#629).
        if(NOT APPLE)
            set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address,undefined -Wl,--allow-shlib-undefined")
        else()
            set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address,undefined -Wl,-undefined,dynamic_lookup")
        endif()
        # Also allow undefined symbols in shared libraries (same QScintilla stub reason)
        if(NOT APPLE)
            set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--allow-shlib-undefined")
        endif()
    endif()
    # LeakSanitizer suppression for test execution is configured in SicnuTestEnv;
    # a configure-time ENV assignment would not propagate to ctest.
endif()

# Release optimization flags. ENABLE_LTO is declared once above (NOT MSVC
# branch, default OFF per the #629 policy); re-declaring it here with ON
# silently flipped the default on GCC/Clang Release builds (#706).
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_compile_options(-O2 -DNDEBUG)
    if(ENABLE_LTO)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()

option(WITH_DRACO "Enable Draco geometry compression support" OFF)
option(WITH_INTERNAL_POLY2TRI "Use the vendored poly2tri library" ON)
option(WITH_INTERNAL_LAZPERF "Use the vendored laz-perf library" ON)
if(WITH_INTERNAL_LAZPERF)
  include_directories(SYSTEM ${CMAKE_SOURCE_DIR}/external/lazperf)
endif()

# ─── SICNU_BUILD_OTB: vendored ITK + OTB algorithm libraries ───────────
# Platform 3.0: optional ONNX Runtime model execution provider. OFF (or a
# missing dependency) compiles the graceful-degradation stub: models declaring
# framework "onnxruntime" surface runtime_unavailable, nothing else changes.
option(SICNU_WITH_ONNX_RUNTIME "Enable the ONNX Runtime inference provider" OFF)

# ONNX Runtime discovery (only meaningful with SICNU_WITH_ONNX_RUNTIME=ON):
# provide ONNXRUNTIME_ROOT_DIR pointing at the installation, or rely on
# standard prefix search. Both official layouts are accepted: the prebuilt
# release SDK ships include/onnxruntime_cxx_api.h, while distro/conda
# installs often use include/onnxruntime/onnxruntime_cxx_api.h.
if(SICNU_WITH_ONNX_RUNTIME)
    find_path(ONNXRUNTIME_INCLUDE_DIR NAMES onnxruntime/onnxruntime_cxx_api.h
                                          onnxruntime_cxx_api.h
              HINTS "${ONNXRUNTIME_ROOT_DIR}" ENV ONNXRUNTIME_ROOT_DIR
              PATH_SUFFIXES include/onnxruntime include)
    find_library(ONNXRUNTIME_LIBRARY NAMES onnxruntime onnxruntime_shared
                 HINTS "${ONNXRUNTIME_ROOT_DIR}" ENV ONNXRUNTIME_ROOT_DIR
                 PATH_SUFFIXES lib lib64)
    if(ONNXRUNTIME_INCLUDE_DIR AND ONNXRUNTIME_LIBRARY)
        message(STATUS "ONNX Runtime provider enabled (${ONNXRUNTIME_LIBRARY})")
    else()
        message(STATUS "ONNX Runtime requested but not found; provider compiled as a stub")
    endif()
endif()

option(SICNU_BUILD_OTB "Build vendored OTB + ITK algorithm libraries" OFF)
if(SICNU_BUILD_OTB)
    message(STATUS "SICNU_BUILD_OTB=ON — configuring vendored ITK + OTB")
    # Track whether vendored sources are actually present; SICNU_HAS_OTB must reflect reality
    # (otherwise tests/CMakeLists links non-existent OTBCommon target).
    set(_sicnu_otb_ok TRUE)
    # Force -fPIC for all OTB/ITK libraries (needed for shared module applications)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON CACHE BOOL "" FORCE)

    # ── ITK: only algorithm core modules ──────────────────────────────────
    set(ITK_BUILD_DEFAULT_MODULES OFF CACHE BOOL "" FORCE)

    # ── ITK: only algorithm core modules ──────────────────────────────────
    foreach(m
        # Core
        ITKCommon
        ITKFiniteDifference
        ITKGPUCommon
        ITKGPUFiniteDifference
        ITKImageAdaptors
        ITKImageFunction
        ITKMesh
        ITKQuadEdgeMesh
        ITKSpatialObjects
        ITKTransform
        # Filtering
        ITKAnisotropicSmoothing
        ITKAntiAlias
        ITKBiasCorrection
        ITKBinaryMathematicalMorphology
        ITKColormap
        ITKConvolution
        ITKCurvatureFlow
        ITKDeconvolution
        ITKDenoising
        ITKDisplacementField
        ITKDistanceMap
        ITKFastMarching
        ITKFFT
        ITKGPUAnisotropicSmoothing
        ITKGPUImageFilterBase
        ITKGPURegistrationCommon
        ITKGPUTotalVariation
        ITKGPUThresholding
        ITKGPUSmoothing
        ITKGPUPDEDeformableRegistration
        ITKImageCompare
        ITKImageCompose
        ITKImageFeature
        ITKImageFilterBase
        ITKImageFusion
        ITKImageGradient
        ITKImageGrid
        ITKImageIntensity
        ITKImageLabel
        ITKImageSources
        ITKImageStatistics
        ITKLabelMap
        ITKMathematicalMorphology
        ITKPath
        ITKQuadEdgeMeshFiltering
        ITKSmoothing
        ITKSpatialFunction
        ITKThresholding
        # ThirdParty / Numerics
        ITKEigen
        ITKNarrowBand
        ITKOptimizers
        ITKOptimizersv4
        ITKPolynomials
        ITKStatistics
        # Registration
        ITKRegistrationCommon
        ITKMetricsv4
        ITKPDEDeformableRegistration
        ITKRegistrationMethodsv4
        # Segmentation
        ITKClassifiers
        ITKConnectedComponents
        ITKDeformableMesh
        ITKKLMRegionGrowing
        ITKLabelVoting
        ITKLevelSets
        ITKLevelSetsv4
        ITKMarkovRandomFieldsClassifiers
        ITKRegionGrowing
        ITKSignedDistanceFunction
        ITKVoronoi
        ITKWatersheds
        # IO
        ITKIOImageBase
        ITKIOTIFF
        ITKIOGDAL
        ITKIOGEOM
        ITKIOPNG
        ITKIOJPEG
        ITKIOMeta
        ITKIORAW
        ITKNrrdIO
    )
        set(Module_${m} ON CACHE BOOL "" FORCE)
    endforeach()
    set(ITK_WRAP_PYTHON OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(ITK_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/itk_ref/CMakeLists.txt")
        add_subdirectory(itk_ref)
    else()
        message(FATAL_ERROR
            "SICNU_BUILD_OTB=ON requires the optional vendored ITK tree at "
            "itk_ref/CMakeLists.txt. Provision itk_ref or configure with SICNU_BUILD_OTB=OFF; "
            "silently skipping ITK would make the ci-full preset lie about OTB coverage.")
    endif()

    # Tell OTB where to find the built ITK
    set(ITK_DIR "${CMAKE_BINARY_DIR}/itk_ref" CACHE PATH "ITK build directory" FORCE)

    # ── OTB: only core modules (Applications/Wrappers disabled — use CLI wrappers) ──
    set(OTB_BUILD_DEFAULT_MODULES OFF CACHE BOOL "" FORCE)
    foreach(m
        OTBCommon
        OTBImageBase
        OTBImageManipulation
        OTBObjectList
        OTBImageIO
        OTBStreaming
        OTBStatistics
        OTBLabelling
    )
        set(Module_${m} ON CACHE BOOL "" FORCE)
    endforeach()
    # Disable all Application/Wrapper modules (use CLI wrappers instead)
    set(Module_OTBApplicationEngine OFF CACHE BOOL "" FORCE)
    set(Module_OTBAppCore OFF CACHE BOOL "" FORCE)
    set(Module_OTBCommandLine OFF CACHE BOOL "" FORCE)
    # Disable all Application submodules and TestKernel
    file(GLOB OTB_APP_MODULES "${CMAKE_SOURCE_DIR}/otb_ref/Modules/*/Applications/otb-module.cmake")
    foreach(app_module ${OTB_APP_MODULES})
        get_filename_component(app_dir ${app_module} DIRECTORY)
        get_filename_component(app_name ${app_dir} NAME)
        set(Module_${app_name} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(Module_OTBTestKernel OFF CACHE BOOL "" FORCE)

    # Tell OTB where to find GDAL. The main project has already required
    # GDAL::GDAL, but OTB consumes the legacy variables; derive them honestly
    # and fail the explicit OTB build if they cannot be determined.

    # OTB requires Boost (filesystem, serialization). Headers must match the
    # system runtime ABI; refs/boost is only one optional candidate and may be
    # absent or carry a different minor version.
    include(sicnu_boost)
    sicnu_resolve_boost_for_otb(SICNU_BOOST_INCLUDE_DIR SICNU_BOOST_VERSION)
    set(Boost_FILESYSTEM_LIBRARY "${SICNU_BOOST_FILESYSTEM_LIBRARY}")
    set(Boost_SERIALIZATION_LIBRARY "${SICNU_BOOST_SERIALIZATION_LIBRARY}")

    if(Boost_FILESYSTEM_LIBRARY AND Boost_SERIALIZATION_LIBRARY)
        message(STATUS "Found system Boost libraries: ${Boost_FILESYSTEM_LIBRARY}")
        # Create imported targets
        if(NOT TARGET Boost::filesystem)
            add_library(Boost::filesystem STATIC IMPORTED)
        endif()
        set_target_properties(Boost::filesystem PROPERTIES
            IMPORTED_LOCATION "${Boost_FILESYSTEM_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${SICNU_BOOST_INCLUDE_DIR}"
        )
        if(NOT TARGET Boost::serialization)
            add_library(Boost::serialization STATIC IMPORTED)
        endif()
        set_target_properties(Boost::serialization PROPERTIES
            IMPORTED_LOCATION "${Boost_SERIALIZATION_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${SICNU_BOOST_INCLUDE_DIR}"
        )
    else()
        message(FATAL_ERROR "Boost libraries not found. Please install libboost-filesystem-dev and libboost-serialization-dev")
    endif()

    # Pre-set all Boost variables so OTB's patched Boost init skips find_package
    set(Boost_FOUND TRUE)
    set(Boost_INCLUDE_DIRS "${SICNU_BOOST_INCLUDE_DIR}")
    set(Boost_LIBRARIES "Boost::filesystem;Boost::serialization")
    set(Boost_INCLUDE_DIR "${SICNU_BOOST_INCLUDE_DIR}")
    set(Boost_FILESYSTEM_FOUND TRUE)
    set(Boost_SERIALIZATION_FOUND TRUE)
    set(Boost_VERSION "${SICNU_BOOST_VERSION}")
    set(Boost_VERSION_STRING "${SICNU_BOOST_VERSION}")
    set(Boost_USE_STATIC_LIBS ON)
    set(Boost_USE_MULTITHREADED ON)
    
    # CMake policy CMP0167: FindBoost is removed. Set to NEW to use CONFIG mode.
    if(POLICY CMP0167)
        cmake_policy(SET CMP0167 NEW)
    endif()

    set(OTB_USE_QT OFF CACHE BOOL "" FORCE)
    set(OTB_WRAP_PYTHON OFF CACHE BOOL "" FORCE)
    set(OTB_BUILD_MODULE_AS_STANDALONE OFF CACHE BOOL "" FORCE)
    set(OTB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(OTB_DATA_ROOT "" CACHE PATH "OTB data root" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

    # Disable optional OTB ThirdParty activation options
    set(OTB_USE_OPENMP OFF CACHE BOOL "" FORCE)
    set(OTB_USE_SSE_FLAGS OFF CACHE BOOL "" FORCE)

    # OTB's GDAL init uses legacy GDAL_INCLUDE_DIR/GDAL_LIBRARY variables.
    # Modern GDAL (4.x) CMake config doesn't set these, so provide them.
    if(NOT GDAL_INCLUDE_DIR)
        if(TARGET GDAL::GDAL)
            get_target_property(GDAL_INCLUDE_DIR GDAL::GDAL INTERFACE_INCLUDE_DIRECTORIES)
        endif()
        if(NOT GDAL_INCLUDE_DIR)
            find_path(GDAL_INCLUDE_DIR gdal.h PATHS /usr/include /usr/local/include)
        endif()
    endif()
    if(NOT GDAL_LIBRARY)
        if(TARGET GDAL::GDAL)
            get_target_property(GDAL_LIBRARY GDAL::GDAL IMPORTED_LOCATION)
            if(NOT GDAL_LIBRARY)
                get_target_property(GDAL_LIBRARY GDAL::GDAL IMPORTED_LOCATION_RELEASE)
            endif()
        endif()
        if(NOT GDAL_LIBRARY)
            find_library(GDAL_LIBRARY NAMES gdal PATHS /usr/lib /usr/local/lib)
        endif()
    endif()
    if(NOT GDAL_INCLUDE_DIR OR NOT GDAL_LIBRARY)
        message(FATAL_ERROR
            "SICNU_BUILD_OTB=ON requires a resolvable GDAL include directory and library; "
            "refusing to force GDAL_FOUND=TRUE for a NOTFOUND dependency")
    endif()
    set(GDAL_INCLUDE_DIRS "${GDAL_INCLUDE_DIR}")
    set(GDAL_LIBRARIES "${GDAL_LIBRARY}")
    set(GDAL_FOUND TRUE)
    # Skip GDAL config checking (try_run tests fail on Linux due to empty TEMP var)
    set(GDAL_CONFIG_CHECKING OFF CACHE BOOL "Tests to check gdal config." FORCE)

    # TinyXML is not available as a system package on this system.
    # Build a vendored copy from source and pre-set variables for OTB.
    add_subdirectory(cmake/TinyXML)
    set(TINYXML_FOUND TRUE CACHE BOOL "" FORCE)
    set(TINYXML_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/cmake/TinyXML/src" CACHE PATH "" FORCE)
    set(TINYXML_INCLUDE_DIRS "${CMAKE_SOURCE_DIR}/cmake/TinyXML/src" CACHE PATH "" FORCE)
    set(TINYXML_LIBRARY "tinyxml_vendored" CACHE STRING "" FORCE)
    set(TINYXML_LIBRARIES "tinyxml_vendored" CACHE STRING "" FORCE)
    set(TINYXML_VERSION "2.6.2" CACHE STRING "" FORCE)
    set(TIXML_TEST_STL TRUE CACHE BOOL "TinyXML STL test result" FORCE)

    # OTB CMAKE_SOURCE_DIR patches applied: GDAL init, GenerateExportHeaderCustom,
    # PreventInSourceBuilds, GetVersionFromGitTag, uninstall target all use OTB_SOURCE_DIR.
    # TinyXML init skips find_package when pre-set.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/otb_ref/CMakeLists.txt")
        add_subdirectory(otb_ref)
    else()
        message(FATAL_ERROR
            "SICNU_BUILD_OTB=ON requires the optional vendored OTB tree at "
            "otb_ref/CMakeLists.txt. Provision otb_ref or configure with SICNU_BUILD_OTB=OFF; "
            "silently skipping OTB would make the ci-full preset lie about OTB coverage.")
    endif()

    if(_sicnu_otb_ok)
        set(SICNU_HAS_OTB TRUE)
    else()
        set(SICNU_HAS_OTB FALSE)
        message(WARNING "SICNU_HAS_OTB stays FALSE — OTB smoke test will be skipped")
    endif()
endif()

# GSL: required for Helmert/projective least-squares in the georeferencer
# (QgsLeastSquares::helmert uses LU decomposition, ::projective uses SVD).
# Mirrors upstream QGIS: WITH_GSL gates the HAVE_GSL config macro.
set(WITH_GSL TRUE CACHE BOOL "Determines whether GSL library should be used")
if(WITH_GSL)
  sicnu_require_dependency(GSL)
  set(HAVE_GSL TRUE)
endif()

# configure_file AFTER all HAVE_* variables are resolved
configure_file(cmake_templates/qgsconfig.h.in ${CMAKE_BINARY_DIR}/qgsconfig.h)
include_directories(${CMAKE_BINARY_DIR})

# jsoncpp: normalize the CMake package across platforms. Upstream configs and
# vcpkg export a `jsoncpp` target, but Ubuntu 24.04's libjsoncpp-dev exports
# only `jsoncpp_lib`/`jsoncpp_static` (and no JSONCPP_* variables). Create a
# canonical `jsoncpp` target plus JSONCPP_* variables so every consumer below
# (processing, operators, workflow, jobs, cli, app, tests) links a real target
# that carries the include dir (e.g. /usr/include/jsoncpp) instead of a bare
# -ljsoncpp with no -I path.
find_package(jsoncpp QUIET)
if(NOT TARGET jsoncpp)
  if(TARGET JsonCpp::JsonCpp)
    add_library(jsoncpp INTERFACE IMPORTED)
    set_target_properties(jsoncpp PROPERTIES INTERFACE_LINK_LIBRARIES JsonCpp::JsonCpp)
    get_target_property(JSONCPP_INCLUDE_DIRS JsonCpp::JsonCpp INTERFACE_INCLUDE_DIRECTORIES)
    set(JSONCPP_LIBRARIES JsonCpp::JsonCpp)
  elseif(TARGET jsoncpp_lib)
    add_library(jsoncpp INTERFACE IMPORTED)
    set_target_properties(jsoncpp PROPERTIES INTERFACE_LINK_LIBRARIES jsoncpp_lib)
    get_target_property(JSONCPP_INCLUDE_DIRS jsoncpp_lib INTERFACE_INCLUDE_DIRECTORIES)
    set(JSONCPP_LIBRARIES jsoncpp_lib)
  elseif(TARGET jsoncpp_static)
    add_library(jsoncpp INTERFACE IMPORTED)
    set_target_properties(jsoncpp PROPERTIES INTERFACE_LINK_LIBRARIES jsoncpp_static)
    get_target_property(JSONCPP_INCLUDE_DIRS jsoncpp_static INTERFACE_INCLUDE_DIRECTORIES)
    set(JSONCPP_LIBRARIES jsoncpp_static)
  endif()
endif()
if(NOT TARGET jsoncpp AND NOT JSONCPP_LIBRARIES)
  # pkg-config-only distributions (e.g. Arch Linux's jsoncpp package ships no
  # CMake package config at all): fall back to plain header/library search.
  # find_path returns the directory CONTAINING json/json.h — /usr/include on
  # Arch, /usr/include/jsoncpp on Ubuntu — which is exactly what consumers
  # need on their include path either way.
  find_path(JSONCPP_INCLUDE_DIRS NAMES json/json.h)
  find_library(JSONCPP_LIBRARIES NAMES jsoncpp)
  if(JSONCPP_INCLUDE_DIRS AND JSONCPP_LIBRARIES)
    message(STATUS "jsoncpp found via find_path/find_library fallback (pkg-config-only distro)")
  endif()
endif()
if(TARGET jsoncpp AND NOT JSONCPP_LIBRARIES)
  set(JSONCPP_LIBRARIES jsoncpp)
endif()
if(NOT JSONCPP_INCLUDE_DIRS OR JSONCPP_INCLUDE_DIRS MATCHES "NOTFOUND")
  set(JSONCPP_INCLUDE_DIRS "")
endif()
if(JSONCPP_INCLUDE_DIRS)
  message(STATUS "jsoncpp include dir: ${JSONCPP_INCLUDE_DIRS}")
  # jsoncpp headers are consumed transitively via public processing headers
  # (e.g. algorithm_descriptor.h includes <json/json.h>), so every target that
  # pulls those headers needs the include path — not just targets that link
  # jsoncpp themselves (e.g. sicnu_python_isolated).
  include_directories(SYSTEM ${JSONCPP_INCLUDE_DIRS})
endif()
if(NOT TARGET jsoncpp AND NOT JSONCPP_LIBRARIES)
  message(FATAL_ERROR "jsoncpp not found: install libjsoncpp-dev or set jsoncpp_DIR; configure must fail here instead of at the first <json/json.h> compile")
endif()
if(TARGET jsoncpp OR JSONCPP_LIBRARIES)
  sicnu_dep_note(jsoncpp MODE "config" PATH "${JSONCPP_INCLUDE_DIRS}")
else()
  sicnu_dep_note(jsoncpp MODE "absent" PATH "")
endif()

# ─── Portable feature probes: COMPILE CHECKS, never version guesses ─────────
# #1108's lesson: version-range ifdefs guessed the GDAL 3.8.4 API wrong (the
# single-argument CPLErrorStateBackuper constructor is 3.9+). Each probe
# compiles against the headers actually found and records the result; the
# generated ${CMAKE_BINARY_DIR}/sicnu_feature_probes.h defines every macro to
# 0 or 1 so consumers can #if without #ifdef dances. tests/test_feature_probes
# pins the contract (and fails to compile without the header).
include(SicnuFeatureProbes)
sicnu_feature_probe(SICNU_HAVE_GDAL_QUIET_ERROR_CTOR
  "GDAL single-argument CPLErrorStateBackuper(handler) constructor (GDAL 3.9+)"
  INCLUDES "#include <gdal.h>"
  CODE "CPLErrorStateBackuper state(CPLQuietErrorHandler)"
  REQUIRED_INCLUDES "${GDAL_INCLUDE_DIRS}"
  REQUIRED_LIBRARIES "GDAL::GDAL"
  DEPENDS GDAL::GDAL)
sicnu_feature_probe(SICNU_HAVE_GDAL_ERROR_HANDLER_PUSHER
  "GDAL CPLerrorHandlerPusher RAII — portable error quieting (works on GDAL 3.8+)"
  INCLUDES "#include <gdal.h>"
  CODE "CPLErrorHandlerPusher push(CPLQuietErrorHandler)"
  REQUIRED_INCLUDES "${GDAL_INCLUDE_DIRS}"
  REQUIRED_LIBRARIES "GDAL::GDAL"
  DEPENDS GDAL::GDAL)
sicnu_feature_probe(SICNU_HAVE_STD_FORMAT
  "C++20 std::format (GCC 13+, MSVC 19.29+, libc++ 15+)"
  INCLUDES "#include <format>"
  CODE "return static_cast<int>(std::format(\"{}\", 42).size()) == 2 ? 0 : 1")
sicnu_feature_probe(SICNU_HAVE_STD_STACKTRACE
  "C++23 <stacktrace> current() (GCC 12+, MSVC 19.30+)"
  INCLUDES "#include <stacktrace>"
  CODE "std::stacktrace st = std::stacktrace::current()")
# Qt's include dirs read from the imported target (Qt6Core_INCLUDE_DIRS is not
# reliably populated on every Qt config).
get_target_property(SICNU_QT6CORE_INCLUDES Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
# MSVC needs /Zc:__cplusplus or Qt's headers refuse to compile in a
# try-compile (qt_standard_project_setup adds it to the main project only).
if(MSVC)
    set(SICNU_QT_TYPES_PROBE_FLAGS "/Zc:__cplusplus")
endif()
sicnu_feature_probe(SICNU_HAVE_QT6_QTYPES
  "Qt6 QtTypes header (Qt 6.5+, project minimum 6.8)"
  INCLUDES "#include <QtTypes>"
  CODE "return QT_VERSION_MAJOR >= 6 ? 0 : 1"
  REQUIRED_FLAGS "${SICNU_QT_TYPES_PROBE_FLAGS}"
  REQUIRED_INCLUDES "${SICNU_QT6CORE_INCLUDES}"
  DEPENDS Qt6::Core)
sicnu_feature_probes_report()
sicnu_write_feature_probes_header("${CMAKE_BINARY_DIR}/sicnu_feature_probes.h")

# R6: bottom-layer durability authority (Qt-free leaf; the single sidecar
# write authority) — added before every consumer.
add_subdirectory(src/platform)
add_subdirectory(src/core)
add_subdirectory(src/data)
# RS14-05 Process-aware Experiment Grader (ADR 0174): pure C++20 + jsoncpp
# leaf library (sicnu_grader) — zero Qt/GDAL/sicnu dependencies, no I/O.
add_subdirectory(src/grader)
# sicnu.lab-pack/1 data pack contract: Qt-free shared leaf — the ONE
# parser/validator consumed by both sicnu::agent (Qt façade) and
# sicnu::teaching_admin (pack inventory/preflight). No second pack truth.
add_subdirectory(src/lab_pack)
# Dataset, Experiment & Reproducibility Foundation 5.0 (ADR 0134-0138): the
# science-core stores over sicnu_data (dataset identity/manifest/splits) and
# sicnu_dataset (experiment/run/metrics). Qt-free leaves; tests and src/app
# link Sicnu::dataset / Sicnu::experiment.
add_subdirectory(src/dataset)
# Scene/Dataset Suitability Assessor (RS14): goal-vs-data fit report before any
# compute. Pure science-core leaf over Sicnu::data/Sicnu::dataset vocabulary.
add_subdirectory(src/suitability)
add_subdirectory(src/experiment)
# Parameter Sensitivity & Uncertainty Studio (RS14-07): studies the existing
# experiment/execution authorities — never a second store or scheduler.
add_subdirectory(src/study)
# Experiment Exploration Studio projection leaf (Qt Core): unifies study /
# faultlab / debugger evidence into teaching view models. Must follow study.
add_subdirectory(src/experiment_studio)
# Teacher Authoring & Assessment Console (Qt Core orchestration leaf).
# Parallel to #1237 teaching / #1238 experiment_studio — owns teaching_admin only.
add_subdirectory(src/teaching_admin)
# RS14-06 Experiment Debugger (ADR 0174): read-only first-divergence
# projection over recorded run evidence. Leaf over Sicnu::experiment +
# sicnu_workflow read surfaces; consumers are opt-in (tests, future CLI/GUI).
add_subdirectory(src/experiment/debugger)
# Unified Scientific Verifier Slice A (#1191, ADR 0172): the one verification
# truth — status lattice, versioned spec/report serde, sha256. Qt-free leaf;
# the verifier authority: the ADR 0172 provider adapters in src/verify_adapters
# (below) compile against these headers, while the parallel core in
# src/verification is included by no production TU (split notice there).
add_subdirectory(src/verify)
# RS14-03 Scientific Repair Planner (ADR 0174): explicit, auditable,
# rejectable repair candidate plans over preflight findings. Qt-free leaf.
add_subdirectory(src/repair_planner)
# RS14-02 Scientific Preflight Engine: typed findings + versioned, deterministic
# PreflightReport judged before execution. Qt/QGIS/GDAL-free leaf.
add_subdirectory(src/preflight)
# RS14-20 Scientific Recipe Compiler (#1206): LabSpec → versioned
# machine-readable recipes. Qt-free leaf over the lab contract chain.
add_subdirectory(src/recipes)
# RS14-11 Evidence-first Agent Session (ADR 0175): bounded, auditable
# orchestration loop core — session state machine, decision records, journal,
# seams, policy. Qt-free leaf; the Qt-capable adapter stays out of this dir.
add_subdirectory(src/agent_loop)
# RS14-07 Study → ExecutionPlane adapter: thin bridge routing study points
# through the single execution spine (pattern: src/experiment/bridge). Links
# Sicnu::study and sicnu_task_center — the latter is defined in src/processing
# below; CMake resolves target names at generate time. Consumers are opt-in.
add_subdirectory(src/study/bridge)
# Unified Help, Hint & Diagnostic Knowledge System 6.0: single authority for
# help/diagnostic knowledge (descriptor model, registry, search, JSON store,
# projections). Qt-core leaf over Sicnu::data; reads authoritative catalogs
# through narrow source interfaces, never links the app/operator layers.
add_subdirectory(src/help)
# Explainable Scientific Workflow (RS14-15, ADR 0167): per-step explanation
# schema, authored-guidance store, builder and hallucination-guard validator.
# Pure C++20 + jsoncpp leaf; authoritative facts enter through narrow source
# interfaces implemented by src/explain/adapters (added after src/workflow).
add_subdirectory(src/explain)
# Geospatial I/O Foundation 4.0 (Qt-free leaf: canonical metadata, CRS policy,
# raster/vector I/O contracts, format profiles, COG, STAC, multidim, doctor).
add_subdirectory(src/geospatial)
# ADR 0172 real provider adapters (filesystem/exp-rs-prov/d17 checkpoint,
# GDAL grid probe): they adapt the authorities above onto the verifier's
# provider seam and judge nothing. Placed after geospatial (the gdal variant
# links Sicnu::Geospatial); the verifier leaf itself stays dependency-free.
add_subdirectory(src/verify_adapters)
# Execution & Data Plane 3.0 runtime services (chunk graph, GPU plane, worker
# host, telemetry). Qt-free leaf; must precede processing (fused-chain executor).
add_subdirectory(src/runtime)
# Scientific Fault Injection Lab Framework (RS14-13). Qt-free C++20 leaf over
# jsoncpp only; placed after the runtime/data leaves, before consumers.
add_subdirectory(src/faultlab)
# Experiment Exploration Studio live-execution bridge: composes the REAL
# providers (StudyRunner + execution spine, GDAL summarizer, debugger
# evidence, faultlab sandbox, capsule IO) with the projection leaf. Opt-in
# surface for the dock/tests; after every alias it links.
add_subdirectory(src/experiment_studio/live)
add_subdirectory(src/analysis)
add_subdirectory(src/app/georeferencer)
add_subdirectory(src/app/classification)
add_subdirectory(src/app/obia)
# SICNU_GEO_RS: P3 GUI options — disable optional deps not installed on this system
option(WITH_QWTPOLAR "Enable QwtPolar dependent widgets" OFF)
option(WITH_QSCINTILLA "Enable QScintilla dependent widgets" OFF)
option(WITH_QTGAMEPAD "Enable Qt Gamepad integration" OFF)
option(WITH_QUICK "Enable Qt Quick/QML dependent features" OFF)
add_subdirectory(src/ui)
add_subdirectory(src/native)
if(WITH_GUI)
  add_subdirectory(src/gui)
endif()
add_subdirectory(src/processing)
# Study → ExecutionPlane adapter (RS14-07): thin opt-in bridge leaf; must
# follow src/processing because it links the sicnu_task_center target defined
# there (pattern: src/experiment/bridge after its workflow dependency).
# RS14-12 teaching autonomy ladder: Qt-free policy leaf; must precede the
# agent library that links it (and hosts the two gate call sites).
add_subdirectory(src/agent/autonomy)
# Undergraduate Lab Cockpit projection leaf (student UI projects these VMs).
add_subdirectory(src/teaching)
add_subdirectory(src/agent)

# SICNU_GEO_RS: extra include paths needed by unconditional core sources
if(QCA_FOUND)
  target_include_directories(qgis_core SYSTEM PRIVATE ${QCA_INCLUDE_DIR} ${QCA_INCLUDE_DIR}/QtCrypto)
elseif(UNIX)
  target_include_directories(qgis_core SYSTEM PRIVATE /usr/include/qt6/Qca-qt6/QtCrypto)
endif()
target_include_directories(qgis_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src/core/providers/vpc
  ${CMAKE_SOURCE_DIR}/src/core/providers/copc
  ${CMAKE_SOURCE_DIR}/src/core/providers/ept
)

# SICNU_GEO_RS: Plugin architecture subdirectories
add_subdirectory(src/plugins)
add_subdirectory(src/operators)
# Contract Platform 9.0: canonical descriptors, contract graph and the
# mechanical drift scanners (test/tooling side, zero product runtime cost).
add_subdirectory(src/contracts)
# RS14-09 Scientific Task Planner (recovery of PR #1193): goal → explainable
# ScientificPlan decision layer. Pure C++20, links sicnu_contracts only.
# Planning-only: never executes operators (kill-switch = no target links it).
add_subdirectory(src/planner)
# R3 planner live capability seam: the capability-mirror → CapabilityProvider
# adapter (production implementation of the injected seam; core unchanged).
add_subdirectory(src/planner/live)
# RS14-11: evidence-first agent session orchestration — pure C++20 core
# (state machine, decision records, journal, seams). The Qt-capable
# production adapter and tool live in src/agent/tools.
# RS14-01 Scientific Data Passport: versioned read-only scientific asset
# state layer (Qt-free, jsoncpp-only core).
add_subdirectory(src/scientific_state)
add_subdirectory(src/scientific_state/gdal)
add_subdirectory(src/scientific_state/catalog)
# Science Context Broker & Skill Router (Qt-free projection over passport/capability/recipe).
add_subdirectory(src/science_context)
# RS14 agent-benchmark: offline traces-in agent trajectory benchmark.
# Plain C++20 + jsoncpp, no Qt (headless harness; see docs/agent/benchmark-harness.md).
add_subdirectory(src/agentbench)
# Agent Operations & Recovery Control Center (compose authorities only).
add_subdirectory(src/agent_ops)
# RS14-10 parallel verifier core (#1601): ADR 0172's decision text names this
# directory, but the verifier authority is src/verify above — the hardening
# recon records src/verify as the master authority and this as the old
# parallel implementation. Three-valued verification of declared expectations.
# Qt-free and QGIS-free by design, so it stays usable headless; must follow
# src/contracts (packs_builtin reads the registry) and src/geospatial (the
# module compiles in the repo's single sha256 TU). No production includer —
# the only linkers are the test_verifier_* lanes in tests/CMakeLists.txt — so
# it is wired for that suite alone.
add_subdirectory(src/verification)
# Read-only operator registry adapter for the help layer (CLI/GUI/tests).
# Must follow src/operators: the adapters link the sicnu_operators target.
add_subdirectory(src/help/adapters)
add_subdirectory(src/workflow)
# Workflow → experiment auto-recording adapter (goal 8.0). Must follow
# src/workflow: the adapter links the sicnu_workflow target.
add_subdirectory(src/experiment/bridge)
add_subdirectory(src/jobs)
# LabSpec v3 lab runtime (rs14-labspec2-runtime, ADR 0174). Qt-free metadata
# layer; depends on jsoncpp only.
add_subdirectory(src/lab)
add_subdirectory(src/python/isolated)
add_subdirectory(src/python/sdk)
# ExpRS Developer Platform public SDK (plugin infrastructure + install/export)
add_subdirectory(src/sdk)
# Headless CLI pipeline executor (depends on sicnu_operators)
add_subdirectory(src/cli)
if(WITH_GUI)
  add_subdirectory(src/app)
endif()
# Agent Ops Control Center UI + Qt benchmark store writer (after app/Qt).
if(WITH_GUI)
  add_subdirectory(src/app/agent_ops)
endif()
# Lab Sample Data Foundry (D1) + offline classroom bundle (D7): standalone
# deterministic sample-data generator (tools/sicnu_generate_samples).
# Qt-free — GDAL + jsoncpp only — so it configures unconditionally on every
# lane; see tools/CMakeLists.txt.
add_subdirectory(tools)

# Shared-library link guard (review P0-3): make a sicnu_* SHARED library
# with an unresolved symbol fail at its own link step on Linux instead of
# breaking every downstream executable. See cmake/SicnuSharedLinkGuard.cmake.
include(SicnuSharedLinkGuard)
sicnu_apply_shared_link_guard()

# Module registry validation + per-module build targets (cmake/modules.json):
# coverage of src/** library targets, layered acyclic depends_on, actual link
# edges ⊆ declared edges; creates the `module_<name>` aggregate targets and
# <build>/sicnu-module-graph.json. See docs/architecture/module-map.md.
include(SicnuModules)
sicnu_apply_module_registry()

# SICNU_GEO_RS: Unit tests (Catch2)
if(ENABLE_TESTS)
    enable_testing()
    # QGIS/Qt/GDAL driver singletons live for the process lifetime and are
    # reported as leaks; ctest must suppress them for test discovery too.
    # Written unconditionally (#706): previously only the sanitizer branch
    # wrote it, so non-sanitizer lanes relied on CI exporting LSAN_OPTIONS.
    # #730: also pin PYTHONHOME, LD_LIBRARY_PATH=/usr/lib, and QT_IM_MODULE so
    # the documented ctest command is not red for environment reasons.
    include(SicnuTestEnv)
    sicnu_configure_test_harness_env()
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        fa43b77429ba76c462b1898d6cd2f2d7a9416b14 # v3.7.1
    )
    FetchContent_MakeAvailable(Catch2)
    add_subdirectory(tests)
    add_subdirectory(tests/components)
endif()

# =============================================================================
# D6 i18n — zh_CN translation pipeline (sicnu_i18n)
#
# tr() source text is English; Simplified Chinese ships as a Qt translation.
# resources/translations/sicnu_zh_CN.ts is tracked; the compiled .qm lands in
# the build tree at build time and is never committed. lupdate is an explicit
# maintenance target (sicnu_i18n_update) so ordinary builds never rewrite a
# tracked source file.
# =============================================================================
set(SICNU_ZH_CN_TS "${CMAKE_SOURCE_DIR}/resources/translations/sicnu_zh_CN.ts")
set(SICNU_ZH_CN_QM_DIR "${CMAKE_BINARY_DIR}/resources/translations")
set(SICNU_ZH_CN_QM "${SICNU_ZH_CN_QM_DIR}/sicnu_zh_CN.qm")
file(MAKE_DIRECTORY "${SICNU_ZH_CN_QM_DIR}")
add_custom_command(
  OUTPUT "${SICNU_ZH_CN_QM}"
  COMMAND Qt6::lrelease -silent "${SICNU_ZH_CN_TS}" -qm "${SICNU_ZH_CN_QM}"
  DEPENDS "${SICNU_ZH_CN_TS}"
  COMMENT "lrelease sicnu_zh_CN.ts -> sicnu_zh_CN.qm (D6 i18n)"
  VERBATIM
)
# Qt's standard widgets/dialogs need their own catalog. Resolve the configured
# kit's qmake target, including kits with only per-configuration tool locations;
# do not discover another Qt installation through PATH.
set(_sicnu_qmake "")
if(TARGET Qt6::qmake)
  get_target_property(_sicnu_qmake Qt6::qmake IMPORTED_LOCATION)
  if(NOT _sicnu_qmake)
    get_target_property(_sicnu_qmake_configs Qt6::qmake IMPORTED_CONFIGURATIONS)
    foreach(_config IN LISTS _sicnu_qmake_configs)
      get_target_property(_sicnu_qmake Qt6::qmake "IMPORTED_LOCATION_${_config}")
      if(_sicnu_qmake)
        break()
      endif()
    endforeach()
  endif()
endif()
set(_sicnu_qt_translations "")
if(_sicnu_qmake)
  execute_process(COMMAND "${_sicnu_qmake}" -query QT_INSTALL_TRANSLATIONS
    OUTPUT_VARIABLE _sicnu_qt_translations OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _sicnu_qmake_result ERROR_QUIET)
  if(NOT _sicnu_qmake_result EQUAL 0)
    set(_sicnu_qt_translations "")
  endif()
endif()
set(_sicnu_i18n_qm_files "${SICNU_ZH_CN_QM}")
if(_sicnu_qt_translations AND EXISTS "${_sicnu_qt_translations}/qtbase_zh_CN.qm")
  set(SICNU_QTBASE_ZH_CN_QM "${SICNU_ZH_CN_QM_DIR}/qtbase_zh_CN.qm")
  add_custom_command(OUTPUT "${SICNU_QTBASE_ZH_CN_QM}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${_sicnu_qt_translations}/qtbase_zh_CN.qm" "${SICNU_QTBASE_ZH_CN_QM}"
    DEPENDS "${_sicnu_qt_translations}/qtbase_zh_CN.qm"
    COMMENT "Stage Qt standard-widget Chinese translations"
    VERBATIM)
  list(APPEND _sicnu_i18n_qm_files "${SICNU_QTBASE_ZH_CN_QM}")
else()
  message(WARNING "Configured Qt kit has no qtbase_zh_CN.qm; Chinese UI falls back to English and installation will fail.")
  install(CODE [[message(FATAL_ERROR "qtbase_zh_CN.qm is required for packaging; install the configured Qt kit's translations and rebuild sicnu_i18n.")]]
    COMPONENT Translations)
endif()
add_custom_target(sicnu_i18n DEPENDS ${_sicnu_i18n_qm_files})
add_custom_target(sicnu_i18n_update
  COMMAND Qt6::lupdate -no-obsolete -locations none src/app src/gui src/core src/processing src/analysis src/agent src/agent_ops src/workflow src/experiment_studio src/teaching_admin src/teaching src/operators src/ui src/python -ts resources/translations/sicnu_zh_CN.ts
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMENT "lupdate first-party sources -> resources/translations/sicnu_zh_CN.ts (D6 i18n)"
  VERBATIM
)
add_custom_target(update_translations DEPENDS sicnu_i18n_update)
if(TARGET sicnu_geo_rs)
  add_dependencies(sicnu_geo_rs sicnu_i18n)
endif()
# Install the compiled .qm beside the installed executable: the app target
# installs to bin/ (src/app/CMakeLists.txt) and main.cpp's translation
# candidates include <appdir>/resources/translations, so without this rule the
# installed tree and the AppImage ship no .qm and a zh locale silently falls
# back to English (main.cpp degrades, never errors). Deliberately not
# OPTIONAL — a missing .qm must fail the install loudly, which matches
# sicnu_geo_rs's build-time dependency on sicnu_i18n above.
install(FILES ${_sicnu_i18n_qm_files}
        DESTINATION bin/resources/translations COMPONENT Translations)

# =============================================================================
# End-of-configure dependency report (dependency doctor, ds41-build-portability):
# one paste-able block with every recorded library's version, discovery mode
# and resolved path. The clean-tree smoke gate (scripts/build.sh smoke) asserts
# this block exists; bug reports should include it verbatim.
# =============================================================================
sicnu_dependency_summary()

# Managed agent Python is delivered as an independently verified install
# component. Preparation is explicit; configuring never downloads a runtime.
include(PythonRuntime)
include(PiRuntime)

# CPack must see the complete install rules, including translations/Python/Pi.
if(SICNU_ENABLE_PACKAGING)
  include(Bundle)
endif()

# Mirror compile_commands.json into the source root for clangd: the file is
# only written at generate time, so on any given configure this copies the
# previous generate's output (self-healing on every reconfigure). Plain copy,
# never a symlink — Windows checkouts cannot rely on symlink privileges.
if(EXISTS "${CMAKE_BINARY_DIR}/compile_commands.json"
   AND NOT CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/compile_commands.json")
endif()
