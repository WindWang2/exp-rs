cmake_minimum_required(VERSION 3.20)

# Phase 10A — Pixel-Based Classification GUI shell.
# Phase 6 functional-domain split: 25 TUs partitioned into 3 OBJECT sub-targets
# (rs_classify_workflow, rs_classify_roi_tools, rs_classify_ui) while keeping
# the backward-compatible qgis_app_classify STATIC library 100% intact.
#
# Strong dependency on OpenCV (ml component required for Phase 10A.8 RF/SVM).
# Without OpenCV the static library is skipped entirely; the main app falls
# back to a disabled menu entry guarded by SICNU_HAS_CLASSIFY.
if(NOT SICNU_HAS_OPENCV)
    message(STATUS "Skipping qgis_app_classify — OpenCV ml component unavailable")
    return()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

function(_rs_classify_configure_subtarget target_name)
    target_include_directories(${target_name} PUBLIC
        ${CMAKE_SOURCE_DIR}/src/core/layertree
        ${CMAKE_SOURCE_DIR}/src/gui/layertree
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/app
        ${CMAKE_SOURCE_DIR}/src/core
        ${CMAKE_SOURCE_DIR}/src/core/geometry
        ${CMAKE_SOURCE_DIR}/src/core/proj
        ${CMAKE_SOURCE_DIR}/src/core/providers/memory
        ${CMAKE_SOURCE_DIR}/src/core/symbology
        ${CMAKE_SOURCE_DIR}/src/gui
        ${CMAKE_SOURCE_DIR}/src/gui/maptools
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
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
        ${OpenCV_LIBS}
    )
    target_compile_definitions(${target_name} PUBLIC SICNU_HAS_OPENCV=1)
    set_target_properties(${target_name} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        AUTOMOC ON
    )
    target_compile_features(${target_name} PUBLIC cxx_std_17)
endfunction()

# Sub-target 1: Workflow controller, session state, runtime bridge & tasks (5 TU)
add_library(rs_classify_workflow OBJECT
    rs_classify_session_state.cpp
    rs_classify_workflow_controller.cpp
    rs_classify_workflow_bridge.cpp
    rs_post_process_task.cpp
    rs_classify_step_host.cpp
)
_rs_classify_configure_subtarget(rs_classify_workflow)

# Sub-target 2: ROI interactive map tools (7 TU)
add_library(rs_classify_roi_tools OBJECT
    rs_roi_tool_base.cpp
    rs_roi_tool_point.cpp
    rs_roi_tool_rectangle.cpp
    rs_roi_tool_polygon.cpp
    rs_roi_tool_freehand.cpp
    rs_roi_tool_magicwand.cpp
    rs_roi_tool_sam_prompt.cpp
)
_rs_classify_configure_subtarget(rs_classify_roi_tools)

# Sub-target 3: Classification main window, panels, widgets & dialogs (13 TU)
add_library(rs_classify_ui OBJECT
    qgsclassificationmainwindow.cpp
    rs_class_table_widget.cpp
    rs_class_quick_list.cpp
    rs_spectral_curve_widget.cpp
    rs_jm_matrix_widget.cpp
    rs_classifier_setup_bar.cpp
    rs_accuracy_dialog.cpp
    rs_accuracy_panel.cpp
    rs_classifier_load_dialog.cpp
    rs_classify_stepper_bar.cpp
    rs_classify_flowchart_widget.cpp
    rs_post_process_dialog.cpp
    rs_merge_classes_dialog.cpp
)
_rs_classify_configure_subtarget(rs_classify_ui)

# Backward-compatible aggregate static library (0 direct .cpp sources).
# ADR 0019 — GuiJobHandle lives on sicnu_geo_rs (shell QObject TU, see
# tests/CMakeLists.txt MOC ODR note); tests compile it directly.
qt_add_library(qgis_app_classify STATIC
    $<TARGET_OBJECTS:rs_classify_workflow>
    $<TARGET_OBJECTS:rs_classify_roi_tools>
    $<TARGET_OBJECTS:rs_classify_ui>
)
_rs_classify_configure_subtarget(qgis_app_classify)
