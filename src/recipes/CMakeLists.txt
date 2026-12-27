# src/recipes — Scientific Recipe & Lab Document Core
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / compiler / registry) while keeping sicnu_recipes 100%
# backward compatible and strictly Qt/QGIS/GDAL-free.

set( _SICNU_RECIPES_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_RECIPES_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_RECIPES_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_RECIPES_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_RECIPES_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Lab document, source model, provider interfaces & scientific recipe schema
add_library( sicnu_recipes_model OBJECT
    lab_document.cpp
    lab_source.cpp
    provider_interfaces.cpp
    scientific_recipe.cpp
)

# 2) Recipe compiler, validator & structured diagnostics
add_library( sicnu_recipes_compiler OBJECT
    recipe_compiler.cpp
    recipe_diagnostics.cpp
    recipe_validator.cpp
)

# 3) Recipe registry & lookup index
add_library( sicnu_recipes_registry OBJECT
    recipe_lookup.cpp
    recipe_registry.cpp
)

foreach( _rc_obj
    sicnu_recipes_model
    sicnu_recipes_compiler
    sicnu_recipes_registry
)
    target_include_directories( ${_rc_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_RECIPES_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_rc_obj} SYSTEM PRIVATE ${_SICNU_RECIPES_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_rc_obj} PRIVATE ${_SICNU_RECIPES_JSONCPP_TARGET} )
    set_target_properties( ${_rc_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _rc_links ${_rc_obj} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _rc_links )
            message( FATAL_ERROR "${_rc_obj} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_recipes STATIC
    $<TARGET_OBJECTS:sicnu_recipes_model>
    $<TARGET_OBJECTS:sicnu_recipes_compiler>
    $<TARGET_OBJECTS:sicnu_recipes_registry>
)

target_include_directories( sicnu_recipes PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_recipes PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_RECIPES_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_recipes SYSTEM PUBLIC ${_SICNU_RECIPES_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_recipes PUBLIC ${_SICNU_RECIPES_JSONCPP_TARGET} )
