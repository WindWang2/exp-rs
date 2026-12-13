// Vector Layer Properties tests — construct the real QgsVectorLayerProperties
// dialog and verify the vector-specific tabs exist (a memory-layer metadata
// echo cannot catch a properties-page regression: #2170 F-T-tests-102-01).
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>
#include <QDialog>
#include <QListWidget>
#include <QStringList>
#include <QTabWidget>

#include <qgsvectorlayer.h>
#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsmapcanvas.h>
#include <qgsmessagebar.h>

#include "gui/vector/qgsvectorlayerproperties.h"

#include <memory>

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{

void ensureQgisApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_vector_properties";
    static char *argv[] = { applicationName, nullptr };
    ( void ) sicnu::test::qtlifecycle::heapQgsApplication( argc, argv, true );
    QgsApplication::initQgis();
}

// mOptListWidget/mOptStackedWidget are protected in QgsOptionsDialogBase;
// the subclass re-exposes them (same seam as test_vector_layer_properties_lazy).
class TestableVectorLayerProperties : public QgsVectorLayerProperties
{
  public:
    TestableVectorLayerProperties( QgsMapCanvas *canvas, QgsMessageBar *messageBar, QgsVectorLayer *lyr )
        : QgsVectorLayerProperties( canvas, messageBar, lyr ) {}

    QListWidget *optionsList() const { return mOptListWidget; }
};

} // namespace

// Helper to create a test vector layer with some features
static QgsVectorLayer *createTestVectorLayer()
{
    QgsVectorLayer *layer = new QgsVectorLayer(
        "Point?crs=epsg:4326&field=name:string&field=value:double&field=count:int",
        "test_vector", "memory");
    return layer;
}

TEST_CASE("Vector layer properties dialog has vector-specific tabs", "[vector][properties]") {
    ensureQgisApplication();

    std::unique_ptr<QgsVectorLayer> layer( createTestVectorLayer() );
    REQUIRE(layer->isValid());

    QgsMapCanvas canvas;
    QgsMessageBar messageBar;
    TestableVectorLayerProperties dialog( &canvas, &messageBar, layer.get() );

    REQUIRE( dialog.optionsList() != nullptr );
    QStringList tabs;
    for ( int i = 0; i < dialog.optionsList()->count(); ++i )
        tabs << dialog.optionsList()->item( i )->text();

    // Vector-only surfaces from qgsvectorlayerpropertiesbase.ui — a raster
    // properties dialog has none of these, so a wiring regression that drops
    // or renames the vector pages is red here.
    for ( const char *expected : { "Symbology", "Labels", "Diagrams", "Fields",
                                   "Attributes Form", "Joins", "Actions" } )
    {
        INFO( "missing tab: " << expected );
        CHECK( tabs.contains( QString::fromLatin1( expected ) ) );
    }
    // The constructor adds the statistics page programmatically (#324).
    CHECK( tabs.contains( QStringLiteral( "Statistics" ) ) );
    CHECK( dialog.statisticsPage() != nullptr );
}

TEST_CASE("Vector statistics computation", "[vector][statistics]") {
    ensureQgisApplication();
    std::unique_ptr<QgsVectorLayer> layer( createTestVectorLayer() );
    REQUIRE(layer->isValid());

    SECTION("Empty layer has zero feature count") {
        CHECK(layer->featureCount() == 0);
    }

    SECTION("Layer exposes its data provider") {
        CHECK(layer->dataProvider() != nullptr);
    }

    SECTION("Layer has geometry type") {
        CHECK(layer->geometryType() == Qgis::GeometryType::Point);
    }

    SECTION("Numeric field statistics are computed from features") {
        QgsFeature first( layer->fields() );
        first.setAttribute( QStringLiteral( "name" ), QStringLiteral( "a" ) );
        first.setAttribute( QStringLiteral( "value" ), 2.5 );
        first.setAttribute( QStringLiteral( "count" ), 4 );
        QgsFeature second( layer->fields() );
        second.setAttribute( QStringLiteral( "name" ), QStringLiteral( "b" ) );
        second.setAttribute( QStringLiteral( "value" ), 7.5 );
        second.setAttribute( QStringLiteral( "count" ), 8 );
        QgsFeatureList features{ first, second };
        REQUIRE( layer->dataProvider()->addFeatures( features ) );
        REQUIRE( layer->featureCount() == 2 );
        CHECK( layer->minimumValue( 1 ).toDouble() == Catch::Approx( 2.5 ) );
        CHECK( layer->maximumValue( 1 ).toDouble() == Catch::Approx( 7.5 ) );
        CHECK( layer->minimumValue( 2 ).toInt() == 4 );
        CHECK( layer->maximumValue( 2 ).toInt() == 8 );
    }
}
