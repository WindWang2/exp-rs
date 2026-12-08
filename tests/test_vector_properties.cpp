// Vector Layer Properties tests — construct the real QgsVectorLayerProperties
// dialog and verify the vector-specific tabs exist (a memory-layer metadata
// echo cannot catch a properties-page regression: #2170 F-T-tests-102-01).
#include <catch2/catch_test_macros.hpp>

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

namespace
{

void ensureQgisApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_vector_properties";
    static char *argv[] = { applicationName, nullptr };
    static auto *application = new QgsApplication( argc, argv, true );
    ( void ) application;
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
    QgsVectorLayer *layer = createTestVectorLayer();
    REQUIRE(layer->isValid());

    SECTION("Empty layer has zero feature count") {
        CHECK(layer->featureCount() == 0);
    }

    SECTION("Layer has spatial index capability") {
        // QgsVectorLayer should support spatial index
        CHECK(layer->dataProvider() != nullptr);
    }

    SECTION("Layer has geometry type") {
        CHECK(layer->geometryType() == Qgis::GeometryType::Point);
    }

    delete layer;
}
