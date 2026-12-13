/***************************************************************************
  geospatial/products/cn_product_adapters.cpp
  Remote Sensing I/O Foundation 5.0 — ProductAdapter implementations for the
  Chinese satellite families (GF-1/2/6 PMS/WFV, ZY-3 TLC/NAD/FWD/BWD,
  HJ-1A/1B CCD), ADR 0157.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS

  One adapter per family. accept() is a cheap filename/shape claim (never
  opens files beyond a bounded directory listing for product directories);
  enumerate() locates the CRESDA sidecar XML, parses the declared metadata,
  maps the declared band inventory onto ADR 0065 roles through the
  data-driven band-role tables, and issues a completeness verdict.

  Fail-closed: a missing/unparseable sidecar or a missing band-role table is
  a structured verdict (Invalid + notes), never a guessed record and never a
  silent GenericRaster degradation for recognized CN names.
 ***************************************************************************/

#include "geospatial/products/cn_product_adapters.h"

#include "geospatial/products/cn_product_metadata.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <utility>
#include "platform/portable.h"

namespace sicnu::geo
{

namespace
{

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

bool isDirectoryLocal( const std::string &path )
{
  std::error_code ec;
  return std::filesystem::is_directory( sicnu::portable::pathFromUtf8( path ), ec );
}

/// Bounded UTF-8 directory listing shared by accept/enumerate. The cap is a
/// hard bound even when directory iteration itself is cheap.
std::vector<std::string> listCnDirectoryBounded( const std::string &path, int maxEntries )
{
  std::vector<std::string> entries;
  std::error_code ec;
  for ( std::filesystem::directory_iterator it( sicnu::portable::pathFromUtf8( path ), ec ), end;
        !ec && it != end && static_cast<int>( entries.size() ) < maxEntries; it.increment( ec ) )
  {
    const std::u8string u8 = it->path().generic_u8string();
    entries.emplace_back( reinterpret_cast<const char *>( u8.data() ), u8.size() );
  }
  return entries;
}

bool plausibleCnProductEntry( const std::string &entry )
{
  const std::string lower = baseNameOf( entry );
  const std::size_t dot = lower.rfind( '.' );
  if ( dot == std::string::npos )
    return false;
  std::string ext = lower.substr( dot );
  std::transform( ext.begin(), ext.end(), ext.begin(), [] ( unsigned char c ) {
    return static_cast<char>( std::tolower( c ) );
  } );
  return ext == ".xml" || ext == ".tif" || ext == ".tiff" || ext == ".rpb";
}

std::string parentOfLocal( const std::string &path )
{
  const std::size_t slash = path.find_last_of( "/\\" );
  return slash == std::string::npos ? std::string() : path.substr( 0, slash );
}

/// Shared enumeration body for the three CN families. @p kind and
/// @p adapterId label the verdict; @p familyPattern selects the family in
/// cnIdentifyProduct (either the direct filename pattern or, for product
/// directories, any *.xml sibling carrying the family prefix).
ProductAssets enumerateCnProduct( const std::string &path, ProductKind kind,
                                  const std::string &adapterId, const char *familyPattern )
{
  ProductAssets result;
  result.kind = kind;
  result.adapterId = adapterId;
  result.notes["family"] = adapterId;

  CnProductIdentity identity = cnIdentifyProduct( path );
  if ( !identity.supported && isDirectoryLocal( path ) )
  {
    // Product directory: the family name lives on the sidecar/image files.
    // Bounded listing; the first matching name claims the directory.
    for ( const std::string &entry : listCnDirectoryBounded( path, 512 ) )
    {
      const CnProductIdentity entryIdentity = cnIdentifyProduct( entry );
      if ( entryIdentity.supported && entryIdentity.kindName == familyPattern )
      {
        identity = entryIdentity;
        break;
      }
    }
  }

  if ( !identity.supported )
  {
    result.completeness = ProductCompleteness::Invalid;
    result.notes["reason"] = identity.reason.empty()
                               ? Json::Value( "path does not name a supported CN product" )
                               : Json::Value( identity.reason );
    return result;
  }
  result.notes["satellite"] = identity.satellite;
  result.notes["sensor_mode"] = identity.sensorMode;

  ProductMetadata metadata;
  try
  {
    metadata = readCnProductMetadata( path, identity );
  }
  catch ( const GeoError &error )
  {
    result.completeness = ProductCompleteness::Invalid;
    result.notes["metadata"] = error.what();
    return result;
  }
  result.metadata = metadata;
  result.productId = metadata.productId.empty() ? baseNameOf( path ) : metadata.productId;

  const std::string sensorKey = cnSensorKey( identity, metadata );
  result.notes["sensor_key"] = sensorKey;
  CnBandRoleTable table;
  try
  {
    table = cnBandRoleTable( sensorKey );
  }
  catch ( const GeoError &error )
  {
    // Fail-closed (DECISIONS D-04): without the band-role table the adapter
    // cannot promise role semantics, so the product is not enumerated.
    result.completeness = ProductCompleteness::Invalid;
    result.notes["band_roles"] = error.what();
    return result;
  }

  // Measurement assets: one per declared band (multi-band TIFF → one asset
  // per band index, mirroring the Sentinel-2 per-band enumeration). The
  // image is paired with the sidecar by stem so PMS directories never mix
  // the MSS/PAN pair by directory-order accident.
  const std::string sidecarPath = cnLocateSidecarXml( path );
  const std::string tiffPath = cnLocateImageTiff( path, sidecarPath );
  if ( tiffPath.empty() )
  {
    // Hyperspectral packages are only adapted TIFF-backed so far (ADR 0159
    // D-11): say so instead of implying an HDF5 product is merely missing a
    // TIFF sibling.
    result.missingConstituents.push_back(
      table.hasBandAxis
        ? "measurement raster (TIFF-backed hyperspectral packages only; "
          "HDF5-backed distributions are a declared follow-up)"
        : "measurement TIFF beside the sidecar" );
  }

  if ( metadata.declaredBandIds.empty() )
  {
    // No declared inventory: carry the image as one role-less asset and say
    // so — the verdict degrades, nothing is invented.
    if ( !tiffPath.empty() )
    {
      ProductAsset asset;
      asset.path = tiffPath;
      asset.role = "measurement";
      asset.nativeBandName = baseNameOf( tiffPath );
      result.assets.push_back( std::move( asset ) );
    }
    result.notes["bands"] = "sidecar declares no BandID inventory";
  }
  else if ( table.hasBandAxis || metadata.declaredBandIds.size() > 64 )
  {
    // Hyperspectral axis (ADR 0159): hundreds of declared bands aggregate
    // into ONE measurement asset carrying the axis description — a
    // per-band asset row would bury the report, not inform it.
    if ( !tiffPath.empty() )
    {
      ProductAsset asset;
      asset.path = tiffPath;
      asset.role = "measurement";
      asset.nativeBandName = baseNameOf( tiffPath );
      result.assets.push_back( std::move( asset ) );
    }
    Json::Value axis( Json::objectValue );
    axis["count"] = table.hasBandAxis ? table.bandAxisCount
                                      : static_cast<int>( metadata.declaredBandIds.size() );
    axis["declared_bands"] = static_cast<int>( metadata.declaredBandIds.size() );
    if ( !table.bandAxisOrdering.empty() )
      axis["ordering"] = table.bandAxisOrdering;
    if ( !table.badBandIds.empty() )
    {
      Json::Value bad( Json::arrayValue );
      for ( const std::string &badId : table.badBandIds )
        bad.append( badId );
      axis["bad_bands"] = bad;
    }
    result.notes["band_axis"] = axis;
    result.notes["bands"] = "hyperspectral band axis aggregated into one measurement asset";
  }
  else if ( !tiffPath.empty() )
  {
    for ( std::size_t i = 0; i < metadata.declaredBandIds.size(); ++i )
    {
      ProductAsset asset;
      asset.path = tiffPath;
      asset.role = "measurement";
      asset.nativeBandName = metadata.declaredBandIds[i];
      const CnBandSpec *spec = nullptr;
      for ( const CnBandSpec &candidate : table.bands )
      {
        if ( upperAscii( candidate.band ) == upperAscii( asset.nativeBandName ) )
        {
          spec = &candidate;
          break;
        }
      }
      if ( spec )
      {
        asset.bandRole = spec->role;
        if ( spec->hasWavelength )
        {
          asset.hasWavelength = true;
          asset.wavelengthNm = spec->wavelengthNm;
        }
        if ( !spec->roleReason.empty() )
          result.notes[std::string( "role_" ) + asset.nativeBandName] = spec->roleReason;
      }
      else
      {
        result.notes[std::string( "role_" ) + asset.nativeBandName] =
          "band not present in band-role table " + sensorKey;
      }
      result.assets.push_back( std::move( asset ) );
    }
  }

  ProductAsset sidecar;
  sidecar.path = metadata.extra.empty() ? std::string()
                                         : [&] {
                                           for ( const auto &entry : metadata.extra )
                                             if ( entry.first == "parsed_sidecar" )
                                               return entry.second;
                                           return std::string();
                                         }();
  if ( !sidecar.path.empty() )
  {
    // Resolve the sidecar path relative to the input for the report.
    if ( isDirectoryLocal( path ) )
    {
      if ( !path.empty() && path.back() != '/' )
        sidecar.path = path + "/" + sidecar.path;
      else
        sidecar.path = path + sidecar.path;
    }
    else if ( const std::string parent = parentOfLocal( path ); !parent.empty() )
    {
      sidecar.path = parent + "/" + sidecar.path;
    }
    sidecar.role = "metadata";
    sidecar.nativeBandName = baseNameOf( sidecar.path );
    result.assets.push_back( std::move( sidecar ) );
  }

  if ( result.missingConstituents.empty() )
    result.completeness = ProductCompleteness::Complete;
  else
    result.completeness = ProductCompleteness::PartialReadable;
  return result;
}

/// One parameterized adapter per CN product family (the family semantics —
/// sidecar location, metadata parsing, registry-backed role mapping — are
/// shared; only the identity key differs).
class CnAdapter final : public ProductAdapter
{
  public:
    CnAdapter( ProductKind kind, std::string id )
      : mKind( kind ), mId( std::move( id ) ) {}

    std::string id() const override { return mId; }
    ProductKind kind() const override { return mKind; }

    bool accepts( const std::string &path ) const override
    {
      const CnProductIdentity identity = cnIdentifyProduct( path );
      if ( identity.supported && identity.kindName == mId )
        return true;
      if ( !isDirectoryLocal( path ) )
        return false;
      // Cheap accept probe: only a small bounded prefix and only entries
      // that can be a sidecar/measurement/RPC product member. Detection must
      // never amount to eight adapters each scanning a large directory.
      constexpr int kAcceptProbeEntries = 64;
      for ( const std::string &entry : listCnDirectoryBounded( path, kAcceptProbeEntries ) )
      {
        if ( !plausibleCnProductEntry( entry ) )
          continue;
        const CnProductIdentity entryIdentity = cnIdentifyProduct( entry );
        if ( entryIdentity.supported && entryIdentity.kindName == mId )
          return true;
      }
      return false;
    }

    ProductAssets enumerate( const std::string &path ) const override
    {
      return enumerateCnProduct( path, mKind, mId, mId.c_str() );
    }

  private:
    ProductKind mKind;
    std::string mId;
};

} // namespace

std::unique_ptr<ProductAdapter> makeGaofenAdapter()
{
  return std::make_unique<CnAdapter>( ProductKind::GaofenProduct, "gaofen_product" );
}

std::unique_ptr<ProductAdapter> makeGaofen3Adapter()
{
  return std::make_unique<CnAdapter>( ProductKind::Gaofen3SarProduct, "gaofen3_sar_product" );
}

std::unique_ptr<ProductAdapter> makeGaofen4Adapter()
{
  return std::make_unique<CnAdapter>( ProductKind::Gaofen4Product, "gaofen4_product" );
}

std::unique_ptr<ProductAdapter> makeGaofen5Adapter()
{
  return std::make_unique<CnAdapter>( ProductKind::Gaofen5Product, "gaofen5_product" );
}

std::unique_ptr<ProductAdapter> makeCbersAdapter()
{
  return std::make_unique<CnAdapter>( ProductKind::CbersProduct, "cbers_product" );
}

std::unique_ptr<ProductAdapter> makeZy3Adapter()
{
  return std::make_unique<CnAdapter>( ProductKind::Zy3Product, "zy3_product" );
}

std::unique_ptr<ProductAdapter> makeZy1Adapter()
{
  return std::make_unique<CnAdapter>( ProductKind::Zy1Product, "zy1_product" );
}

std::unique_ptr<ProductAdapter> makeHjAdapter()
{
  return std::make_unique<CnAdapter>( ProductKind::HjCcdProduct, "hj_ccd_product" );
}

} // namespace sicnu::geo
