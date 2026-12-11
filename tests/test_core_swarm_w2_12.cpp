/***************************************************************************
  tests/test_core_swarm_w2_12.cpp — Cluster W2-12 regression cases.

  Pins the locally observable repairs from this cluster:
    * all-NoData raster blocks report no minimum/maximum instead of reading
      past the buffer (R1-core-P2-202);
    * all-negative per-band elevation ranges keep their upper bound
      (R1-core-P2-208);
    * settings entry minValue returns the minimum (R1-core-P2-215);
    * removeSubRegistry actually removes a registered child
      (R1-core-P2-214);
    * SLD export survives a null contrast enhancement / shader
      (R1-core-P2-211/213).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "raster/qgscontrastenhancement.h"
#include "raster/qgsrasterblock.h"
#include "raster/qgsrasterlayerelevationproperties.h"
#include "raster/qgsrastershader.h"
#include "raster/qgsrastershaderfunction.h"
#include "raster/qgssinglebandgrayrenderer.h"
#include "raster/qgssinglebandpseudocolorrenderer.h"
#include "qgsrange.h"
#include "qgssettingsentryimpl.h"
#include "qgssettingsregistry.h"
#include "qgssldexportcontext.h"

#include <QDomDocument>
#include <QDomElement>
#include <QMap>
#include <QString>

#include <cmath>
#include <memory>

TEST_CASE( "an all-NoData raster block has no minimum or maximum",
           "[core][w2_12][rasterblock]" )
{
    QgsRasterBlock block( Qgis::DataType::Byte, 2, 2 );
    block.setNoDataValue( 0 );
    for ( int row = 0; row < 2; ++row )
        for ( int column = 0; column < 2; ++column )
            block.setValue( row, column, 0.0 );

    double minimum = 1.0;
    int row = -1;
    int column = -1;
    CHECK_FALSE( block.minimum( minimum, row, column ) );
    CHECK( std::isnan( minimum ) );

    double maximum = 1.0;
    CHECK_FALSE( block.maximum( maximum, row, column ) );
    CHECK( std::isnan( maximum ) );
}

TEST_CASE( "an all-negative per-band Z range has the correct upper bound",
           "[core][w2_12][elevation]" )
{
    QgsRasterLayerElevationProperties properties( nullptr );
    properties.setMode( Qgis::RasterElevationMode::FixedRangePerBand );
    properties.setFixedRangePerBand( QMap<int, QgsDoubleRange>{ { 1, QgsDoubleRange( -50.0, -5.0 ) } } );

    const QgsDoubleRange range = properties.calculateZRange( nullptr );
    CHECK( range.lower() == -50.0 );
    CHECK( range.upper() == -5.0 );
}

TEST_CASE( "settings entries expose their configured minimum",
           "[core][w2_12][settings]" )
{
    QgsSettingsEntryInteger integerEntry( QStringLiteral( "w2_12_int" ), QStringLiteral( "w2_12" ), 0,
                                          QString(), Qgis::SettingsOptions(), -7, 7 );
    CHECK( integerEntry.minValue() == -7 );

    QgsSettingsEntryInteger64 integer64Entry( QStringLiteral( "w2_12_i64" ), QStringLiteral( "w2_12" ), 0,
                                              QString(), Qgis::SettingsOptions(), -9, 9 );
    CHECK( integer64Entry.minValue() == -9 );
}

TEST_CASE( "removeSubRegistry removes a registered child",
           "[core][w2_12][settings]" )
{
    QgsSettingsRegistry parent;
    QgsSettingsRegistry child;
    parent.addSubRegistry( &child );
    CHECK( parent.subRegistries().contains( &child ) );

    parent.removeSubRegistry( &child );
    CHECK_FALSE( parent.subRegistries().contains( &child ) );
}

TEST_CASE( "SLD export survives a null contrast enhancement and shader",
           "[core][w2_12][renderer]" )
{
    QgsSingleBandGrayRenderer grayRenderer( nullptr, 1 );
    grayRenderer.setContrastEnhancement( nullptr );

    QDomDocument doc;
    QDomElement element = doc.createElement( QStringLiteral( "root" ) );
    QgsSldExportContext context;
    // The point is that this must not dereference a null enhancement.
    ( void ) grayRenderer.toSld( doc, element, context );

    QgsSingleBandPseudoColorRenderer pseudoRenderer( nullptr, 1, nullptr );
    QDomDocument pseudoDoc;
    QDomElement pseudoElement = pseudoDoc.createElement( QStringLiteral( "root" ) );
    QgsSldExportContext pseudoContext;
    CHECK_FALSE( pseudoRenderer.toSld( pseudoDoc, pseudoElement, pseudoContext ) );
}
