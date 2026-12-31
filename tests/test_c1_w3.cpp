// test_c1_w3.cpp — OCR deep-audit wave 3, C1 heavy lane.
//
// X-DATA-01-F03 + X-EN-04-F12: the publish-then-swap moves the previous
// stable file to "<stable>.old" before the replacement rename lands; a crash
// inside that window leaves the stable path ABSENT with the last-good bytes
// parked at the .old sibling. reconcilePublished() must heal that state (the
// item names "启动恢复" — reconcile is the restart entry) instead of handing
// back output.reconcile_missing and leaving the recovery to the operator.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <gdal.h>

#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/output_commit_seam.h"
#include "processing/framework/output_committer.h"

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;
using sicnu::data::AssetKind;
using sicnu::data::DataManager;
using sicnu::data::DerivationInput;
using sicnu::data::DerivationRecord;
using sicnu::data::PersistencePolicy;
using sicnu::AlgorithmOutputRequest;
using sicnu::CommitResult;
using sicnu::OutputCommitter;

namespace
{

/// A real 16x16 Float32 GeoTIFF (raster outputs must be structurally openable).
std::string makeGtiff( const std::string &path )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds =
      GDALCreate( driver, path.c_str(), 16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 30.0, 1.0, 0.0, 60.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
      ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
          "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( 16, 1.0f );
    for ( int row = 0; row < 16; ++row )
        GDALRasterIO( band, GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

AlgorithmOutputRequest rasterRequest( const QString &stablePath )
{
    AlgorithmOutputRequest request;
    request.kind = AssetKind::Raster;
    request.stablePath = stablePath;
    request.persistence = PersistencePolicy::SessionTemporary;

    DerivationRecord derivation;
    derivation.algorithmId = QStringLiteral( "sicnu:ndvi" );
    derivation.algorithmVersion = QStringLiteral( "1.0.0" );
    DerivationInput inputAsset;
    inputAsset.assetId = sicnu::data::AssetId::generate();
    inputAsset.revision = sicnu::data::AssetRevision::initial();
    derivation.inputs = { inputAsset };
    derivation.outputAssetId = sicnu::data::AssetId();
    derivation.taskReference = QStringLiteral( "task-w3" );
    request.derivation = derivation;
    return request;
}

} // namespace

TEST_CASE( "X-DATA-01-F03 + X-EN-04-F12: reconcile heals a crash-window stable "
           "path from its .old sibling",
           "[c1_w3][output_committer]" )
{
    QTemporaryDir dir;
    DataManager manager;
    OutputCommitter committer( &manager );

    const QString stable = dir.filePath( QStringLiteral( "ndvi_stable.tif" ) );
    // The crash-window state, built directly: last-good bytes at the .old
    // sibling (commit() parked them there before the swap rename), stable
    // path absent (the replacement rename never landed).
    const std::string lastGood = makeGtiff(
        ( fs::path( dir.path().toStdString() ) / "ndvi_stable.tif.old" ).string() );
    const unsigned long long lastGoodSize = fs::file_size( fs::path( lastGood ) );
    REQUIRE( QFile::exists( stable + QStringLiteral( ".old" ) ) );
    REQUIRE_FALSE( QFile::exists( stable ) );

    const CommitResult healed = committer.reconcilePublished( rasterRequest( stable ) );

    // The heal: stable exists again (renamed back from .old), .old consumed,
    // and reconcile proceeds to its normal registration outcome.
    REQUIRE( healed );   // pre-fix: fails with output.reconcile_missing
    CHECK( QFile::exists( stable ) );
    CHECK_FALSE( QFile::exists( stable + QStringLiteral( ".old" ) ) );
    const auto snapshot = manager.asset( healed.value() );
    REQUIRE( snapshot.has_value() );
    CHECK( snapshot->kind() == AssetKind::Raster );

    // The stable path holds the restored bytes (the heal consumed the .old
    // sibling by renaming it back, so the bytes now live at stable).
    CHECK( fs::file_size( fs::path( stable.toStdString() ) ) == lastGoodSize );
}

TEST_CASE( "X-DATA-01-F03 + X-EN-04-F12: reconcile still refuses when neither "
           "the stable path nor an .old sibling exists",
           "[c1_w3][output_committer]" )
{
    QTemporaryDir dir;
    DataManager manager;
    OutputCommitter committer( &manager );

    const QString stable = dir.filePath( QStringLiteral( "gone.tif" ) );
    REQUIRE_FALSE( QFile::exists( stable ) );
    REQUIRE_FALSE( QFile::exists( stable + QStringLiteral( ".old" ) ) );

    const CommitResult result = committer.reconcilePublished( rasterRequest( stable ) );

    // No healer can invent bytes: the typed refusal is unchanged.
    REQUIRE_FALSE( result );
    bool reconcileMissing = false;
    for ( const auto &diagnostic : result.diagnostics() )
        reconcileMissing |= diagnostic.code == QStringLiteral( "output.reconcile_missing" );
    CHECK( reconcileMissing );
}
