/***************************************************************************
  tests/test_mixed_swarm_w1_39.cpp — Cluster W1-39 regression cases.

  Covers verify-adapter and workflow honesty:
    * a NaN-NoData raster reports its NoData fraction (the probe no longer
      counts NaN as "non-finite" before the NoData authority);
    * a run id carrying path separators is refused before any file is read;
    * the DFS cycle detector sees a sibling cross-edge cycle;
    * a checkpoint must carry exactly one step plan per definition step.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "verify_adapters/gdal_grid_probe.h"
#include "verify_adapters/provenance_sidecar_view.h"
#include "workflow/workflow_dag_analyzer.h"
#include "workflow/workflow_definition.h"
#include "workflow/workflow_run.h"

#include <gdal.h>
#include <gdal_priv.h>

#include <QString>
#include <QVector>

#include <cmath>
#include <limits>
#include <memory>
#include <string>

using sicnu::workflow::EdgeFact;
using sicnu::workflow::NodeFact;
using sicnu::workflow::PortFact;
using sicnu::workflow::WorkflowDagAnalyzer;
using sicnu::workflow::WorkflowDefinition;
using sicnu::workflow::WorkflowDocument;

namespace
{

PortFact outPort()
{
    return PortFact{ QStringLiteral( "output" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ),
                     QStringLiteral( "None" ), 0, 0, 0, false };
}

PortFact inPort( const QString &name )
{
    return PortFact{ name, QStringLiteral( "Raster" ), QStringLiteral( "*" ),
                     QStringLiteral( "None" ), 0, 0, 0, true };
}

WorkflowDocument graph( const QStringList &ids,
                        const QList<QPair<QString, QString>> &edges )
{
    WorkflowDocument def;
    for ( const QString &id : ids )
    {
        NodeFact node;
        node.nodeId = id;
        node.operatorId = QStringLiteral( "rs:noop" );
        node.outputPorts = { outPort() };
        node.inputPorts = { inPort( QStringLiteral( "input" ) ) };
        def.nodes.append( node );
    }
    int index = 0;
    for ( const auto &[from, to] : edges )
    {
        def.edges.append( EdgeFact{ QStringLiteral( "e%1" ).arg( index++ ), from,
                                    QStringLiteral( "output" ), to,
                                    QStringLiteral( "input" ) } );
    }
    return def;
}

QString writeNaNNoDataRaster()
{
    GDALAllRegister();
    const QString path = QStringLiteral( "/tmp/w139_nan_nodata.tif" );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds =
      GDALCreate( driver, path.toUtf8().constData(), 8, 8, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, 8.0, 0.0, -1.0 };
    REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
    REQUIRE( GDALSetProjection(
               ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,"
                   "298.257223563]],PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" )
             == CE_None );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    REQUIRE( band != nullptr );
    REQUIRE( GDALSetRasterNoDataValue( band, std::numeric_limits<double>::quiet_NaN() )
             == CE_None );
    std::vector<float> values( 64 );
    for ( int i = 0; i < 64; ++i )
        values[static_cast<std::size_t>( i )] =
          ( i % 2 == 0 ) ? std::numeric_limits<float>::quiet_NaN() : 1.0f;
    REQUIRE( GDALRasterIO( band, GF_Write, 0, 0, 8, 8, values.data(), 8, 8, GDT_Float32, 0, 0 )
             == CE_None );
    GDALClose( ds );
    return path;
}

} // namespace

TEST_CASE( "a NaN-NoData raster reports its nodata fraction",
           "[mixed][w1_39][probe]" )
{
    const QString path = writeNaNNoDataRaster();
    sicnu::verify_adapters::GdalGridProbe probe( 8 );
    const auto info = probe.grid( path.toStdString() );
    REQUIRE( info.has_value() );
    // Half the pixels are the declared NaN sentinel.
    CHECK( info->nodataFraction == Catch::Approx( 0.5 ).margin( 0.01 ) );
    CHECK( info->finiteFraction == Catch::Approx( 0.5 ).margin( 0.01 ) );
}

TEST_CASE( "a run id with path separators is refused before reading",
           "[mixed][w1_39][provenance]" )
{
    const auto result =
      sicnu::verify_adapters::readRunProvenance( "../../etc/passwd", { "/tmp" } );
    CHECK( result.status == sicnu::verify_adapters::ProvenanceReadStatus::Missing );
    CHECK( result.detail.find( "invalid runId" ) != std::string::npos );

    const auto slash = sicnu::verify_adapters::readRunProvenance( "a/b", { "/tmp" } );
    CHECK( slash.status == sicnu::verify_adapters::ProvenanceReadStatus::Missing );
    CHECK( slash.detail.find( "invalid runId" ) != std::string::npos );
}

TEST_CASE( "a sibling cross-edge cycle is detected",
           "[mixed][w1_39][workflow]" )
{
    // a -> b, a -> c, b -> c, c -> b: the b<->c cycle is not on the initial
    // DFS spine; pushing all children at once used to miss it.
    const WorkflowDocument def = graph(
      { QStringLiteral( "a" ), QStringLiteral( "b" ), QStringLiteral( "c" ) },
      { { QStringLiteral( "a" ), QStringLiteral( "b" ) },
        { QStringLiteral( "a" ), QStringLiteral( "c" ) },
        { QStringLiteral( "b" ), QStringLiteral( "c" ) },
        { QStringLiteral( "c" ), QStringLiteral( "b" ) } } );
    QVector<QString> cyclePath;
    CHECK_FALSE( WorkflowDagAnalyzer::detectCycleDFS( def, cyclePath ) );
    REQUIRE( cyclePath.size() >= 3 );
    CHECK( cyclePath.first() == cyclePath.last() );
    CHECK( cyclePath.contains( QStringLiteral( "b" ) ) );
    CHECK( cyclePath.contains( QStringLiteral( "c" ) ) );
}

TEST_CASE( "a checkpoint missing a step plan is rejected",
           "[mixed][w1_39][workflow]" )
{
    WorkflowDefinition definition;
    definition.id = "w139-def";
    definition.title = "W1-39";
    definition.steps.resize( 2 );
    definition.steps[0].id = "step-a";
    definition.steps[1].id = "step-b";

    Json::Value checkpoint( Json::objectValue );
    checkpoint["version"] = 2;
    checkpoint["runId"] = "w139-run";
    checkpoint["workflowId"] = "w139-def";
    checkpoint["state"] = "Running";
    checkpoint["definition"] = sicnu::workflow::workflowDefinitionToJson( definition );

    Json::Value plan( Json::objectValue );
    plan["stepId"] = "step-a";
    plan["operatorId"] = "rs:noop";
    plan["kind"] = "operator";
    plan["status"] = "Pending";
    checkpoint["stepPlans"].append( plan );

    std::string error;
    auto run = sicnu::workflow::WorkflowRun::fromJson( checkpoint, error );
    INFO( "error: " << error );
    CHECK( run == nullptr );
    CHECK( error.find( "no step plan for definition step 'step-b'" ) != std::string::npos );

    // An extra plan (not in the definition) is equally invalid.
    Json::Value extra = checkpoint;
    Json::Value second( Json::objectValue );
    second["stepId"] = "step-b";
    second["operatorId"] = "rs:noop";
    second["kind"] = "operator";
    second["status"] = "Pending";
    extra["stepPlans"].append( second );
    Json::Value orphan( Json::objectValue );
    orphan["stepId"] = "not-in-definition";
    orphan["operatorId"] = "rs:noop";
    orphan["kind"] = "operator";
    orphan["status"] = "Pending";
    extra["stepPlans"].append( orphan );
    error.clear();
    run = sicnu::workflow::WorkflowRun::fromJson( extra, error );
    INFO( "error: " << error );
    CHECK( run == nullptr );
    CHECK( error.find( "not a step of the checkpoint definition" ) != std::string::npos );
}
