// test_sar_wave7_domain_assumed.cpp — #2865 SAR regression companion.
//
// Upstream regression (#2865): for a DECLARED-sigma0 input (SICNU_SAR_CALIBRATION
// present, no SICNU_SAR_DOMAIN), rs:sar_terrain_correction's output reads
// SICNU_SAR_DOMAIN_ASSUMED as empty while the contract (#1165, test_sar_radiometric_state
// "terrain operators accept a legacy undeclared input with a warning") requires the
// linear-power assumption to be persisted whenever the input declares no domain —
// declared calibration or not.
//
// Root cause on this track: rs_sar_terrain_correction_operator.cpp nested its
// DOMAIN_ASSUMED write inside the OkUndeclared branch, so a declared-sigma0 input
// (OkDeclared) skipped it. rs_sar_terrain_flatten_operator.cpp already had the
// write outside the branch (correct).
//
// The committed test file is owned by open PR #2871 (its patch only APPENDS new
// #2761 cases and does not touch this case); this companion pins the #1165
// domain-assumption contract for both operators, including the negative case
// (a declared domain must NOT grow an ASSUMED flag).
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>

#include <json/json.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <string>
#include <vector>

#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/algorithms/sar/sar_metadata.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

using namespace sicnu::operators;

namespace
{

int &appArgc()
{
    static int argc = 1;
    return argc;
}
char appArgv0[] = "test_sar_wave7_domain_assumed";
char *appArgv[] = { appArgv0, nullptr };

struct AppInit
{
    AppInit()
    {
        if ( !QCoreApplication::instance() )
            new QCoreApplication( appArgc(), appArgv );
    }
};

/// Writes a single-band Float32 GeoTIFF (EPSG:32648, 10 m pixels) with
/// arbitrary dataset-level metadata items (same shape as the radiometric-state
/// suite's writeRasterEx).
bool writeRasterEx( const QString &path, const std::vector<float> &values, int width, int height,
                    const std::vector<std::pair<std::string, std::string>> &meta )
{
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDatasetH ds =
        GDALCreate( driver, path.toUtf8().constData(), width, height, 1, GDT_Float32, nullptr );
    if ( !ds )
        return false;
    const double gt[6] = { 500000, 10, 0, 4500000, 0, -10 };
    GDALSetGeoTransform( ds, const_cast<double *>( gt ) );
    OGRSpatialReference srs;
    if ( srs.importFromEPSG( 32648 ) == OGRERR_NONE )
    {
        char *wkt = nullptr;
        srs.exportToWkt( &wkt );
        GDALSetProjection( ds, wkt );
        CPLFree( wkt );
    }
    for ( const auto &item : meta )
        GDALSetMetadataItem( ds, item.first.c_str(), item.second.c_str(), nullptr );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    const bool ok = GDALRasterIO( band, GF_Write, 0, 0, width, height,
                                  const_cast<float *>( values.data() ), width, height,
                                  GDT_Float32, 0, 0 ) == CE_None;
    GDALClose( ds );
    return ok;
}

std::string metaItem( const QString &path, const char *key )
{
    GdalDatasetWrapper ds;
    if ( !ds.open( path ) )
        return {};
    return sicnu::sar::datasetMeta( ds, key ).toStdString();
}

Json::Value runOp( const std::string &id, const Json::Value &params )
{
    auto op = RSOperatorRegistry::instance().create( id );
    if ( !op )
        throw RSOperatorError( ErrorCode::InvalidParameter, "operator not registered: " + id );
    RSOperatorContext ctx;
    return op->run( params, ctx );
}

} // namespace

TEST_CASE( "terrain operators persist the linear-power assumption for a declared-sigma0 input (#2865)",
           "[wave7][sar][radiometry][terrain]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString dem = tmp.filePath( "wave7_dem.tif" );
    REQUIRE( writeRasterEx( dem, std::vector<float>( 16, 100.0f ), 4, 4, {} ) );

    for ( const char *id : { "rs:sar_terrain_flatten", "rs:sar_terrain_correction" } )
    {
        const QString tag = QString::fromLatin1( id ).mid( 8 );
        const QString in = tmp.filePath( tag + "_declared_in.tif" );
        const QString out = tmp.filePath( tag + "_declared_out.tif" );
        // Calibration declared, numeric DOMAIN not: the linear-power assumption
        // must still be persisted honestly (#1165).
        REQUIRE( writeRasterEx( in, std::vector<float>( 16, 0.4f ), 4, 4,
                                { { sicnu::sar::kCalibrationKey, "sigma0" } } ) );
        Json::Value params;
        params["input"] = in.toStdString();
        params["output"] = out.toStdString();
        params["dem"] = dem.toStdString();
        params["incidenceDeg"] = 35.0;
        runOp( id, params );
        REQUIRE( metaItem( out, sicnu::sar::kRadiometricStateKey ) == "gamma0" );
        // The calibration is declared, so no legacy-undeclared state flag.
        REQUIRE( metaItem( out, "SICNU_SAR_STATE_ASSUMED" ).empty() );
        // #2865 / #1165: the DOMAIN assumption travels even for declared-sigma0.
        CHECK( metaItem( out, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" );
    }
}

TEST_CASE( "terrain operators keep the legacy-undeclared provenance pair (#1165 guard)",
           "[wave7][sar][radiometry][terrain]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString dem = tmp.filePath( "wave7_dem_undeclared.tif" );
    REQUIRE( writeRasterEx( dem, std::vector<float>( 16, 100.0f ), 4, 4, {} ) );

    for ( const char *id : { "rs:sar_terrain_flatten", "rs:sar_terrain_correction" } )
    {
        const QString tag = QString::fromLatin1( id ).mid( 8 );
        const QString in = tmp.filePath( tag + "_undeclared_in.tif" );
        const QString out = tmp.filePath( tag + "_undeclared_out.tif" );
        REQUIRE( writeRasterEx( in, std::vector<float>( 16, 0.4f ), 4, 4, {} ) );
        Json::Value params;
        params["input"] = in.toStdString();
        params["output"] = out.toStdString();
        params["dem"] = dem.toStdString();
        params["incidenceDeg"] = 35.0;
        runOp( id, params );
        REQUIRE( metaItem( out, sicnu::sar::kRadiometricStateKey ) == "gamma0" );
        REQUIRE( metaItem( out, "SICNU_SAR_STATE_ASSUMED" ) == "sigma0_legacy_undeclared" );
        CHECK( metaItem( out, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" );
    }
}

TEST_CASE( "a declared linear_power domain does not grow an ASSUMED flag",
           "[wave7][sar][radiometry][terrain]" )
{
    const AppInit app;
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString dem = tmp.filePath( "wave7_dem_declared_domain.tif" );
    REQUIRE( writeRasterEx( dem, std::vector<float>( 16, 100.0f ), 4, 4, {} ) );

    for ( const char *id : { "rs:sar_terrain_flatten", "rs:sar_terrain_correction" } )
    {
        const QString tag = QString::fromLatin1( id ).mid( 8 );
        const QString in = tmp.filePath( tag + "_declared_domain_in.tif" );
        const QString out = tmp.filePath( tag + "_declared_domain_out.tif" );
        // Both blocks declared: nothing is assumed, so nothing must be flagged.
        REQUIRE( writeRasterEx( in, std::vector<float>( 16, 0.4f ), 4, 4,
                                { { sicnu::sar::kCalibrationKey, "sigma0" },
                                  { sicnu::sar::kDomainKey, "linear_power" } } ) );
        Json::Value params;
        params["input"] = in.toStdString();
        params["output"] = out.toStdString();
        params["dem"] = dem.toStdString();
        params["incidenceDeg"] = 35.0;
        runOp( id, params );
        REQUIRE( metaItem( out, sicnu::sar::kRadiometricStateKey ) == "gamma0" );
        CHECK( metaItem( out, "SICNU_SAR_STATE_ASSUMED" ).empty() );
        CHECK( metaItem( out, "SICNU_SAR_DOMAIN_ASSUMED" ).empty() );
    }
}
