// tests/test_remote_map_parser_ocr_p1_2846.cpp
//
// OCR P1 #2846 — the RemoteMap registration probe parses untrusted
// capabilities bodies with QDomDocument. The parser carries the parse-side
// gates: an 8 MiB body ceiling, a DTD/entity refusal (XML-bomb shape), and a
// DOM nesting-depth ceiling. Pure XML fixtures; no network.

#include <catch2/catch_test_macros.hpp>

#include "app/display/remote_map_capabilities_parser.h"

using sicnu::display::parseWmsCapabilities;
using sicnu::display::parseWmtsCapabilities;

namespace
{

const QByteArray kSmallWms = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<WMS_Capabilities version=\"1.3.0\">"
  "  <Capability><Layer><Name>imagery</Name><CRS>EPSG:4326</CRS></Layer></Capability>"
  "</WMS_Capabilities>" );

const QByteArray kSmallWmts = QByteArrayLiteral(
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
  "<Capabilities>"
  "  <Layer><ows:Identifier>imagery</ows:Identifier><Format>image/png</Format></Layer>"
  "</Capabilities>" );

} // namespace

TEST_CASE( "small well-formed capabilities still parse (#2846)", "[ocr_p1_2846]" )
{
  const auto wms = parseWmsCapabilities( kSmallWms );
  REQUIRE( wms.valid );
  CHECK( wms.layerNames == QStringList { QStringLiteral( "imagery" ) } );

  const auto wmts = parseWmtsCapabilities( kSmallWmts );
  REQUIRE( wmts.valid );
  CHECK( wmts.layerNames == QStringList { QStringLiteral( "imagery" ) } );
}

TEST_CASE( "a body beyond the byte budget is refused before the DOM build (#2846)",
           "[ocr_p1_2846]" )
{
  // 8 MiB budget + 1 byte of junk: bigger than any real capabilities answer
  // and still cheap to allocate.
  const QByteArray oversized( 8ll * 1024 * 1024 + 1, 'A' );
  const auto wms = parseWmsCapabilities( oversized );
  CHECK( !wms.valid );

  const auto wmts = parseWmtsCapabilities( oversized );
  CHECK( !wmts.valid );
}

TEST_CASE( "a DOCTYPE / entity payload is refused before the DOM build (#2846)",
           "[ocr_p1_2846]" )
{
  // The billion-laughs shape: an internal DTD subset with expansion entities.
  // WMS/WMTS capabilities never legitimately carry a DOCTYPE.
  const QByteArray bomb = QByteArrayLiteral(
    "<?xml version=\"1.0\"?>"
    "<!DOCTYPE WMS_Capabilities ["
    "  <!ENTITY a \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\">"
    "  <!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;&a;&a;\">"
    "]>"
    "<WMS_Capabilities version=\"1.3.0\"><Capability/></WMS_Capabilities>" );
  const auto wms = parseWmsCapabilities( bomb );
  CHECK( !wms.valid );
  const auto wmts = parseWmtsCapabilities( bomb );
  CHECK( !wmts.valid );

  // Case-varied spelling must not slip past the scan.
  const QByteArray cased = QByteArrayLiteral(
    "<?xml version=\"1.0\"?><!DoCtYpE WMS_Capabilities>"
    "<WMS_Capabilities version=\"1.3.0\"><Capability/></WMS_Capabilities>" );
  CHECK( !parseWmsCapabilities( cased ).valid );

  // A bare <!entity declaration without a DOCTYPE wrapper — the entity
  // needle must match on its own length (a fixed 9-byte window read the
  // terminator of the 8-byte needle and could never match, Phase 6
  // adversarial review P2-5).
  const QByteArray bareEntity = QByteArrayLiteral(
    "<?xml version=\"1.0\"?><!ENTITY a \"aaaaaaaa\">"
    "<WMS_Capabilities version=\"1.3.0\"><Capability/></WMS_Capabilities>" );
  CHECK( !parseWmsCapabilities( bareEntity ).valid );
  CHECK( !parseWmtsCapabilities( bareEntity ).valid );
}

TEST_CASE( "a DOM nested beyond the depth ceiling is refused (#2846)",
           "[ocr_p1_2846]" )
{
  // 80 nested wrappers: legal XML, hostile nesting (ceiling 64).
  QByteArray deep;
  deep += "<?xml version=\"1.0\"?><WMS_Capabilities version=\"1.3.0\">";
  for ( int i = 0; i < 80; ++i )
    deep += "<l>";
  deep += "<Capability/><Name>deep</Name>";
  for ( int i = 0; i < 80; ++i )
    deep += "</l>";
  deep += "</WMS_Capabilities>";

  const auto wms = parseWmsCapabilities( deep );
  CHECK( !wms.valid );
}
