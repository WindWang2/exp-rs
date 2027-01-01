/***************************************************************************
  geospatial/products/product_adapters.cpp
  Geospatial I/O Foundation 4.0 — RS product metadata adapters.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS

  Landsat MTL and the Sentinel XML documents are parsed with a small expat
  scanner over a whitelist of tags (no Qt, no regex guesswork). Everything is
  read-only; sidecar files never influence CRS resolution beyond carrying the
  product's *declared* projection text.
 ***************************************************************************/

#include "geospatial/products/product_adapters.h"

#include "geospatial/products/cn_product_metadata.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <utility>
#include <cstdio>
#include <cstring>
#include <expat.h>
#include <fstream>
#include <map>
#include <sstream>
#include "platform/portable.h"

namespace sicnu::geo
{
namespace
{

std::string trim( const std::string &text )
{
  std::size_t begin = 0;
  std::size_t end = text.size();
  while ( begin < end && std::isspace( static_cast<unsigned char>( text[begin] ) ) )
    ++begin;
  while ( end > begin && std::isspace( static_cast<unsigned char>( text[end - 1] ) ) )
    --end;
  return text.substr( begin, end - begin );
}

std::string upperAscii( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  [] ( unsigned char c ) { return static_cast<char>( std::toupper( c ) ); } );
  return text;
}

std::string baseNameOf( const std::string &path )
{
  const std::size_t slash = path.find_last_of( "/\\" );
  return slash == std::string::npos ? path : path.substr( slash + 1 );
}

namespace fs = std::filesystem;

bool fileExistsLocal( const std::string &path )
{
  std::error_code ec;
  const fs::file_status status = fs::status( sicnu::portable::pathFromUtf8( path ), ec );
  return !ec && fs::exists( status );
}

/// Manifest/MTL/MTD sidecars are KB-scale documents; past this bound the
/// file is misidentified or hostile and must be refused typed before the
/// whole thing is held in memory (#1637-3 — same bound as the CN reader).
constexpr std::uintmax_t kMaxSidecarBytes = 4ull * 1024 * 1024;

bool readFileText( const std::string &path, std::string &out )
{
  // swarm-review GEO-6: open through the wide-char filesystem path — a
  // narrow std::ifstream on Windows cannot address product directories with
  // non-ANSI (Chinese) names and fails silently (same fix as the CN reader
  // in cn_product_metadata.cpp).
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in.is_open() )
    return false;
  // Genuinely bounded read (chunked, refuse when the total exceeds the
  // bound): a stat-then-slurp would leave FIFO/growing-file bypasses.
  std::ostringstream buffer;
  char chunk[65536];
  std::uintmax_t total = 0;
  while ( in.read( chunk, sizeof chunk ) || in.gcount() > 0 )
  {
    const std::streamsize got = in.gcount();
    if ( got > 0 )
    {
      total += static_cast<std::uintmax_t>( got );
      if ( total > kMaxSidecarBytes )
        throw GeoError( ErrorCode::InvalidMetadata,
                        "product metadata exceeds the 4 MiB bound, refused while reading: " + path );
      buffer.write( chunk, got );
    }
    if ( in.eof() )
      break;
  }
  out = buffer.str();
  return true;
}

// ─── Landsat MTL ─────────────────────────────────────────────────────────────

/// MTL is "KEY = value" lines, possibly quoted, grouped into GROUP blocks.
/// Collection-2 nesting (LANDSAT_PRODUCT_ID inside LEVEL1_PROCESSING_RECORD)
/// is flat enough that a last-wins key map captures the relevant fields.
std::map<std::string, std::string> parseMtlKeyValues( const std::string &text )
{
  std::map<std::string, std::string> values;
  std::istringstream stream( text );
  std::string line;
  while ( std::getline( stream, line ) )
  {
    const std::size_t eq = line.find( '=' );
    if ( eq == std::string::npos )
      continue;
    const std::string key = trim( line.substr( 0, eq ) );
    std::string value = trim( line.substr( eq + 1 ) );
    if ( value.size() >= 2 && value.front() == '"' && value.back() == '"' )
      value = value.substr( 1, value.size() - 2 );
    if ( !key.empty() && !value.empty() )
      values[upperAscii( key )] = value;
  }
  return values;
}

std::pair<double, bool> mtlDouble( const std::map<std::string, std::string> &values, const char *key )
{
  const auto it = values.find( upperAscii( key ) );
  if ( it == values.end() )
    return { 0.0, false };
  try
  {
    return { std::stod( it->second ), true };
  }
  catch ( const std::exception & )
  {
    return { 0.0, false };
  }
}

ProductMetadata readLandsatMtl( const std::string &path )
{
  std::string text;
  if ( !readFileText( path, text ) )
    throw GeoError( ErrorCode::OpenFailed, "Cannot read Landsat MTL: " + path );

  const std::map<std::string, std::string> values = parseMtlKeyValues( text );
  ProductMetadata product;
  product.productId = values.count( "LANDSAT_PRODUCT_ID" ) ? values.at( "LANDSAT_PRODUCT_ID" ) : std::string();
  product.platform = values.count( "SPACECRAFT_ID" ) ? values.at( "SPACECRAFT_ID" ) : std::string();
  product.sensor = values.count( "SENSOR_ID" ) ? values.at( "SENSOR_ID" ) : std::string();
  product.processingLevel = values.count( "COLLECTION_NUMBER" ) ? ( "C" + values.at( "COLLECTION_NUMBER" ) )
                                                                : std::string();
  const auto dateIt = values.find( "DATE_ACQUIRED" );
  const auto timeIt = values.find( "SCENE_CENTER_TIME" );
  if ( dateIt != values.end() )
  {
    product.acquisitionTime = dateIt->second;
    if ( timeIt != values.end() )
      product.acquisitionTime += "T" + timeIt->second;
  }
  const auto cloud = mtlDouble( values, "CLOUD_COVER" );
  product.hasCloudCover = cloud.second && std::isfinite( cloud.first );
  if ( product.hasCloudCover )
    product.cloudCover = cloud.first;
  product.modality = "optical";
  product.radiometricState = "digital_number";
  if ( values.count( "MAP_PROJECTION" ) )
  {
    product.crsHint = values.at( "MAP_PROJECTION" );
    if ( values.count( "UTM_ZONE" ) )
      product.crsHint += " zone " + values.at( "UTM_ZONE" );
  }

  // Radiometric state, from the MTL's own group structure: Collection-2
  // Level-2 MTLs carry REFLECTANCE_MULT_BAND_1 too (inside the
  // LEVEL2_SURFACE_REFLECTANCE group), so its presence alone cannot
  // distinguish TOA from surface reflectance.
  // GROUP names do not survive the key/value map (last-wins "GROUP" key),
  // so the L2 group is detected against the raw MTL text; FILE_NAME_ST_B10
  // is a real key.
  const bool hasLevel2Group = text.find( "LEVEL2_SURFACE_REFLECTANCE" ) != std::string::npos ||
                              values.count( "FILE_NAME_SURFACE_REFLECTANCE" ) > 0 ||
                              values.count( "FILE_NAME_ST_B10" ) > 0;
  const bool l2Product = values.count( "COLLECTION_CATEGORY" ) &&
                         values.at( "COLLECTION_CATEGORY" ).find( "L2" ) != std::string::npos;
  if ( hasLevel2Group || l2Product )
    product.radiometricState = "surface_reflectance";
  else if ( values.count( "REFLECTANCE_MULT_BAND_1" ) )
    product.radiometricState = "toa_reflectance";

  // Declared rescaling constants are REPORTED, never applied (ADR 0137):
  // carry the band-1 reflectance/radiance rescaling factors as declared
  // values so calibration consumers can apply them deliberately.
  static const char *const kRadiometricKeys[] = {
    "REFLECTANCE_MULT_BAND_1", "REFLECTANCE_ADD_BAND_1",
    "RADIANCE_MULT_BAND_1", "RADIANCE_ADD_BAND_1",
    "TEMPERATURE_MULT_BAND_ST_B10", "TEMPERATURE_ADD_BAND_ST_B10",
    "SUN_ELEVATION", "EARTH_SUN_DISTANCE",
  };
  for ( const char *key : kRadiometricKeys )
  {
    const auto it = values.find( key );
    if ( it != values.end() && product.extra.size() < 16 )
      product.extra.emplace_back( key, it->second );
  }
  return product;
}

// ─── XML sidecars (Sentinel-2 / Sentinel-1) ─────────────────────────────────

struct XmlScan
{
  std::map<std::string, std::string> values;                 // watched pattern → first text
  std::map<std::string, std::vector<std::string>> allValues; // watched pattern → every text, in document order
  std::vector<std::string> watched;
  std::vector<std::string> pathStack;
  std::ostringstream buffer;
};

std::vector<std::string> splitPattern( const std::string &pattern )
{
  std::vector<std::string> parts;
  std::size_t start = 0;
  while ( start <= pattern.size() )
  {
    const std::size_t at = pattern.find( "::", start );
    parts.push_back( pattern.substr( start, at == std::string::npos ? std::string::npos : at - start ) );
    if ( at == std::string::npos )
      break;
    start = at + 2;
  }
  return parts;
}

std::string lowerXmlName( const char *name )
{
  std::string lower;
  for ( const char *p = name; p && *p; ++p )
    lower.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( *p ) ) ) );
  return lower;
}

/// A watched pattern is either a leaf name (one segment) or a contiguous
/// path suffix ("safe:instrument::safe:familyname"). This keeps nested ESA
/// container structures distinct instead of mixing every same-named leaf.
bool xmlPatternMatches( const std::string &pattern, const std::vector<std::string> &pathStack )
{
  const std::vector<std::string> parts = splitPattern( pattern );
  if ( parts.empty() || pathStack.size() < parts.size() )
    return false;
  const std::size_t offset = pathStack.size() - parts.size();
  for ( std::size_t i = 0; i < parts.size(); ++i )
  {
    if ( pathStack[offset + i] != parts[i] )
      return false;
  }
  return true;
}

void xmlStart( void *user, const XML_Char *element, const XML_Char ** )
{
  auto *scan = static_cast<XmlScan *>( user );
  scan->pathStack.push_back( lowerXmlName( element ) );
  scan->buffer.str( std::string() );
  scan->buffer.clear();
}

void xmlEnd( void *user, const XML_Char * )
{
  auto *scan = static_cast<XmlScan *>( user );
  const std::string text = trim( scan->buffer.str() );
  if ( !text.empty() )
  {
    for ( const std::string &pattern : scan->watched )
    {
      if ( !xmlPatternMatches( pattern, scan->pathStack ) )
        continue;
      if ( !scan->values.count( pattern ) )
        scan->values[pattern] = text;
      scan->allValues[pattern].push_back( text );
    }
  }
  if ( !scan->pathStack.empty() )
    scan->pathStack.pop_back();
  scan->buffer.str( std::string() );
  scan->buffer.clear();
}

void xmlChars( void *user, const XML_Char *data, int length )
{
  auto *scan = static_cast<XmlScan *>( user );
  scan->buffer.write( data, length );
}

XmlScan scanXml( const std::string &path, std::vector<std::string> watchedTags )
{
  std::string text;
  if ( !readFileText( path, text ) )
    throw GeoError( ErrorCode::OpenFailed, "Cannot read product metadata: " + path );

  XmlScan scan;
  scan.watched = std::move( watchedTags );
  XML_Parser parser = XML_ParserCreate( nullptr );
  if ( !parser )
    throw GeoError( ErrorCode::OpenFailed, "Cannot allocate XML parser for " + path );
  XML_SetUserData( parser, &scan );
  XML_SetElementHandler( parser, &xmlStart, &xmlEnd );
  XML_SetCharacterDataHandler( parser, &xmlChars );
  if ( XML_Parse( parser, text.data(), static_cast<int>( text.size() ), 1 ) == XML_STATUS_ERROR )
  {
    const XML_LChar *error = XML_ErrorString( XML_GetErrorCode( parser ) );
    XML_ParserFree( parser );
    throw GeoError( ErrorCode::InvalidArgument,
                    std::string( "Malformed product XML: " ) + ( error ? reinterpret_cast<const char *>( error ) : "parse error" ) );
  }
  XML_ParserFree( parser );
  return scan;
}

std::string scanValue( const XmlScan &scan, const char *tag )
{
  const auto it = scan.values.find( tag );
  return it == scan.values.end() ? std::string() : it->second;
}

std::vector<std::string> scanValues( const XmlScan &scan, const char *tag )
{
  const auto it = scan.allValues.find( tag );
  return it == scan.allValues.end() ? std::vector<std::string>() : it->second;
}

/// The `.SAFE` directory component, skipping a trailing `manifest.safe`.
/// Empty when the path does not name a SAFE directory. Identity is this
/// component, not an unanchored substring of an ancestor (`/S1/S2A_….SAFE`).
std::string sentinelSafeComponent( const std::string &upper )
{
  std::size_t search = upper.size();
  while ( search > 0 )
  {
    const std::size_t found = upper.rfind( ".SAFE", search - 1 );
    if ( found == std::string::npos )
      break;
    const std::size_t end = found + 5;
    if ( end <= upper.size() && ( end == upper.size() || upper[end] == '/' || upper[end] == '\\' ) )
    {
      const std::size_t slash = found == 0 ? std::string::npos : upper.find_last_of( "/\\", found - 1 );
      const std::size_t start = slash == std::string::npos ? 0 : slash + 1;
      if ( upper.compare( start, end - start, "MANIFEST.SAFE" ) != 0 )
        return upper.substr( start, end - start );
    }
    if ( found == 0 )
      break;
    search = found;
  }
  return {};
}

/// Mission id at the start of the SAFE name: `S1A_…` / `S2B_…`. `S1` alone
/// must not match a longer unrelated name (`S10_…`, `S1EXTRA`, `XS1A_…`).
bool sentinelMissionToken( const std::string &component, char mission )
{
  if ( component.size() < 3 || component[0] != 'S' || component[1] != mission )
    return false;
  if ( !std::isalpha( static_cast<unsigned char>( component[2] ) ) )
    return false;
  return component.size() == 3 || !std::isalnum( static_cast<unsigned char>( component[3] ) );
}

bool looksLikeSentinel2Directory( const std::string &path )
{
  const std::string name = upperAscii( path );
  return sentinelMissionToken( sentinelSafeComponent( name ), '2' );
}

ProductMetadata readSentinel2( const std::string &path )
{
  // Product-level MTD or the .SAFE directory: locate MTD_MSIL1C/2A.xml beside
  // or inside the given path.
  const std::string &base = path;
  std::string mtdPath = path;
  if ( looksLikeSentinel2Directory( path ) )
  {
    // MTD lives in the product directory. rfind(".SAFE") on
    // "….SAFE/manifest.safe" stops at the sidecar, not the directory.
    const std::string component = sentinelSafeComponent( upperAscii( base ) );
    const std::size_t at = component.empty() ? std::string::npos : upperAscii( base ).rfind( component );
    const std::string root = at == std::string::npos ? base : base.substr( 0, at + component.size() );
    mtdPath = root + "/MTD_MSIL1C.xml";
    if ( !fileExistsLocal( mtdPath ) )
    {
      mtdPath = root + "/MTD_MSIL2A.xml";
      if ( !fileExistsLocal( mtdPath ) )
        throw GeoError( ErrorCode::OpenFailed, "Sentinel-2 product metadata not found under " + root );
    }
  }

  ProductMetadata product;
  // Platform from the directory/zip name (S2A_..._T... → SENTINEL-2A).
  const std::string upper = upperAscii( base );
  // Guard the fabrication path: this reader must never stamp optical
  // semantics onto an unknown sidecar. If no S2 product metadata can be
  // located, refuse — the caller sees a structured error instead of an
  // invented record.
  if ( !looksLikeSentinel2Directory( path ) &&
       upper.find( "MTD_MSIL1C" ) == std::string::npos &&
       upper.find( "MTD_MSIL2A" ) == std::string::npos )
  {
    throw GeoError( ErrorCode::UnsupportedProduct,
                    "Sentinel-2 adapter requires the .SAFE directory or its MTD_MSIL*.xml" );
  }
  const std::string safeComponent = sentinelSafeComponent( upper );
  if ( sentinelMissionToken( safeComponent, '2' ) && safeComponent.size() >= 3 )
    product.platform = std::string( "SENTINEL-2" ) + safeComponent[2];

  const bool isL2A = upper.find( "MSIL2A" ) != std::string::npos || upper.find( "_L2A_" ) != std::string::npos
                      || upper.find( "MTD_MSIL2A" ) != std::string::npos;
  // Filename-derived values are HINTS; the MTD XML overrides them when it
  // declares the product type and quantification (authoritative sidecar
  // wins — the foundation's no-fabrication contract).
  product.processingLevel = isL2A ? "Level-2A" : "Level-1C";
  product.radiometricState = isL2A ? "surface_reflectance" : "toa_reflectance";
  product.numericScale = 10000.0;
  product.modality = "optical";
  product.sensor = "MSI";

  if ( fileExistsLocal( mtdPath ) )
  {
    const XmlScan scan = scanXml( mtdPath,
                                  { "product_start_time", "cloud_coverage_assessment", "productive_centre",
                                    "sensing_time", "cloudy_pixel_percentage", "product_type",
                                    "quantification_values_max", "boa_quantification" } );
    const std::string productType = scanValue( scan, "product_type" );
    if ( !productType.empty() )
    {
      // e.g. "S2MSI2A" → Level-2A surface reflectance
      if ( productType.find( "2A" ) != std::string::npos )
      {
        product.processingLevel = "Level-2A";
        product.radiometricState = "surface_reflectance";
      }
      else if ( productType.find( "1C" ) != std::string::npos )
      {
        product.processingLevel = "Level-1C";
        product.radiometricState = "toa_reflectance";
      }
    }
    const std::string quantification = scanValue( scan, "boa_quantification" );
    const std::string quantificationFallback = scanValue( scan, "quantification_values_max" );
    const std::string &declared = !quantification.empty() ? quantification : quantificationFallback;
    if ( !declared.empty() )
    {
      // The authoritative sidecar SPOKE — whatever it says supersedes the
      // filename hint. A declared value that is unparseable, non-finite
      // (std::stod accepts "nan"/"inf" as valid literals — X-EN-02-F07) or
      // non-positive invalidates the scale entirely (X-IO-02-F09): keeping
      // the 10000 hint would propagate a guess as if it were authoritative.
      bool scaleValid = false;
      try
      {
        const double parsed = std::stod( declared );
        if ( std::isfinite( parsed ) && parsed > 0.0 )
        {
          product.numericScale = parsed;
          scaleValid = true;
        }
      }
      catch ( const std::exception & )
      {
      }
      if ( !scaleValid )
        product.numericScale = 0.0; // absent — downstream treats 0 as "no scale declared"
    }
    std::string startTime = scanValue( scan, "product_start_time" );
    if ( startTime.empty() )
      startTime = scanValue( scan, "sensing_time" );
    product.acquisitionTime = startTime;
    const std::string cloud = scanValue( scan, "cloud_coverage_assessment" );
    if ( !cloud.empty() )
    {
      try
      {
        const double parsed = std::stod( cloud );
        if ( std::isfinite( parsed ) )
        {
          product.cloudCover = parsed;
          product.hasCloudCover = true;
        }
      }
      catch ( const std::exception & ) { /* declared value unparseable: leave unset */ }
    }
    const std::string cloudy = scanValue( scan, "cloudy_pixel_percentage" );
    if ( !product.hasCloudCover && !cloudy.empty() )
    {
      // X-EN-02-F07: std::stod accepts "nan"/"inf" as valid literals — a
      // non-finite percentage must not poison the metadata as a real value.
      try
      {
        const double parsed = std::stod( cloudy );
        if ( std::isfinite( parsed ) )
        {
          product.cloudCover = parsed;
          product.hasCloudCover = true;
        }
      }
      catch ( const std::exception & ) { /* ignore */ }
    }
  }
  return product;
}

ProductMetadata readSentinel1( const std::string &path )
{
  // manifest.safe inside the .SAFE directory (or the manifest itself).
  std::string manifestPath = path;
  std::error_code ec;
  const bool isDirectory = fs::is_directory( sicnu::portable::pathFromUtf8( path ), ec );
  if ( !ec && isDirectory )
  {
    const fs::path manifest = sicnu::portable::pathFromUtf8( path ) / "manifest.safe";
    if ( !fs::exists( manifest ) )
      throw GeoError( ErrorCode::OpenFailed, "Sentinel-1 manifest.safe not found in " + path );
    const std::u8string u8 = manifest.u8string();
    manifestPath = std::string( u8.begin(), u8.end() );
  }
  const XmlScan scan = scanXml( manifestPath,
                                { "safe:platform::safe:familyname", "safe:platform::safe:number",
                                  "safe:instrument::safe:familyname", "safe:name",
                                  "s1sarl1:instrumentmode", "s1sarl1:instrumentmode::s1sarl1:mode",
                                  "s1sarl1:producttype", "safe:starttime", "safe:stoptime",
                                  "orbitdirection", "s1sarl1:orbitdirection", "safe:pass",
                                  "s1sarl1:polarisation", "s1sarl1:transmitterreceiverpolarisation" } );

  ProductMetadata product;
  const std::string platformFamily = scanValue( scan, "safe:platform::safe:familyname" );
  const std::string platformNumber = scanValue( scan, "safe:platform::safe:number" );
  if ( upperAscii( platformFamily ) == "SENTINEL-1" && !platformNumber.empty() )
    product.platform = upperAscii( platformFamily ) + upperAscii( platformNumber );
  else if ( !platformFamily.empty() && upperAscii( platformFamily ) != "SAR" )
    product.platform = platformFamily;
  if ( product.platform.empty() )
    product.platform = scanValue( scan, "safe:name" );
  if ( product.platform.empty() )
  {
    const std::string safeName = sentinelSafeComponent( upperAscii( path ) );
    if ( sentinelMissionToken( safeName, '1' ) && safeName.size() >= 3 )
      product.platform = std::string( "SENTINEL-1" ) + safeName[2];
  }
  product.sensor = scanValue( scan, "safe:instrument::safe:familyname" );
  if ( product.sensor.empty() )
    product.sensor = upperAscii( platformFamily ) == "SAR" ? platformFamily : "SAR";
  product.instrumentMode = scanValue( scan, "s1sarl1:instrumentmode::s1sarl1:mode" );
  if ( product.instrumentMode.empty() )
    product.instrumentMode = scanValue( scan, "s1sarl1:instrumentmode" );
  product.processingLevel = scanValue( scan, "s1sarl1:producttype" );
  product.acquisitionTime = scanValue( scan, "safe:starttime" );
  product.orbitDirection = upperAscii( scanValue( scan, "s1sarl1:orbitdirection" ) );
  if ( product.orbitDirection.empty() )
    product.orbitDirection = upperAscii( scanValue( scan, "orbitdirection" ) );
  if ( product.orbitDirection.empty() )
    product.orbitDirection = upperAscii( scanValue( scan, "safe:pass" ) );

  // Polarizations are tag-scoped: real ESA manifests repeat
  // transmitterReceiverPolarisation, while simplified/older sidecars use
  // polarisation. Values from unrelated watched tags can never enter here.
  std::vector<std::string> candidates = scanValues( scan, "s1sarl1:transmitterreceiverpolarisation" );
  const std::vector<std::string> legacy = scanValues( scan, "s1sarl1:polarisation" );
  candidates.insert( candidates.end(), legacy.begin(), legacy.end() );
  for ( const std::string &rawValue : candidates )
  {
    const std::string value = upperAscii( rawValue );
    if ( ( value == "VV" || value == "VH" || value == "HH" || value == "HV" )
         && std::find( product.polarizations.begin(), product.polarizations.end(), value ) == product.polarizations.end() )
      product.polarizations.push_back( value );
  }
  product.modality = "sar";
  product.radiometricState = "dn";
  return product;
}

ProductMetadata readSentinel3( const std::string &path )
{
  // ESA Sentinel-3 product packages use xfdumanifest.xml (XFDU), not
  // manifest.safe. Platform and instrument come from the package name
  // (S3A_OL_1_EFR…, S3B_SL_2_…). Measurement files are NetCDF.
  ProductMetadata product;
  product.modality = "optical";
  const std::string safeName = sentinelSafeComponent( upperAscii( path ) );
  const std::string base = upperAscii( baseNameOf( path ) );
  const std::string token = sentinelMissionToken( safeName, '3' ) ? safeName : base;
  if ( sentinelMissionToken( token, '3' ) && token.size() >= 3 )
    product.platform = std::string( "SENTINEL-3" ) + token[2];
  else
    product.platform = "SENTINEL-3";
  const std::string &name = token.size() > base.size() ? token : base;
  if ( name.find( "_OL_" ) != std::string::npos || name.find( "OLCI" ) != std::string::npos )
    product.sensor = "OLCI";
  else if ( name.find( "_SL_" ) != std::string::npos || name.find( "SLSTR" ) != std::string::npos )
    product.sensor = "SLSTR";
  else if ( name.find( "_SR_" ) != std::string::npos )
    product.sensor = "SRAL";
  else
    product.sensor = "SENTINEL-3";
  if ( name.find( "_1_" ) != std::string::npos )
    product.processingLevel = "L1";
  else if ( name.find( "_2_" ) != std::string::npos )
    product.processingLevel = "L2";
  return product;
}

ProductMetadata readDimap( const std::string &path )
{
  // DIMAP v2 (SPOT 5 and later, Pléiades): DIM_<id>.XML beside GeoTIFF or
  // JPEG 2000 imagery. The XML is the product marker; pixels stay in GDAL.
  ProductMetadata product;
  product.modality = "optical";
  product.sensor = "DIMAP";
  const std::string base = upperAscii( baseNameOf( path ) );
  if ( base.find( "PHR" ) != std::string::npos || base.find( "PNEO" ) != std::string::npos )
    product.platform = "PLEIADES";
  else if ( base.find( "SPOT" ) != std::string::npos )
    product.platform = "SPOT";
  else
    product.platform = "DIMAP";
  return product;
}

ProductMetadata readViirs( const std::string &path )
{
  // NASA LAADS naming: VNP Suomi-NPP, VJ1 NOAA-20, VJ2 NOAA-21. The file
  // is HDF5 or NetCDF; subdatasets are enumerated by the adapter.
  ProductMetadata product;
  product.modality = "optical";
  product.sensor = "VIIRS";
  const std::string base = upperAscii( baseNameOf( path ) );
  if ( base.rfind( "VJ1", 0 ) == 0 )
    product.platform = "NOAA-20";
  else if ( base.rfind( "VJ2", 0 ) == 0 )
    product.platform = "NOAA-21";
  else
    product.platform = "SUOMI-NPP";
  return product;
}

ProductMetadata readModis( const std::string &path )
{
  // MODIS HDF containers: structure comes from GDAL subdatasets; the adapter
  // carries the well-known sinusoidal/level facts only when declared.
  ProductMetadata product;
  const std::string base = upperAscii( baseNameOf( path ) );
  // Only a basename anchored in the MOD/MYD mission convention may carry
  // MODIS semantics. Arbitrary HDF/H5 containers stay semantically absent;
  // an ancestor directory named MOD* must not fabricate a platform either.
  const bool myd = base.rfind( "MYD", 0 ) == 0;
  const bool mod = !myd && base.rfind( "MOD", 0 ) == 0;
  if ( mod || myd )
  {
    product.modality = "optical";
    product.sensor = "MODIS";
    product.platform = myd ? "AQUA" : "TERRA";
  }
  return product;
}

struct BandRoleMapping
{
  const char *name;
  const char *role;
  double wavelengthNm;
};

// Roles use the canonical lowercase vocabulary of src/data/band_role.h
// ("coastal", "blue", ..., "qa", "scene_classification"); SAR polarizations
// extend the same string vocabulary ("vv"/"vh"/"hh"/"hv") rather than
// inventing a sensor-specific enum (ADR 0137).
const BandRoleMapping kSentinel2Bands[] = {
  { "B01", "coastal", 443.0 }, { "B02", "blue", 490.0 }, { "B03", "green", 560.0 },
  { "B04", "red", 665.0 }, { "B05", "red_edge", 705.0 }, { "B06", "red_edge", 740.0 },
  { "B07", "red_edge", 783.0 }, { "B08", "nir", 842.0 }, { "B8A", "narrow_nir", 865.0 },
  { "B09", "", 945.0 }, { "B10", "cirrus", 1375.0 }, { "B11", "swir1", 1610.0 },
  { "B12", "swir2", 2190.0 }, { "SCL", "scene_classification", 0.0 },
  { "VV", "vv", 0.0 }, { "VH", "vh", 0.0 }, { "HH", "hh", 0.0 }, { "HV", "hv", 0.0 },
};

const BandRoleMapping kLandsatBands[] = {
  { "B1", "coastal", 443.0 }, { "B2", "blue", 482.0 }, { "B3", "green", 561.0 },
  { "B4", "red", 655.0 }, { "B5", "nir", 865.0 }, { "B6", "swir1", 1610.0 },
  { "B7", "swir2", 2200.0 }, { "B8", "panchromatic", 590.0 }, { "B9", "cirrus", 1375.0 },
  { "B10", "thermal", 10895.0 }, { "B11", "thermal", 12005.0 }, { "QA", "qa", 0.0 },
};

// Landsat 4-7 (TM / ETM+): B1 blue (not coastal), B6 thermal, B8 pan (ETM+
// only). Used when the MTL SENSOR_ID says TM/ETM — an OLI table would
// mislabel every legacy band.
const BandRoleMapping kLandsatLegacyBands[] = {
  { "B1", "blue", 485.0 }, { "B2", "green", 560.0 }, { "B3", "red", 660.0 },
  { "B4", "nir", 835.0 }, { "B5", "swir1", 1650.0 }, { "B6", "thermal", 11450.0 },
  { "B7", "swir2", 2215.0 }, { "B8", "panchromatic", 710.0 }, { "QA", "qa", 0.0 },
};

template <std::size_t N>
const BandRoleMapping *findBand( const BandRoleMapping ( &table )[N], const std::string &name )
{
  const std::string upper = upperAscii( name );
  for ( const BandRoleMapping &entry : table )
  {
    if ( upper == entry.name )
      return &entry;
  }
  return nullptr;
}

} // namespace

std::map<std::string, std::string> parseLandsatMtlKeys( const std::string &mtlPath )
{
  std::string text;
  if ( !readFileText( mtlPath, text ) )
    return {};
  return parseMtlKeyValues( text );
}

Json::Value ProductMetadata::toJson() const
{
  Json::Value json;
  json["product_id"] = productId;
  json["sensor"] = sensor;
  json["platform"] = platform;
  json["processing_level"] = processingLevel;
  json["acquisition_time"] = acquisitionTime;
  json["radiometric_state"] = radiometricState;
  if ( numericScale != 0.0 )
    json["numeric_scale"] = numericScale;
  json["has_cloud_cover"] = hasCloudCover;
  if ( hasCloudCover )
    json["cloud_cover"] = cloudCover;
  json["has_resolution"] = hasResolution;
  if ( hasResolution )
    json["resolution_m"] = resolutionMeters;
  json["modality"] = modality;
  if ( !polarizations.empty() )
  {
    Json::Value pols( Json::arrayValue );
    for ( const std::string &pol : polarizations )
      pols.append( pol );
    json["polarizations"] = pols;
  }
  json["orbit_direction"] = orbitDirection;
  json["instrument_mode"] = instrumentMode;
  json["crs_hint"] = crsHint;
  if ( !parseDiagnostics.isNull() && parseDiagnostics.isObject() && !parseDiagnostics.empty() )
    json["parse_diagnostics"] = parseDiagnostics;
  if ( !sensorMode.empty() )
    json["sensor_mode"] = sensorMode;
  if ( !orbitId.empty() )
    json["orbit_id"] = orbitId;
  json["has_sun_elevation"] = hasSunElevation;
  if ( hasSunElevation )
    json["sun_elevation_deg"] = sunElevationDeg;
  if ( !sunElevationSource.empty() )
    json["sun_elevation_source"] = sunElevationSource;
  json["has_sun_azimuth"] = hasSunAzimuth;
  if ( hasSunAzimuth )
    json["sun_azimuth_deg"] = sunAzimuthDeg;
  if ( !bandCalibration.empty() )
  {
    Json::Value calibration( Json::arrayValue );
    for ( const BandCalibration &entry : bandCalibration )
    {
      Json::Value band( Json::objectValue );
      band["band"] = entry.band;
      band["has_gain"] = entry.hasGain;
      if ( entry.hasGain )
        band["gain"] = entry.gain;
      band["has_bias"] = entry.hasBias;
      if ( entry.hasBias )
        band["bias"] = entry.bias;
      calibration.append( band );
    }
    json["band_calibration"] = calibration;
  }
  if ( !declaredBandIds.empty() )
  {
    Json::Value bandIds( Json::arrayValue );
    for ( const std::string &band : declaredBandIds )
      bandIds.append( band );
    json["declared_band_ids"] = bandIds;
  }
  if ( !extra.empty() )
  {
    Json::Value extras( Json::objectValue );
    for ( const auto &entry : extra )
      extras[entry.first] = entry.second;
    json["declared"] = extras; // verbatim sidecar values, reported never applied
  }
  return json;
}

bool baseEndsWith( const std::string &base, const char *suffix )
{
  const std::size_t n = std::strlen( suffix );
  return base.size() >= n && base.compare( base.size() - n, n, suffix ) == 0;
}

ProductKind namedSatelliteKind( const std::string &base )
{
  // Order is most-specific prefix first. These are the published package
  // names (ESA, NASA LAADS/Earthdata, NOAA, JMA, CMA, JAXA, MDA, DLR, ASI,
  // Maxar, Planet, Changguang, Siwei), not a claim on every HDF or XML.
  if ( base.rfind( "S5P", 0 ) == 0 )
    return ProductKind::Sentinel5P;
  if ( base.rfind( "S6A", 0 ) == 0 || base.rfind( "S6B", 0 ) == 0 )
    return ProductKind::Sentinel6;
  if ( base.rfind( "AST_", 0 ) == 0 )
    return ProductKind::AsterContainer;
  if ( base.rfind( "PRS_", 0 ) == 0 )
    return ProductKind::PrismaContainer;
  if ( base.rfind( "ENMAP", 0 ) == 0 )
    return ProductKind::EnmapProduct;
  if ( base.rfind( "ECOSTRESS", 0 ) == 0 )
    return ProductKind::EcostressContainer;
  if ( base.rfind( "EMIT_", 0 ) == 0 )
    return ProductKind::EmitContainer;
  if ( base.rfind( "ATL", 0 ) == 0 && base.size() > 3
       && std::isdigit( static_cast<unsigned char>( base[3] ) ) )
    return ProductKind::Icesat2Container;
  if ( base.rfind( "OR_ABI", 0 ) == 0 )
    return ProductKind::GoesAbi;
  if ( base.rfind( "FY3", 0 ) == 0 || base.rfind( "FY4", 0 ) == 0
       || base.rfind( "FY-3", 0 ) == 0 || base.rfind( "FY-4", 0 ) == 0 )
    return ProductKind::FengyunProduct;
  if ( base.rfind( "NC_H08", 0 ) == 0 || base.rfind( "NC_H09", 0 ) == 0
       || base.rfind( "HS_H08", 0 ) == 0 || base.rfind( "HS_H09", 0 ) == 0 )
    return ProductKind::HimawariProduct;
  if ( baseEndsWith( base, ".IMD" ) || baseEndsWith( base, ".TIL" )
       || base.find( "_IMD.XML" ) != std::string::npos
       || base.find( "WV01" ) != std::string::npos || base.find( "WV02" ) != std::string::npos
       || base.find( "WV03" ) != std::string::npos || base.find( "WV04" ) != std::string::npos
       || base.find( "GE01" ) != std::string::npos )
    return ProductKind::WorldViewProduct;
  if ( base.find( "_3B_ANALYTIC" ) != std::string::npos
       || base.find( "_3B_VISUAL" ) != std::string::npos
       || base.find( "PSSCENE" ) != std::string::npos )
    return ProductKind::PlanetScopeProduct;
  if ( base.rfind( "RS2_", 0 ) == 0 || base.rfind( "RS2-", 0 ) == 0 )
    return ProductKind::Radarsat2Product;
  if ( base.rfind( "ALOS2", 0 ) == 0 || base.rfind( "IMG-HH", 0 ) == 0
       || base.rfind( "IMG-HV", 0 ) == 0 || base.rfind( "IMG-VV", 0 ) == 0
       || base.rfind( "IMG-VH", 0 ) == 0 || base.rfind( "LED-", 0 ) == 0 )
    return ProductKind::Alos2Product;
  if ( base.rfind( "JL1", 0 ) == 0 )
    return ProductKind::Jilin1Product;
  if ( base.rfind( "SV1", 0 ) == 0 || base.rfind( "SV2", 0 ) == 0 )
    return ProductKind::SuperViewProduct;
  return ProductKind::Unknown;
}

ProductMetadata readNamedSatellite( const std::string &path, ProductKind kind )
{
  ProductMetadata product;
  const std::string base = upperAscii( baseNameOf( path ) );
  auto levelFromName = [&]() {
    if ( base.find( "_L1" ) != std::string::npos )
      product.processingLevel = "L1";
    else if ( base.find( "_L2" ) != std::string::npos )
      product.processingLevel = "L2";
  };
  switch ( kind )
  {
    case ProductKind::Sentinel5P:
      product.platform = "SENTINEL-5P";
      product.sensor = "TROPOMI";
      product.modality = "optical";
      levelFromName();
      break;
    case ProductKind::Sentinel6:
      product.platform = base.rfind( "S6B", 0 ) == 0 ? "SENTINEL-6B" : "SENTINEL-6A";
      product.sensor = "POSEIDON-4";
      product.modality = "altimetry";
      levelFromName();
      break;
    case ProductKind::AsterContainer:
      product.platform = "TERRA";
      product.sensor = "ASTER";
      product.modality = "optical";
      break;
    case ProductKind::WorldViewProduct:
      product.sensor = "WORLDVIEW";
      product.modality = "optical";
      if ( base.find( "WV02" ) != std::string::npos )
        product.platform = "WORLDVIEW-2";
      else if ( base.find( "WV03" ) != std::string::npos )
        product.platform = "WORLDVIEW-3";
      else if ( base.find( "WV04" ) != std::string::npos )
        product.platform = "WORLDVIEW-4";
      else if ( base.find( "WV01" ) != std::string::npos )
        product.platform = "WORLDVIEW-1";
      else if ( base.find( "GE01" ) != std::string::npos )
        product.platform = "GEOEYE-1";
      else
        product.platform = "WORLDVIEW";
      break;
    case ProductKind::PlanetScopeProduct:
      product.platform = "PLANET";
      product.sensor = "PLANETSCOPE";
      product.modality = "optical";
      break;
    case ProductKind::PrismaContainer:
      product.platform = "PRISMA";
      product.sensor = "HYC";
      product.modality = "optical";
      break;
    case ProductKind::EnmapProduct:
      product.platform = "ENMAP";
      product.sensor = "ENMAP";
      product.modality = "optical";
      break;
    case ProductKind::Alos2Product:
      product.platform = "ALOS-2";
      product.sensor = "PALSAR-2";
      product.modality = "sar";
      break;
    case ProductKind::Radarsat2Product:
      product.platform = "RADARSAT-2";
      product.sensor = "SAR";
      product.modality = "sar";
      break;
    case ProductKind::GoesAbi:
      product.sensor = "ABI";
      product.modality = "optical";
      if ( base.find( "_G16" ) != std::string::npos )
        product.platform = "GOES-16";
      else if ( base.find( "_G17" ) != std::string::npos )
        product.platform = "GOES-17";
      else if ( base.find( "_G18" ) != std::string::npos )
        product.platform = "GOES-18";
      else if ( base.find( "_G19" ) != std::string::npos )
        product.platform = "GOES-19";
      else
        product.platform = "GOES-R";
      break;
    case ProductKind::FengyunProduct:
      product.modality = "optical";
      if ( base.rfind( "FY4", 0 ) == 0 || base.rfind( "FY-4", 0 ) == 0 )
      {
        product.platform = "FENGYUN-4";
        product.sensor = "AGRI";
      }
      else
      {
        product.platform = "FENGYUN-3";
        product.sensor = "MERSI";
      }
      break;
    case ProductKind::HimawariProduct:
      product.sensor = "AHI";
      product.modality = "optical";
      product.platform = base.find( "H09" ) != std::string::npos ? "HIMAWARI-9" : "HIMAWARI-8";
      break;
    case ProductKind::Icesat2Container:
      product.platform = "ICESAT-2";
      product.sensor = "ATLAS";
      product.modality = "altimetry";
      break;
    case ProductKind::EcostressContainer:
      product.platform = "ISS";
      product.sensor = "ECOSTRESS";
      product.modality = "optical";
      break;
    case ProductKind::EmitContainer:
      product.platform = "ISS";
      product.sensor = "EMIT";
      product.modality = "optical";
      break;
    case ProductKind::Jilin1Product:
      product.platform = "JILIN-1";
      product.sensor = "JILIN-1";
      product.modality = "optical";
      break;
    case ProductKind::SuperViewProduct:
      product.platform = base.rfind( "SV2", 0 ) == 0 ? "SUPERVIEW-2" : "SUPERVIEW-1";
      product.sensor = "SUPERVIEW";
      product.modality = "optical";
      break;
    default:
      break;
  }
  return product;
}

ProductKind detectProductKind( const std::string &path )
{
  const std::string upper = upperAscii( path );
  if ( upper.find( "MTL.TXT" ) != std::string::npos || upper.find( "_MTL" ) != std::string::npos )
    return ProductKind::LandsatMtl;
  // Mission id is the SAFE directory name (`S2A_….SAFE`), not a substring
  // of the whole path. `/S1/S2A_….SAFE` is Sentinel-2; `S10_….SAFE` and a
  // bare `manifest.safe` are not Sentinel-1. S3 is not Sentinel-1 either.
  const std::string safeName = sentinelSafeComponent( upper );
  if ( upper.find( "MTD_MSIL1C" ) != std::string::npos || upper.find( "MTD_MSIL2A" ) != std::string::npos
       || sentinelMissionToken( safeName, '2' ) )
    return ProductKind::Sentinel2Safe;
  if ( sentinelMissionToken( safeName, '1' ) )
    return ProductKind::Sentinel1Safe;
  // Sentinel-3 packages are XFDU directories named S3A_/S3B_ with
  // xfdumanifest.xml (ESA PDS). They are not Sentinel-1 and not generic HDF.
  if ( sentinelMissionToken( safeName, '3' )
       || upper.find( "XFDUMANIFEST.XML" ) != std::string::npos )
    return ProductKind::Sentinel3Safe;
  const std::string baseName = upperAscii( baseNameOf( path ) );
  if ( baseName.rfind( "MOD", 0 ) == 0 || baseName.rfind( "MYD", 0 ) == 0 )
    return ProductKind::ModisContainer;
  // NASA LAADS VIIRS: VNP = Suomi-NPP, VJ1 = NOAA-20, VJ2 = NOAA-21.
  if ( baseName.rfind( "VNP", 0 ) == 0 || baseName.rfind( "VJ1", 0 ) == 0
       || baseName.rfind( "VJ2", 0 ) == 0 )
    return ProductKind::ViirsContainer;
  // DIMAP metadata file (SPOT 5 and later, Pléiades). The image files beside
  // it stay measurements; the XML is the product marker.
  if ( baseName.rfind( "DIM_", 0 ) == 0 && baseName.find( ".XML" ) != std::string::npos )
    return ProductKind::DimapProduct;
  const ProductKind named = namedSatelliteKind( baseName );
  if ( named != ProductKind::Unknown )
    return named;

  // Chinese L1A families (ADR 0157) — claimed before the generic fallback.
  const CnProductIdentity identity = cnIdentifyProduct( path );
  if ( identity.supported )
  {
    if ( identity.kindName == "gaofen_product" )
      return ProductKind::GaofenProduct;
    if ( identity.kindName == "gaofen3_sar_product" )
      return ProductKind::Gaofen3SarProduct;
    if ( identity.kindName == "gaofen4_product" )
      return ProductKind::Gaofen4Product;
    if ( identity.kindName == "gaofen5_product" )
      return ProductKind::Gaofen5Product;
    if ( identity.kindName == "cbers_product" )
      return ProductKind::CbersProduct;
    if ( identity.kindName == "zy3_product" )
      return ProductKind::Zy3Product;
    if ( identity.kindName == "zy1_product" )
      return ProductKind::Zy1Product;
    if ( identity.kindName == "hj_ccd_product" )
      return ProductKind::HjCcdProduct;
  }
  // A recognized Chinese family we deliberately do not adapt must not
  // silently degrade to GenericRaster: Unknown keeps the readProductMetadataAuto
  // refusal diagnosable (it reports the concrete reason).
  if ( identity.recognized )
    return ProductKind::Unknown;
  return ProductKind::GenericRaster;
}

const char *productKindName( ProductKind kind )
{
  switch ( kind )
  {
    case ProductKind::LandsatMtl: return "landsat_mtl";
    case ProductKind::Sentinel2Safe: return "sentinel2_safe";
    case ProductKind::Sentinel1Safe: return "sentinel1_safe";
    case ProductKind::ModisContainer: return "modis_container";
    case ProductKind::Sentinel3Safe: return "sentinel3_safe";
    case ProductKind::DimapProduct: return "dimap_product";
    case ProductKind::ViirsContainer: return "viirs_container";
    case ProductKind::Sentinel5P: return "sentinel5p_netcdf";
    case ProductKind::Sentinel6: return "sentinel6_netcdf";
    case ProductKind::AsterContainer: return "aster_hdf";
    case ProductKind::WorldViewProduct: return "worldview_product";
    case ProductKind::PlanetScopeProduct: return "planetscope_product";
    case ProductKind::PrismaContainer: return "prisma_product";
    case ProductKind::EnmapProduct: return "enmap_product";
    case ProductKind::Alos2Product: return "alos2_product";
    case ProductKind::Radarsat2Product: return "radarsat2_product";
    case ProductKind::GoesAbi: return "goes_abi";
    case ProductKind::FengyunProduct: return "fengyun_product";
    case ProductKind::HimawariProduct: return "himawari_product";
    case ProductKind::Icesat2Container: return "icesat2_h5";
    case ProductKind::EcostressContainer: return "ecostress_h5";
    case ProductKind::EmitContainer: return "emit_netcdf";
    case ProductKind::Jilin1Product: return "jilin1_product";
    case ProductKind::SuperViewProduct: return "superview_product";
    case ProductKind::GaofenProduct: return "gaofen_product";
    case ProductKind::Gaofen3SarProduct: return "gaofen3_sar_product";
    case ProductKind::Gaofen4Product: return "gaofen4_product";
    case ProductKind::Gaofen5Product: return "gaofen5_product";
    case ProductKind::CbersProduct: return "cbers_product";
    case ProductKind::Zy3Product: return "zy3_product";
    case ProductKind::Zy1Product: return "zy1_product";
    case ProductKind::HjCcdProduct: return "hj_ccd_product";
    case ProductKind::GenericRaster: return "generic_raster";
    case ProductKind::Unknown: break;
  }
  return "unknown";
}

std::string productKindDisplayName( ProductKind kind )
{
  switch ( kind )
  {
    case ProductKind::LandsatMtl: return "Landsat MTL scene";
    case ProductKind::Sentinel2Safe: return "Sentinel-2 SAFE product";
    case ProductKind::Sentinel1Safe: return "Sentinel-1 SAFE product";
    case ProductKind::ModisContainer: return "MODIS HDF container";
    case ProductKind::Sentinel3Safe: return "Sentinel-3 SAFE product";
    case ProductKind::DimapProduct: return "DIMAP optical product";
    case ProductKind::ViirsContainer: return "VIIRS HDF/NetCDF container";
    case ProductKind::Sentinel5P: return "Sentinel-5P TROPOMI NetCDF";
    case ProductKind::Sentinel6: return "Sentinel-6 radar altimeter product";
    case ProductKind::AsterContainer: return "ASTER HDF-EOS";
    case ProductKind::WorldViewProduct: return "WorldView / GeoEye product";
    case ProductKind::PlanetScopeProduct: return "PlanetScope product";
    case ProductKind::PrismaContainer: return "PRISMA hyperspectral product";
    case ProductKind::EnmapProduct: return "EnMAP hyperspectral product";
    case ProductKind::Alos2Product: return "ALOS-2 PALSAR-2 product";
    case ProductKind::Radarsat2Product: return "RADARSAT-2 product";
    case ProductKind::GoesAbi: return "GOES-R ABI NetCDF";
    case ProductKind::FengyunProduct: return "Fengyun FY-3/FY-4 product";
    case ProductKind::HimawariProduct: return "Himawari-8/9 AHI NetCDF";
    case ProductKind::Icesat2Container: return "ICESat-2 ATLAS HDF5";
    case ProductKind::EcostressContainer: return "ECOSTRESS HDF5";
    case ProductKind::EmitContainer: return "EMIT imaging spectrometer NetCDF";
    case ProductKind::Jilin1Product: return "Jilin-1 product";
    case ProductKind::SuperViewProduct: return "SuperView product";
    case ProductKind::GaofenProduct: return "Gaofen (GF-1/2/6, GF-7) L1A product";
    case ProductKind::Gaofen3SarProduct: return "Gaofen-3 (GF-3) SAR L1A product";
    case ProductKind::Gaofen4Product: return "Gaofen-4 (GF-4 PMI) geostationary L1A product";
    case ProductKind::Gaofen5Product: return "Gaofen-5 (GF-5 AHSI) hyperspectral L1A product";
    case ProductKind::CbersProduct: return "CBERS-4 L1A product (INPE sidecar generation)";
    case ProductKind::Zy3Product: return "Ziyuan-3 (ZY-3) L1A product";
    case ProductKind::Zy1Product: return "Ziyuan-1 02C (ZY-1 02C) L1A product";
    case ProductKind::HjCcdProduct: return "Huanjing (HJ-1A/1B, HJ-2A/B) CCD product";
    case ProductKind::GenericRaster: return "Generic raster";
    case ProductKind::Unknown: break;
  }
  return "Unknown";
}

ProductMetadata readProductMetadata( const std::string &path, ProductKind kind )
{
  switch ( kind )
  {
    case ProductKind::LandsatMtl:
      return readLandsatMtl( path );
    case ProductKind::Sentinel2Safe:
      return readSentinel2( path );
    case ProductKind::Sentinel1Safe:
      return readSentinel1( path );
    case ProductKind::ModisContainer:
      return readModis( path );
    case ProductKind::Sentinel3Safe:
      return readSentinel3( path );
    case ProductKind::DimapProduct:
      return readDimap( path );
    case ProductKind::ViirsContainer:
      return readViirs( path );
    case ProductKind::Sentinel5P:
    case ProductKind::Sentinel6:
    case ProductKind::AsterContainer:
    case ProductKind::WorldViewProduct:
    case ProductKind::PlanetScopeProduct:
    case ProductKind::PrismaContainer:
    case ProductKind::EnmapProduct:
    case ProductKind::Alos2Product:
    case ProductKind::Radarsat2Product:
    case ProductKind::GoesAbi:
    case ProductKind::FengyunProduct:
    case ProductKind::HimawariProduct:
    case ProductKind::Icesat2Container:
    case ProductKind::EcostressContainer:
    case ProductKind::EmitContainer:
    case ProductKind::Jilin1Product:
    case ProductKind::SuperViewProduct:
      return readNamedSatellite( path, kind );
    case ProductKind::GaofenProduct:
    case ProductKind::Gaofen3SarProduct:
    case ProductKind::Gaofen4Product:
    case ProductKind::Gaofen5Product:
    case ProductKind::Zy3Product:
    case ProductKind::Zy1Product:
    case ProductKind::HjCcdProduct:
    case ProductKind::CbersProduct:
    {
      const CnProductIdentity identity = cnIdentifyProduct( path );
      if ( identity.supported && identity.kindName == productKindName( kind ) )
        return readCnProductMetadata( path, identity );
      // The kind was forced but the path does not name that family: refuse
      // with the identity diagnosis instead of parsing the wrong product.
      Json::Value details;
      details["path"] = path;
      details["expected"] = productKindName( kind );
      details["reason"] = identity.reason.empty()
                            ? Json::Value( "path does not name this product family" )
                            : Json::Value( identity.reason );
      throw GeoError( ErrorCode::UnsupportedProduct,
                      "Path does not name the requested CN product family", details );
    }
    case ProductKind::GenericRaster:
    case ProductKind::Unknown:
      break;
  }
  Json::Value details;
  details["path"] = path;
  throw GeoError( ErrorCode::InvalidArgument, "No product adapter for this kind of source", details );
}

ProductMetadata readProductMetadataAuto( const std::string &path )
{
  const ProductKind kind = detectProductKind( path );
  if ( kind == ProductKind::Unknown || kind == ProductKind::GenericRaster )
  {
    Json::Value details;
    details["path"] = path;
    const CnProductIdentity identity = cnIdentifyProduct( path );
    if ( identity.recognized && !identity.supported && !identity.reason.empty() )
    {
      // Recognized Chinese family outside the adapted set: diagnosable
      // refusal, never a silent generic-raster fallback (DECISIONS D-01).
      details["reason"] = identity.reason;
      throw GeoError( ErrorCode::UnsupportedProduct,
                      "Chinese satellite product family is not adapted", details );
    }
    throw GeoError( ErrorCode::InvalidArgument, "No product adapter detected for source", details );
  }
  return readProductMetadata( path, kind );
}

void enrichWithProductMetadata( RasterMetadata &canonical, const ProductMetadata &product )
{
  // Canonical values already present win: the adapter is a fallback layer.
  if ( canonical.productId.empty() )
    canonical.productId = product.productId;
  if ( canonical.sensor.empty() )
    canonical.sensor = product.sensor;
  if ( canonical.platform.empty() )
    canonical.platform = product.platform;
  if ( canonical.processingLevel.empty() )
    canonical.processingLevel = product.processingLevel;
  if ( canonical.acquisitionTime.empty() )
    canonical.acquisitionTime = product.acquisitionTime;
  if ( canonical.radiometricState.empty() )
    canonical.radiometricState = product.radiometricState;
  if ( canonical.numericScale == 0.0 )
    canonical.numericScale = product.numericScale;
  if ( !canonical.hasCloudCover && product.hasCloudCover )
  {
    canonical.hasCloudCover = true;
    canonical.cloudCover = product.cloudCover;
  }
  if ( !canonical.hasGsd && product.hasResolution )
  {
    canonical.hasGsd = true;
    canonical.gsd = product.resolutionMeters;
  }
  if ( !product.polarizations.empty() )
  {
    std::string joined;
    for ( const std::string &pol : product.polarizations )
    {
      if ( !joined.empty() )
        joined += ",";
      joined += pol;
    }
    canonical.metadata["sar:polarizations"] = joined;
  }
  if ( !product.orbitDirection.empty() )
    canonical.metadata["sar:orbit_direction"] = product.orbitDirection;
  if ( !product.instrumentMode.empty() )
    canonical.metadata["sar:instrument_mode"] = product.instrumentMode;
  if ( !product.modality.empty() )
    canonical.metadata["modality"] = product.modality;
}

std::string productBandRole( ProductKind kind, const std::string &bandName )
{
  if ( kind == ProductKind::Sentinel2Safe )
  {
    const BandRoleMapping *mapping = findBand( kSentinel2Bands, bandName );
    return mapping ? mapping->role : std::string();
  }
  if ( kind == ProductKind::LandsatMtl )
  {
    const BandRoleMapping *mapping = findBand( kLandsatBands, bandName );
    return mapping ? mapping->role : std::string();
  }
  if ( kind == ProductKind::Sentinel1Safe )
  {
    // SAR polarizations share the canonical string vocabulary; wavelength
    // is meaningless and stays unset.
    const BandRoleMapping *mapping = findBand( kSentinel2Bands, bandName );
    return mapping && mapping->wavelengthNm <= 0.0 ? mapping->role : std::string();
  }
  return std::string();
}

std::string productLandsatBandRole( const std::string &sensorId, const std::string &bandName )
{
  const std::string upper = upperAscii( sensorId );
  if ( upper.find( "ETM" ) != std::string::npos || upper.find( "TM" ) != std::string::npos )
  {
    const BandRoleMapping *mapping = findBand( kLandsatLegacyBands, bandName );
    return mapping ? mapping->role : std::string();
  }
  const BandRoleMapping *mapping = findBand( kLandsatBands, bandName );
  return mapping ? mapping->role : std::string();
}

bool productBandWavelengthNm( ProductKind kind, const std::string &bandName, double &wavelengthNm )
{
  return productBandWavelengthNm( kind, bandName, std::string(), wavelengthNm );
}

bool productBandWavelengthNm( ProductKind kind, const std::string &bandName,
                              const std::string &sensorId, double &wavelengthNm )
{
  const BandRoleMapping *mapping = nullptr;
  if ( kind == ProductKind::Sentinel2Safe )
    mapping = findBand( kSentinel2Bands, bandName );
  else if ( kind == ProductKind::LandsatMtl )
  {
    // F-S-geospatial-08-05 (#2162): TM/ETM+ products must not inherit OLI
    // wavelengths — a thermal B6 would report 1610 nm.
    const std::string upper = upperAscii( sensorId );
    const bool legacy = upper.find( "ETM" ) != std::string::npos
                        || upper.find( "TM" ) != std::string::npos;
    mapping = legacy ? findBand( kLandsatLegacyBands, bandName )
                     : findBand( kLandsatBands, bandName );
  }
  if ( !mapping || mapping->wavelengthNm <= 0.0 )
    return false; // roles without a declared centre wavelength carry none
  wavelengthNm = mapping->wavelengthNm;
  return true;
}

} // namespace sicnu::geo
