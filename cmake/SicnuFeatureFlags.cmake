# SicnuFeatureFlags.cmake — Phase 3 functional-domain compile-time feature flags.
#
# Defines EXP_RS_ENABLE_<DOMAIN> options for all 8 canonical functional domains
# (Foundation, Display, RasterBase, VectorBase, Preprocess, Classification,
# SpatialAnalysis, Extension) plus EXP_RS_DOMAIN_PROFILE presets.
#
# Generates:
#   * ${CMAKE_BINARY_DIR}/generated/sicnu_feature_flags.h
#   * ${CMAKE_BINARY_DIR}/sicnu-feature-flags.json
#
# Hooked from src/plugins/CMakeLists.txt so it works cleanly without modifying
# root CMakeLists.txt, and applies EXCLUDE_FROM_ALL to optional plugins when
# their owning functional domain is disabled so SicnuModules.cmake stays 100%
# valid in both full and cropped builds.

include_guard(GLOBAL)

set(EXP_RS_DOMAIN_PROFILE "full" CACHE STRING
  "Functional-domain build profile (full|headless_science|raster_only|vector_only|classification_focus|spatial_focus|minimal_foundation)")
set_property(CACHE EXP_RS_DOMAIN_PROFILE PROPERTY STRINGS
  full headless_science raster_only vector_only classification_focus spatial_focus minimal_foundation)

# Compute per-domain defaults from EXP_RS_DOMAIN_PROFILE.
set(_def_foundation       ON)
set(_def_display          ON)
set(_def_raster_base      ON)
set(_def_vector_base      ON)
set(_def_preprocess       ON)
set(_def_classification   ON)
set(_def_spatial_analysis ON)
set(_def_extensions       ON)

if(EXP_RS_DOMAIN_PROFILE STREQUAL "full")
  # All domains enabled (default).
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "headless_science")
  set(_def_display OFF)
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "raster_only")
  set(_def_vector_base OFF)
  set(_def_classification OFF)
  set(_def_spatial_analysis OFF)
  set(_def_extensions OFF)
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "vector_only")
  set(_def_raster_base OFF)
  set(_def_preprocess OFF)
  set(_def_classification OFF)
  set(_def_extensions OFF)
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "classification_focus")
  set(_def_vector_base OFF)
  set(_def_spatial_analysis OFF)
  set(_def_extensions OFF)
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "spatial_focus")
  set(_def_preprocess OFF)
  set(_def_classification OFF)
  set(_def_extensions OFF)
elseif(EXP_RS_DOMAIN_PROFILE STREQUAL "minimal_foundation")
  set(_def_display OFF)
  set(_def_raster_base OFF)
  set(_def_vector_base OFF)
  set(_def_preprocess OFF)
  set(_def_classification OFF)
  set(_def_spatial_analysis OFF)
  set(_def_extensions OFF)
else()
  message(FATAL_ERROR
    "SicnuFeatureFlags: unknown EXP_RS_DOMAIN_PROFILE '${EXP_RS_DOMAIN_PROFILE}'. "
    "Expected one of: full, headless_science, raster_only, vector_only, "
    "classification_focus, spatial_focus, minimal_foundation.")
endif()

option(EXP_RS_ENABLE_FOUNDATION       "Enable Foundation domain (required)"                         ${_def_foundation})
option(EXP_RS_ENABLE_DISPLAY          "Enable Display & Rendering domain (LayerTree/MapCanvas UI)"  ${_def_display})
option(EXP_RS_ENABLE_RASTER_BASE      "Enable Raster Base domain"                                   ${_def_raster_base})
option(EXP_RS_ENABLE_VECTOR_BASE      "Enable Vector Base & Remote Map domain"                      ${_def_vector_base})
option(EXP_RS_ENABLE_PREPROCESS       "Enable Remote Sensing Preprocess domain"                     ${_def_preprocess})
option(EXP_RS_ENABLE_CLASSIFICATION   "Enable Classification & OBIA domain"                         ${_def_classification})
option(EXP_RS_ENABLE_SPATIAL_ANALYSIS "Enable Spatial Analysis, Suitability & Workflow domain"      ${_def_spatial_analysis})
option(EXP_RS_ENABLE_EXTENSIONS       "Enable Optional Extensions domain (Plugins/Agent/Studio)"    ${_def_extensions})

# Validate cross-domain dependency invariants at configure time.
set(_ff_errors "")
if(NOT EXP_RS_ENABLE_FOUNDATION)
  list(APPEND _ff_errors "EXP_RS_ENABLE_FOUNDATION cannot be OFF (required by all domains)")
endif()
if(EXP_RS_ENABLE_PREPROCESS AND NOT EXP_RS_ENABLE_RASTER_BASE)
  list(APPEND _ff_errors "EXP_RS_ENABLE_PREPROCESS requires EXP_RS_ENABLE_RASTER_BASE=ON")
endif()
if(EXP_RS_ENABLE_CLASSIFICATION AND NOT EXP_RS_ENABLE_RASTER_BASE)
  list(APPEND _ff_errors "EXP_RS_ENABLE_CLASSIFICATION requires EXP_RS_ENABLE_RASTER_BASE=ON")
endif()
if(EXP_RS_ENABLE_SPATIAL_ANALYSIS AND NOT (EXP_RS_ENABLE_RASTER_BASE OR EXP_RS_ENABLE_VECTOR_BASE))
  list(APPEND _ff_errors "EXP_RS_ENABLE_SPATIAL_ANALYSIS requires EXP_RS_ENABLE_RASTER_BASE=ON or EXP_RS_ENABLE_VECTOR_BASE=ON")
endif()

if(_ff_errors)
  string(REPLACE ";" "\n  - " _ff_msg "${_ff_errors}")
  message(FATAL_ERROR "SicnuFeatureFlags: invalid domain feature combination:\n  - ${_ff_msg}")
endif()

function(_sicnu_ff_to_01 var_name out_var)
  if(${var_name})
    set(${out_var} 1 PARENT_SCOPE)
  else()
    set(${out_var} 0 PARENT_SCOPE)
  endif()
endfunction()

function(_sicnu_ff_to_json_bool var_name out_var)
  if(${var_name})
    set(${out_var} "true" PARENT_SCOPE)
  else()
    set(${out_var} "false" PARENT_SCOPE)
  endif()
endfunction()

_sicnu_ff_to_01(EXP_RS_ENABLE_FOUNDATION       _ff_foundation_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_DISPLAY          _ff_display_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_RASTER_BASE      _ff_raster_base_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_VECTOR_BASE      _ff_vector_base_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_PREPROCESS       _ff_preprocess_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_CLASSIFICATION   _ff_classification_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_SPATIAL_ANALYSIS _ff_spatial_analysis_01)
_sicnu_ff_to_01(EXP_RS_ENABLE_EXTENSIONS       _ff_extensions_01)

_sicnu_ff_to_json_bool(EXP_RS_ENABLE_FOUNDATION       _ff_foundation_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_DISPLAY          _ff_display_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_RASTER_BASE      _ff_raster_base_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_VECTOR_BASE      _ff_vector_base_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_PREPROCESS       _ff_preprocess_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_CLASSIFICATION   _ff_classification_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_SPATIAL_ANALYSIS _ff_spatial_analysis_jb)
_sicnu_ff_to_json_bool(EXP_RS_ENABLE_EXTENSIONS       _ff_extensions_jb)

set(SICNU_FEATURE_FLAGS_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${SICNU_FEATURE_FLAGS_GENERATED_DIR}")
set(_ff_header_path "${SICNU_FEATURE_FLAGS_GENERATED_DIR}/sicnu_feature_flags.h")
set(_ff_header_content "// Auto-generated by cmake/SicnuFeatureFlags.cmake — DO NOT EDIT.
#pragma once

#define EXP_RS_ACTIVE_DOMAIN_PROFILE \"${EXP_RS_DOMAIN_PROFILE}\"

#define EXP_RS_FEATURE_FOUNDATION       ${_ff_foundation_01}
#define EXP_RS_FEATURE_DISPLAY          ${_ff_display_01}
#define EXP_RS_FEATURE_RASTER_BASE      ${_ff_raster_base_01}
#define EXP_RS_FEATURE_VECTOR_BASE      ${_ff_vector_base_01}
#define EXP_RS_FEATURE_PREPROCESS       ${_ff_preprocess_01}
#define EXP_RS_FEATURE_CLASSIFICATION   ${_ff_classification_01}
#define EXP_RS_FEATURE_SPATIAL_ANALYSIS ${_ff_spatial_analysis_01}
#define EXP_RS_FEATURE_EXTENSIONS       ${_ff_extensions_01}
")

set(_ff_write_header TRUE)
if(EXISTS "${_ff_header_path}")
  file(READ "${_ff_header_path}" _ff_existing)
  if(_ff_existing STREQUAL _ff_header_content)
    set(_ff_write_header FALSE)
  endif()
endif()
if(_ff_write_header)
  file(WRITE "${_ff_header_path}" "${_ff_header_content}")
endif()

set(_ff_json_path "${CMAKE_BINARY_DIR}/sicnu-feature-flags.json")
set(_ff_json_content "{\n  \"schema\": \"sicnu.feature_flags/1\",\n  \"profile\": \"${EXP_RS_DOMAIN_PROFILE}\",\n  \"domains\": {\n    \"foundation\": ${_ff_foundation_jb},\n    \"display\": ${_ff_display_jb},\n    \"raster_base\": ${_ff_raster_base_jb},\n    \"vector_base\": ${_ff_vector_base_jb},\n    \"preprocess\": ${_ff_preprocess_jb},\n    \"classification\": ${_ff_classification_jb},\n    \"spatial_analysis\": ${_ff_spatial_analysis_jb},\n    \"extension\": ${_ff_extensions_jb}\n  }\n}\n")
file(WRITE "${_ff_json_path}" "${_ff_json_content}")

# Apply EXCLUDE_FROM_ALL to optional plugin targets whose domain is disabled.
# Keeping the targets defined preserves SicnuModules.cmake coverage checks.
function(sicnu_apply_domain_plugin_gating)
  if(TARGET layer_tree_plugin AND NOT EXP_RS_ENABLE_DISPLAY)
    set_target_properties(layer_tree_plugin PROPERTIES EXCLUDE_FROM_ALL ON)
    message(STATUS "SicnuFeatureFlags: layer_tree_plugin marked EXCLUDE_FROM_ALL (EXP_RS_ENABLE_DISPLAY=OFF)")
  endif()
  if(TARGET processing_plugin AND NOT (EXP_RS_ENABLE_SPATIAL_ANALYSIS OR EXP_RS_ENABLE_PREPROCESS OR EXP_RS_ENABLE_CLASSIFICATION))
    set_target_properties(processing_plugin PROPERTIES EXCLUDE_FROM_ALL ON)
    message(STATUS "SicnuFeatureFlags: processing_plugin marked EXCLUDE_FROM_ALL (all analysis/processing domains OFF)")
  endif()
endfunction()

message(STATUS
  "SicnuFeatureFlags: profile='${EXP_RS_DOMAIN_PROFILE}' "
  "[foundation=${_ff_foundation_01} display=${_ff_display_01} "
  "raster=${_ff_raster_base_01} vector=${_ff_vector_base_01} "
  "preprocess=${_ff_preprocess_01} classification=${_ff_classification_01} "
  "spatial=${_ff_spatial_analysis_01} extensions=${_ff_extensions_01}]")
