// test_remote_map_uri.cpp - final RemoteMap -> QGIS provider URI contract
//
// QGIS 4.0.2 registers WMS, WMTS, XYZ and TMS raster layers through the single
// "wms" provider. These pure tests pin both sides of that mapping: the real
// provider key and the exact layer URI passed to QgsRasterLayer. No network or
// QGIS initialization is required.
#include <catch2/catch_test_macros.hpp>

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QUrlQuery>

#include "app/display/auth_resolver.h"
#include "app/display/remote_map_uri.h"

using sicnu::display::buildRemoteMapUri;
using sicnu::display::qgisRemoteMapProviderKey;
using sicnu::display::QgisAuthResolver;

TEST_CASE( "RemoteMap service keys map to the registered QGIS raster provider",
           "[remote_map][uri]" )
{
  CHECK( qgisRemoteMapProviderKey( QStringLiteral( "wms" ) ) ==
         QStringLiteral( "wms" ) );
  CHECK( qgisRemoteMapProviderKey( QStringLiteral( "xyz" ) ) ==
         QStringLiteral( "wms" ) );
  CHECK( qgisRemoteMapProviderKey( QStringLiteral( "tms" ) ) ==
         QStringLiteral( "wms" ) );
  CHECK( qgisRemoteMapProviderKey( QStringLiteral( "wmts" ) ) ==
         QStringLiteral( "wms" ) );
  CHECK( qgisRemoteMapProviderKey( QStringLiteral( "custom" ) ) ==
         QStringLiteral( "custom" ) );
}

TEST_CASE( "XYZ URI is the wms provider's type=xyz form with its z-range",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "zMin" ), QStringLiteral( "0" ) );
  options.insert( QStringLiteral( "zMax" ), QStringLiteral( "12" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "xyz" ),
    QStringLiteral( "https://tiles.example.com/{z}/{x}/{y}.png" ), options );
  CHECK( uri == QStringLiteral(
           "type=xyz&url=https%3A%2F%2Ftiles.example.com%2F%7Bz%7D%2F%7Bx%7D%2F%7By%7D.png&zmin=0&zmax=12" ) );
}

TEST_CASE( "TMS URI flips the row axis inside the wms provider's xyz URL",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "zMin" ), QStringLiteral( "1" ) );
  options.insert( QStringLiteral( "zMax" ), QStringLiteral( "14" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "tms" ),
    QStringLiteral( "https://tms.example.com/{z}/{x}/{y}.jpg" ), options );
  CHECK( uri == QStringLiteral(
           "type=xyz&url=https%3A%2F%2Ftms.example.com%2F%7Bz%7D%2F%7Bx%7D%2F%7B-y%7D.jpg&zmin=1&zmax=14" ) );
}

TEST_CASE( "An XYZ template without a z-range still uses type=xyz",
           "[remote_map][uri]" )
{
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "xyz" ),
    QStringLiteral( "https://tiles.example.com/{z}/{x}/{y}.png" ), {} );
  CHECK( uri == QStringLiteral(
           "type=xyz&url=https%3A%2F%2Ftiles.example.com%2F%7Bz%7D%2F%7Bx%7D%2F%7By%7D.png" ) );
}

TEST_CASE( "An XYZ source query remains inside the encoded url parameter",
           "[remote_map][uri]" )
{
  const QString source =
    QStringLiteral( "https://tiles.example.com/{z}/{x}/{y}.png?key=a&variant=b" );
  const QString uri = buildRemoteMapUri( QStringLiteral( "xyz" ), source, {} );
  const QUrlQuery query( uri );
  CHECK( query.queryItems().size() == 2 );
  CHECK( query.queryItemValue( QStringLiteral( "type" ), QUrl::FullyDecoded ) ==
         QStringLiteral( "xyz" ) );
  CHECK( query.queryItemValue( QStringLiteral( "url" ), QUrl::FullyDecoded ) ==
         source );
}

TEST_CASE( "WMS URI is a layers/crs/format/url query string",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "layers" ), QStringLiteral( "imagery,labels" ) );
  options.insert( QStringLiteral( "crs" ), QStringLiteral( "EPSG:4326" ) );
  options.insert( QStringLiteral( "format" ), QStringLiteral( "image/png" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "wms" ), QStringLiteral( "https://wms.example.com" ), options );
  CHECK( uri == QStringLiteral(
           "layers=imagery&layers=labels&styles=&styles=&crs=EPSG%3A4326&format=image%2Fpng&url=https%3A%2F%2Fwms.example.com" ) );
  const QUrlQuery query( uri );
  CHECK( query.allQueryItemValues( QStringLiteral( "layers" ), QUrl::FullyDecoded ) ==
         QStringList{ QStringLiteral( "imagery" ), QStringLiteral( "labels" ) } );
  CHECK( query.allQueryItemValues( QStringLiteral( "styles" ), QUrl::FullyDecoded ) ==
         QStringList{ QString(), QString() } );
}

TEST_CASE( "WMS explicit styles remain aligned with repeated layers",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "layers" ), QStringLiteral( "imagery,labels" ) );
  options.insert( QStringLiteral( "styles" ), QStringLiteral( "default,roads" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "wms" ), QStringLiteral( "https://wms.example.com" ), options );
  const QUrlQuery query( uri );
  CHECK( query.allQueryItemValues( QStringLiteral( "layers" ), QUrl::FullyDecoded ) ==
         QStringList{ QStringLiteral( "imagery" ), QStringLiteral( "labels" ) } );
  CHECK( query.allQueryItemValues( QStringLiteral( "styles" ), QUrl::FullyDecoded ) ==
         QStringList{ QStringLiteral( "default" ), QStringLiteral( "roads" ) } );
}

TEST_CASE( "WMTS URI selects tiled mode and a recognizable capabilities URL",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "layer" ), QStringLiteral( "Imagery" ) );
  options.insert( QStringLiteral( "tileMatrixSet" ), QStringLiteral( "EPSG:3857" ) );
  options.insert( QStringLiteral( "format" ), QStringLiteral( "image/png" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "wmts" ), QStringLiteral( "https://wmts.example.com" ), options );
  CHECK( uri == QStringLiteral(
           "type=wmts&layers=Imagery&styles=&format=image%2Fpng&tileMatrixSet=EPSG%3A3857&url=https%3A%2F%2Fwmts.example.com%3FSERVICE%3DWMTS%26REQUEST%3DGetCapabilities" ) );
  const QUrlQuery query( uri );
  CHECK( query.allQueryItemValues( QStringLiteral( "styles" ), QUrl::FullyDecoded ) ==
         QStringList{ QString() } );
}

TEST_CASE( "WMTS capabilities parameters are joined without duplicating separators",
           "[remote_map][uri]" )
{
  const QList<QPair<QString, QString>> cases = {
    { QStringLiteral( "https://wmts.example.com/wmts?token=a" ),
      QStringLiteral( "https://wmts.example.com/wmts?token=a&SERVICE=WMTS&REQUEST=GetCapabilities" ) },
    { QStringLiteral( "https://wmts.example.com/wmts?" ),
      QStringLiteral( "https://wmts.example.com/wmts?SERVICE=WMTS&REQUEST=GetCapabilities" ) },
    { QStringLiteral( "https://wmts.example.com/wmts?token=a&" ),
      QStringLiteral( "https://wmts.example.com/wmts?token=a&SERVICE=WMTS&REQUEST=GetCapabilities" ) },
  };
  for (const auto &[source, expected] : cases)
  {
    CAPTURE( source );
    const QString uri = buildRemoteMapUri( QStringLiteral( "wmts" ), source, {} );
    const QUrlQuery query( uri );
    CHECK( query.queryItemValue( QStringLiteral( "url" ), QUrl::FullyDecoded ) ==
           expected );
  }
}

TEST_CASE( "WMTS URLs already recognized by QGIS pass through unchanged",
           "[remote_map][uri]" )
{
  const QList<QString> sources = {
    QStringLiteral( "https://wmts.example.com/wmts?SERVICE=WMTS&REQUEST=GetCapabilities" ),
    QStringLiteral( "https://wmts.example.com/wmts?service=wmts&request=GetCapabilities" ),
    QStringLiteral( "https://wmts.example.com/WMTSCapabilities.xml" ),
  };
  for (const QString &source : sources)
  {
    CAPTURE( source );
    const QString uri = buildRemoteMapUri( QStringLiteral( "wmts" ), source, {} );
    const QUrlQuery query( uri );
    CHECK( query.queryItemValue( QStringLiteral( "url" ), QUrl::FullyDecoded ) ==
           source );
  }
}

TEST_CASE( "A WMS descriptor with no layers emits no layers= parameter",
           "[remote_map][uri]" )
{
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "crs" ), QStringLiteral( "EPSG:3857" ) );
  const QString uri = buildRemoteMapUri(
    QStringLiteral( "wms" ), QStringLiteral( "https://wms.example.com" ), options );
  CHECK( uri == QStringLiteral(
           "crs=EPSG%3A3857&url=https%3A%2F%2Fwms.example.com" ) );
}

TEST_CASE( "Auth cfg joins a key=value provider URI with '&' and a bare URL with '?'",
           "[remote_map][uri][auth]" )
{
  // No QgsApplication: authManager() would construct a manager and configIds()
  // initializes QCA. applyAuthConfig accepts any non-empty id in that case.
  QgisAuthResolver resolver;
  const QString configId = QStringLiteral( "cfg-123" );

  QMap<QString, QString> options;
  options.insert( QStringLiteral( "zMin" ), QStringLiteral( "1" ) );
  options.insert( QStringLiteral( "zMax" ), QStringLiteral( "10" ) );
  const QString providerUri = buildRemoteMapUri(
    QStringLiteral( "xyz" ), QStringLiteral( "https://example.com/t" ), options );
  CHECK( providerUri == QStringLiteral(
           "type=xyz&url=https%3A%2F%2Fexample.com%2Ft&zmin=1&zmax=10" ) );

  const auto configured = resolver.applyAuthConfig(
    configId, QStringLiteral( "wms" ), providerUri );
  REQUIRE( configured );
  CHECK( configured.value() ==
         QStringLiteral( "type=xyz&url=https%3A%2F%2Fexample.com%2Ft&zmin=1&zmax=10&authcfg=cfg-123" ) );
  CHECK_FALSE( configured.value().contains( QStringLiteral( "?authcfg" ) ) );
  CHECK_FALSE( configured.value().contains( QStringLiteral( "zmax=10?" ) ) );

  const auto bare = resolver.applyAuthConfig(
    configId, QStringLiteral( "wms" ), QStringLiteral( "https://example.com/wms" ) );
  REQUIRE( bare );
  CHECK( bare.value() == QStringLiteral( "https://example.com/wms?authcfg=cfg-123" ) );

  const auto openService =
    resolver.applyAuthConfig( QString(), QStringLiteral( "wms" ), providerUri );
  REQUIRE( openService );
  CHECK( openService.value() == providerUri );
}
