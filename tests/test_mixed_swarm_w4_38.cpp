/***************************************************************************
 * test_mixed_swarm_w4_38.cpp — source-contract regressions for issue-sweep W4-38
 *
 * This sweep spans GDAL raster operators whose failure modes need very large
 * or specially stamped inputs. The executable assertions pin the typed
 * refusals, schema contracts, and implementation seams in production source;
 * they are intentionally source contracts rather than placeholders.
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

std::filesystem::path repoRoot() {
#ifdef CMAKE_SOURCE_DIR
    return std::filesystem::path(CMAKE_SOURCE_DIR);
#else
    return std::filesystem::path( qEnvironmentVariable( "SICNU_SOURCE_DIR" ).toStdString() );
#endif
}

std::string source(const std::string& rel) {
    std::ifstream in(repoRoot() / rel);
    REQUIRE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // anonymous namespace

TEST_CASE("W4-38 product/import schemas and guards stay explicit [F-S-operators-rs-09-03][F-S-operators-rs-09-04][F-S-operators-rs-09-05][F-S-operators-rs-09-09][R1-operators-P3-51][F-S-operators-rs-09-07][F-S-operators-rs-09-08]", "[operators][rs][w4-38]") {
    const std::string pca = source("src/operators/rs/rs_pca_operator.cpp");
    REQUIRE(pca.find("numComponents must be 0 (all bands) or in [1,") != std::string::npos);
    REQUIRE(pca.find("numComponents <= 0") == std::string::npos);

    const std::string post = source("src/operators/rs/rs_post_classification_change_operator.cpp");
    REQUIRE(post.find("outputs[\"transitionMatrix\"] = makeArrayParam") != std::string::npos);
    REQUIRE(post.find("outputs[\"fromAreasKm2\"] = makeArrayParam") != std::string::npos);
    REQUIRE(post.find("No valid pixels found; nothing to compare") != std::string::npos);
    REQUIRE(post.find("const size_t pixelCount") == std::string::npos);

    const std::string plan = source("src/operators/rs/rs_product_import_plan.cpp");
    REQUIRE(plan.find("stemFamilyOfName") != std::string::npos);
    REQUIRE(plan.find("!std::isfinite( calibration->gain )") != std::string::npos);

    const std::string qa = source("src/operators/rs/rs_qa_mask_operator.cpp");
    REQUIRE(qa.find("explicitBand != 0") != std::string::npos);
    REQUIRE(qa.find("outputs[\"sclClassHistogram\"][\"type\"] = \"object\"") != std::string::npos);
}

TEST_CASE("W4-38 raster calibration/quality/spatial contracts remain typed [F-S-operators-rs-10-01][F-S-operators-rs-10-02][R1-operators-P3-50][F-S-operators-rs-10-03][R1-operators-P3-52][R1-operators-P3-53]", "[operators][rs][w4-38]") {
    const std::string mosaic = source("src/operators/rs/rs_quality_mosaic_operator.cpp");
    REQUIRE(mosaic.find("const float outNodata = std::numeric_limits<float>::quiet_NaN()") != std::string::npos);
    REQUIRE(mosaic.find("nodataPerScene") == std::string::npos);

    const std::string radiometric = source("src/operators/rs/rs_radiometric_calibration_operator.cpp");
    REQUIRE(radiometric.find("bands must be an array of 1-based integer band indices") != std::string::npos);

    const std::string spatial = source("src/operators/rs/rs_raster_spatial_operators.cpp");
    REQUIRE(spatial.find("more than 2^24 labels") != std::string::npos);
    REQUIRE(spatial.find("props[\"tile_size\"] = makeIntegerParam") != std::string::npos);
    REQUIRE(spatial.find("root[\"properties\"][\"extremum\"]") != std::string::npos);
    REQUIRE(spatial.find("0 = background/NoData") == std::string::npos);

    const std::string recode = source("src/operators/rs/rs_recode_operator.cpp");
    REQUIRE(recode.find("std::from_chars") != std::string::npos);
    REQUIRE(recode.find("parsed.ptr != keyEnd") != std::string::npos);

    const std::string registration = source("src/operators/rs/rs_register_images_operator.cpp");
    REQUIRE(registration.find("finiteNodata && value == nodataF") != std::string::npos);
}

TEST_CASE("W4-38 SAR scalar/grid/stream seams remain hardened [F-S-operators-rs-10-08][F-S-operators-rs-10-10][F-S-operators-rs-10-11][F-S-operators-rs-10-12][F-S-operators-rs-10-13][F-S-operators-rs-10-14][R1-operators-P3-53][R1-operators-P3-54][R1-operators-P3-55][R1-operators-P3-56][R1-operators-P3-57]", "[operators][rs][w4-38]") {
    const std::string calibrate = source("src/operators/rs/rs_sar_calibrate_operator.cpp");
    REQUIRE(calibrate.find("band must be 0 (all bands) or a 1-based band index") != std::string::npos);

    const std::string local = source("src/operators/rs/rs_sar_coregister_local_operator.cpp");
    REQUIRE(local.find("sizeof(std::complex<float>) * 3ULL * wh") != std::string::npos);
    REQUIRE(local.find("48ULL * wh") == std::string::npos);

    const std::string network = source("src/operators/rs/rs_sar_network_inversion_operator.cpp");
    REQUIRE(network.find("epoch indices must be <") != std::string::npos);

    const std::string topo = source("src/operators/rs/rs_sar_remove_topographic_phase_operator.cpp");
    REQUIRE(topo.find("demHalfX") != std::string::npos);
    const std::string duplicated = "Points the transform cannot map come back as HUGE_VAL";
    REQUIRE(topo.find(duplicated) != std::string::npos);

    const std::string events = source("src/operators/rs/rs_sar_temporal_events_operator.cpp");
    const std::string stats = source("src/operators/rs/rs_sar_temporal_stats_operator.cpp");
    REQUIRE(events.find("firstTile") != std::string::npos);
    REQUIRE(stats.find("firstTile") != std::string::npos);
    REQUIRE(events.find("assuming linear power") != std::string::npos);
    REQUIRE(stats.find("assuming linear power") != std::string::npos);
    REQUIRE(stats.find("dates entries must be strings") != std::string::npos);
    REQUIRE(stats.find("kProductBands - 1") != std::string::npos);

    const std::string unwrap = source("src/operators/rs/rs_sar_unwrap_operator.cpp");
    REQUIRE(unwrap.find("quality raster geotransform differs") != std::string::npos);
    REQUIRE(unwrap.find("quality raster CRS differs") != std::string::npos);
    const std::string segment = source("src/operators/rs/rs_segment_stats_operator.cpp");
    REQUIRE(segment.find("same geotransform") != std::string::npos);
    REQUIRE(segment.find("same CRS") != std::string::npos);

    const std::string solar = source("src/operators/rs/rs_solar_geometry_operator.cpp");
    REQUIRE(solar.find("GDALSetMetadataItem") != std::string::npos);
    REQUIRE(solar.find("GDALFlushCache") != std::string::npos);
    REQUIRE(solar.find("writeFailed") != std::string::npos);
}

TEST_CASE("W4-38 terrain/spectral contracts use the implemented formulas and schemas [R1-operators-P3-58][R1-operators-P3-59][F-S-operators-rs-10-05][F-S-operators-rs-11-03][F-S-operators-rs-11-05][F-S-operators-rs-11-04][F-S-operators-rs-11-06][R1-operators-P3-60][R1-operators-P3-61]", "[operators][rs][w4-38]") {
    const std::string correctionCpp = source("src/operators/rs/rs_sar_terrain_correction_operator.cpp");
    const std::string correctionH = source("src/operators/rs/rs_sar_terrain_correction_operator.h");
    REQUIRE(correctionCpp.find("Float32 mask (0/1/255)") != std::string::npos);
    REQUIRE(correctionCpp.find("SICNU_SAR_STATE_ASSUMED") != std::string::npos);
    REQUIRE(correctionH.find("sigma0·sinθi/sinθ0") != std::string::npos);
    REQUIRE(correctionH.find("cosθ0/cosθi") == std::string::npos);

    const std::string flattenH = source("src/operators/rs/rs_sar_terrain_flatten_operator.h");
    const std::string flattenCpp = source("src/operators/rs/rs_sar_terrain_flatten_operator.cpp");
    REQUIRE(flattenH.find("sigma0·sinθi/sinθ0") != std::string::npos);
    REQUIRE(flattenCpp.find("must be a finite numeric angle in degrees") != std::string::npos);

    const std::string detection = source("src/operators/rs/rs_spectral_detection_operators.cpp");
    // #2771 (rs_spectral_detection_operators.cpp): target/interference must NOT
    // be schema-required (three mutually exclusive sources: inline, ref, library);
    // schema requires only input+output while run() refuses missing interference
    // with a typed InvalidParameter error.
    REQUIRE(detection.find("std::vector<std::string> required { \"input\", \"output\" }") != std::string::npos);
    REQUIRE(detection.find("required.push_back( \"interference\" )") == std::string::npos);
    REQUIRE(detection.find("requires 'interference' (array of spectra)") != std::string::npos);
    REQUIRE(detection.find("use rs:cem_detection instead") != std::string::npos);

    const std::string spectral = source("src/operators/rs/rs_spectral_index_operator.cpp");
    REQUIRE(spectral.find("props[\"offset\"] = makeNumberParam") != std::string::npos);
    REQUIRE(spectral.find("namespace SpectralIndices") == std::string::npos);
    REQUIRE(spectral.find("separatePostfire ? nirBand : 0") != std::string::npos);
    REQUIRE(spectral.find("!std::isfinite(buf[i])") != std::string::npos);
}
