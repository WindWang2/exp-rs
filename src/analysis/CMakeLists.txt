cmake_minimum_required(VERSION 3.20)

find_package(GDAL 3.4 REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core)

# Phase 2 functional-domain split:
#   * rs_analysis_georef         (OBJECT, Preprocess domain — georeferencing/GCP)
#   * rs_analysis_classification (OBJECT, Classification domain — pixel ROI/ML)
#   * rs_analysis_segmentation   (OBJECT, Classification/OBIA domain — segmentation)
#   * qgis_analysis              (STATIC, composed from all three OBJECT targets
#                                 for 100% backward compatibility)
add_library(rs_analysis_georef OBJECT
    georeferencing/qgsgcppoint.cpp
    georeferencing/qgsgcptransformer.cpp
    georeferencing/qgsleastsquares.cpp
    georeferencing/qgsrpcgcptransformer.cpp
)
target_include_directories(rs_analysis_georef PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/georeferencing
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/core/geometry
    ${CMAKE_SOURCE_DIR}/src/core/proj
)
target_link_libraries(rs_analysis_georef PUBLIC
    qgis_core
    GDAL::GDAL
    Qt6::Core
)
if(HAVE_GSL)
    target_link_libraries(rs_analysis_georef PUBLIC GSL::gsl)
endif()
target_compile_features(rs_analysis_georef PUBLIC cxx_std_17)
set_target_properties(rs_analysis_georef PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Phase 10A — Pixel-based classification ROI model + I/O
add_subdirectory(classification)

# Phase 10B — OBIA segmentation data model + feature extraction
add_subdirectory(segmentation)

add_library(qgis_analysis STATIC
    $<TARGET_OBJECTS:rs_analysis_georef>
    $<TARGET_OBJECTS:rs_analysis_classification>
    $<TARGET_OBJECTS:rs_analysis_segmentation>
)

target_include_directories(qgis_analysis PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/georeferencing
    ${CMAKE_CURRENT_SOURCE_DIR}/classification
    ${CMAKE_CURRENT_SOURCE_DIR}/segmentation
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/core/geometry
    ${CMAKE_SOURCE_DIR}/src/core/proj
)

target_link_libraries(qgis_analysis PUBLIC
    qgis_core
    GDAL::GDAL
    Qt6::Core
    Qt6::Gui
    # #1174: classification/OBIA polygonize publish routes through atomic_fs.
    Sicnu::Geospatial
    # R6: the classification metadata sidecar writes through the platform
    # durable-sidecar authority (single sidecar write path).
    Sicnu::Platform
)
target_link_libraries(qgis_analysis PRIVATE sicnu_processing)

# qgsleastsquares.cpp (helmert/projective) uses GSL LU/SVD.
if(HAVE_GSL)
    target_link_libraries(qgis_analysis PUBLIC GSL::gsl)
endif()

if(SICNU_HAS_OPENCV)
    target_link_libraries(qgis_analysis PUBLIC ${OpenCV_LIBS})
    target_include_directories(qgis_analysis PUBLIC ${OpenCV_INCLUDE_DIRS})
    target_compile_definitions(qgis_analysis PUBLIC SICNU_HAS_OPENCV=1)
endif()

target_compile_features(qgis_analysis PUBLIC cxx_std_17)
set_target_properties(qgis_analysis PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ─── D13 · Radiometric Spectral Workbench ─────────────────────────────────
# 6S-style LUT atmospheric correction and hyperspectral continuum removal:
# pure analytic std-only kernels (headers carry no Qt), built C++20.
add_library(sicnu_spectral_analysis STATIC
    atmospheric/fast_6s_lookup.cpp
    hyperspectral/continuum_removal.cpp
)
target_include_directories(sicnu_spectral_analysis PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)
target_compile_features(sicnu_spectral_analysis PUBLIC cxx_std_20)
set_target_properties(sicnu_spectral_analysis PROPERTIES POSITION_INDEPENDENT_CODE ON)
