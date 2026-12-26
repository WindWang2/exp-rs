/***************************************************************************
  tests/test_core_swarm_w2_01.cpp — Cluster W2-01 regression cases.

  Pins the observable repairs from the vendored-QGIS core sweep:
    * ArrowArray/ArrowArrayStream move assignment releases the buffer it
      overwrites (R1-core-P2-151/152);
    * QgsAuxiliaryStorage::deleteTable() reports a failed DROP instead of the
      following VACUUM's success (R1-core-P2-153);
    * QgsFileUtils::findFile() restores the process CWD on the success path
      (R1-core-P2-164);
    * QgsGmlSchema pops the Feature mode when a feature closes, so later
      elements cannot pollute the schema (R1-core-P2-168);
    * QgsGradientColorRamp::invert() tolerates a discrete ramp with no stops
      (R1-core-P2-158);
    * QgsColorUtils CMYK XML round-trips without swapping magenta/yellow
      (R1-core-P2-156);
    * QgsDiagramInterpolationSettings members are value-initialised and the
      interpolated renderer copy assignment tolerates a null legend
      (R1-core-P2-157/160);
    * QgsFields::iconForField() returns a null icon for invalid indices
      (R1-core-P2-162, already guarded upstream — pinned here);
    * QgsDataSourceUri::removePassword() refuses to index a short SDE URI.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgsarrowiterator.h"
#include "qgsauxiliarystorage.h"
#include "qgscolorrampimpl.h"
#include "qgscolorutils.h"
#include "qgsdatasourceuri.h"
#include "qgsdiagramrenderer.h"
#include "qgsfields.h"
#include "qgsfileutils.h"
#include "qgsgmlschema.h"
#include "qgshistogram.h"
#include "qgsreadwritecontext.h"

#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <utility>

namespace
{

int g_arrayReleases = 0;
int g_streamReleases = 0;

void countingArrayRelease( struct ArrowArray *array )
{
  ++g_arrayReleases;
  array->release = nullptr;
}

void countingStreamRelease( struct ArrowArrayStream *stream )
{
  ++g_streamReleases;
  stream->release = nullptr;
}

} // namespace

TEST_CASE( "ArrowArray move assignment releases the overwritten array",
           "[core][w2_01][arrow]" )
{
    g_arrayReleases = 0;
    QgsArrowArray destination;
    destination.array()->release = &countingArrayRelease;

    QgsArrowArray source;
    destination = std::move( source );

    CHECK( g_arrayReleases == 1 );
    CHECK( !destination.isValid() );
}

TEST_CASE( "ArrowArrayStream move assignment releases the overwritten stream",
           "[core][w2_01][arrow]" )
{
    g_streamReleases = 0;
    QgsArrowArrayStream destination;
    destination.arrayStream()->release = &countingStreamRelease;

    QgsArrowArrayStream source;
    destination = std::move( source );

    CHECK( g_streamReleases == 1 );
    CHECK( !destination.isValid() );
}

TEST_CASE( "deleteTable reports a failed DROP even when VACUUM succeeds",
           "[core][w2_01][auxiliary]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString dbPath = dir.filePath( QStringLiteral( "aux.sqlite" ) );

    QgsAuxiliaryStorage storage( dbPath, false );
    REQUIRE( storage.isValid() );

    // OGR-style datasource: "<db>|layername=<missing table>".
    QgsDataSourceUri uri( dbPath + QStringLiteral( "|layername=does_not_exist" ) );
    CHECK_FALSE( QgsAuxiliaryStorage::deleteTable( uri ) );
}

TEST_CASE( "findFile restores the process CWD when it finds a file",
           "[core][w2_01][fileutils]" )
{
    const QString originalCwd = QDir::currentPath();
    // TE-04-F13: restore CWD on exit even if findFile changed it and failed.
    struct CwdGuard { QString cwd; ~CwdGuard() { QDir::setCurrent( cwd ); } } cwdGuard{ originalCwd };

    QTemporaryDir root;
    REQUIRE( root.isValid() );
    QDir rootDir( root.path() );
    REQUIRE( rootDir.mkpath( QStringLiteral( "search" ) ) );
    {
        QFile file( rootDir.filePath( QStringLiteral( "search/target.txt" ) ) );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        file.write( "x" );
    }

    const QStringList found = QgsFileUtils::findFile(
                                QStringLiteral( "target.txt" ),
                                rootDir.filePath( QStringLiteral( "search" ) ),
                                4, 1, root.path() );
    CHECK( found.size() == 1 );
    CHECK( QDir::currentPath() == originalCwd );
}

TEST_CASE( "a GML feature closes its parse mode before the next sibling",
           "[core][w2_01][gml]" )
{
    const QByteArray gml =
      "<?xml version=\"1.0\"?>"
      "<FeatureCollection xmlns:gml=\"http://www.opengis.net/gml\" xmlns:f=\"urn:test\">"
      "  <gml:featureMember>"
      "    <f:roads><f:name>A</f:name></f:roads>"
      "  </gml:featureMember>"
      "  <gml:featureMember>"
      "    <f:roads><f:name>B</f:name></f:roads>"
      "  </gml:featureMember>"
      "  <f:extra>outside</f:extra>"
      "</FeatureCollection>";

    QgsGmlSchema schema;
    REQUIRE( schema.guessSchema( gml ) );

    const QList<QgsField> fields = schema.fields( QStringLiteral( "roads" ) );
    QStringList names;
    names.reserve( fields.size() );
    for ( const QgsField &field : fields )
        names << field.name();

    // A stale Feature mode used to re-open "roads" and "extra" as attributes,
    // appending both as bogus fields.
    CHECK( names == QStringList{ QStringLiteral( "name" ) } );
}

TEST_CASE( "inverting a discrete gradient ramp with no stops is safe",
           "[core][w2_01][colorramp]" )
{
    const QColor red( 255, 0, 0 );
    const QColor blue( 0, 0, 255 );
    QgsGradientColorRamp ramp( red, blue, true );

    ramp.invert();

    CHECK( ramp.color1() == blue );
    CHECK( ramp.color2() == red );
}

TEST_CASE( "CMYK XML round-trips swap no channels",
           "[core][w2_01][colorutils]" )
{
    const QColor original = QColor::fromCmykF( 0.10f, 0.20f, 0.70f, 0.15f );
    REQUIRE( original.spec() == QColor::Cmyk );

    QDomDocument doc;
    QDomElement root = doc.createElement( QStringLiteral( "root" ) );
    QgsColorUtils::writeXml( original, QStringLiteral( "c" ), doc, root, QgsReadWriteContext() );
    const QColor read = QgsColorUtils::readXml( root, QStringLiteral( "c" ), QgsReadWriteContext() );
    REQUIRE( read.spec() == QColor::Cmyk );

    float c1 = 0, m1 = 0, y1 = 0, k1 = 0;
    float c2 = 0, m2 = 0, y2 = 0, k2 = 0;
    original.getCmykF( &c1, &m1, &y1, &k1 );
    read.getCmykF( &c2, &m2, &y2, &k2 );

    CHECK( c2 == Catch::Approx( c1 ).margin( 1e-4 ) );
    CHECK( m2 == Catch::Approx( m1 ).margin( 1e-4 ) );
    CHECK( y2 == Catch::Approx( y1 ).margin( 1e-4 ) );
    CHECK( k2 == Catch::Approx( k1 ).margin( 1e-4 ) );
}

TEST_CASE( "interpolated diagram renderer assignment tolerates a null legend",
           "[core][w2_01][diagram]" )
{
    QgsDiagramInterpolationSettings settings;
    CHECK( settings.lowerValue == 0.0 );
    CHECK( settings.upperValue == 0.0 );
    CHECK_FALSE( settings.classificationAttributeIsExpression );

    QgsLinearlyInterpolatedDiagramRenderer first;
    first.setAttributeLegend( false );

    QgsLinearlyInterpolatedDiagramRenderer second;
    second = first; // used to dereference a null mDataDefinedSizeLegend

    CHECK_FALSE( second.attributeLegend() ); // base state used to be skipped
}

TEST_CASE( "iconForField returns a null icon for invalid indices",
           "[core][w2_01][fields]" )
{
    QgsFields fields;
    CHECK( fields.iconForField( -1 ).isNull() );
    CHECK( fields.iconForField( 0 ).isNull() );
}

TEST_CASE( "histogram handles a zero IQR and counts every maximum duplicate",
           "[core][w2_01][histogram]" )
{
    QgsHistogram constant;
    constant.setValues( QList<double>{ 5.0, 5.0, 5.0, 5.0 } );
    CHECK( constant.optimalBinWidth() == 0.0 );
    CHECK( constant.optimalNumberBins() == 1 ); // no inf-to-int conversion
    CHECK( constant.counts( 1 ) == QList<int>{ 4 } );

    QgsHistogram duplicates;
    duplicates.setValues( QList<double>{ 0.0, 1.0, 2.0, 2.0, 2.0, 2.0 } );
    const QList<int> counts = duplicates.counts( 2 );
    REQUIRE( counts.size() == 2 );
    CHECK( counts.at( 0 ) == 1 );
    // The old tail fix-up added only one of the four values equal to mMax.
    CHECK( counts.at( 1 ) == 5 );

    CHECK( duplicates.counts( 0 ).isEmpty() );
    CHECK( duplicates.binEdges( 0 ).isEmpty() );
}

TEST_CASE( "removePassword rejects a short SDE URI instead of indexing past it",
           "[core][w2_01][datasourceuri]" )
{
    CHECK( QgsDataSourceUri::removePassword( QStringLiteral( "SDE:a,b" ) )
           == QStringLiteral( "SDE:a,b" ) );
    CHECK( QgsDataSourceUri::removePassword( QStringLiteral( "SDE:a,b,c,d,e" ) )
           == QStringLiteral( "SDE:a,b,c,d" ) );
}
