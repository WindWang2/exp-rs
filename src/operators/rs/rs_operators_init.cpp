/***************************************************************************
 * rs_operators_init.cpp  —  Static registration of native RS operators
 ***************************************************************************/
#include "rs_spectral_index_operator.h"
#include "rs_spectral_index_aliases.h"
#include "rs_band_math_operator.h"
#include "rs_band_tools_operators.h"
#include "rs_image_enhancement_operator.h"
#include "rs_sam_classify_operator.h"
#include "rs_spectral_unmixing_operator.h"
#include "rs_rx_anomaly_operator.h"
#include "rs_local_rx_operator.h"
#include "rs_sparse_unmixing_operator.h"
#include "rs_spectral_similarity_operator.h"
#include "rs_endmember_analysis_operator.h"
#include "rs_continuum_removal_operator.h"
#include "rs_spectral_resample_operator.h"
#include "rs_endmember_extraction_operator.h"
#include "rs_atmospheric_correction_operator.h"
#include "rs_atmospheric_aliases.h"
#include "rs_radiometric_calibration_operator.h"
#include "rs_change_detection_operator.h"
#include "rs_change_primitives.h"
#include "rs_threshold_raster_operator.h"
#include "rs_sar_calibrate_operator.h"
#include "rs_sar_backscatter_operator.h"
#include "rs_sar_change_operator.h"
#include "rs_sar_ratio_operator.h"
#include "rs_sar_speckle_operator.h"
#include "rs_sar_terrain_correction_operator.h"
#include "rs_sar_terrain_flatten_operator.h"
#include "rs_sar_texture_operator.h"
#include "rs_sar_polsar_decompose_operator.h"
#include "rs_sar_interferogram_operator.h"
#include "rs_sar_phase_filter_operator.h"
#include "rs_sar_unwrap_operator.h"
#include "rs_sar_displacement_operator.h"
#include "rs_sar_coregister_operator.h"
#include "rs_sar_temporal_events_operator.h"
#include "rs_sar_remove_topographic_phase_operator.h"
#include "rs_sar_coregister_local_operator.h"
#include "rs_sar_pair_network_operator.h"
#include "rs_sar_network_inversion_operator.h"
#include "rs_post_classification_change_operator.h"
#include "rs_qa_mask_operator.h"
#include "rs_apply_mask_operator.h"
#include "rs_image_fusion_operator.h"
#include "rs_fusion_aliases.h"
#include "rs_feature_stack_operator.h"
#include "rs_feature_normalize_operator.h"
#include "rs_feature_select_operator.h"
#include "rs_topographic_correction_operator.h"
#include "rs_solar_geometry_operator.h"
#include "rs_brdf_normalization_operator.h"
#include "rs_radiometric_qa_operator.h"
#include "rs_spectral_derivative_operator.h"
#include "rs_spectral_detection_operators.h"
#include "rs_spectral_spatial_fuse_operator.h"
#include "rs_sar_dualpol_operator.h"
#include "rs_sar_terrain_masks_operator.h"
#include "rs_sar_geocode_operator.h"
#include "rs_rasterize_operator.h"
#include "rs_sar_temporal_stats_operator.h"
#include "rs_zonal_stats_operator.h"
#include "rs_temporal_monitor_operator.h"
#include "rs_terrain_flow_operator.h"
#include "rs_terrain_viewshed_operator.h"
#include "rs_terrain_solar_operator.h"
#include "rs_terrain_landform_operator.h"
#include "rs_grid_operators.h"
#include "rs_raster_spatial_operators.h"
#include "rs_terrain_analysis_operator.h"
#include "rs_pca_operator.h"
#include "rs_mnf_operator.h"
#include "rs_mnf_inverse_operator.h"
#include "rs_spectral_band_select_operator.h"
#include "rs_library_select_operator.h"
#include "rs_mosaic_operator.h"
#include "rs_quality_mosaic_operator.h"
#include "rs_temporal_summary_operator.h"
#include "rs_temporal_composite_operator.h"
#include "rs_temporal_index_operator.h"
#include "rs_temporal_trend_operator.h"
#include "rs_temporal_anomaly_operator.h"
#include "rs_temporal_breakpoints_operator.h"
#include "rs_temporal_sen_trend_operator.h"
#include "rs_temporal_sar_fusion_operator.h"
#include "rs_temporal_decompose_operator.h"
#include "rs_temporal_gap_fill_operator.h"
#include "rs_temporal_harmonic_fit_operator.h"
#include "rs_temporal_phenology_operator.h"
#include "rs_temporal_smooth_operator.h"
#include "rs_temporal_extract_series_operator.h"
#include "rs_temporal_extract_regions_operator.h"
#include "rs_temporal_regularize_operator.h"
#include "rs_temporal_harmonic_breaks_operator.h"
#include "rs_temporal_seasonal_breaks_operator.h"
#include "rs_temporal_model_select_operator.h"
#include "rs_temporal_phenology_multi_operator.h"
#include "rs_temporal_region_features_operator.h"
#include "rs_landsat_import_operator.h"
#include "rs_sentinel2_import_operator.h"
#include "rs_modis_import_operator.h"
#include "rs_cn_product_import_operator.h"
#include "rs_gaofen_import_operator.h"
#include "rs_zy3_import_operator.h"
#include "rs_hj_import_operator.h"
#include "rs_modis_georeference_operator.h"
#include "rs_register_images_operator.h"
#include "rs_stack_register_operator.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_atomic_provider.h"

#ifdef SICNU_HAS_OPENCV
#include "rs_kmeans_operator.h"
#include "rs_supervised_classification_operator.h"
#include "rs_obia_segment_operator.h"
#include "rs_obia_classify_operator.h"
#include "rs_obia_hierarchy_operator.h"
#include "rs_obia_features_operator.h"
#include "rs_obia_label_operator.h"
#include "rs_segment_stats_operator.h"
#include "rs_majority_filter_operator.h"
#include "rs_recode_operator.h"
#include "rs_inference_operator.h"
#include "rs_model_task_operators.h"
#endif

namespace sicnu::operators::rs {

REGISTER_RS_OPERATOR(RsSpectralIndexOperator, "rs:spectral_index")
REGISTER_RS_OPERATOR(RsNdviOperator, "rs:ndvi")
REGISTER_RS_OPERATOR(RsEviOperator, "rs:evi")
REGISTER_RS_OPERATOR(RsNdwiOperator, "rs:ndwi")
REGISTER_RS_OPERATOR(RsSaviOperator, "rs:savi")
REGISTER_RS_OPERATOR(RsNdbiOperator, "rs:ndbi")
REGISTER_RS_OPERATOR(RsMndwiOperator, "rs:mndwi")
REGISTER_RS_OPERATOR(RsBandMathOperator, "rs:band_math")
REGISTER_RS_OPERATOR(RsBandRatioOperator, "rs:band_ratio")
REGISTER_RS_OPERATOR(RsExtractBandsOperator, "rs:extract_bands")
REGISTER_RS_OPERATOR(RsContrastStretchOperator, "rs:contrast_stretch")
REGISTER_RS_OPERATOR(RsImageEnhancementOperator, "rs:image_enhancement")
REGISTER_RS_OPERATOR(RsSamClassifyOperator, "rs:sam_classify")
REGISTER_RS_OPERATOR(RsSpectralUnmixingOperator, "rs:spectral_unmixing")
REGISTER_RS_OPERATOR(RsRxAnomalyOperator, "rs:rx_anomaly")
// Spectral Intelligence 11.0: local RX, sparse unmixing, hybrid similarity,
// endmember analysis.
REGISTER_RS_OPERATOR(RsLocalRxOperator, "rs:local_rx_anomaly")
REGISTER_RS_OPERATOR(RsSparseUnmixingOperator, "rs:sparse_unmixing")
REGISTER_RS_OPERATOR(RsSpectralSimilarityOperator, "rs:spectral_similarity")
REGISTER_RS_OPERATOR(RsEndmemberAnalysisOperator, "rs:endmember_analysis")
REGISTER_RS_OPERATOR(RsContinuumRemovalOperator, "rs:continuum_removal")
REGISTER_RS_OPERATOR(RsSpectralResampleOperator, "rs:spectral_resample")
REGISTER_RS_OPERATOR(RsEndmemberExtractionOperator, "rs:endmember_extraction")
REGISTER_RS_OPERATOR(RsAtmosphericCorrectionOperator, "rs:atmospheric_correction")
REGISTER_RS_OPERATOR(RsDnToRadianceOperator, "rs:dn_to_radiance")
REGISTER_RS_OPERATOR(RsAtmosphericDos1Operator, "rs:atmospheric_dos1")
REGISTER_RS_OPERATOR(RsAtmosphericDos2Operator, "rs:atmospheric_dos2")
REGISTER_RS_OPERATOR(RsAtmosphericQuacOperator, "rs:atmospheric_quac")
REGISTER_RS_OPERATOR(RsRadiometricCalibrationOperator, "rs:radiometric_calibration")
REGISTER_RS_OPERATOR(RsChangeDetectionOperator, "rs:change_detection")
REGISTER_RS_OPERATOR(RsChangeDifferenceOperator, "rs:change_difference")
REGISTER_RS_OPERATOR(RsChangeNormalizedDifferenceOperator, "rs:change_normalized_difference")
REGISTER_RS_OPERATOR(RsChangeRatioOperator, "rs:change_ratio")
REGISTER_RS_OPERATOR(RsChangeCvaOperator, "rs:change_cva")
REGISTER_RS_OPERATOR(RsChangeCvaAngleOperator, "rs:change_cva_angle")
REGISTER_RS_OPERATOR(RsChangeSamOperator, "rs:change_sam")
REGISTER_RS_OPERATOR(RsChangeLogRatioOperator, "rs:change_log_ratio")
REGISTER_RS_OPERATOR(RsChangeMadOperator, "rs:change_mad")
REGISTER_RS_OPERATOR(RsChangeIrMadOperator, "rs:change_irmad")
REGISTER_RS_OPERATOR(RsThresholdRasterOperator, "rs:threshold_raster")
REGISTER_RS_OPERATOR(RsSarCalibrateOperator, "rs:sar_calibrate")
REGISTER_RS_OPERATOR(RsSarBackscatterOperator, "rs:sar_backscatter")
REGISTER_RS_OPERATOR(RsSarTerrainFlattenOperator, "rs:sar_terrain_flatten")
REGISTER_RS_OPERATOR(RsSarTerrainCorrectionOperator, "rs:sar_terrain_correction")
REGISTER_RS_OPERATOR(RsSarSpeckleOperator, "rs:sar_speckle")
REGISTER_RS_OPERATOR(RsSarRatioOperator, "rs:sar_ratio")
REGISTER_RS_OPERATOR(RsSarTextureOperator, "rs:sar_texture")
REGISTER_RS_OPERATOR(RsSarChangeOperator, "rs:sar_change")
REGISTER_RS_OPERATOR(RsPostClassificationChangeOperator, "rs:post_classification_change")
REGISTER_RS_OPERATOR(RsQaMaskOperator, "rs:qa_mask")
REGISTER_RS_OPERATOR(RsApplyMaskOperator, "rs:apply_mask")
REGISTER_RS_OPERATOR(RsImageFusionOperator, "rs:image_fusion")
REGISTER_RS_OPERATOR(RsFusionLinearOperator, "rs:fusion_linear")
REGISTER_RS_OPERATOR(RsFusionBroveyOperator, "rs:fusion_brovey")
REGISTER_RS_OPERATOR(RsFusionPcaOperator, "rs:fusion_pca")
REGISTER_RS_OPERATOR(RsFusionIhsOperator, "rs:fusion_ihs")
REGISTER_RS_OPERATOR(RsFusionGramSchmidtOperator, "rs:fusion_gram_schmidt")
REGISTER_RS_OPERATOR(RsFeatureStackOperator, "rs:feature_stack")
REGISTER_RS_OPERATOR(RsFeatureNormalizeOperator, "rs:feature_normalize")
REGISTER_RS_OPERATOR(RsFeatureSelectOperator, "rs:feature_select")
REGISTER_RS_OPERATOR(RsTerrainAnalysisOperator, "rs:terrain_analysis")
REGISTER_RS_OPERATOR(RsTopographicCorrectionOperator, "rs:topographic_correction")
REGISTER_RS_OPERATOR(RsSolarGeometryOperator, "rs:solar_geometry")
REGISTER_RS_OPERATOR(RsBrdfNormalizationOperator, "rs:brdf_normalization")
REGISTER_RS_OPERATOR(RsRadiometricQaOperator, "rs:radiometric_qa")
REGISTER_RS_OPERATOR(RsSpectralDerivativeOperator, "rs:spectral_derivative")
REGISTER_RS_OPERATOR(RsMatchedFilterOperator, "rs:matched_filter")
REGISTER_RS_OPERATOR(RsAceOperator, "rs:ace")
REGISTER_RS_OPERATOR(RsCemOperator, "rs:cem_detection")
REGISTER_RS_OPERATOR(RsTcimfOperator, "rs:tcimf_detection")
REGISTER_RS_OPERATOR(RsOspOperator, "rs:osp_detection")
REGISTER_RS_OPERATOR(RsSpectralSpatialFuseOperator, "rs:spectral_spatial_fuse")
REGISTER_RS_OPERATOR(RsSarDualPolOperator, "rs:sar_dualpol_features")
REGISTER_RS_OPERATOR(RsSarTerrainMasksOperator, "rs:sar_terrain_masks")
REGISTER_RS_OPERATOR(RsSarGeocodeOperator, "rs:sar_geocode")
REGISTER_RS_OPERATOR(RsRasterizeOperator, "rs:rasterize")
REGISTER_RS_OPERATOR(RsSarTemporalStatsOperator, "rs:sar_temporal_stats")
REGISTER_RS_OPERATOR(RsSarPolsarDecomposeOperator, "rs:sar_polsar_decompose")
REGISTER_RS_OPERATOR(RsSarInterferogramOperator, "rs:sar_interferogram")
REGISTER_RS_OPERATOR(RsSarPhaseFilterOperator, "rs:sar_phase_filter")
REGISTER_RS_OPERATOR(RsSarUnwrapOperator, "rs:sar_unwrap")
REGISTER_RS_OPERATOR(RsSarDisplacementOperator, "rs:sar_displacement")
REGISTER_RS_OPERATOR(RsSarCoregisterOperator, "rs:sar_coregister")
REGISTER_RS_OPERATOR(RsSarTemporalEventsOperator, "rs:sar_temporal_events")
REGISTER_RS_OPERATOR(RsSarRemoveTopographicPhaseOperator, "rs:sar_remove_topographic_phase")
REGISTER_RS_OPERATOR(RsSarCoregisterLocalOperator, "rs:sar_coregister_local")
REGISTER_RS_OPERATOR(RsSarPairNetworkOperator, "rs:sar_pair_network")
REGISTER_RS_OPERATOR(RsSarNetworkInversionOperator, "rs:sar_network_inversion")
REGISTER_RS_OPERATOR(RsZonalStatsOperator, "rs:zonal_stats")
REGISTER_RS_OPERATOR(RsTemporalMonitorOperator, "rs:temporal_monitor")
REGISTER_RS_OPERATOR(RsTerrainFlowOperator, "rs:terrain_flow")
REGISTER_RS_OPERATOR(RsTerrainViewshedOperator, "rs:terrain_viewshed")
REGISTER_RS_OPERATOR(RsTerrainSolarOperator, "rs:terrain_solar")
REGISTER_RS_OPERATOR(RsTerrainLandformOperator, "rs:terrain_landform")
REGISTER_RS_OPERATOR(RsResampleOperator, "rs:resample")
REGISTER_RS_OPERATOR(RsAlignOperator, "rs:align")
REGISTER_RS_OPERATOR(RsMorphologyOperator, "rs:morphology")
REGISTER_RS_OPERATOR(RsConnectedComponentsOperator, "rs:connected_components")
REGISTER_RS_OPERATOR(RsFillHolesOperator, "rs:fill_holes")
REGISTER_RS_OPERATOR(RsSieveOperator, "rs:sieve")
REGISTER_RS_OPERATOR(RsProximityOperator, "rs:proximity")
REGISTER_RS_OPERATOR(RsLocalExtremaOperator, "rs:local_extrema")
REGISTER_RS_OPERATOR(RsFocalStatsOperator, "rs:focal_stats")
REGISTER_RS_OPERATOR(RsPcaOperator, "rs:pca")
REGISTER_RS_OPERATOR(RsMnfOperator, "rs:mnf")
REGISTER_RS_OPERATOR(RsMnfInverseOperator, "rs:mnf_inverse")
REGISTER_RS_OPERATOR(RsSpectralBandSelectOperator, "rs:spectral_band_select")
REGISTER_RS_OPERATOR(RsLibrarySelectOperator, "rs:library_select")
REGISTER_RS_OPERATOR(RsMosaicOperator, "rs:mosaic")
REGISTER_RS_OPERATOR(RsQualityMosaicOperator, "rs:quality_mosaic")
REGISTER_RS_OPERATOR(RsTemporalSummaryOperator, "rs:temporal_summary")
REGISTER_RS_OPERATOR(RsTemporalCompositeOperator, "rs:temporal_composite")
REGISTER_RS_OPERATOR(RsTemporalIndexSeriesOperator, "rs:temporal_index_series")
REGISTER_RS_OPERATOR(RsTemporalTrendOperator, "rs:temporal_trend")
REGISTER_RS_OPERATOR(RsTemporalSmoothOperator, "rs:temporal_smooth")
REGISTER_RS_OPERATOR(RsTemporalGapFillOperator, "rs:temporal_gap_fill")
REGISTER_RS_OPERATOR(RsTemporalHarmonicFitOperator, "rs:temporal_harmonic_fit")
REGISTER_RS_OPERATOR(RsTemporalPhenologyOperator, "rs:temporal_phenology")
REGISTER_RS_OPERATOR(RsTemporalBreakpointsOperator, "rs:temporal_breakpoints")
REGISTER_RS_OPERATOR(RsTemporalSenTrendOperator, "rs:temporal_sen_trend")
REGISTER_RS_OPERATOR(RsTemporalSarFusionOperator, "rs:temporal_sar_fusion")
REGISTER_RS_OPERATOR(RsTemporalDecomposeOperator, "rs:temporal_decompose")
REGISTER_RS_OPERATOR(RsTemporalAnomalyOperator, "rs:temporal_anomaly")
REGISTER_RS_OPERATOR(RsTemporalExtractSeriesOperator, "rs:temporal_extract_series")
REGISTER_RS_OPERATOR(RsTemporalExtractRegionsOperator, "rs:temporal_extract_regions")
REGISTER_RS_OPERATOR(RsTemporalRegularizeOperator, "rs:temporal_regularize")
REGISTER_RS_OPERATOR(RsTemporalHarmonicBreaksOperator, "rs:temporal_harmonic_breaks")
REGISTER_RS_OPERATOR(RsTemporalSeasonalBreaksOperator, "rs:temporal_seasonal_breaks")
REGISTER_RS_OPERATOR(RsTemporalModelSelectOperator, "rs:temporal_model_select")
REGISTER_RS_OPERATOR(RsTemporalPhenologyMultiOperator, "rs:temporal_phenology_multi")
REGISTER_RS_OPERATOR(RsTemporalRegionFeaturesOperator, "rs:temporal_region_features")
REGISTER_RS_OPERATOR(RsLandsatImportOperator, "rs:landsat_import")
REGISTER_RS_OPERATOR(RsSentinel2ImportOperator, "rs:sentinel2_import")
REGISTER_RS_OPERATOR(RsModisImportOperator, "rs:modis_import")
REGISTER_RS_OPERATOR(RsCnProductImportOperator, "rs:cn_product_import")
REGISTER_RS_OPERATOR(RsGaofenImportOperator, "rs:gaofen_import")
REGISTER_RS_OPERATOR(RsZy3ImportOperator, "rs:zy3_import")
REGISTER_RS_OPERATOR(RsHjImportOperator, "rs:hj_import")
REGISTER_RS_OPERATOR(RsModisGeoreferenceOperator, "rs:modis_georeference")
// F13: multimodal registration & stack adjustment (ADR 0160).
REGISTER_RS_OPERATOR(RsRegisterImagesOperator, "rs:register_images")
REGISTER_RS_OPERATOR(RsStackRegisterOperator, "rs:stack_register")

#ifdef SICNU_HAS_OPENCV
REGISTER_RS_OPERATOR(RsKmeansOperator, "rs:kmeans_classification")
REGISTER_RS_OPERATOR(RsSupervisedClassificationOperator, "rs:supervised_classification")
REGISTER_RS_OPERATOR(RsObiaSegmentOperator, "rs:obia_segment")
REGISTER_RS_OPERATOR(RsObiaClassifyOperator, "rs:obia_classify")
REGISTER_RS_OPERATOR(RsObiaHierarchyOperator, "rs:obia_hierarchy")
REGISTER_RS_OPERATOR(RsObiaFeaturesOperator, "rs:obia_features")
REGISTER_RS_OPERATOR(RsObiaLabelOperator, "rs:obia_label")
REGISTER_RS_OPERATOR(RsSegmentStatsOperator, "rs:segment_stats")
REGISTER_RS_OPERATOR(RsMajorityFilterOperator, "rs:majority_filter")
REGISTER_RS_OPERATOR(RsRecodeOperator, "rs:recode")
REGISTER_RS_OPERATOR(RsInferenceOperator, "rs:infer")
REGISTER_RS_OPERATOR(RsSegmentOperator, "rs:segment")
REGISTER_RS_OPERATOR(RsDetectOperator, "rs:detect")
REGISTER_RS_OPERATOR(RsEmbeddingOperator, "rs:embedding")
REGISTER_RS_OPERATOR(RsClassifyOperator, "rs:classify")
REGISTER_RS_OPERATOR(RsChangeOperator, "rs:change")
REGISTER_RS_OPERATOR(RsRegressOperator, "rs:regress")
#endif

void installRsOperatorProvider();
void markRegistryInitComplete();

struct AtomicRsOperatorProviderRegistration {
  AtomicRsOperatorProviderRegistration() {
    installRsOperatorProvider();
  }
};
static AtomicRsOperatorProviderRegistration sAtomicRsOperatorProviderReg;

RSOperatorRegistry *sRegistryUnderConstruction = nullptr;

void initBuiltinRsOperators() {
  // Runs inside RSOperatorRegistry::instance()'s call_once chain. The
  // registry object is being constructed; its address is published through
  // sRegistryUnderConstruction so this function never re-enters instance()
  // (doing so from inside the chain leaves the init guard unreleased and
  // the next instance() re-runs the chain, clearing m_factories — #707).
  RSOperatorRegistry *registry = sRegistryUnderConstruction;
  if ( !registry )
    return;

  // The REGISTER_RS_OPERATOR static initializers in this TU are
  // dead-stripped when the linker decides no symbol is referenced, so the
  // explicit list below is the ONLY guaranteed registration path (#707).
  const auto add = [registry]( const std::string &id, auto factory ) {
    registry->registerOperator( id, std::move( factory ) );
  };
  add( "rs:spectral_index", [] { return std::make_unique<RsSpectralIndexOperator>(); } );
  add( "rs:ndvi", [] { return std::make_unique<RsNdviOperator>(); } );
  add( "rs:evi", [] { return std::make_unique<RsEviOperator>(); } );
  add( "rs:ndwi", [] { return std::make_unique<RsNdwiOperator>(); } );
  add( "rs:savi", [] { return std::make_unique<RsSaviOperator>(); } );
  add( "rs:ndbi", [] { return std::make_unique<RsNdbiOperator>(); } );
  add( "rs:mndwi", [] { return std::make_unique<RsMndwiOperator>(); } );
  add( "rs:band_math", [] { return std::make_unique<RsBandMathOperator>(); } );
  add( "rs:band_ratio", [] { return std::make_unique<RsBandRatioOperator>(); } );
  add( "rs:extract_bands", [] { return std::make_unique<RsExtractBandsOperator>(); } );
  add( "rs:contrast_stretch", [] { return std::make_unique<RsContrastStretchOperator>(); } );
  add( "rs:image_enhancement", [] { return std::make_unique<RsImageEnhancementOperator>(); } );
  add( "rs:sam_classify", [] { return std::make_unique<RsSamClassifyOperator>(); } );
  add( "rs:spectral_unmixing", [] { return std::make_unique<RsSpectralUnmixingOperator>(); } );
  add( "rs:rx_anomaly", [] { return std::make_unique<RsRxAnomalyOperator>(); } );
  // Spectral Intelligence 11.0: local RX, sparse unmixing, hybrid similarity,
  // endmember analysis.
  add( "rs:local_rx_anomaly", [] { return std::make_unique<RsLocalRxOperator>(); } );
  add( "rs:sparse_unmixing", [] { return std::make_unique<RsSparseUnmixingOperator>(); } );
  add( "rs:spectral_similarity", [] { return std::make_unique<RsSpectralSimilarityOperator>(); } );
  add( "rs:endmember_analysis", [] { return std::make_unique<RsEndmemberAnalysisOperator>(); } );
  add( "rs:continuum_removal", [] { return std::make_unique<RsContinuumRemovalOperator>(); } );
  add( "rs:spectral_resample", [] { return std::make_unique<RsSpectralResampleOperator>(); } );
  add( "rs:endmember_extraction", [] { return std::make_unique<RsEndmemberExtractionOperator>(); } );
  add( "rs:atmospheric_correction", [] { return std::make_unique<RsAtmosphericCorrectionOperator>(); } );
  add( "rs:dn_to_radiance", [] { return std::make_unique<RsDnToRadianceOperator>(); } );
  add( "rs:atmospheric_dos1", [] { return std::make_unique<RsAtmosphericDos1Operator>(); } );
  add( "rs:atmospheric_dos2", [] { return std::make_unique<RsAtmosphericDos2Operator>(); } );
  add( "rs:atmospheric_quac", [] { return std::make_unique<RsAtmosphericQuacOperator>(); } );
  add( "rs:radiometric_calibration", [] { return std::make_unique<RsRadiometricCalibrationOperator>(); } );
  add( "rs:change_detection", [] { return std::make_unique<RsChangeDetectionOperator>(); } );
  add( "rs:change_difference", [] { return std::make_unique<RsChangeDifferenceOperator>(); } );
  add( "rs:change_normalized_difference", [] { return std::make_unique<RsChangeNormalizedDifferenceOperator>(); } );
  add( "rs:change_ratio", [] { return std::make_unique<RsChangeRatioOperator>(); } );
  add( "rs:change_cva", [] { return std::make_unique<RsChangeCvaOperator>(); } );
  add( "rs:change_cva_angle", [] { return std::make_unique<RsChangeCvaAngleOperator>(); } );
  add( "rs:change_sam", [] { return std::make_unique<RsChangeSamOperator>(); } );
  add( "rs:change_log_ratio", [] { return std::make_unique<RsChangeLogRatioOperator>(); } );
  add( "rs:change_mad", [] { return std::make_unique<RsChangeMadOperator>(); } );
  add( "rs:change_irmad", [] { return std::make_unique<RsChangeIrMadOperator>(); } );
  add( "rs:threshold_raster", [] { return std::make_unique<RsThresholdRasterOperator>(); } );
  add( "rs:sar_calibrate", [] { return std::make_unique<RsSarCalibrateOperator>(); } );
  add( "rs:sar_backscatter", [] { return std::make_unique<RsSarBackscatterOperator>(); } );
  add( "rs:sar_terrain_flatten", [] { return std::make_unique<RsSarTerrainFlattenOperator>(); } );
  add( "rs:sar_terrain_correction", [] { return std::make_unique<RsSarTerrainCorrectionOperator>(); } );
  add( "rs:sar_speckle", [] { return std::make_unique<RsSarSpeckleOperator>(); } );
  add( "rs:sar_ratio", [] { return std::make_unique<RsSarRatioOperator>(); } );
  add( "rs:sar_texture", [] { return std::make_unique<RsSarTextureOperator>(); } );
  add( "rs:sar_change", [] { return std::make_unique<RsSarChangeOperator>(); } );
  add( "rs:post_classification_change", [] { return std::make_unique<RsPostClassificationChangeOperator>(); } );
  add( "rs:qa_mask", [] { return std::make_unique<RsQaMaskOperator>(); } );
  add( "rs:apply_mask", [] { return std::make_unique<RsApplyMaskOperator>(); } );
  add( "rs:image_fusion", [] { return std::make_unique<RsImageFusionOperator>(); } );
  add( "rs:fusion_linear", [] { return std::make_unique<RsFusionLinearOperator>(); } );
  add( "rs:fusion_brovey", [] { return std::make_unique<RsFusionBroveyOperator>(); } );
  add( "rs:fusion_pca", [] { return std::make_unique<RsFusionPcaOperator>(); } );
  add( "rs:fusion_ihs", [] { return std::make_unique<RsFusionIhsOperator>(); } );
  add( "rs:fusion_gram_schmidt", [] { return std::make_unique<RsFusionGramSchmidtOperator>(); } );
  add( "rs:feature_stack", [] { return std::make_unique<RsFeatureStackOperator>(); } );
  add( "rs:feature_normalize", [] { return std::make_unique<RsFeatureNormalizeOperator>(); } );
  add( "rs:feature_select", [] { return std::make_unique<RsFeatureSelectOperator>(); } );
  add( "rs:terrain_analysis", [] { return std::make_unique<RsTerrainAnalysisOperator>(); } );
  add( "rs:topographic_correction", [] { return std::make_unique<RsTopographicCorrectionOperator>(); } );
  add( "rs:solar_geometry", [] { return std::make_unique<RsSolarGeometryOperator>(); } );
  add( "rs:brdf_normalization", [] { return std::make_unique<RsBrdfNormalizationOperator>(); } );
  add( "rs:radiometric_qa", [] { return std::make_unique<RsRadiometricQaOperator>(); } );
  add( "rs:spectral_derivative", [] { return std::make_unique<RsSpectralDerivativeOperator>(); } );
  add( "rs:matched_filter", [] { return std::make_unique<RsMatchedFilterOperator>(); } );
  add( "rs:ace", [] { return std::make_unique<RsAceOperator>(); } );
  add( "rs:cem_detection", [] { return std::make_unique<RsCemOperator>(); } );
  add( "rs:tcimf_detection", [] { return std::make_unique<RsTcimfOperator>(); } );
  add( "rs:osp_detection", [] { return std::make_unique<RsOspOperator>(); } );
  add( "rs:spectral_spatial_fuse", [] { return std::make_unique<RsSpectralSpatialFuseOperator>(); } );
  add( "rs:sar_dualpol_features", [] { return std::make_unique<RsSarDualPolOperator>(); } );
  add( "rs:sar_terrain_masks", [] { return std::make_unique<RsSarTerrainMasksOperator>(); } );
  add( "rs:sar_geocode", [] { return std::make_unique<RsSarGeocodeOperator>(); } );
  add( "rs:rasterize", [] { return std::make_unique<RsRasterizeOperator>(); } );
  add( "rs:sar_temporal_stats", [] { return std::make_unique<RsSarTemporalStatsOperator>(); } );
  add( "rs:sar_polsar_decompose", [] { return std::make_unique<RsSarPolsarDecomposeOperator>(); } );
  add( "rs:sar_interferogram", [] { return std::make_unique<RsSarInterferogramOperator>(); } );
  add( "rs:sar_phase_filter", [] { return std::make_unique<RsSarPhaseFilterOperator>(); } );
  add( "rs:sar_unwrap", [] { return std::make_unique<RsSarUnwrapOperator>(); } );
  add( "rs:sar_displacement", [] { return std::make_unique<RsSarDisplacementOperator>(); } );
  add( "rs:sar_coregister", [] { return std::make_unique<RsSarCoregisterOperator>(); } );
  add( "rs:sar_temporal_events", [] { return std::make_unique<RsSarTemporalEventsOperator>(); } );
  add( "rs:sar_remove_topographic_phase", [] { return std::make_unique<RsSarRemoveTopographicPhaseOperator>(); } );
  add( "rs:sar_coregister_local", [] { return std::make_unique<RsSarCoregisterLocalOperator>(); } );
  add( "rs:sar_pair_network", [] { return std::make_unique<RsSarPairNetworkOperator>(); } );
  add( "rs:sar_network_inversion", [] { return std::make_unique<RsSarNetworkInversionOperator>(); } );
  add( "rs:zonal_stats", [] { return std::make_unique<RsZonalStatsOperator>(); } );
  add( "rs:temporal_monitor", [] { return std::make_unique<RsTemporalMonitorOperator>(); } );
  add( "rs:terrain_flow", [] { return std::make_unique<RsTerrainFlowOperator>(); } );
add( "rs:terrain_viewshed", [] { return std::make_unique<RsTerrainViewshedOperator>(); } );
add( "rs:terrain_solar", [] { return std::make_unique<RsTerrainSolarOperator>(); } );
add( "rs:terrain_landform", [] { return std::make_unique<RsTerrainLandformOperator>(); } );
  add( "rs:resample", [] { return std::make_unique<RsResampleOperator>(); } );
  add( "rs:align", [] { return std::make_unique<RsAlignOperator>(); } );
  add( "rs:morphology", [] { return std::make_unique<RsMorphologyOperator>(); } );
  add( "rs:connected_components", [] { return std::make_unique<RsConnectedComponentsOperator>(); } );
  add( "rs:fill_holes", [] { return std::make_unique<RsFillHolesOperator>(); } );
  add( "rs:sieve", [] { return std::make_unique<RsSieveOperator>(); } );
  add( "rs:proximity", [] { return std::make_unique<RsProximityOperator>(); } );
  add( "rs:local_extrema", [] { return std::make_unique<RsLocalExtremaOperator>(); } );
  add( "rs:focal_stats", [] { return std::make_unique<RsFocalStatsOperator>(); } );
  add( "rs:pca", [] { return std::make_unique<RsPcaOperator>(); } );
  add( "rs:mnf", [] { return std::make_unique<RsMnfOperator>(); } );
  add( "rs:mnf_inverse", [] { return std::make_unique<RsMnfInverseOperator>(); } );
  add( "rs:spectral_band_select", [] { return std::make_unique<RsSpectralBandSelectOperator>(); } );
  add( "rs:library_select", [] { return std::make_unique<RsLibrarySelectOperator>(); } );
  add( "rs:mosaic", [] { return std::make_unique<RsMosaicOperator>(); } );
  add( "rs:quality_mosaic", [] { return std::make_unique<RsQualityMosaicOperator>(); } );
  add( "rs:temporal_summary", [] { return std::make_unique<RsTemporalSummaryOperator>(); } );
  add( "rs:temporal_composite", [] { return std::make_unique<RsTemporalCompositeOperator>(); } );
  add( "rs:temporal_index_series", [] { return std::make_unique<RsTemporalIndexSeriesOperator>(); } );
  add( "rs:temporal_trend", [] { return std::make_unique<RsTemporalTrendOperator>(); } );
  add( "rs:temporal_smooth", [] { return std::make_unique<RsTemporalSmoothOperator>(); } );
  add( "rs:temporal_gap_fill", [] { return std::make_unique<RsTemporalGapFillOperator>(); } );
  add( "rs:temporal_harmonic_fit", [] { return std::make_unique<RsTemporalHarmonicFitOperator>(); } );
  add( "rs:temporal_phenology", [] { return std::make_unique<RsTemporalPhenologyOperator>(); } );
  add( "rs:temporal_breakpoints", [] { return std::make_unique<RsTemporalBreakpointsOperator>(); } );
  add( "rs:temporal_sen_trend", [] { return std::make_unique<RsTemporalSenTrendOperator>(); } );
  add( "rs:temporal_decompose", [] { return std::make_unique<RsTemporalDecomposeOperator>(); } );
  add( "rs:temporal_anomaly", [] { return std::make_unique<RsTemporalAnomalyOperator>(); } );
  add( "rs:temporal_extract_series", [] { return std::make_unique<RsTemporalExtractSeriesOperator>(); } );
  add( "rs:temporal_sar_fusion", [] { return std::make_unique<RsTemporalSarFusionOperator>(); } );
  add( "rs:temporal_extract_regions", [] { return std::make_unique<RsTemporalExtractRegionsOperator>(); } );
  add( "rs:temporal_regularize", [] { return std::make_unique<RsTemporalRegularizeOperator>(); } );
  add( "rs:temporal_harmonic_breaks", [] { return std::make_unique<RsTemporalHarmonicBreaksOperator>(); } );
  add( "rs:temporal_seasonal_breaks", [] { return std::make_unique<RsTemporalSeasonalBreaksOperator>(); } );
  add( "rs:temporal_model_select", [] { return std::make_unique<RsTemporalModelSelectOperator>(); } );
  add( "rs:temporal_phenology_multi", [] { return std::make_unique<RsTemporalPhenologyMultiOperator>(); } );
  add( "rs:temporal_region_features", [] { return std::make_unique<RsTemporalRegionFeaturesOperator>(); } );
  add( "rs:landsat_import", [] { return std::make_unique<RsLandsatImportOperator>(); } );
  add( "rs:sentinel2_import", [] { return std::make_unique<RsSentinel2ImportOperator>(); } );
  add( "rs:modis_import", [] { return std::make_unique<RsModisImportOperator>(); } );
  add( "rs:cn_product_import", [] { return std::make_unique<RsCnProductImportOperator>(); } );
  add( "rs:gaofen_import", [] { return std::make_unique<RsGaofenImportOperator>(); } );
  add( "rs:zy3_import", [] { return std::make_unique<RsZy3ImportOperator>(); } );
  add( "rs:hj_import", [] { return std::make_unique<RsHjImportOperator>(); } );
  add( "rs:modis_georeference", [] { return std::make_unique<RsModisGeoreferenceOperator>(); } );
  // F13: multimodal registration & geometric accuracy (ADR 0160).
  add( "rs:register_images", [] { return std::make_unique<RsRegisterImagesOperator>(); } );
  add( "rs:stack_register", [] { return std::make_unique<RsStackRegisterOperator>(); } );
#ifdef SICNU_HAS_OPENCV
  add( "rs:kmeans_classification", [] { return std::make_unique<RsKmeansOperator>(); } );
  add( "rs:supervised_classification", [] { return std::make_unique<RsSupervisedClassificationOperator>(); } );
  add( "rs:obia_segment", [] { return std::make_unique<RsObiaSegmentOperator>(); } );
  add( "rs:obia_classify", [] { return std::make_unique<RsObiaClassifyOperator>(); } );
  add( "rs:obia_hierarchy", [] { return std::make_unique<RsObiaHierarchyOperator>(); } );
  add( "rs:obia_features", [] { return std::make_unique<RsObiaFeaturesOperator>(); } );
  add( "rs:obia_label", [] { return std::make_unique<RsObiaLabelOperator>(); } );
  add( "rs:segment_stats", [] { return std::make_unique<RsSegmentStatsOperator>(); } );
  add( "rs:majority_filter", [] { return std::make_unique<RsMajorityFilterOperator>(); } );
  add( "rs:recode", [] { return std::make_unique<RsRecodeOperator>(); } );
  add( "rs:infer", [] { return std::make_unique<RsInferenceOperator>(); } );
  add( "rs:segment", [] { return std::make_unique<RsSegmentOperator>(); } );
  add( "rs:detect", [] { return std::make_unique<RsDetectOperator>(); } );
  add( "rs:embedding", [] { return std::make_unique<RsEmbeddingOperator>(); } );
  add( "rs:classify", [] { return std::make_unique<RsClassifyOperator>(); } );
  add( "rs:change", [] { return std::make_unique<RsChangeOperator>(); } );
  add( "rs:regress", [] { return std::make_unique<RsRegressOperator>(); } );
#endif
}

void installRsOperatorProvider() {
  // Safe to call from static init or after startup: if this is the first
  // instance() call it simply RUNS the call_once chain (constructing the
  // registry); what must never happen is calling instance() from INSIDE
  // that chain, which would re-enter the same call_once and deadlock
  // (#707). arch-debt-layer2: the provider now enumerates RSOperators and
  // the processing-side registry does the adapter wrapping — the operator
  // layer no longer names processing types here. Storage only: the
  // registry pulls the enumerator at initialize()/reset().
  auto *rsRegistry = &RSOperatorRegistry::instance();
  sicnu::operators::setAtomicAlgorithmProvider( [rsRegistry]() {
    std::vector<std::unique_ptr<RSOperator>> ops;
    auto names = rsRegistry->operatorNames();
    ops.reserve( names.size() );
    for ( const auto &name : names ) {
      auto op = rsRegistry->create( name );
      if ( op ) ops.push_back( std::move( op ) );
    }
    return ops;
  } );
}

} // namespace sicnu::operators::rs
