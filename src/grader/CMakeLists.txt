###############################################################################
# src/grader/CMakeLists.txt — Process-aware Experiment Grader (RS14-05)
#
# sicnu_grader: STATIC leaf library. Pure C++20 + jsoncpp — zero Qt, zero
# GDAL, zero sicnu dependencies (same leaf discipline as the sibling light
# lanes). Everything the grader needs arrives as versioned JSON documents;
# it performs no I/O and owns no stores (ADR 0174).
###############################################################################

set( SICNU_GRADER_SOURCES
  grader_error.cpp
  # ADR 0218: the repository's single SHA-256 (compiled in; leaf link graph unchanged).
  ${CMAKE_SOURCE_DIR}/src/platform/digest.cpp
  grader_json.cpp
  grader_types.cpp
  grader_matcher.cpp
  grader_engine.cpp
  grader_adapters.cpp
  grader_render.cpp
)

add_library( sicnu_grader STATIC ${SICNU_GRADER_SOURCES} )
# Under ENABLE_SANITIZERS the ASan runtime introduces
# __asan_option_* references even in -O0 objects; this leaf is linked into
# the SHARED sicnu_agent library, so its objects must be PIC or the agent
# link fails with "relocation R_X86_64_PC32 against undefined symbol
# __asan_option_detect_stack_use_after_return". PIC is a no-op for the
# normal (non-sanitizer) lane beyond an indirect-addressing choice.
set_target_properties( sicnu_grader PROPERTIES POSITION_INDEPENDENT_CODE ON )
target_link_libraries( sicnu_grader PUBLIC jsoncpp )
target_include_directories( sicnu_grader PUBLIC ${CMAKE_SOURCE_DIR}/src )
target_compile_features( sicnu_grader PUBLIC cxx_std_20 )

# Layer guard — deliberately LAST in this file so it observes every link
# declared above (adding a link below this guard defeats it; keep new links in
# the add_library block). The grader leaf consumes recorded facts — including
# verifier verdicts — as versioned JSON documents
# (EvidenceKind::verifier_verdict); it never links the verifier to recompute
# it. Qt/GDAL/sicnu linkage would break the ADR 0174 leaf discipline.
get_target_property( SICNU_GRADER_LINK_LIBRARIES sicnu_grader LINK_LIBRARIES )
set( SICNU_GRADER_ALLOWED_LINKS jsoncpp jsoncpp_lib )
foreach( SICNU_GRADER_LINK IN LISTS SICNU_GRADER_LINK_LIBRARIES )
  if ( NOT SICNU_GRADER_LINK IN_LIST SICNU_GRADER_ALLOWED_LINKS )
    message( FATAL_ERROR
      "sicnu_grader must link jsoncpp only — found '${SICNU_GRADER_LINK}' (leaf discipline, ADR 0174)" )
  endif()
endforeach()
