add_library(rs_analysis_segmentation OBJECT
    rs_segment_map.cpp
    rs_segment_features.cpp
    rs_simple_segmenter.cpp
    rs_multires_segmenter.cpp
    # Hierarchical OBIA V1
    rs_parent_link.cpp
    rs_object_hierarchy.cpp
    rs_otb_segmenter.cpp
    rs_hierarchy_features.cpp
    rs_class_raster.cpp
    rs_object_classify.cpp
    rs_hierarchy_class_consolidator.cpp
    # ADR 0060 — canonical ROI-majority segment labeling (rs_majority_vote.h
    # is header-only and needs no source entry).
    rs_roi_labeler.cpp
)
target_include_directories(rs_analysis_segmentation PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/analysis/classification
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/core/geometry
    ${CMAKE_SOURCE_DIR}/src/core/proj
)
# ToolPathManager (OTB discovery) lives under src/processing; math_utils and
# other processing headers are included src-root relative (no ../../ escapes).
target_include_directories(rs_analysis_segmentation PRIVATE ${CMAKE_SOURCE_DIR}/src/processing)
target_include_directories(rs_analysis_segmentation PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(rs_analysis_segmentation PUBLIC
    qgis_core
    GDAL::GDAL
    Qt6::Core
    Qt6::Gui
    Sicnu::Geospatial
    Sicnu::Platform
)
target_link_libraries(rs_analysis_segmentation PRIVATE sicnu_processing)
if(SICNU_HAS_OPENCV)
    target_link_libraries(rs_analysis_segmentation PUBLIC ${OpenCV_LIBS})
    target_include_directories(rs_analysis_segmentation PUBLIC ${OpenCV_INCLUDE_DIRS})
    target_compile_definitions(rs_analysis_segmentation PUBLIC SICNU_HAS_OPENCV=1)
endif()
target_compile_features(rs_analysis_segmentation PUBLIC cxx_std_17)
set_target_properties(rs_analysis_segmentation PROPERTIES POSITION_INDEPENDENT_CODE ON)
