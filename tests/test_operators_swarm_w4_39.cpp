/***************************************************************************
 * test_operators_swarm_w4_39.cpp — source-contract regressions for issue-sweep W4-39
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

TEST_CASE("W4-39 spectral contracts preserve per-band offsets and truthful output types [R1-operators-P3-62][R1-operators-P3-63][F-S-operators-rs-12-04][F-S-operators-rs-12-07]", "[operators][rs][w4-39]") {
    const std::string spectral = source("src/operators/rs/rs_spectral_index_operator.cpp");
    REQUIRE(spectral.find("readDeclaredOffset(ds, probeBands[b])") != std::string::npos);
    REQUIRE(spectral.find("const double probeOffset") == std::string::npos);

    const std::string resample = source("src/operators/rs/rs_spectral_resample_operator.cpp");
    REQUIRE(resample.find("Failed to open output band") != std::string::npos);
    REQUIRE(resample.find("GDALRasterIO(outBand") != std::string::npos);

    const std::string similarity = source("src/operators/rs/rs_spectral_similarity_operator.h");
    REQUIRE(similarity.find("Float32; NaN = unlabelled/NoData") != std::string::npos);
    REQUIRE(similarity.find("UInt16") == std::string::npos);

    const std::string unmixing = source("src/operators/rs/rs_spectral_unmixing_operator.h");
    REQUIRE(unmixing.find("bands       (array, optional)") != std::string::npos);
}

TEST_CASE("W4-39 terrain writers fail closed on NoData metadata and parse whole numeric tokens [R1-operators-P3-70][R1-operators-P3-73][F-S-operators-rs-16-04][R1-operators-P3-68]", "[operators][rs][w4-39]") {
    const std::string flow = source("src/operators/rs/rs_terrain_flow_operator.cpp");
    REQUIRE(flow.find("Failed to declare output NoData metadata") != std::string::npos);
    REQUIRE(flow.find("usedCol != colToken.size()") != std::string::npos);

    const std::string landform = source("src/operators/rs/rs_terrain_landform_operator.cpp");
    REQUIRE(landform.find("Failed to declare output NoData metadata") != std::string::npos);
    REQUIRE(landform.find("byteClassProduct ? GDT_Byte") != std::string::npos);
    REQUIRE(landform.find("byteClassProduct ? 255.0") != std::string::npos);
    REQUIRE(landform.find("used != token.size()") != std::string::npos);

    const std::string correction = source("src/operators/rs/rs_topographic_correction_operator.cpp");
    REQUIRE(correction.find("Failed to declare output NoData metadata") != std::string::npos);
    REQUIRE(correction.find("static_cast<double>( tileIndex ) / totalTiles") != std::string::npos);
    REQUIRE(correction.find("0.45 * tileIndex / totalTiles") == std::string::npos);
}

TEST_CASE("W4-39 zonal/import input handling stays strict and overflow-safe [F-S-operators-rs-16-07][F-S-operators-rs-16-06]", "[operators][rs][w4-39]") {
    const std::string zonal = source("src/operators/rs/rs_zonal_stats_operator.cpp");
    REQUIRE(zonal.find("std::int64_t windowsX") != std::string::npos);
    REQUIRE(zonal.find("std::int64_t totalWindows") != std::string::npos);
    REQUIRE(zonal.find("seen.insert( band ).second") != std::string::npos);

    const std::string zy3 = source("src/operators/rs/rs_zy3_import_operator.cpp");
    REQUIRE(zy3.find("bands entries must be band-name strings") != std::string::npos);
    REQUIRE(zy3.find("if (p[\"bands\"][i].isString())") == std::string::npos);
}
