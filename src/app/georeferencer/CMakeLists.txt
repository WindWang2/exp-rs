cmake_minimum_required(VERSION 3.20)

# Phase 6 functional-domain split: 32 TUs partitioned into 3 OBJECT sub-targets
# (rs_georef_core, rs_georef_canvas_tools, rs_georef_ui) while keeping the
# backward-compatible qgis_app_georef STATIC library 100% intact.

find_package(GDAL 3.4 REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Concurrent)

function(_rs_georef_configure_subtarget target_name)
    target_include_directories(${target_name} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/app
        ${CMAKE_SOURCE_DIR}/src/core
        ${CMAKE_SOURCE_DIR}/src/core/geometry
        ${CMAKE_SOURCE_DIR}/src/core/proj
        ${CMAKE_SOURCE_DIR}/src/core/raster
        ${CMAKE_SOURCE_DIR}/src/core/settings
        ${CMAKE_SOURCE_DIR}/src/gui
        ${CMAKE_SOURCE_DIR}/src/gui/proj
        ${CMAKE_SOURCE_DIR}/src/gui/maptools
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
        ${CMAKE_SOURCE_DIR}/src/ui/georeferencer
        ${CMAKE_BINARY_DIR}
    )
    target_link_libraries(${target_name} PUBLIC
        qgis_analysis
        qgis_core
        qgis_gui
        sicnu_processing
        sicnu_workflow
        sicnu_workflow_runtime
        sicnu_jobs
        sicnu_task_center
        Sicnu::session_map
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        GDAL::GDAL
    )
    set_target_properties(${target_name} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        AUTOUIC_SEARCH_PATHS "${CMAKE_SOURCE_DIR}/src/ui/georeferencer"
    )
    target_compile_features(${target_name} PUBLIC cxx_std_17)
    if(SICNU_HAS_OPENCV)
        target_compile_definitions(${target_name} PUBLIC SICNU_HAS_OPENCV=1)
        target_link_libraries(${target_name} PUBLIC ${OpenCV_LIBS})
        target_include_directories(${target_name} PUBLIC ${OpenCV_INCLUDE_DIRS})
    endif()
endfunction()

# Sub-target 1: Transform math, image warper, GCP model, SIFT/template matchers & tasks (9 TU)
add_library(rs_georef_core OBJECT
    qgsimagewarper.cpp
    qgsgeoreftransform.cpp
    qgsrasterchangecoords.cpp
    qgsgcplist.cpp
    qgsgcplistmodel.cpp
    rs_warp_task.cpp
    rs_sift_matcher.cpp
    rs_sift_task.cpp
    rs_template_matcher.cpp
)
_rs_georef_configure_subtarget(rs_georef_core)

# Sub-target 2: Canvas items, map tools, delegates & twin-canvas sync (8 TU)
add_library(rs_georef_canvas_tools OBJECT
    qgsgeorefdatapoint.cpp
    qgsgcpcanvasitem.cpp
    qgsresidualplotitem.cpp
    qgsgeorefdelegates.cpp
    qgsgeoreftooladdpoint.cpp
    qgsgeoreftooldeletepoint.cpp
    qgsgeoreftoolmovepoint.cpp
    rs_twincanvas_sync_controller.cpp
)
_rs_georef_configure_subtarget(rs_georef_canvas_tools)

# Sub-target 3: Georeferencer windows, dialogs, panels, widgets & session (15 TU)
add_library(rs_georef_ui OBJECT
    qgsgcplistwidget.cpp
    qgsgeoref_shell_window.cpp
    rs_georef_crs_pick.cpp
    qgsgeoreferencermainwindow.cpp
    qgsgeoref_image_to_map_window.cpp
    rs_georef_mode_toggle.cpp
    qgsmapcoordsdialog.cpp
    qgsgeorefvalidators.cpp
    rs_rms_scatter_widget.cpp
    rs_georef_params_panel.cpp
    rs_sift_dialog.cpp
    rs_template_match_dialog.cpp
    rs_georeferencing_session.cpp
    rs_georef_task_list.cpp
    rs_georef_flowchart_widget.cpp
)
_rs_georef_configure_subtarget(rs_georef_ui)

# Backward-compatible aggregate static library (0 direct .cpp sources).
add_library(qgis_app_georef STATIC
    $<TARGET_OBJECTS:rs_georef_core>
    $<TARGET_OBJECTS:rs_georef_canvas_tools>
    $<TARGET_OBJECTS:rs_georef_ui>
)
_rs_georef_configure_subtarget(qgis_app_georef)
