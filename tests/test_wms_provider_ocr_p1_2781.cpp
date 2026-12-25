// tests/test_wms_provider_ocr_p1_2781.cpp
//
// OCR P1 #2781 — a WMTS TileMatrixSet with zero tile matrices must be
// rejected at CONSTRUCTION. Master accepted it (the null checks in
// setImageCrs cannot see "non-null but empty"), leaving sample() to hit
// mNativeResolutions.at(0) and identify() to walk an empty matrix map with an
// uninitialized iterator — both UB. The fixture's TileMatrixSet carries an
// unparseable SupportedCRS so the parse-side bounding-box detection (guarded
// by open PR #2863's #2755) is skipped and the empty set reaches the provider
// constructor intact.

#include <catch2/catch_test_macros.hpp>

#include <QDomDocument>

#include <qgsapplication.h>
#include <qgscoordinatetransformcontext.h>

#include <qgswmscapabilities.h>
#include <qgswmsprovider.h>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_wms_provider_ocr_p1_2781";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

const QByteArray kEmptyTmsCaps = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<Capabilities xmlns=\"http://www.opengis.net/wmts/1.0\""
  "              xmlns:ows=\"http://www.opengis.net/ows/1.1\">"
  "  <Contents>"
  "    <Layer>"
  "      <ows:Identifier>demo</ows:Identifier>"
  "      <Title>demo</Title>"
  "      <Format>image/png</Format>"
  "      <TileMatrixSetLink><TileMatrixSet>emptyset</TileMatrixSet></TileMatrixSetLink>"
  "    </Layer>"
  "    <TileMatrixSet>"
  "      <ows:Identifier>emptyset</ows:Identifier>"
  "      <ows:SupportedCRS>not-a-valid-crs</ows:SupportedCRS>"
  "    </TileMatrixSet>"
  "  </Contents>"
  "</Capabilities>" );

} // namespace

TEST_CASE( "a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781)",
           "[ocr_p1_2781]" )
{
  ensureQgisApplication();

  QDomDocument capsDoc;
  REQUIRE( capsDoc.setContent( kEmptyTmsCaps ) );
  QgsWmsCapabilities caps{ QgsCoordinateTransformContext() };
  QgsWmsParserSettings parserSettings;
  REQUIRE( caps.parseResponse( kEmptyTmsCaps, parserSettings ) );

  const QString uri = QStringLiteral(
    "url=http://127.0.0.1:1/wmts&type=wmts&layers=demo&styles=&tileMatrixSet=emptyset"
    "&format=image/png&crs=EPSG:4326" );

  // The constructor must refuse the empty matrix set (typed error on the
  // provider) instead of silently producing a provider whose later
  // identify()/sample() operations walk empty containers.
  QgsWmsProvider provider( uri, QgsDataProvider::ProviderOptions(), &caps );
  INFO( "provider error summary: " + provider.error().summary().toStdString() );
  CHECK( !provider.isValid() );
  // The refusal must name the empty tile matrix set — not some unrelated
  // construction failure (that is what makes this a #2781 regression rather
  // than a generic validity check).
  CHECK( provider.error().summary().contains( QStringLiteral( "tile matrices" ) ) );
}
