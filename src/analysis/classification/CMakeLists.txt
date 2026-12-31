add_library(rs_analysis_classification OBJECT
    rs_class_def.cpp
    rs_roi.cpp
    rs_roi_collection.cpp
    rs_roi_io.cpp
    rs_pixel_rasterizer.cpp
    # Classification v1.1 — viewport → pixel window (no OpenCV).
    rs_pixel_window.cpp
    rs_pixel_ignore_options.cpp
    # Classification & Object Intelligence 11.0 — OpenCV-free contracts:
    # class-order authority, probability calibration, uncertainty measures,
    # named feature schema.
    rs_class_order.cpp
    rs_probability_calibration.cpp
    rs_uncertainty.cpp
    rs_feature_schema.cpp
    # UI3-03-F04 productization — Qt-free magic-wand region growing core
    # (budget / chunked reads / progress / cancel) + the QgsRasterLayer
    # chunked-read adapter.
    rs_magic_wand.cpp
)
target_include_directories(rs_analysis_classification PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/analysis
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/core/geometry
    ${CMAKE_SOURCE_DIR}/src/core/proj
)
# math_utils (accuracy assessment stats) is included src-root relative.
target_include_directories(rs_analysis_classification PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(rs_analysis_classification PUBLIC
    qgis_core
    GDAL::GDAL
    Qt6::Core
    Qt6::Gui
    Sicnu::Geospatial
    Sicnu::Platform
)
target_compile_features(rs_analysis_classification PUBLIC cxx_std_17)
set_target_properties(rs_analysis_classification PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Phase 10A Task 10.6 — Jeffries-Matusita separability uses OpenCV core
# (cv::Mat, cv::calcCovarMatrix, cv::determinant). When OpenCV is absent
# the algorithm is unavailable along with the rest of the classification
# stack (the qgis_app_classify GUI library is also skipped — see
# src/app/classification/CMakeLists.txt).
if(SICNU_HAS_OPENCV)
    # Phase 10A Task 10.7 — RsFloodFill is OpenCV-dependent (cv::Mat).
    # Phase 10A Task 10.8 — Classifier backends use cv::ml.
    target_sources(rs_analysis_classification PRIVATE
        rs_jm_separability.cpp
        rs_flood_fill.cpp
        rs_classifier_backend.cpp
        rs_classifier_normalbayes.cpp
        rs_classifier_svm.cpp
        rs_classifier_isodata.cpp
        rs_classifier_kmeans.cpp
        rs_classifier_random_forest.cpp
        rs_classifier_mlp.cpp
        rs_classifier_knn.cpp
        rs_classifier_statistical.cpp
        # ADR 0061 — single method-name → backend construction owner.
        rs_classifier_backend_factory.cpp
        # Phase 10A review patch — stratified train/test split helper.
        rs_classification_split.cpp
        # Phase 10A Task 10.9 — confusion matrix + Kappa + per-class P/R/F1.
        rs_accuracy_assessment.cpp
        # Phase 10A.1.1 — Munkres O(n^3) Hungarian min-cost assignment.
        rs_hungarian_assignment.cpp
        # Phase 10A.1.2 — Stratified 5-fold cross validation.
        rs_cross_validation.cpp
        # ADR 0019 S1 — unified training-sample extraction (ROIs/vector → X/y).
        rs_training_data_extraction.cpp
        # ADR 0019 S2 — classification pipeline core (train → persist →
        # tiled predict → class map → accuracy); GUI-free seam consumed
        # directly by the app (QgsTask adapter deleted in ADR 0053).
        rs_classification_pipeline.cpp
        rs_feature_scaler.cpp
        # Classification workflow — post-process pure operators (sieve/majority/clump/recode).
        rs_post_process.cpp
        # Classification workflow — project (.rscproj) JSON persistence.
        rs_classification_project.cpp
        # Classification & Object Intelligence 11.0 — spatially aware
        # k-fold CV (group / block / buffered folds) with leakage audit.
        rs_spatial_cross_validation.cpp
    )
    target_link_libraries(rs_analysis_classification PUBLIC ${OpenCV_LIBS})
    target_include_directories(rs_analysis_classification PUBLIC ${OpenCV_INCLUDE_DIRS})
    target_compile_definitions(rs_analysis_classification PUBLIC SICNU_HAS_OPENCV=1)
endif()
