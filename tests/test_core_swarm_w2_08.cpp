/***************************************************************************
  tests/test_core_swarm_w2_08.cpp — Cluster W2-08 regression cases.

  Pins the locally observable repairs from this cluster:
    * unknown 3D-averaging methods deserialise to null instead of crashing
      (R1-core-P2-83);
    * the vector traces tail length keeps its fractional value
      (R1-core-P2-90);
    * an all-negative per-group Z range keeps its real upper bound
      (R1-core-P2-89);
    * replacing a numeric format with the same id does not leak the old
      instance (R1-core-P2-98).
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "mesh/qgsmesh3daveraging.h"
#include "mesh/qgsmeshlayerelevationproperties.h"
#include "mesh/qgsmeshrenderersettings.h"
#include "numericformats/qgsbasicnumericformat.h"
#include "numericformats/qgsnumericformatregistry.h"
#include "qgsrange.h"
#include "qgsreadwritecontext.h"

#include <QDomDocument>
#include <QDomElement>
#include <QMap>
#include <QString>
#include <QStringList>

TEST_CASE( "an unknown mesh averaging method deserialises to null",
           "[core][w2_08][mesh]" )
{
    QDomDocument doc;
    QDomElement element = doc.createElement( QStringLiteral( "averaging" ) );
    element.setAttribute( QStringLiteral( "method" ), QStringLiteral( "999" ) );

    CHECK( QgsMesh3DAveragingMethod::createFromXml( element ) == nullptr );
}

TEST_CASE( "vector trace tail length keeps its fractional value",
           "[core][w2_08][mesh]" )
{
    QgsMeshRendererVectorTracesSettings settings;
    settings.setMaximumTailLength( 1.5 );

    QDomDocument doc;
    const QDomElement element = settings.writeXml( doc );

    QgsMeshRendererVectorTracesSettings restored;
    restored.readXml( element );

    CHECK( restored.maximumTailLength() == Catch::Approx( 1.5 ) );
}

TEST_CASE( "an all-negative per-group Z range has the correct upper bound",
           "[core][w2_08][mesh]" )
{
    QgsMeshLayerElevationProperties properties( nullptr );
    properties.setMode( Qgis::MeshElevationMode::FixedRangePerGroup );
    properties.setFixedRangePerGroup( QMap<int, QgsDoubleRange>{ { 0, QgsDoubleRange( -100.0, -10.0 ) } } );

    const QgsDoubleRange range = properties.calculateZRange( nullptr );
    CHECK( range.lower() == Catch::Approx( -100.0 ) );
    CHECK( range.upper() == Catch::Approx( -10.0 ) );
}

TEST_CASE( "replacing a numeric format with the same id keeps one live entry",
           "[core][w2_08][numeric]" )
{
    QgsNumericFormatRegistry registry;
    const QStringList before = registry.formats();

    registry.addFormat( new QgsBasicNumericFormat() );
    registry.addFormat( new QgsBasicNumericFormat() );

    // The registry ships defaults; the replacement must not add or duplicate
    // the id (the overwritten instance used to leak).
    CHECK( registry.formats() == before );
    CHECK( registry.formats().count( QStringLiteral( "basic" ) ) == 1 );
}
