/***************************************************************************
  geospatial/probe/probe.cpp
  Remote Sensing I/O Foundation 5.0 — unified probe / sniff / open contract.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/probe/probe.h"

#include "geospatial/cog/cog_validator.h"
#include "geospatial/gdal_guard.h"
#include "geospatial/metadata/canonical_metadata.h"

#include "platform/portable.h"

#include <cpl_conv.h>
#include <gdal.h>

#include <algorithm>
#include <cstring>
#include <fstream>

namespace sicnu::geo
{

namespace
{

void note( Json::Value &diagnostics, const char *stage, const std::string &message )
{
  Json::Value entry;
  entry["stage"] = stage;
  entry["note"] = message;
  diagnostics.append( entry );
}

bool headStartsWith( const std::vector<char> &head, const char *magic, std::size_t length )
{
  if ( head.size() < length )
    return false;
  return std::memcmp( head.data(), magic, length ) == 0;
}

/// Unambiguous binary byte-signature families and their format profile. Zip,
/// JSON, XML and plain text are containers/textual shapes rather than one
/// geospatial driver family, so they intentionally have no mapping here.
const FormatProfile *profileForSignature( FileSignature signature )
{
  const FormatRegistry &registry = FormatRegistry::instance();
  switch ( signature )
  {
    case FileSignature::Tiff:
    case FileSignature::BigTiff:
      return registry.find( "GeoTIFF" );
    case FileSignature::Gpkg:
      return registry.find( "GeoPackage" );
    case FileSignature::Hdf5:
    case FileSignature::Hdf4:
      return registry.find( "HDF" );
    case FileSignature::Netcdf:
      return registry.find( "NetCDF" );
    default:
      return nullptr;
  }
}

} // namespace

const char *probeStageName( ProbeStage stage )
{
  switch ( stage )
  {
    case ProbeStage::Uri: return "uri";
    case ProbeStage::Signature: return "signature";
    case ProbeStage::GdalDriver: return "gdal_driver";
    case ProbeStage::ProductAdapter: return "product_adapter";
    case ProbeStage::Metadata: return "metadata";
    case ProbeStage::None: break;
  }
  return "none";
}

const char *fileSignatureName( FileSignature signature )
{
  switch ( signature )
  {
    case FileSignature::Tiff: return "tiff";
    case FileSignature::BigTiff: return "bigtiff";
    case FileSignature::Zip: return "zip";
    case FileSignature::Gpkg: return "gpkg_sqlite";
    case FileSignature::Hdf5: return "hdf5";
    case FileSignature::Hdf4: return "hdf4";
    case FileSignature::Netcdf: return "netcdf_classic";
    case FileSignature::Json: return "json";
    case FileSignature::Xml: return "xml";
    case FileSignature::PlainText: return "text";
    case FileSignature::Unknown: break;
  }
  return "unknown";
}

FileSignature classifySignature( const std::vector<char> &head )
{
  // TIFF little/big endian; BigTIFF uses version 43 ("+" / 0x2b). Magic
  // lengths are explicit — strlen would stop at the embedded NUL and make
  // BigTIFF undetectable.
  if ( headStartsWith( head, "II*\0", 4 ) || headStartsWith( head, "MM\0*", 4 ) )
    return FileSignature::Tiff;
  if ( headStartsWith( head, "II+\0", 4 ) || headStartsWith( head, "MM\0+", 4 ) )
    return FileSignature::BigTiff;
  if ( headStartsWith( head, "PK\x03\x04", 4 ) || headStartsWith( head, "PK\x05\x06", 4 ) )
    return FileSignature::Zip;
  if ( headStartsWith( head, "SQLite format 3", 15 ) )
    return FileSignature::Gpkg;
  if ( headStartsWith( head, "\x89HDF\r\n\x1a\n", 8 ) )
    return FileSignature::Hdf5;
  if ( head.size() >= 4 && static_cast<unsigned char>( head[0] ) == 0x0e &&
       static_cast<unsigned char>( head[1] ) == 0x03 &&
       static_cast<unsigned char>( head[2] ) == 0x13 &&
       static_cast<unsigned char>( head[3] ) == 0x01 )
    return FileSignature::Hdf4;
  if ( headStartsWith( head, "CDF\x01", 4 ) || headStartsWith( head, "CDF\x02", 4 ) )
    return FileSignature::Netcdf;

  // Text-ish families: scan the head for a BOM or printable dominance.
  bool printable = !head.empty();
  for ( const char c : head )
  {
    const unsigned char byte = static_cast<unsigned char>( c );
    if ( byte != '\t' && byte != '\n' && byte != '\r' && ( byte < 0x20 || byte == 0x7f ) )
    {
      printable = false;
      break;
    }
  }
  if ( !printable )
    return FileSignature::Unknown;

  const std::string text( head.begin(), head.end() );
  const auto firstNonSpace = text.find_first_not_of( " \t\r\n" );
  if ( firstNonSpace != std::string::npos )
  {
    if ( text[firstNonSpace] == '{' || text[firstNonSpace] == '[' )
      return FileSignature::Json;
    if ( text[firstNonSpace] == '<' )
      return FileSignature::Xml;
  }
  return FileSignature::PlainText;
}

Json::Value FormatDescriptor::toJson() const
{
  Json::Value json;
  json["profileId"] = profileId;
  json["displayName"] = displayName;
  json["driver"] = driverName;
  json["certification"] =
    certification == Certification::Certified ? "certified"
    : certification == Certification::Accessible ? "accessible" : "unsupported";
  json["driverAvailable"] = driverAvailable;
  return json;
}

Json::Value ProductDescriptor::toJson() const
{
  Json::Value json;
  json["kind"] = productKindName( kind );
  json["family"] = family;
  return json;
}

namespace {
// F-S-geospatial-07-03 (#2162): credential-bearing URLs must not reach tool
// or CLI output; scrub the userinfo segment (scheme://user:pass@ → scheme://).
std::string withoutUrlCredentials( const std::string &value )
{
  const std::size_t schemeEnd = value.find( "://" );
  if ( schemeEnd == std::string::npos )
    return value;
  const std::size_t at = value.find( '@', schemeEnd + 3 );
  const std::size_t slash = value.find( '/', schemeEnd + 3 );
  if ( at == std::string::npos || ( slash != std::string::npos && at > slash ) )
    return value;
  const std::size_t colon = value.find( ':', schemeEnd + 3 );
  if ( colon == std::string::npos || colon > at )
    return value; // scheme://user@host — no password part
  return value.substr( 0, schemeEnd + 3 ) + "[REDACTED]@" + value.substr( at + 1 );
}
} // namespace

Json::Value ProbeResult::toJson() const
{
  Json::Value json;
  json["path"] = withoutUrlCredentials( path );
  json["display_path"] = withoutUrlCredentials( displayPath );
  json["resource_kind"] = resourceKindName( resourceKind );
  json["decided_by"] = probeStageName( decidedBy );
  json["signature"] = fileSignatureName( signature );
  json["format"] = format.toJson();
  json["product"] = product.toJson();
  json["is_cog"] = isCog;
  json["diagnostics"] = diagnostics;
  if ( !metadata.isNull() )
    json["metadata"] = metadata;
  return json;
}

ProbeResult probeResource( const std::string &path, const ProbeOptions &options )
{
  ProbeResult result;
  ensureGdalRegistered();

  // ---- Stage 1: URI classification ---------------------------------------
  const ResourceUri uri = ResourceUri::parse( path );
  result.path = path;
  result.displayPath = uri.display();
  result.resourceKind = uri.kind;
  if ( uri.kind == ResourceKind::Invalid )
  {
    throw GeoError( ErrorCode::NotFound, "resource does not exist: " + uri.display(),
                    uri.parseReason.empty() ? Json::Value() : Json::Value( uri.parseReason ) );
  }
  result.decidedBy = ProbeStage::Uri;
  note( result.diagnostics, probeStageName( ProbeStage::Uri ),
        std::string( "classified as " ) + resourceKindName( uri.kind ) );

  // ---- Stage 2: signature sniff (local payload, bounded) ------------------
  std::vector<char> head;
  if ( options.includeSignature && uri.isLocalPayload() )
  {
    const std::string payload = uri.embeddedLocalPath().empty() ? uri.canonical()
                                                                : uri.embeddedLocalPath();
    // swarm-review GEO-6: open through the wide-char filesystem path — a
    // narrow std::ifstream on Windows cannot address non-ANSI (Chinese)
    // directories and fails silently (same fix as product_adapters.cpp).
    std::ifstream in( sicnu::portable::pathFromUtf8( payload ), std::ios::binary );
    if ( in )
    {
      const int boundedBytes = std::clamp( options.maxSignatureBytes, 0, 1024 * 1024 );
      head.resize( static_cast<std::size_t>( boundedBytes ) );
      in.read( head.data(), head.size() );
      head.resize( static_cast<std::size_t>( in.gcount() ) );
      result.signature = classifySignature( head );
      note( result.diagnostics, probeStageName( ProbeStage::Signature ),
            std::string( "signature " ) + fileSignatureName( result.signature ) );
    }
  }

  // ---- Stage 3: GDAL identify/open ---------------------------------------
  // A specific product adapter (Landsat MTL / S2 SAFE / S1 SAFE / MODIS)
  // claims sidecar files (.txt/.xml) and directories (.SAFE) that no GDAL
  // driver can identify — those skip the GDAL stage entirely; "GDAL cannot
  // identify" must never mask a valid product answer.
  // #809: remote identification/open/inspection can hit the network —
  // bound it. Thread-local config so the limits never leak into other
  // threads; the previous values (if any) are restored on scope exit.
  // Applied around the GDAL stage AND the stage-5 metadata re-open.
  const bool nestedPayload =
    uri.kind == ResourceKind::VsiVirtual || uri.kind == ResourceKind::Subdataset;
  const bool remoteResource =
    uri.kind == ResourceKind::VsiRemote || uri.kind == ResourceKind::RemoteHttp ||
    // #2121: embeddedLocalPath() is empty exactly when a VSI/subdataset
    // payload carries a remote spelling at any nesting depth (/vsizip//
    // vsicurl/, NETCDF:"/vsis3/..."), so those need the same #809 bound.
    ( nestedPayload && uri.embeddedLocalPath().empty() );
  struct ScopedHttpConfig
  {
    const char *keys[4];
    const char *oldValues[4];
    int count = 0;
    ScopedHttpConfig()
    {
      keys[0] = "GDAL_HTTP_TIMEOUT";
      // swarm-review GEO-5: the config option is GDAL_HTTP_CONNECTTIMEOUT (no
      // underscore between CONNECT and TIMEOUT — see the stage-3 fallback
      // below, which spelled it right); the misspelled key was silently
      // ignored by GDAL, leaving #809's connect budget unbounded.
      keys[1] = "GDAL_HTTP_CONNECTTIMEOUT";
      keys[2] = "GDAL_HTTP_MAX_RETRY";
      keys[3] = "GDAL_HTTP_RETRY_DELAY";
    }
    void set( const char *key, const std::string &value )
    {
      oldValues[count] = CPLGetConfigOption( key, nullptr );
      CPLSetThreadLocalConfigOption( key, value.c_str() );
      ++count;
    }
    ~ScopedHttpConfig()
    {
      for ( int i = 0; i < count; ++i )
        CPLSetThreadLocalConfigOption( keys[i], oldValues[i] );
    }
  } httpScope;
  // Clamp to >= 1 s: a 0/negative timeout would disable the bound (#809 review).
  const int httpTimeoutSeconds = std::max( 1, options.httpTimeoutSeconds );
  if ( remoteResource )
  {
    httpScope.set( "GDAL_HTTP_TIMEOUT", std::to_string( httpTimeoutSeconds ) );
    httpScope.set( "GDAL_HTTP_CONNECTTIMEOUT", std::to_string( httpTimeoutSeconds ) );
    httpScope.set( "GDAL_HTTP_MAX_RETRY", "2" );
    httpScope.set( "GDAL_HTTP_RETRY_DELAY", "1" );
  }

  const bool gdalCandidate = uri.kind != ResourceKind::StacAsset &&
                             uri.kind != ResourceKind::InMemory &&
                             uri.kind != ResourceKind::VirtualDataset;
  ProductKind claimedKind = ProductKind::Unknown;
  if ( options.includeProduct )
    claimedKind = detectProductKind( path );
  const bool specificProductClaim =
    claimedKind != ProductKind::Unknown && claimedKind != ProductKind::GenericRaster;

  const std::string gdalPath = uri.gdalOpenTarget();
  if ( gdalCandidate && !specificProductClaim )
  {
    QuietCplErrors quiet;
    GDALDriverH driver = nullptr;
    // #809: remote identification/open can hit the network — the bounds
    // were applied by httpScope above.
    // Identify is metadata-only; open confirms the driver can really serve it.
    driver = GDALIdentifyDriverEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_VECTOR, nullptr, nullptr );
    if ( driver == nullptr && remoteResource )
    {
      // Identification of remote resources can require network round trips
      // that Identify skips for some drivers; fall back to a read-only open
      // (still metadata-only — no pixel access). The fallback runs under the
      // DECLARED timeout and restores the scope's values afterwards — the
      // old hardcoded reset to nullptr dropped #809's bound for the rest of
      // the probe (stage-5 metadata re-open included).
      const std::string savedTimeout = CPLGetConfigOption( "GDAL_HTTP_TIMEOUT", "" );
      const std::string savedConnect = CPLGetConfigOption( "GDAL_HTTP_CONNECTTIMEOUT", "" );
      const std::string timeoutText = std::to_string( httpTimeoutSeconds );
      CPLSetThreadLocalConfigOption( "GDAL_HTTP_TIMEOUT", timeoutText.c_str() );
      CPLSetThreadLocalConfigOption( "GDAL_HTTP_CONNECTTIMEOUT", timeoutText.c_str() );
      GDALDatasetH dataset = GDALOpenEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_VECTOR | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
      CPLSetThreadLocalConfigOption( "GDAL_HTTP_TIMEOUT",
                                     savedTimeout.empty() ? nullptr : savedTimeout.c_str() );
      CPLSetThreadLocalConfigOption( "GDAL_HTTP_CONNECTTIMEOUT",
                                     savedConnect.empty() ? nullptr : savedConnect.c_str() );
      if ( dataset )
      {
        driver = GDALGetDatasetDriver( dataset );
        GDALClose( dataset );
      }
    }

    if ( driver != nullptr )
    {
      result.format.driverName = GDALGetDriverShortName( driver );
      result.format.displayName = GDALGetDriverLongName( driver ) ? GDALGetDriverLongName( driver ) : "";
      result.decidedBy = ProbeStage::GdalDriver;
      note( result.diagnostics, probeStageName( ProbeStage::GdalDriver ),
            "driver " + result.format.driverName );

      // Profile lookup: by path extension first, then by driver membership.
      const FormatRegistry &registry = FormatRegistry::instance();
      const FormatProfile *profile = registry.profileForPath( gdalPath );
      bool matchedByDriver = false;
      if ( profile )
      {
        for ( const std::string &name : profile->driverNames )
        {
          if ( name == result.format.driverName )
          {
            matchedByDriver = true;
            break;
          }
        }
      }
      if ( !profile || !matchedByDriver )
      {
        profile = nullptr;
        // Fall back: first profile whose driver list contains this driver.
        for ( const FormatProfile &candidate : registry.profiles() )
        {
          for ( const std::string &name : candidate.driverNames )
          {
            if ( name == result.format.driverName )
            {
              profile = registry.find( candidate.id );
              matchedByDriver = true;
              break;
            }
          }
          if ( matchedByDriver )
            break;
        }
      }
      if ( profile )
      {
        result.format.profileId = profile->id;
        result.format.displayName = profile->displayName;
        result.format.certification = profile->certification;
        result.format.driverAvailable = registry.driverAvailable( *profile );
      }
      else
      {
        result.format.driverAvailable = true;
      }

      // Structural COG verdict: the read-only "COG" driver only accepts
      // conformant Cloud Optimized GeoTIFFs — never a name check.
      if ( result.format.driverName == "COG" )
      {
        result.isCog = true;
      }
      else if ( result.format.driverName == "GTiff" )
      {
        try
        {
          const CogValidationReport report = validateCog( gdalPath );
          result.isCog = report.isCog;
        }
        catch ( const GeoError &error )
        {
          // A file the validator cannot open (truncated/corrupt) is simply
          // not a COG; the corruption itself is reported by the caller's
          // error path or stays a probe note.
          result.isCog = false;
          note( result.diagnostics, probeStageName( ProbeStage::GdalDriver ),
                std::string( "COG validation skipped: " ) + error.what() );
        }
      }

      // Identify matches on signature alone; confirm the driver can actually
      // serve the dataset before calling it a usable format (a truncated TIFF
      // carries the magic but no servable IFD → CorruptData). Remote sources
      // skip the confirmation open: a transient network failure must not be
      // reported as corruption.
      if ( !uri.isRemote() && uri.isLocalPayload() )
      {
        GDALDatasetH confirm = GDALOpenEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_VECTOR | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
        if ( confirm == nullptr )
          throw GeoError( ErrorCode::CorruptData,
                          "signature " + std::string( fileSignatureName( result.signature ) ) +
                            " present but the dataset cannot be opened: " + uri.display() );
        GDALClose( confirm );
      }
    }
    else if ( result.signature == FileSignature::Unknown && !uri.isLocalPayload() )
    {
      throw GeoError( ErrorCode::OpenFailed, "GDAL cannot identify the resource: " + uri.display() );
    }
    else if ( result.signature != FileSignature::Unknown )
    {
      // A known binary signature family whose driver is absent from this
      // GDAL build is unsupported, not corrupt. Corruption is only the
      // answer when the needed driver exists but still refuses the bytes.
      if ( const FormatProfile *profile = profileForSignature( result.signature ) )
      {
        if ( !FormatRegistry::instance().driverAvailable( *profile ) )
        {
          Json::Value details;
          details["signature"] = fileSignatureName( result.signature );
          details["profile"] = profile->id;
          throw GeoError( ErrorCode::UnsupportedFormat,
                          "signature " + std::string( fileSignatureName( result.signature ) ) +
                            " requires a GDAL driver unavailable in this build: " + uri.display(),
                          details );
        }
      }
      throw GeoError( ErrorCode::CorruptData,
                      "signature " + std::string( fileSignatureName( result.signature ) ) +
                        " present but GDAL cannot open: " + uri.display() );
    }
    else if ( uri.isLocalPayload() )
    {
      // A local payload neither claimed by GDAL nor recognized by signature
      // is not a successful empty probe: identification failed, typed.
      throw GeoError( ErrorCode::OpenFailed, "GDAL cannot identify the resource: " + uri.display() );
    }
    else
    {
      note( result.diagnostics, probeStageName( ProbeStage::GdalDriver ),
            "no GDAL driver claims this resource" );
    }
  }

  // ---- Stage 4: product adapter ------------------------------------------
  if ( options.includeProduct )
  {
    const ProductKind kind = claimedKind;
    result.product.kind = kind;
    result.product.family = productKindDisplayName( kind );
    if ( kind != ProductKind::Unknown && kind != ProductKind::GenericRaster )
    {
      // A specific adapter claimed the path — that outranks the format-only
      // decision; a GenericRaster fallback is reported but never "decides".
      result.decidedBy = ProbeStage::ProductAdapter;
      note( result.diagnostics, probeStageName( ProbeStage::ProductAdapter ),
            "product " + result.product.family );
    }
  }

  // ---- Stage 5: (optional) lazy metadata ---------------------------------
  // httpScope (#809) is still alive here: the inspection re-opens remote
  // resources and must inherit the bounded timeout/retry config.
  if ( options.includeMetadata && gdalCandidate && !result.format.driverName.empty() )
  {
    try
    {
      const Json::Value metadata = inspectAny( gdalPath );
      result.metadata = metadata;
      note( result.diagnostics, probeStageName( ProbeStage::Metadata ),
            "metadata inspected lazily" );
    }
    catch ( const GeoError &error )
    {
      note( result.diagnostics, probeStageName( ProbeStage::Metadata ),
            std::string( "metadata inspection skipped: " ) + error.what() );
    }
  }

  return result;
}

} // namespace sicnu::geo
