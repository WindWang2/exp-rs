/***************************************************************************
  tests/test_core_swarm_w2_02.cpp — Cluster W2-02 regression cases.

  Pins the observable repairs from the second vendored-QGIS core cluster:
    * GML positions with a zero/invalid srsDimension fall back to 2D instead
      of dividing by zero (R1-core-P2-176);
    * PropertyIsLike refuses a non-literal right operand instead of
      reinterpret_casting it (R1-core-P2-177);
    * parseStyleString ignores malformed parameters (R1-core-P2-179);
    * QgsRenderedLayerStatistics::setMinimum bounds against mMin, not mMax
      (R1-core-P2-184);
    * QgsSnappingConfig::operator!= compares intersection/self snapping
      (R1-core-P2-187);
    * an empty string-summary finalize does not dereference end()
      (R1-core-P2-189);
    * MilNATO -> Turn uses 6400 mils per turn (R1-core-P2-192);
    * exportAnimation rejects a template with no '#' before touching the
      filesystem (R1-core-P2-191);
    * QgsProperty::setTransformer replaces (and releases) the old one
      (R1-core-P2-181);
    * QgsMapLayerProxyModel matches vector layers for the HasGeometry filter
      (R1-core-P2-173).
 ***************************************************************************/

#include <QTemporaryDir>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsexpression.h"
#include "qgsgeometry.h"
#include "qgsmapsettings.h"
#include "qgsmaplayerproxymodel.h"
#include "qgsogcutils.h"
#include "qgsogrutils.h"
#include "qgsproperty.h"
#include "qgspropertytransformer.h"
#include "qgsproject.h"
#include "qgsrenderedlayerstatistics.h"
#include "qgssnappingconfig.h"
#include "qgsstringstatisticalsummary.h"
#include "qgstemporalutils.h"
#include "qgsunittypes.h"
#include "qgsvectorlayer.h"

#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QString>
#include <QVariantList>

#include <memory>

namespace
{

void ensureQgisApplication()
{
    static QgsApplication *application = [] {
        static int argc = 1;
        static char arg0[] = "test_core_swarm_w2_02";
        static char *argv[] = { arg0, nullptr };
        auto *app = new QgsApplication( argc, argv, false );
        QgsApplication::initQgis();
        return app;
    }();
    (void) application;
}

} // namespace

TEST_CASE( "GML positions ignore a zero or invalid srsDimension",
           "[core][w2_02][ogc]" )
{
    const QgsGeometry line = QgsOgcUtils::geometryFromGML(
                               QStringLiteral( "<gml:LineString xmlns:gml=\"http://www.opengis.net/gml\">"
                                               "<gml:posList srsDimension=\"0\">1 2 3 4</gml:posList>"
                                               "</gml:LineString>" ) );

    const QgsPolylineXY points = line.asPolyline();
    REQUIRE( points.size() == 2 );
    CHECK( points.at( 0 ) == QgsPointXY( 1.0, 2.0 ) );
    CHECK( points.at( 1 ) == QgsPointXY( 3.0, 4.0 ) );

    const QgsGeometry badDimension = QgsOgcUtils::geometryFromGML(
                                       QStringLiteral( "<gml:LineString xmlns:gml=\"http://www.opengis.net/gml\">"
                                                       "<gml:posList dimension=\"nope\">5 6</gml:posList>"
                                                       "</gml:LineString>" ) );
    const QgsPolylineXY badPoints = badDimension.asPolyline();
    REQUIRE( badPoints.size() == 1 );
    CHECK( badPoints.at( 0 ) == QgsPointXY( 5.0, 6.0 ) );
}

TEST_CASE( "PropertyIsLike refuses a non-literal right operand",
           "[core][w2_02][ogc]" )
{
    QDomDocument doc;
    QDomElement filter = doc.createElement( QStringLiteral( "Filter" ) );
    QDomElement like = doc.createElement( QStringLiteral( "PropertyIsLike" ) );
    like.setAttribute( QStringLiteral( "wildCard" ), QStringLiteral( "*" ) );

    QDomElement left = doc.createElement( QStringLiteral( "PropertyName" ) );
    left.appendChild( doc.createTextNode( QStringLiteral( "name" ) ) );
    QDomElement right = doc.createElement( QStringLiteral( "PropertyName" ) );
    right.appendChild( doc.createTextNode( QStringLiteral( "other" ) ) );
    like.appendChild( left );
    like.appendChild( right );
    filter.appendChild( like );

    std::unique_ptr<QgsExpression> expression( QgsOgcUtils::expressionFromOgcFilter( filter ) );
    REQUIRE( expression );

    // The old body cast the column node to a literal (type confusion).
    // expressionFromOgcFilter stores the converter message in
    // mParserErrorString (hasParserError only counts tokenizer errors).
    CHECK( expression->parserErrorString().contains( QStringLiteral( "invalid right operand" ) ) );
    CHECK( expression->rootNode() == nullptr );
}

TEST_CASE( "parseStyleString drops malformed parameters",
           "[core][w2_02][ogr]" )
{
    const QVariantMap styles = QgsOgrUtils::parseStyleString( QStringLiteral( "symbol(a:1,garbage,b:2)" ) );
    REQUIRE( styles.contains( QStringLiteral( "symbol" ) ) );

    const QVariantMap params = styles.value( QStringLiteral( "symbol" ) ).toMap();
    CHECK( params.size() == 2 );
    CHECK( params.value( QStringLiteral( "a" ) ).toString() == QStringLiteral( "1" ) );
    CHECK( params.value( QStringLiteral( "b" ) ).toString() == QStringLiteral( "2" ) );
    CHECK_FALSE( params.contains( QString() ) );
}

TEST_CASE( "rendered layer statistics bound setMinimum against mMin",
           "[core][w2_02][statistics]" )
{
    QgsRenderedLayerStatistics longerMin( QStringLiteral( "layer" ),
                                          QList<double>{ 1.0, 2.0, 3.0 },
                                          QList<double>{ 10.0 } );
    // Old guard compared against mMax.size() == 1 and rejected this.
    CHECK( longerMin.setMinimum( 1, 4.0 ) );
    CHECK( longerMin.minimum( 1 ) == 4.0 );

    QgsRenderedLayerStatistics shorterMin( QStringLiteral( "layer" ),
                                           QList<double>{ 1.0 },
                                           QList<double>{ 10.0, 20.0, 30.0 } );
    // Old guard compared against mMax.size() == 3 and wrote past mMin.
    CHECK_FALSE( shorterMin.setMinimum( 1, 5.0 ) );
}

TEST_CASE( "snapping config inequality includes intersection and self snapping",
           "[core][w2_02][snapping]" )
{
    QgsSnappingConfig base;
    QgsSnappingConfig other;
    CHECK_FALSE( base != other );

    base.setIntersectionSnapping( true );
    CHECK( base != other );
    CHECK_FALSE( base == other );

    QgsSnappingConfig selfA;
    QgsSnappingConfig selfB;
    selfA.setSelfSnapping( true );
    CHECK( selfA != selfB );
}

TEST_CASE( "empty string statistics finalize without touching end()",
           "[core][w2_02][statistics]" )
{
    QgsStringStatisticalSummary summary;
    summary.setStatistics( Qgis::StringStatistic::Minority | Qgis::StringStatistic::Majority );
    summary.calculateFromVariants( QVariantList() );

    CHECK( summary.meanLength() == 0.0 );
    CHECK( summary.minority().isEmpty() );
    CHECK( summary.majority().isEmpty() );
}

TEST_CASE( "one turn is 6400 NATO mils",
           "[core][w2_02][units]" )
{
    CHECK( QgsUnitTypes::fromUnitToUnitFactor( Qgis::AngleUnit::MilNATO, Qgis::AngleUnit::Turn )
           == Catch::Approx( 1.0 / 6400.0 ) );
    CHECK( QgsUnitTypes::fromUnitToUnitFactor( Qgis::AngleUnit::Turn, Qgis::AngleUnit::MilNATO )
           == Catch::Approx( 6400.0 ) );
}

TEST_CASE( "exportAnimation rejects a template without placeholders",
           "[core][w2_02][temporal]" )
{
    QgsMapSettings mapSettings;
    QgsTemporalUtils::AnimationExportSettings settings;
    settings.fileNameTemplate = QStringLiteral( "frame.png" );
    QTemporaryDir uniqueParent; // TE-04-F15: fresh parent guarantees target never pre-exists
    REQUIRE( uniqueParent.isValid() );
    settings.outputDirectory = uniqueParent.filePath( QStringLiteral( "w2_02_never_created" ) );

    QString error;
    CHECK_FALSE( QgsTemporalUtils::exportAnimation( mapSettings, settings, error, nullptr ) );
    CHECK( error.contains( QStringLiteral( "#" ) ) );
    // Validation happens before the output directory is created.
    CHECK_FALSE( QDir( settings.outputDirectory ).exists() );
}

TEST_CASE( "setTransformer replaces and releases the previous transformer",
           "[core][w2_02][property]" )
{
    // TE-04-F14: track destruction to prove "replaces AND releases".
    struct TrackingTransformer : public QgsGenericNumericTransformer
    {
        bool *deletedFlag;
        TrackingTransformer( bool *flag )
            : QgsGenericNumericTransformer( 0.0, 1.0, 0.0, 10.0, 2.0 ), deletedFlag( flag ) {}
        ~TrackingTransformer() override { *deletedFlag = true; }
    };
    bool firstDeleted = false;
    bool secondDeleted = false;
    {
        QgsProperty property = QgsProperty::fromField( QStringLiteral( "field" ) );

        auto *first = new TrackingTransformer( &firstDeleted );
        property.setTransformer( first );
        CHECK( property.transformer() == first );

        auto *second = new TrackingTransformer( &secondDeleted );
        property.setTransformer( second );
        CHECK( property.transformer() == second );
        CHECK( firstDeleted );        // replaced transformer was released
        CHECK_FALSE( secondDeleted ); // live transformer is still owned
    }
    CHECK( secondDeleted ); // property destruction releases its transformer
}

TEST_CASE( "the HasGeometry filter matches spatial vector layers",
           "[core][w2_02][model]" )
{
    ensureQgisApplication();

    auto *layer = new QgsVectorLayer( QStringLiteral( "Point?crs=EPSG:4326&field=id:integer" ),
                                      QStringLiteral( "w2_02_points" ), QStringLiteral( "memory" ) );
    REQUIRE( layer->isValid() );
    QgsProject::instance()->addMapLayer( layer );

    QgsMapLayerProxyModel model;
    model.setFilters( Qgis::LayerFilter::HasGeometry );
    CHECK( model.rowCount() == 1 );

    QgsProject::instance()->removeMapLayer( layer->id() );
}
