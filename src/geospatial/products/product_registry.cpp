/***************************************************************************
  geospatial/products/product_registry.cpp
  Remote Sensing I/O Foundation 5.0 — product adapter registry, constituent
  asset enumeration and completeness verdicts (ADR 0137).
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/products/product_registry.h"

#include "geospatial/products/cn_product_adapters.h"

#include "geospatial/gdal_guard.h"
#include "geospatial/util/resource_uri.h"

#include <cpl_conv.h>
#include <gdal.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include "platform/portable.h"

namespace sicnu::geo
{

namespace fs = std::filesystem;

namespace
{

std::string baseNameOf( const std::string &path )
{
  const std::size_t slash = path.find_last_of( "/\\" );
  return slash == std::string::npos ? path : path.substr( slash + 1 );
}

std::string parentOf( const std::string &path )
{
  const std::size_t slash = path.find_last_of( "/\\" );
  return slash == std::string::npos ? std::string() : path.substr( 0, slash );
}

std::string joinPath( const std::string &base, const std::string &name )
{
  if ( base.empty() )
    return name;
  const char last = base.back();
  if ( last == '/' || last == '\\' )
    return base + name;
  return base + "/" + name;
}

bool existsLocal( const std::string &path )
{
  std::error_code ec;
  return fs::exists( sicnu::portable::pathFromUtf8( path ), ec );
}

bool isDirectoryLocal( const std::string &path )
{
  std::error_code ec;
  return fs::is_directory( sicnu::portable::pathFromUtf8( path ), ec );
}

/// FILE_NAME_* values are scene-relative. An absolute path, a ".." segment,
/// or a VSI/remote spelling must never be joined: exists() follows ".." and
/// symlinks, and the joined path would be published as an asset.
bool landsatDeclaredNameEscapesScene( const std::string &fileName )
{
  if ( fileName.find( "://" ) != std::string::npos )
    return true;
  if ( fileName.size() >= 4 && ( fileName[0] == '/' || fileName[0] == '\\' ) )
  {
    const auto fold = []( unsigned char c ) {
      return static_cast<char>( std::tolower( c ) );
    };
    if ( fold( static_cast<unsigned char>( fileName[1] ) ) == 'v' &&
         fold( static_cast<unsigned char>( fileName[2] ) ) == 's' &&
         fold( static_cast<unsigned char>( fileName[3] ) ) == 'i' )
      return true;
  }
  if ( sicnu::portable::pathFromUtf8( fileName ).is_absolute() )
    return true;
  std::size_t begin = 0;
  for ( std::size_t i = 0; i <= fileName.size(); ++i )
  {
    if ( i == fileName.size() || fileName[i] == '/' || fileName[i] == '\\' )
    {
      if ( i - begin == 2 && fileName[begin] == '.' && fileName[begin + 1] == '.' )
        return true;
      begin = i + 1;
    }
  }
  return false;
}

/// True only when the canonical file (symlinks resolved) sits strictly inside
/// the canonical scene directory. A path we cannot prove is inside is refused.
bool canonicalPathIsInsideDirectory( const std::string &directory, const std::string &candidate )
{
  const std::string sceneText = directory.empty() ? std::string( "." ) : directory;
  std::error_code sceneError;
  const fs::path scene =
    fs::weakly_canonical( sicnu::portable::pathFromUtf8( sceneText ), sceneError );
  if ( sceneError || scene.empty() )
    return false;
  std::error_code candidateError;
  const fs::path file =
    fs::weakly_canonical( sicnu::portable::pathFromUtf8( candidate ), candidateError );
  if ( candidateError || file.empty() )
    return false;
  const fs::path relative = file.lexically_relative( scene );
  if ( relative.empty() || relative == "." || relative.is_absolute() )
    return false;
  for ( const fs::path &part : relative )
  {
    if ( part == ".." )
      return false;
  }
  return true;
}

/// Bounded single-level directory listing (product directories are small;
/// the bound keeps a pathological listing from ballooning the report).
/// Paths are returned as UTF-8 (the foundation's path encoding contract).
std::vector<std::string> listDirectory( const std::string &dir, int maxEntries = 4096 )
{
  std::vector<std::string> names;
  std::error_code ec;
  fs::directory_iterator it( sicnu::portable::pathFromUtf8( dir ), ec );
  if ( ec )
    return names;
  for ( fs::directory_iterator end; it != end && static_cast<int>( names.size() ) < maxEntries; it.increment( ec ) )
  {
    if ( ec )
      break;
    const std::u8string u8 = it->path().generic_u8string();
    names.emplace_back( reinterpret_cast<const char *>( u8.data() ), u8.size() );
  }
  return names;
}

std::string lowerAscii( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  [] ( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return text;
}

std::string trimText( const std::string &text )
{
  std::size_t begin = 0;
  std::size_t end = text.size();
  while ( begin < end && std::isspace( static_cast<unsigned char>( text[begin] ) ) )
    ++begin;
  while ( end > begin && std::isspace( static_cast<unsigned char>( text[end - 1] ) ) )
    --end;
  return text.substr( begin, end - begin );
}

/// Sentinel-2 band id from an image file name. L2A names carry a trailing
/// resolution token ("T33UUU_..._B02_10m.jp2") — the band id is the token
/// before it; L1C names end with the band id ("..._B02.jp2").
std::string s2BandIdFromName( const std::string &fileName )
{
  const std::string stem = baseNameOf( fileName );
  const std::size_t dot = stem.rfind( '.' );
  const std::string core = dot == std::string::npos ? stem : stem.substr( 0, dot );
  std::size_t lastUnderscore = core.rfind( '_' );
  if ( lastUnderscore == std::string::npos )
    return core;
  std::string token = core.substr( lastUnderscore + 1 );
  if ( token == "10m" || token == "20m" || token == "60m" )
  {
    const std::size_t previous = core.rfind( '_', lastUnderscore - 1 );
    if ( previous == std::string::npos )
      return token;
    return core.substr( previous + 1, lastUnderscore - previous - 1 );
  }
  return token;
}

/// Declared Sentinel-2 resolution by band id (L1C flat layout convention);
/// L2A folder-derived values take precedence when present.
bool s2BandIdResolution( const std::string &bandId, double &resolution )
{
  static const struct
  {
    const char *id;
    double meters;
  } kResolutions[] = {
    { "B01", 60 }, { "B09", 60 }, { "B10", 60 },
    { "B02", 10 }, { "B03", 10 }, { "B04", 10 }, { "B08", 10 },
    { "B05", 20 }, { "B06", 20 }, { "B07", 20 }, { "B8A", 20 },
    { "B11", 20 }, { "B12", 20 }, { "SCL", 20 }, { "AOT", 20 }, { "WVP", 10 },
  };
  for ( const auto &entry : kResolutions )
  {
    if ( bandId == entry.id )
    {
      resolution = entry.meters;
      return true;
    }
  }
  return false;
}

bool s2IsMaskId( const std::string &bandId )
{
  return bandId.rfind( "MSK", 0 ) == 0 || bandId == "SCL" || bandId == "AOT" || bandId == "WVP";
}

bool s2IsVisualId( const std::string &bandId )
{
  return bandId == "TCI";
}

std::string upperOf( const std::string &text )
{
  std::string out = text;
  std::transform( out.begin(), out.end(), out.begin(),
                  [] ( unsigned char c ) { return static_cast<char>( std::toupper( c ) ); } );
  return out;
}

/// The `.SAFE` directory component, skipping a trailing `manifest.safe`.
/// Empty when the path does not name a SAFE directory. Kept in step with
/// product_adapters.cpp: identity is this component, not a substring.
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

/// `S1A_…` / `S2B_…` at the start of the SAFE name. `S1` does not match
/// `S10_…`, `S1EXTRA`, or `XS1A_…`, and `S3` is not a Sentinel-1 id.
bool sentinelMissionToken( const std::string &component, char mission )
{
  if ( component.size() < 3 || component[0] != 'S' || component[1] != mission )
    return false;
  if ( !std::isalpha( static_cast<unsigned char>( component[2] ) ) )
    return false;
  return component.size() == 3 || !std::isalnum( static_cast<unsigned char>( component[3] ) );
}

/// Landsat Collection band-role classification by file name.
ProductAsset landsatAssetFromName( const std::string &path, const std::string &sensorId )
{
  ProductAsset asset;
  asset.path = path;
  const std::string name = baseNameOf( path );
  const std::string upper = upperOf( name );
  const std::size_t dot = upper.rfind( '.' );
  const std::string stem = dot == std::string::npos ? upper : upper.substr( 0, dot );

  if ( upper.find( ".TIF" ) != std::string::npos || upper.find( ".TIFF" ) != std::string::npos )
  {
    // QA masks: QA_PIXEL, QA_RADSAT, MSK_CLD/PSN/OCI...
    if ( upper.find( "QA_" ) != std::string::npos || upper.find( "MSK_" ) != std::string::npos ||
         upper.find( "_BQA" ) != std::string::npos )
    {
      asset.role = "mask";
      asset.nativeBandName = stem;
      asset.bandRole = productLandsatBandRole( sensorId, "QA" );
      return asset;
    }
    // Surface temperature (Collection 2: *_ST_B10.TIF) — the thermal band.
    if ( upper.find( "_ST_B" ) != std::string::npos )
    {
      asset.role = "measurement";
      asset.nativeBandName = stem;
      asset.bandRole = productLandsatBandRole( sensorId, "B10" );
      return asset;
    }
    // Optical/pan bands: *_B1.._B11
    const std::size_t bandUnderscore = stem.rfind( "_B" );
    if ( bandUnderscore != std::string::npos )
    {
      const std::string bandName = stem.substr( bandUnderscore + 1 );
      asset.role = "measurement";
      asset.nativeBandName = bandName;
      asset.bandRole = productLandsatBandRole( sensorId, bandName );
      return asset;
    }
  }

  if ( upper.find( ".JPG" ) != std::string::npos || upper.find( ".JPEG" ) != std::string::npos )
  {
    asset.role = "browse";
    asset.nativeBandName = stem;
    return asset;
  }

  asset.role = "metadata";
  asset.nativeBandName = stem;
  return asset;
}

} // namespace

// ---------------------------------------------------------------------------
// JSON plumbing
// ---------------------------------------------------------------------------

Json::Value ProductAsset::toJson() const
{
  Json::Value json;
  json["path"] = path;
  json["role"] = role;
  json["band"] = nativeBandName;
  json["band_role"] = bandRole;
  if ( hasWavelength )
    json["wavelength_nm"] = wavelengthNm;
  if ( hasResolution )
    json["resolution_m"] = resolutionMeters;
  return json;
}

const char *productCompletenessName( ProductCompleteness completeness )
{
  switch ( completeness )
  {
    case ProductCompleteness::Complete: return "complete";
    case ProductCompleteness::PartialReadable: return "partial_readable";
    case ProductCompleteness::Invalid: return "invalid";
    case ProductCompleteness::UnsupportedVersion: return "unsupported_version";
  }
  return "unknown";
}

Json::Value ProductAssets::toJson() const
{
  Json::Value json;
  json["kind"] = productKindName( kind );
  json["adapter"] = adapterId;
  json["product_id"] = productId;
  json["completeness"] = productCompletenessName( completeness );
  Json::Value missing( Json::arrayValue );
  for ( const std::string &name : missingConstituents )
    missing.append( name );
  json["missing"] = missing;
  Json::Value assetList( Json::arrayValue );
  for ( const ProductAsset &asset : assets )
    assetList.append( asset.toJson() );
  json["assets"] = assetList;
  json["metadata"] = metadata.toJson();
  json["notes"] = notes;
  return json;
}

// ---------------------------------------------------------------------------
// Landsat adapter
// ---------------------------------------------------------------------------

namespace
{

class LandsatAdapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "landsat_mtl"; }
    ProductKind kind() const override { return ProductKind::LandsatMtl; }

    bool accepts( const std::string &path ) const override
    {
      const std::string upper = upperOf( path );
      // Only the KEY = VALUE text form is claimed. The official USGS
      // Collection-2 delivery also ships `*_MTL.XML`, which is XML — this
      // adapter has no XML parser, so claiming it produced a "Complete"
      // product with zero measurement assets and a preflight verdict of
      // Importable for a file with no readable pixels (F-S-geospatial-08-01).
      if ( upper.find( "_MTL.TXT" ) != std::string::npos )
        return true;
      // Directory form: a scene dir with exactly one *_MTL.txt child.
      if ( isDirectoryLocal( path ) )
      {
        for ( const std::string &entry : listDirectory( path, 64 ) )
        {
          if ( upperOf( baseNameOf( entry ) ).find( "_MTL.TXT" ) != std::string::npos )
            return true;
        }
      }
      return false;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::LandsatMtl;
      result.adapterId = id();

      // Locate the MTL.
      std::string mtlPath = isDirectoryLocal( path ) ? std::string() : path;
      std::string root = isDirectoryLocal( path ) ? path : parentOf( path );
      if ( mtlPath.empty() )
      {
        for ( const std::string &entry : listDirectory( root, 64 ) )
        {
          if ( upperOf( baseNameOf( entry ) ).find( "_MTL.TXT" ) != std::string::npos )
          {
            mtlPath = entry;
            break;
          }
        }
      }
      if ( mtlPath.empty() || !existsLocal( mtlPath ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "*_MTL.txt" );
        result.notes["reason"] = "MTL metadata file not found";
        return result;
      }

      // parseLandsatMtlKeys opens and parses the MTL itself; an empty map
      // means unreadable or unparseable (both are Invalid, never guessed).
      const std::map<std::string, std::string> keys = parseLandsatMtlKeys( mtlPath );
      if ( keys.empty() )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( mtlPath ) + " (unparseable)" );
        return result;
      }
      const std::string sensorId =
        keys.count( "SENSOR_ID" ) ? keys.at( "SENSOR_ID" ) : std::string();

      // Version honesty: a declared collection we do not understand is
      // reported as UnsupportedVersion, never silently parsed as v1/v2.
      const auto collection = keys.find( "COLLECTION_NUMBER" );
      if ( collection != keys.end() )
      {
        const std::string value = trimText( collection->second );
        if ( value != "1" && value != "2" && value != "01" && value != "02" )
        {
          result.completeness = ProductCompleteness::UnsupportedVersion;
          result.notes["collection_number"] = value;
          return result;
        }
      }

      result.metadata = readProductMetadata( mtlPath, ProductKind::LandsatMtl );
      result.productId = result.metadata.productId.empty() ? baseNameOf( root ) : result.metadata.productId;

      // MTL-declared constituents (FILE_NAME_*): the product's own inventory.
      std::vector<std::string> missing;
      for ( const auto &entry : keys )
      {
        if ( entry.first.rfind( "FILE_NAME_", 0 ) != 0 )
          continue;
        const std::string fileName = trimText( entry.second );
        if ( fileName.empty() )
          continue;
        // Hostile MTL paths are refused, not resolved: do not join them and
        // do not publish the escaped path on the asset list.
        if ( landsatDeclaredNameEscapesScene( fileName ) )
          continue;
        const std::string fullPath = joinPath( root, fileName );
        if ( !existsLocal( fullPath ) )
        {
          missing.push_back( fileName );
          continue;
        }
        if ( !canonicalPathIsInsideDirectory( root, fullPath ) )
          continue;
        ProductAsset asset = landsatAssetFromName( fullPath, sensorId );
        if ( asset.role == "measurement" || asset.role == "mask" )
        {
          double wavelength = 0.0;
          if ( productBandWavelengthNm( ProductKind::LandsatMtl, asset.nativeBandName, sensorId, wavelength ) )
          {
            asset.hasWavelength = true;
            asset.wavelengthNm = wavelength;
          }
        }
        result.assets.push_back( std::move( asset ) );
      }
      result.assets.push_back( [&] {
        ProductAsset mtl;
        mtl.path = mtlPath;
        mtl.role = "metadata";
        mtl.nativeBandName = baseNameOf( mtlPath );
        return mtl;
      }() );

      // Core-constituent gate (F-S-geospatial-08-01): "Complete" means all
      // core constituents present AND parseable (product_registry.h), and the
      // measurement imagery is core — a product with zero measurement assets
      // has no readable pixel at all. The MTL text parse is deliberately
      // permissive (any `KEY = value` line yields a key), so an unparseable
      // delivery (the XML form, a stray text file) survives the keys.empty()
      // check above and lands here with no FILE_NAME_* inventory. Sentinel-2
      // gates on measurementCount the same way.
      int measurementCount = 0;
      for ( const ProductAsset &asset : result.assets )
        if ( asset.role == "measurement" )
          ++measurementCount;
      if ( measurementCount == 0 )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents = std::move( missing );
        result.missingConstituents.push_back( "FILE_NAME_* measurement bands" );
        result.notes["reason"] = "MTL declares no measurement assets";
        return result;
      }

      result.completeness = missing.empty() ? ProductCompleteness::Complete
                                            : ProductCompleteness::PartialReadable;
      result.missingConstituents = std::move( missing );
      return result;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Sentinel-2 adapter
// ---------------------------------------------------------------------------

namespace
{

class Sentinel2Adapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "sentinel2_safe"; }
    ProductKind kind() const override { return ProductKind::Sentinel2Safe; }

    bool accepts( const std::string &path ) const override
    {
      const std::string upper = upperOf( path );
      if ( upper.find( "MTD_MSIL1C" ) != std::string::npos || upper.find( "MTD_MSIL2A" ) != std::string::npos )
        return true;
      // Scene id is the SAFE directory name. A bare manifest.safe, an S1/S3
      // product, or a longer name that merely contains "S2"/"MSI" does not
      // claim this family.
      if ( sentinelMissionToken( sentinelSafeComponent( upper ), '2' ) )
        return true;
      if ( isDirectoryLocal( path ) && isDirectoryLocal( joinPath( path, "GRANULE" ) ) )
        return true;
      return false;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::Sentinel2Safe;
      result.adapterId = id();

      std::string root = path;
      if ( !isDirectoryLocal( root ) )
      {
        // MTD/granule-file input: climb to the .SAFE root (manifest lives
        // there), bounded — never a fixed parent jump. An L2A band file
        // sits five levels below the SAFE root (IMG_DATA/R10m/file), so the
        // old four-hop ceiling misclassified complete products.
        std::string candidate = parentOf( path );
        for ( int hops = 0; hops < 8 && !candidate.empty(); ++hops )
        {
          if ( upperOf( baseNameOf( candidate ) ).find( ".SAFE" ) != std::string::npos ||
               isDirectoryLocal( joinPath( candidate, "GRANULE" ) ) )
          {
            root = candidate;
            break;
          }
          candidate = parentOf( candidate );
        }
      }

      const std::string granuleRoot = joinPath( root, "GRANULE" );
      const bool hasManifest = existsLocal( joinPath( root, "manifest.safe" ) );
      const bool hasGranules = isDirectoryLocal( granuleRoot );

      // Product-level metadata (declared values only). An UNPARSEABLE core
      // MTD is a degraded product, not a note: the adapter must not report
      // Complete while the metadata it claims to have read is broken.
      bool metadataUnparseable = false;
      try
      {
        result.metadata = readProductMetadata( path, ProductKind::Sentinel2Safe );
      }
      catch ( const GeoError &error )
      {
        result.notes["metadata"] = error.what();
        metadataUnparseable = true;
      }
      result.productId = baseNameOf( root );

      // The product-level MTD is a core constituent: a SAFE whose MTD is
      // missing/unreadable is PartialReadable even when granules look fine.
      bool hasMtd = false;
      for ( const char *mtdName : { "MTD_MSIL1C.xml", "MTD_MSIL2A.xml" } )
      {
        if ( existsLocal( joinPath( root, mtdName ) ) )
        {
          hasMtd = true;
          break;
        }
      }

      int measurementCount = 0;
      if ( hasGranules )
      {
        // Bounded granule enumeration (multi-tile products stay bounded).
        const std::vector<std::string> granules = listDirectory( granuleRoot, 64 );
        int visited = 0;
        for ( const std::string &granule : granules )
        {
          if ( !isDirectoryLocal( granule ) )
            continue;
          if ( ++visited > 16 )
          {
            result.notes["granules"] = "enumeration bounded at 16 granules";
            break;
          }
          const std::string imgData = joinPath( granule, "IMG_DATA" );
          if ( !isDirectoryLocal( imgData ) )
            continue;

          // L2A groups by resolution folder (R10m/R20m/R60m); L1C is flat.
          for ( const std::string &imageEntry : listDirectory( imgData ) )
          {
            std::string imageDir = imageEntry;
            double folderResolution = 0.0;
            const std::string entryName = upperOf( baseNameOf( imageEntry ) );
            // "R10m"/"R20m"/"R60m" groups declare the grid authoritatively.
            const bool isResolutionDir = entryName.rfind( "R10M", 0 ) == 0 || entryName.rfind( "R20M", 0 ) == 0 ||
                                         entryName.rfind( "R60M", 0 ) == 0;
            if ( isResolutionDir )
            {
              folderResolution = entryName[1] == '1' ? 10.0 : entryName[1] == '2' ? 20.0 : 60.0;
            }
            if ( isResolutionDir && isDirectoryLocal( imageDir ) )
            {
              for ( const std::string &bandFile : listDirectory( imageDir ) )
                addMeasurement( result, bandFile, folderResolution, measurementCount );
            }
            else if ( !isResolutionDir && existsLocal( imageEntry ) )
            {
              addMeasurement( result, imageEntry, folderResolution, measurementCount );
            }
          }

          // Granule-level masks/QI directory (non-core).
          const std::string qiData = joinPath( granule, "QI_DATA" );
          if ( isDirectoryLocal( qiData ) )
          {
            for ( const std::string &qiFile : listDirectory( qiData, 256 ) )
            {
              ProductAsset asset;
              asset.path = qiFile;
              asset.role = "mask";
              asset.nativeBandName = baseNameOf( qiFile );
              result.assets.push_back( std::move( asset ) );
            }
          }
        }
      }

      if ( !hasManifest || measurementCount == 0 || !hasMtd || metadataUnparseable )
      {
        result.completeness = measurementCount == 0 && !hasManifest
                                ? ProductCompleteness::Invalid
                                : ProductCompleteness::PartialReadable;
        if ( !hasManifest )
          result.missingConstituents.push_back( "manifest.safe" );
        if ( !hasMtd )
          result.missingConstituents.push_back( "MTD_MSIL1C/2A.xml" );
        if ( metadataUnparseable )
          result.missingConstituents.push_back( "readable product metadata (MTD)" );
        if ( measurementCount == 0 )
        {
          result.missingConstituents.push_back( "GRANULE/*/IMG_DATA measurements" );
          if ( !hasManifest )
            result.completeness = ProductCompleteness::Invalid;
        }
      }
      else
      {
        result.completeness = ProductCompleteness::Complete;
        // Core band sanity: an L1C/L2A granule without B02 (blue) is a
        // partial product even when some measurements exist.
        bool hasBlue = false;
        for ( const ProductAsset &asset : result.assets )
        {
          if ( asset.role == "measurement" && asset.nativeBandName == "B02" )
            hasBlue = true;
        }
        if ( !hasBlue )
        {
          result.completeness = ProductCompleteness::PartialReadable;
          result.missingConstituents.push_back( "B02 (core blue band)" );
        }
      }
      return result;
    }

  private:
    static void addMeasurement( ProductAssets &result, const std::string &bandFile,
                                double folderResolution, int &measurementCount )
    {
      if ( !existsLocal( bandFile ) )
        return;
      const std::string bandId = s2BandIdFromName( bandFile );
      ProductAsset asset;
      asset.path = bandFile;
      asset.nativeBandName = bandId;
      asset.bandRole = productBandRole( ProductKind::Sentinel2Safe, bandId );
      if ( s2IsMaskId( bandId ) )
        asset.role = "mask";
      else if ( s2IsVisualId( bandId ) )
        asset.role = "browse";
      else
      {
        asset.role = "measurement";
        ++measurementCount;
        double wavelength = 0.0;
        if ( productBandWavelengthNm( ProductKind::Sentinel2Safe, bandId, wavelength ) )
        {
          asset.hasWavelength = true;
          asset.wavelengthNm = wavelength;
        }
      }
      if ( folderResolution > 0.0 || s2BandIdResolution( bandId, folderResolution ) )
      {
        asset.hasResolution = true;
        asset.resolutionMeters = folderResolution;
      }
      result.assets.push_back( std::move( asset ) );
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Sentinel-1 adapter
// ---------------------------------------------------------------------------

namespace
{

class Sentinel1Adapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "sentinel1_safe"; }
    ProductKind kind() const override { return ProductKind::Sentinel1Safe; }

    bool accepts( const std::string &path ) const override
    {
      const std::string upper = upperOf( path );
      if ( sentinelMissionToken( sentinelSafeComponent( upper ), '1' ) )
        return true;
      // Directory whose own name is the mission id, even before ".SAFE" is
      // spelled in a parent path. `S10…` / `S1EXTRA` / `S3A_…` do not match.
      return isDirectoryLocal( path ) && existsLocal( joinPath( path, "manifest.safe" ) ) &&
             sentinelMissionToken( upperOf( baseNameOf( path ) ), '1' );
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::Sentinel1Safe;
      result.adapterId = id();

      std::string root = path;
      if ( !isDirectoryLocal( root ) )
      {
        // A file input (manifest.safe, annotation XML, measurement) may sit
        // at any depth inside the .SAFE: climb until a directory that holds
        // manifest.safe, bounded. The fixed two-parent jump rejected
        // complete products whose manifest sat elsewhere (#2162).
        std::string candidate = parentOf( path );
        for ( int hops = 0; hops < 6 && !candidate.empty(); ++hops )
        {
          if ( existsLocal( joinPath( candidate, "manifest.safe" ) ) ||
               upperOf( baseNameOf( candidate ) ).find( ".SAFE" ) != std::string::npos )
          {
            root = candidate;
            break;
          }
          candidate = parentOf( candidate );
        }
      }

      const std::string manifest = joinPath( root, "manifest.safe" );
      if ( !existsLocal( manifest ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "manifest.safe" );
        return result;
      }

      try
      {
        result.metadata = readProductMetadata( manifest, ProductKind::Sentinel1Safe );
      }
      catch ( const GeoError &error )
      {
        result.notes["metadata"] = error.what();
      }
      // EN-18-F03: a truncated/unclosed manifest.safe can surface non-Geo
      // library exceptions too — the registry must still produce its one
      // usable report per product.
      catch ( const std::exception &error )
      {
        result.notes["metadata"] = error.what();
      }
      result.productId = baseNameOf( root );

      ProductAsset manifestAsset;
      manifestAsset.path = manifest;
      manifestAsset.role = "metadata";
      manifestAsset.nativeBandName = "manifest.safe";
      result.assets.push_back( std::move( manifestAsset ) );

      int measurementCount = 0;
      int annotationCount = 0;
      const std::string measurementDir = joinPath( root, "measurement" );
      if ( isDirectoryLocal( measurementDir ) )
      {
        for ( const std::string &entry : listDirectory( measurementDir ) )
        {
          const std::string name = baseNameOf( entry );
          const std::string lower = lowerAscii( name );
          if ( lower.find( ".tif" ) == std::string::npos )
            continue;
          ProductAsset asset;
          asset.path = entry;
          asset.role = "measurement";
          // Polarization from the file name: ...-vv-....tiff → "vv".
          std::vector<std::string> parts;
          std::string current;
          for ( const char c : name )
          {
            if ( c == '-' || c == '.' )
            {
              parts.push_back( current );
              current.clear();
            }
            else
              current.push_back( c );
          }
          parts.push_back( current );
          for ( const std::string &part : parts )
          {
            if ( part == "vv" || part == "vh" || part == "hh" || part == "hv" )
            {
              asset.nativeBandName = part;
              asset.bandRole = productBandRole( ProductKind::Sentinel1Safe, part );
            }
          }
          ++measurementCount;
          result.assets.push_back( std::move( asset ) );
        }
      }

      const std::string annotationDir = joinPath( root, "annotation" );
      if ( isDirectoryLocal( annotationDir ) )
      {
        for ( const std::string &entry : listDirectory( annotationDir, 256 ) )
        {
          if ( isDirectoryLocal( entry ) )
            continue; // "calibration" and friends are enumerated separately
          ProductAsset asset;
          asset.path = entry;
          asset.role = "annotation";
          asset.nativeBandName = baseNameOf( entry );
          ++annotationCount;
          result.assets.push_back( std::move( asset ) );
        }
      }
      // Calibration / noise references live under annotation/calibration.
      const std::string calibrationDir = joinPath( annotationDir, "calibration" );
      if ( isDirectoryLocal( calibrationDir ) )
      {
        for ( const std::string &entry : listDirectory( calibrationDir, 256 ) )
        {
          ProductAsset asset;
          asset.path = entry;
          asset.role = "metadata"; // calibration reference (Track A consumes)
          asset.nativeBandName = baseNameOf( entry );
          result.assets.push_back( std::move( asset ) );
        }
      }

      if ( measurementCount == 0 )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "measurement/*.tiff" );
      }
      else if ( annotationCount == 0 )
      {
        result.completeness = ProductCompleteness::PartialReadable;
        result.missingConstituents.push_back( "annotation/*.xml" );
      }
      else
      {
        result.completeness = ProductCompleteness::Complete;
      }
      return result;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// MODIS adapter
// ---------------------------------------------------------------------------

namespace
{

class ModisAdapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "modis_container"; }
    ProductKind kind() const override { return ProductKind::ModisContainer; }

    bool accepts( const std::string &path ) const override
    {
      // MODIS identity is the basename-anchored MOD/MYD product naming
      // convention. Arbitrary HDF/H5/HE5 containers are not MODIS products;
      // claiming them here would hide them from the honest generic adapter.
      const std::string base = upperOf( baseNameOf( path ) );
      return base.rfind( "MOD", 0 ) == 0 || base.rfind( "MYD", 0 ) == 0;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::ModisContainer;
      result.adapterId = id();
      result.productId = baseNameOf( path );

      if ( !existsLocal( path ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) );
        return result;
      }

      try
      {
        result.metadata = readProductMetadata( path, ProductKind::ModisContainer );
      }
      catch ( const GeoError &error )
      {
        result.notes["metadata"] = error.what();
      }

      // Enumerate subdatasets through GDAL (metadata-only open, bounded).
      ensureGdalRegistered();
      QuietCplErrors quiet;
      const std::string gdalPath = ResourceUri::toGdalPath( path );
      GDALDatasetH dataset =
        GDALOpenEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
      if ( dataset == nullptr )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) + " (GDAL cannot open)" );
        return result;
      }
      GdalDatasetGuard guard( dataset );

      int subdatasetCount = 0;
      if ( CSLConstList metadataList = GDALGetMetadata( dataset, "SUBDATASETS" ) )
      {
        for ( CSLConstList entry = metadataList; *entry; ++entry )
        {
          const std::string item = *entry;
          const std::size_t eq = item.find( '=' );
          if ( eq == std::string::npos )
            continue;
          const std::string key = item.substr( 0, eq );
          if ( key.find( "_NAME" ) == std::string::npos )
            continue;
          if ( ++subdatasetCount > 64 )
          {
            result.notes["subdatasets"] = "enumeration bounded at 64";
            break;
          }
          ProductAsset asset;
          asset.path = item.substr( eq + 1 );
          asset.role = "measurement";
          asset.nativeBandName = key.substr( 0, key.find( "_NAME" ) );
          result.assets.push_back( std::move( asset ) );
        }
      }
      result.completeness = subdatasetCount > 0 ? ProductCompleteness::Complete
                                                : ProductCompleteness::PartialReadable;
      if ( subdatasetCount == 0 )
        result.missingConstituents.push_back( "SUBDATASETS (no variables exposed)" );
      return result;
    }
};

bool dimapMetadataName( const std::string &name )
{
  const std::string upper = upperOf( name );
  return upper.rfind( "DIM_", 0 ) == 0 && upper.find( ".XML" ) != std::string::npos;
}

class Sentinel3Adapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "sentinel3_safe"; }
    ProductKind kind() const override { return ProductKind::Sentinel3Safe; }

    bool accepts( const std::string &path ) const override
    {
      const std::string upper = upperOf( path );
      if ( upper.find( "XFDUMANIFEST.XML" ) != std::string::npos )
        return true;
      if ( sentinelMissionToken( sentinelSafeComponent( upper ), '3' ) )
        return true;
      return isDirectoryLocal( path ) && existsLocal( joinPath( path, "xfdumanifest.xml" ) );
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::Sentinel3Safe;
      result.adapterId = id();

      std::string root = path;
      if ( !isDirectoryLocal( root ) )
      {
        std::string candidate = parentOf( path );
        for ( int hops = 0; hops < 6 && !candidate.empty(); ++hops )
        {
          if ( existsLocal( joinPath( candidate, "xfdumanifest.xml" ) ) )
          {
            root = candidate;
            break;
          }
          candidate = parentOf( candidate );
        }
      }
      result.productId = baseNameOf( root );
      const std::string manifest = joinPath( root, "xfdumanifest.xml" );
      if ( !existsLocal( manifest ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "xfdumanifest.xml" );
        return result;
      }
      try
      {
        // Metadata derives from the PACKAGE name (S3A_OL_1_EFR…): platform
        // suffix, instrument token and processing level all live in the
        // root directory name, so the reader gets the package root — not
        // the manifest path, whose name (xfdumanifest.xml) carries none of
        // that (#3050 landing verification: SENTINEL-3A/OLCI/L1 regression).
        result.metadata = readProductMetadata( root, ProductKind::Sentinel3Safe );
      }
      catch ( const std::exception &error )
      {
        result.notes["metadata"] = error.what();
      }
      ProductAsset manifestAsset;
      manifestAsset.path = manifest;
      manifestAsset.role = "metadata";
      manifestAsset.nativeBandName = "xfdumanifest.xml";
      result.assets.push_back( std::move( manifestAsset ) );

      int measurementCount = 0;
      if ( isDirectoryLocal( root ) )
      {
        for ( const std::string &entry : listDirectory( root, 256 ) )
        {
          if ( isDirectoryLocal( entry ) )
            continue;
          const std::string lower = lowerAscii( baseNameOf( entry ) );
          if ( lower.size() < 3 || lower.compare( lower.size() - 3, 3, ".nc" ) != 0 )
            continue;
          ProductAsset asset;
          asset.path = entry;
          asset.role = "measurement";
          asset.nativeBandName = baseNameOf( entry );
          ++measurementCount;
          result.assets.push_back( std::move( asset ) );
        }
      }
      if ( measurementCount == 0 )
      {
        result.completeness = ProductCompleteness::PartialReadable;
        result.missingConstituents.push_back( "measurement/*.nc" );
      }
      else
      {
        result.completeness = ProductCompleteness::Complete;
      }
      return result;
    }
};

class DimapAdapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "dimap_product"; }
    ProductKind kind() const override { return ProductKind::DimapProduct; }

    bool accepts( const std::string &path ) const override
    {
      if ( dimapMetadataName( baseNameOf( path ) ) )
        return true;
      if ( !isDirectoryLocal( path ) )
        return false;
      for ( const std::string &entry : listDirectory( path, 64 ) )
      {
        if ( dimapMetadataName( baseNameOf( entry ) ) )
          return true;
      }
      return false;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::DimapProduct;
      result.adapterId = id();

      std::string root = path;
      std::string metadata;
      if ( dimapMetadataName( baseNameOf( path ) ) && !isDirectoryLocal( path ) )
      {
        metadata = path;
        root = parentOf( path );
      }
      else if ( isDirectoryLocal( path ) )
      {
        for ( const std::string &entry : listDirectory( path, 64 ) )
        {
          if ( dimapMetadataName( baseNameOf( entry ) ) )
          {
            metadata = entry;
            break;
          }
        }
      }
      result.productId = baseNameOf( root.empty() ? path : root );
      if ( metadata.empty() )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "DIM_*.XML" );
        return result;
      }
      try
      {
        result.metadata = readProductMetadata( metadata, ProductKind::DimapProduct );
      }
      catch ( const std::exception &error )
      {
        result.notes["metadata"] = error.what();
      }
      ProductAsset metaAsset;
      metaAsset.path = metadata;
      metaAsset.role = "metadata";
      metaAsset.nativeBandName = baseNameOf( metadata );
      result.assets.push_back( std::move( metaAsset ) );

      int measurementCount = 0;
      if ( isDirectoryLocal( root ) )
      {
        for ( const std::string &entry : listDirectory( root, 256 ) )
        {
          if ( isDirectoryLocal( entry ) )
            continue;
          const std::string lower = lowerAscii( baseNameOf( entry ) );
          const bool raster = lower.size() >= 4
                              && ( lower.compare( lower.size() - 4, 4, ".tif" ) == 0
                                   || ( lower.size() >= 5
                                        && ( lower.compare( lower.size() - 5, 5, ".tiff" ) == 0
                                             || lower.compare( lower.size() - 4, 4, ".jp2" ) == 0 ) ) );
          if ( !raster )
            continue;
          ProductAsset asset;
          asset.path = entry;
          asset.role = "measurement";
          asset.nativeBandName = baseNameOf( entry );
          ++measurementCount;
          result.assets.push_back( std::move( asset ) );
        }
      }
      if ( measurementCount == 0 )
      {
        result.completeness = ProductCompleteness::PartialReadable;
        result.missingConstituents.push_back( "IMG GeoTIFF or JPEG2000" );
      }
      else
      {
        result.completeness = ProductCompleteness::Complete;
      }
      return result;
    }
};

class ViirsAdapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "viirs_container"; }
    ProductKind kind() const override { return ProductKind::ViirsContainer; }

    bool accepts( const std::string &path ) const override
    {
      const std::string base = upperOf( baseNameOf( path ) );
      return base.rfind( "VNP", 0 ) == 0 || base.rfind( "VJ1", 0 ) == 0
             || base.rfind( "VJ2", 0 ) == 0;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::ViirsContainer;
      result.adapterId = id();
      result.productId = baseNameOf( path );
      if ( !existsLocal( path ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) );
        return result;
      }
      try
      {
        result.metadata = readProductMetadata( path, ProductKind::ViirsContainer );
      }
      catch ( const std::exception &error )
      {
        result.notes["metadata"] = error.what();
      }

      ensureGdalRegistered();
      QuietCplErrors quiet;
      const std::string gdalPath = ResourceUri::toGdalPath( path );
      GDALDatasetH dataset =
        GDALOpenEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
      if ( dataset == nullptr )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) + " (GDAL cannot open)" );
        return result;
      }
      GdalDatasetGuard guard( dataset );
      int subdatasetCount = 0;
      if ( CSLConstList metadataList = GDALGetMetadata( dataset, "SUBDATASETS" ) )
      {
        for ( CSLConstList entry = metadataList; *entry; ++entry )
        {
          const std::string item = *entry;
          const std::size_t eq = item.find( '=' );
          if ( eq == std::string::npos )
            continue;
          const std::string key = item.substr( 0, eq );
          if ( key.find( "_NAME" ) == std::string::npos )
            continue;
          if ( ++subdatasetCount > 64 )
          {
            result.notes["subdatasets"] = "enumeration bounded at 64";
            break;
          }
          ProductAsset asset;
          asset.path = item.substr( eq + 1 );
          asset.role = "measurement";
          asset.nativeBandName = key.substr( 0, key.find( "_NAME" ) );
          result.assets.push_back( std::move( asset ) );
        }
      }
      result.completeness = subdatasetCount > 0 ? ProductCompleteness::Complete
                                                : ProductCompleteness::PartialReadable;
      if ( subdatasetCount == 0 )
        result.missingConstituents.push_back( "SUBDATASETS (no variables exposed)" );
      return result;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Named satellite packages (filename conventions). One adapter instance per
// family so import preflight reports a distinct adapter id.
// ---------------------------------------------------------------------------

namespace
{

bool nameEndsWith( const std::string &text, const char *suffix )
{
  const std::size_t n = std::strlen( suffix );
  return text.size() >= n && text.compare( text.size() - n, n, suffix ) == 0;
}

bool isPackagedImageName( const std::string &baseUpper )
{
  const std::string lower = lowerAscii( baseUpper );
  if ( nameEndsWith( lower, ".tif" ) || nameEndsWith( lower, ".tiff" )
       || nameEndsWith( lower, ".jp2" ) || nameEndsWith( lower, ".img" ) )
    return true;
  return baseUpper.rfind( "IMG-", 0 ) == 0;
}

bool isDirectoryPackage( ProductKind kind )
{
  switch ( kind )
  {
    case ProductKind::WorldViewProduct:
    case ProductKind::PlanetScopeProduct:
    case ProductKind::EnmapProduct:
    case ProductKind::Alos2Product:
    case ProductKind::Radarsat2Product:
    case ProductKind::Jilin1Product:
    case ProductKind::SuperViewProduct:
      return true;
    default:
      return false;
  }
}

class NamedSatelliteAdapter final : public ProductAdapter
{
  public:
    explicit NamedSatelliteAdapter( ProductKind kind )
      : mKind( kind )
    {}

    std::string id() const override { return productKindName( mKind ); }
    ProductKind kind() const override { return mKind; }

    bool accepts( const std::string &path ) const override
    {
      if ( namedSatelliteKind( upperOf( baseNameOf( path ) ) ) == mKind )
        return true;
      if ( !isDirectoryPackage( mKind ) || !isDirectoryLocal( path ) )
        return false;
      for ( const std::string &entry : listDirectory( path, 64 ) )
      {
        if ( namedSatelliteKind( upperOf( baseNameOf( entry ) ) ) == mKind )
          return true;
      }
      return false;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = mKind;
      result.adapterId = id();
      result.productId = baseNameOf( path );
      try
      {
        result.metadata = readProductMetadata( path, mKind );
      }
      catch ( const std::exception &error )
      {
        result.notes["metadata"] = error.what();
      }

      if ( isDirectoryPackage( mKind ) )
        return enumerateDirectory( path, result );
      return enumerateContainer( path, result );
    }

  private:
    ProductKind mKind;

    ProductAssets enumerateDirectory( const std::string &path, ProductAssets result ) const
    {
      std::string root = path;
      if ( !isDirectoryLocal( path ) )
        root = parentOf( path );
      result.productId = baseNameOf( root.empty() ? path : root );
      int measurementCount = 0;
      int markerCount = 0;
      const bool directoryIsFamily =
        namedSatelliteKind( upperOf( baseNameOf( root ) ) ) == mKind;
      const auto consider = [&]( const std::string &entry ) {
        const std::string base = upperOf( baseNameOf( entry ) );
        const bool family = namedSatelliteKind( base ) == mKind;
        const bool image = isPackagedImageName( base );
        // A sibling image is part of this product only when its own name
        // says so, or the directory itself is the product (RS2_*, WV02_*).
        // Otherwise a file sitting next to unrelated scenes would absorb them.
        if ( !( family || ( image && directoryIsFamily ) ) )
          return;
        ProductAsset asset;
        asset.path = entry;
        asset.nativeBandName = baseNameOf( entry );
        if ( image )
        {
          asset.role = "measurement";
          ++measurementCount;
        }
        else
        {
          asset.role = "metadata";
          ++markerCount;
        }
        result.assets.push_back( std::move( asset ) );
      };
      if ( !isDirectoryLocal( path ) )
        consider( path );
      if ( isDirectoryLocal( root ) )
      {
        for ( const std::string &entry : listDirectory( root, 256 ) )
        {
          if ( !isDirectoryLocal( entry ) )
            consider( entry );
        }
      }
      if ( measurementCount == 0 )
      {
        result.completeness = markerCount > 0 ? ProductCompleteness::PartialReadable
                                              : ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "measurement image" );
      }
      else
      {
        result.completeness = ProductCompleteness::Complete;
      }
      return result;
    }

    ProductAssets enumerateContainer( const std::string &path, ProductAssets result ) const
    {
      if ( !existsLocal( path ) || isDirectoryLocal( path ) )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) );
        return result;
      }
      ensureGdalRegistered();
      QuietCplErrors quiet;
      const std::string gdalPath = ResourceUri::toGdalPath( path );
      GDALDatasetH dataset =
        GDALOpenEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
      if ( dataset == nullptr )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( baseNameOf( path ) + " (GDAL cannot open)" );
        return result;
      }
      GdalDatasetGuard guard( dataset );
      int subdatasetCount = 0;
      if ( CSLConstList metadataList = GDALGetMetadata( dataset, "SUBDATASETS" ) )
      {
        for ( CSLConstList entry = metadataList; *entry; ++entry )
        {
          const std::string item = *entry;
          const std::size_t eq = item.find( '=' );
          if ( eq == std::string::npos )
            continue;
          const std::string key = item.substr( 0, eq );
          if ( key.find( "_NAME" ) == std::string::npos )
            continue;
          if ( ++subdatasetCount > 64 )
          {
            result.notes["subdatasets"] = "enumeration bounded at 64";
            break;
          }
          ProductAsset asset;
          asset.path = item.substr( eq + 1 );
          asset.role = "measurement";
          asset.nativeBandName = key.substr( 0, key.find( "_NAME" ) );
          result.assets.push_back( std::move( asset ) );
        }
      }
      if ( subdatasetCount == 0 )
      {
        ProductAsset asset;
        asset.path = path;
        asset.role = "measurement";
        asset.nativeBandName = baseNameOf( path );
        result.assets.push_back( std::move( asset ) );
      }
      result.completeness = ProductCompleteness::Complete;
      return result;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Generic raster adapter (the never-say-unusable fallback, ADR 0137)
// ---------------------------------------------------------------------------

namespace
{

class GenericRasterAdapter final : public ProductAdapter
{
  public:
    std::string id() const override { return "generic_raster"; }
    ProductKind kind() const override { return ProductKind::GenericRaster; }

    bool accepts( const std::string & ) const override { return true; }

    ProductAssets enumerate( const std::string &path ) const override
    {
      ProductAssets result;
      result.kind = ProductKind::GenericRaster;
      result.adapterId = id();
      result.productId = baseNameOf( path );

      ensureGdalRegistered();
      QuietCplErrors quiet;
      const std::string gdalPath = ResourceUri::toGdalPath( path );
      GDALDriverH driver = GDALIdentifyDriverEx( gdalPath.c_str(), GDAL_OF_RASTER | GDAL_OF_VECTOR, nullptr, nullptr );
      if ( driver == nullptr )
      {
        result.completeness = ProductCompleteness::Invalid;
        result.missingConstituents.push_back( "GDAL-identifiable dataset" );
        return result;
      }
      ProductAsset asset;
      asset.path = path;
      asset.role = "measurement";
      asset.nativeBandName = baseNameOf( path );
      result.assets.push_back( std::move( asset ) );
      result.completeness = ProductCompleteness::Complete;
      result.notes["driver"] = GDALGetDriverShortName( driver );
      return result;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Registry
// ---------------------------------------------------------------------------

ProductAdapterRegistry::ProductAdapterRegistry()
{
  mAdapters.push_back( std::make_unique<LandsatAdapter>() );
  mAdapters.push_back( std::make_unique<Sentinel2Adapter>() );
  mAdapters.push_back( std::make_unique<Sentinel1Adapter>() );
  mAdapters.push_back( std::make_unique<ModisAdapter>() );
  mAdapters.push_back( std::make_unique<Sentinel3Adapter>() );
  mAdapters.push_back( std::make_unique<DimapAdapter>() );
  mAdapters.push_back( std::make_unique<ViirsAdapter>() );
  const ProductKind namedFamilies[] = {
    ProductKind::Sentinel5P, ProductKind::Sentinel6, ProductKind::AsterContainer,
    ProductKind::PrismaContainer, ProductKind::EnmapProduct,
    ProductKind::EcostressContainer, ProductKind::EmitContainer,
    ProductKind::Icesat2Container, ProductKind::GoesAbi, ProductKind::FengyunProduct,
    ProductKind::HimawariProduct, ProductKind::WorldViewProduct,
    ProductKind::PlanetScopeProduct, ProductKind::Alos2Product,
    ProductKind::Radarsat2Product, ProductKind::Jilin1Product,
    ProductKind::SuperViewProduct,
  };
  for ( const ProductKind named : namedFamilies )
    mAdapters.push_back( std::make_unique<NamedSatelliteAdapter>( named ) );
  // Chinese satellite families (ADR 0157) — specific adapters before the
  // GenericRaster fallback.
  mAdapters.push_back( makeGaofenAdapter() );
  mAdapters.push_back( makeGaofen3Adapter() );
  mAdapters.push_back( makeGaofen4Adapter() );
  mAdapters.push_back( makeGaofen5Adapter() );
  mAdapters.push_back( makeZy3Adapter() );
  mAdapters.push_back( makeZy1Adapter() );
  mAdapters.push_back( makeHjAdapter() );
  mAdapters.push_back( makeCbersAdapter() );
  mAdapters.push_back( std::make_unique<GenericRasterAdapter>() );
}

ProductAdapterRegistry &ProductAdapterRegistry::instance()
{
  static ProductAdapterRegistry registry;
  return registry;
}

ProductAdapter *ProductAdapterRegistry::adapterFor( const std::string &path ) const
{
  // Specific adapters were registered before the GenericRaster fallback, so
  // first-match ordering realizes the specificity rule.
  for ( const std::unique_ptr<ProductAdapter> &adapter : mAdapters )
  {
    if ( adapter->accepts( path ) )
      return adapter.get();
  }
  return nullptr;
}

std::vector<ProductAdapter *> ProductAdapterRegistry::adaptersAccepting( const std::string &path ) const
{
  std::vector<ProductAdapter *> accepting;
  for ( const std::unique_ptr<ProductAdapter> &adapter : mAdapters )
  {
    if ( adapter->accepts( path ) )
      accepting.push_back( adapter.get() );
  }
  return accepting;
}

ProductAssets ProductAdapterRegistry::describe( const std::string &path ) const
{
  ProductAdapter *adapter = adapterFor( path );
  if ( adapter == nullptr )
  {
    Json::Value details;
    details["path"] = path;
    throw GeoError( ErrorCode::UnsupportedProduct, "no product adapter accepts this path", details );
  }
  return adapter->enumerate( path );
}

} // namespace sicnu::geo
