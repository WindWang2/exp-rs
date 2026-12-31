# src/grader — Deterministic Rubric Grading Leaf (ADR 0174)
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / engine / io) while keeping sicnu_grader 100% backward
# compatible and enforcing the strict ADR 0174 jsoncpp-only leaf allowlist on
# BOTH every OBJECT sub-target and the parent library.

# 1) Grader errors, SHA-256 digest, JSON codec & schema types
add_library( sicnu_grader_model OBJECT
  grader_error.cpp
  grader_json.cpp
  grader_types.cpp
)

# 2) Rule matcher & deterministic grading engine
add_library( sicnu_grader_engine OBJECT
  grader_matcher.cpp
  grader_engine.cpp
)

# 3) Input adapters & report renderers
add_library( sicnu_grader_io OBJECT
  grader_adapters.cpp
  grader_render.cpp
)

# sicnu_digest: the shared std-only SHA-256 authority (ADR 0218) — carries
# the digest symbols the grader previously compiled into itself, same
# dependency-free discipline as jsoncpp itself.
set( SICNU_GRADER_ALLOWED_LINKS jsoncpp jsoncpp_lib sicnu_digest )

foreach( _gr_obj
  sicnu_grader_model
  sicnu_grader_engine
  sicnu_grader_io
)
  set_target_properties( ${_gr_obj} PROPERTIES POSITION_INDEPENDENT_CODE ON )
  target_link_libraries( ${_gr_obj} PRIVATE jsoncpp )
  target_include_directories( ${_gr_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
  target_compile_features( ${_gr_obj} PRIVATE cxx_std_20 )
  get_target_property( _gr_links ${_gr_obj} LINK_LIBRARIES )
  foreach( _gr_link IN LISTS _gr_links )
    if ( NOT _gr_link IN_LIST SICNU_GRADER_ALLOWED_LINKS )
      message( FATAL_ERROR
        "${_gr_obj} must link jsoncpp only — found '${_gr_link}' (leaf discipline, ADR 0174)" )
    endif()
  endforeach()
endforeach()

add_library( sicnu_grader STATIC
  $<TARGET_OBJECTS:sicnu_grader_model>
  $<TARGET_OBJECTS:sicnu_grader_engine>
  $<TARGET_OBJECTS:sicnu_grader_io>
)
set_target_properties( sicnu_grader PROPERTIES POSITION_INDEPENDENT_CODE ON )
target_link_libraries( sicnu_grader PUBLIC jsoncpp )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_grader PRIVATE sicnu_digest )
target_include_directories( sicnu_grader PUBLIC ${CMAKE_SOURCE_DIR}/src )
target_compile_features( sicnu_grader PUBLIC cxx_std_20 )

get_target_property( SICNU_GRADER_LINK_LIBRARIES sicnu_grader LINK_LIBRARIES )
foreach( SICNU_GRADER_LINK IN LISTS SICNU_GRADER_LINK_LIBRARIES )
  if ( NOT SICNU_GRADER_LINK IN_LIST SICNU_GRADER_ALLOWED_LINKS )
    message( FATAL_ERROR
      "sicnu_grader must link jsoncpp only — found '${SICNU_GRADER_LINK}' (leaf discipline, ADR 0174)" )
  endif()
endforeach()
