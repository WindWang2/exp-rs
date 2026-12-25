#include "remote_map_capabilities_parser.h"

#include <optional>
#include <utility>
#include <vector>

#include <QRegularExpression>
#include <QStringList>

#include <QtXml/QDomDocument>
#include <QtXml/QDomElement>

namespace sicnu::display
{

namespace
{

// OCR P1 #2846: the registration probe hands untrusted capabilities bodies
// straight to QDomDocument. The parse-side gates bound what a hostile origin
// can make the parser do: a body size ceiling, a DTD/entity refusal (WMS and
// WMTS capabilities never carry a DOCTYPE — entity expansion is the classic
// XML bomb), and a DOM nesting-depth ceiling. The receive-stage byte cap on
// the blockingGet transport lives in network_probe.cpp (open PR #2864); these
// gates hold on whatever body reaches the parser.
constexpr qint64 kMaxCapabilitiesBytes = 8ll * 1024 * 1024;
constexpr int kMaxXmlDepth = 64;

bool exceedsBodyBudget( const QByteArray &xml )
{
  return xml.size() > kMaxCapabilitiesBytes;
}

/// ASCII case-insensitive scan for DTD markers. Only the prolog region can
/// carry them in a well-formed document, but a hostile body need not be
/// well-formed yet — scan the whole buffer, it is one bounded pass.
bool prologCarriesDtd( const QByteArray &xml )
{
  const char *needleDoctype = "<!doctype";
  const char *needleEntity = "<!entity";
  const int size = xml.size();
  for ( int i = 0; i < size; ++i )
  {
    char c = xml[i] | 0x20; // lowercase ASCII; harmless for the '<'/'!' gates
    if ( c != '<' )
      continue;
    if ( i + 9 > size )
      break;
    // Each needle compares over its own length — a fixed 9-byte window read
    // the terminator of the 8-byte "<!entity" and could never match it
    // (Phase 6 adversarial review P2-5).
    bool doctype = true;
    bool entity = true;
    for ( int j = 1; j < 9; ++j )
    {
      const char lc = xml[i + j] | 0x20;
      doctype = doctype && lc == needleDoctype[j];
    }
    for ( int j = 1; j < 8; ++j )
    {
      const char lc = xml[i + j] | 0x20;
      entity = entity && lc == needleEntity[j];
    }
    if ( doctype || entity )
      return true;
  }
  return false;
}

/// Iterative depth check: a hostile deep document must not overflow this
/// probe's stack either. True once any element nests deeper than `limit`.
bool exceedsXmlDepth( const QDomElement &root, int limit )
{
  std::vector<std::pair<QDomElement, int>> stack;
  stack.emplace_back( root, 0 );
  while ( !stack.empty() )
  {
    const QDomElement element = stack.back().first;
    const int depth = stack.back().second;
    stack.pop_back();
    if ( depth > limit )
      return true;
    for ( QDomElement child = element.firstChildElement();
          !child.isNull();
          child = child.nextSiblingElement() )
    {
      stack.emplace_back( child, depth + 1 );
    }
  }
  return false;
}

/// Returns the local part of a possibly-prefixed tag name ("ows:Identifier" ->
/// "Identifier"). QDomElement::tagName() preserves the prefix as written.
QString localName( const QString &tagName )
{
  const int colon = tagName.indexOf( QChar( ':' ) );
  return colon < 0 ? tagName : tagName.mid( colon + 1 );
}

/// Collects the text of every direct-or-descendant element named `tagName`
/// under `root`, ignoring empty text. Used for <CRS>/<SRS>/<Format> lists.
QStringList collectText( const QDomElement &root, const QString &tagName )
{
  QStringList result;
  const QDomNodeList nodes = root.elementsByTagName( tagName );
  for ( int i = 0; i < nodes.size(); ++i )
  {
    const QDomElement element = nodes.at( i ).toElement();
    if ( element.isNull() )
      continue;
    const QString text = element.text().trimmed();
    if ( !text.isEmpty() )
      result.append( text );
  }
  return result;
}

/// Collects the <Name> (WMS) or <ows:Identifier> (WMTS) of every named Layer.
/// Layers without a name/identifier are organizational and skipped. `childTag`
/// is the LOCAL name ("Name" or "Identifier"); the match tolerates a namespace
/// prefix (WMTS uses <ows:Identifier>), since QDomElement::tagName() keeps the
/// prefix as written.
QStringList collectLayerNames( const QDomElement &root, const QString &childTag )
{
  QStringList result;
  const QDomNodeList layers = root.elementsByTagName( QStringLiteral( "Layer" ) );
  for ( int i = 0; i < layers.size(); ++i )
  {
    const QDomElement layer = layers.at( i ).toElement();
    if ( layer.isNull() )
      continue;
    // Only a <Name>/<Identifier> that is a DIRECT child of this Layer counts;
    // descendants belong to nested layers (collected in their own iteration).
    // Tolerate a namespace prefix (ows:Identifier) by matching the local name.
    for ( QDomElement child = layer.firstChildElement();
          !child.isNull();
          child = child.nextSiblingElement() )
    {
      const QString local = localName( child.tagName() );
      if ( local != childTag )
        continue;
      const QString name = child.text().trimmed();
      if ( !name.isEmpty() )
      {
        result.append( name );
        break; // one name per layer
      }
    }
  }
  return result;
}

/// Reads the WMS 1.3.0 schema form of EX_GeographicBoundingBox: four child
/// elements (westBoundLongitude, eastBoundLongitude, southBoundLatitude,
/// northBoundLatitude). Returns nullopt when any of them is missing or not a
/// number, so the caller can fall back to the legacy text form.
std::optional<sicnu::data::SpatialExtent>
parseExtentChildren( const QDomElement &element )
{
  const auto childValue = [&element]( const QString &local ) -> std::optional<double> {
    for ( QDomElement child = element.firstChildElement();
          !child.isNull();
          child = child.nextSiblingElement() )
    {
      if ( localName( child.tagName() ) != local )
        continue;
      bool ok = false;
      const double value = child.text().trimmed().toDouble( &ok );
      if ( ok )
        return value;
    }
    return std::nullopt;
  };

  const std::optional<double> west =
    childValue( QStringLiteral( "westBoundLongitude" ) );
  const std::optional<double> east =
    childValue( QStringLiteral( "eastBoundLongitude" ) );
  const std::optional<double> south =
    childValue( QStringLiteral( "southBoundLatitude" ) );
  const std::optional<double> north =
    childValue( QStringLiteral( "northBoundLatitude" ) );
  if ( !west || !east || !south || !north )
    return std::nullopt;

  sicnu::data::SpatialExtent extent;
  extent.minimumX = *west;
  extent.minimumY = *south;
  extent.maximumX = *east;
  extent.maximumY = *north;
  extent.valid = true;
  return extent;
}

/// Parses a space-separated numeric extent text (non-conforming servers emit
/// the WMS 1.1.1-style "west south east north" text inside
/// EX_GeographicBoundingBox).
std::optional<sicnu::data::SpatialExtent>
parseExtentText( const QString &text )
{
  const QStringList parts = text.split( QRegularExpression( "\\s+" ),
                                        Qt::SkipEmptyParts );
  if ( parts.size() != 4 )
    return std::nullopt;
  bool ok[4] = { false, false, false, false };
  sicnu::data::SpatialExtent extent;
  extent.minimumX = parts[0].toDouble( &ok[0] );
  extent.minimumY = parts[1].toDouble( &ok[1] );
  extent.maximumX = parts[2].toDouble( &ok[2] );
  extent.maximumY = parts[3].toDouble( &ok[3] );
  if ( !( ok[0] && ok[1] && ok[2] && ok[3] ) )
    return std::nullopt;
  extent.valid = true;
  return extent;
}

/// Builds the GetMap format list in document order (the first is the preferred
/// format the parser reports as imageFormat). Scoped to a <GetMap> request.
QStringList collectGetMapFormats( const QDomElement &root )
{
  QStringList formats;
  const QDomNodeList getMap =
      root.elementsByTagName( QStringLiteral( "GetMap" ) );
  if ( getMap.isEmpty() )
    return formats;
  formats = collectText( getMap.at( 0 ).toElement(),
                         QStringLiteral( "Format" ) );
  return formats;
}

} // namespace

data::RemoteMapStructure parseWmsCapabilities( const QByteArray &xml )
{
  data::RemoteMapStructure structure;
  structure.service = data::RemoteMapService::Wms;

  // OCR P1 #2846: size / DTD / depth gates ahead of the DOM build.
  if ( exceedsBodyBudget( xml ) || prologCarriesDtd( xml ) )
    return structure;

  QDomDocument doc;
  QString errorMsg;
  int errorLine = 0;
  int errorColumn = 0;
  if ( !doc.setContent( xml, &errorMsg, &errorLine, &errorColumn ) )
    return structure; // malformed / empty XML

  // A WMS Capabilities root is <WMS_Capabilities> (1.3.0) or
  // <WMT_MS_Capabilities> (1.1.1).
  const QDomElement root = doc.documentElement();
  if ( exceedsXmlDepth( root, kMaxXmlDepth ) )
    return structure;
  const QString rootName = root.tagName().toLower();
  if ( rootName != QStringLiteral( "wms_capabilities" ) &&
       rootName != QStringLiteral( "wmt_ms_capabilities" ) )
    return structure; // not a WMS Capabilities document

  structure.layerNames = collectLayerNames( root, QStringLiteral( "Name" ) );

  // CRS (1.3.0) or SRS (1.1.1). Prefer 1.3.0 <CRS> when present; fall back to
  // <SRS>. Both may appear multiple times at the root layer.
  structure.crsList = collectText( root, QStringLiteral( "CRS" ) );
  if ( structure.crsList.isEmpty() )
    structure.crsList = collectText( root, QStringLiteral( "SRS" ) );

  const QStringList formats = collectGetMapFormats( root );
  if ( !formats.isEmpty() )
    structure.imageFormat = formats.first();

  // EX_GeographicBoundingBox (1.3.0: four child elements; a few servers emit
  // the legacy space-separated text instead) or LatLonBoundingBox (1.1.1
  // attributes).
  const QDomNodeList exGeo =
      root.elementsByTagName( QStringLiteral( "EX_GeographicBoundingBox" ) );
  if ( !exGeo.isEmpty() )
  {
    const QDomElement extentElement = exGeo.at( 0 ).toElement();
    structure.extent =
        parseExtentChildren( extentElement ).value_or(
          parseExtentText( extentElement.text() ).value_or( structure.extent ) );
  }
  else
  {
    const QDomNodeList latLon =
        root.elementsByTagName( QStringLiteral( "LatLonBoundingBox" ) );
    if ( !latLon.isEmpty() )
    {
      const QDomElement bb = latLon.at( 0 ).toElement();
      bool ok[4] = { false, false, false, false };
      structure.extent.minimumX = bb.attribute( QStringLiteral( "minx" ) ).toDouble( &ok[0] );
      structure.extent.minimumY = bb.attribute( QStringLiteral( "miny" ) ).toDouble( &ok[1] );
      structure.extent.maximumX = bb.attribute( QStringLiteral( "maxx" ) ).toDouble( &ok[2] );
      structure.extent.maximumY = bb.attribute( QStringLiteral( "maxy" ) ).toDouble( &ok[3] );
      structure.extent.valid = ok[0] && ok[1] && ok[2] && ok[3];
    }
  }

  structure.valid = true;
  return structure;
}

data::RemoteMapStructure parseWmtsCapabilities( const QByteArray &xml )
{
  data::RemoteMapStructure structure;
  structure.service = data::RemoteMapService::Wmts;

  // OCR P1 #2846: same gates as the WMS parse above.
  if ( exceedsBodyBudget( xml ) || prologCarriesDtd( xml ) )
    return structure;

  QDomDocument doc;
  QString errorMsg;
  int errorLine = 0;
  int errorColumn = 0;
  if ( !doc.setContent( xml, &errorMsg, &errorLine, &errorColumn ) )
    return structure;

  const QDomElement root = doc.documentElement();
  if ( exceedsXmlDepth( root, kMaxXmlDepth ) )
    return structure;
  // A WMTS Capabilities root is <Capabilities> under the WMTS namespace. We do
  // not require the namespace URI (services vary); the local name is enough for
  // a reachability+metadata parse.
  if ( root.tagName().toLower() != QStringLiteral( "capabilities" ) )
    return structure;

  // WMTS names layers via <Layer>/<ows:Identifier>. elementsByTagName matches
  // the local tag name regardless of namespace prefix.
  structure.layerNames =
      collectLayerNames( root, QStringLiteral( "Identifier" ) );

  // The layer's advertised <Format> (image/png etc.). There may be several;
  // the first is the preferred format.
  const QDomNodeList layers =
      root.elementsByTagName( QStringLiteral( "Layer" ) );
  if ( !layers.isEmpty() )
  {
    const QStringList formats =
        collectText( layers.at( 0 ).toElement(), QStringLiteral( "Format" ) );
    if ( !formats.isEmpty() )
      structure.imageFormat = formats.first();
  }

  // TileMatrixSet parsing (pixelSizeX/Y, z-range) is a documented follow-up.
  structure.valid = true;
  return structure;
}

} // namespace sicnu::display
