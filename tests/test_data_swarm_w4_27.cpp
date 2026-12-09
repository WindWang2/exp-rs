// Regression coverage for issue-sweep cluster W4-27. Fixture-heavy failure
// injection cases are pinned by static production contracts; these cases cover
// deterministic public behaviour changed by the cluster.
#include <catch2/catch_test_macros.hpp>

#include "data/governance/governance_store.h"
#include "data/providers/virtual_raster_generation_lease.h"

#include <QFile>
#include <QTemporaryDir>

using namespace sicnu::data;
using namespace sicnu::workspace;

TEST_CASE( "GovernanceStore: export scans expose explicit caller bounds [F-S-data-04-03]",
           "[data][governance][w4-27]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    GovernanceStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    for ( int i = 0; i < 2; ++i )
    {
        ResultRecord record;
        record.id = ResultId::generate();
        record.header.name = QStringLiteral( "orphan-%1" ).arg( i );
        REQUIRE( store.upsertResult( record ).operator bool() );
    }
    CHECK( store.orphanResults( 1 ).size() == 1 );
    CHECK( store.orphanResults( -1 ).size() == 2 );
}

TEST_CASE( "GovernanceStore: free-text entity tags round-trip commas exactly [F-S-data-04-05]",
           "[data][governance][w4-27]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    GovernanceStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    ResultRecord record;
    record.id = ResultId::generate();
    record.header.name = QStringLiteral( "tagged" );
    record.header.tags = { QStringLiteral( "alpha,beta" ), QStringLiteral( "gamma" ) };
    REQUIRE( store.upsertResult( record ).operator bool() );
    const auto loaded = store.resultById( record.id.toString() );
    REQUIRE( loaded.has_value() );
    CHECK( loaded->header.tags == record.header.tags );
}

TEST_CASE( "VirtualRasterGenerationLease: symlink spellings share one retention bucket [F-S-data-06-08]",
           "[data][virtual-raster][w4-27]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString vrt = dir.filePath( QStringLiteral( "mosaic.vrt" ) );
    const QString base = QFileInfo( vrt ).fileName();
    const QString intermediate = dir.filePath( base + QStringLiteral( ".warp-deadbeef-input.tif" ) );
    {
        QFile f( intermediate );
        REQUIRE( f.open( QIODevice::WriteOnly ) );
        f.write( "x" );
    }
    {
        QFile f( vrt );
        REQUIRE( f.open( QIODevice::WriteOnly ) );
        f.write( QByteArray( "<VRTDataset><VRTRasterBand><SimpleSource><SourceFilename relativeToVRT=\"1\">" ) +
                 QFileInfo( intermediate ).fileName().toUtf8() +
                 QByteArray( "</SourceFilename></SimpleSource></VRTRasterBand></VRTDataset>" ) );
    }
    const QString link = dir.filePath( QStringLiteral( "linked.vrt" ) );
    if ( !QFile::link( vrt, link ) )
        SKIP( "symlink creation is unavailable on this host" );
    auto first = acquireVirtualRasterGenerationLease( vrt );
    auto second = acquireVirtualRasterGenerationLease( link );
    REQUIRE( first.isValid() );
    CHECK( second.isValid() );
    CHECK( virtualRasterGenerationLeaseCount( vrt ) == 2 );
    CHECK( virtualRasterGenerationLeaseCount( link ) == 2 );
}
