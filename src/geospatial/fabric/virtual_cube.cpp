/***************************************************************************
  geospatial/fabric/virtual_cube.cpp — virtual mosaic / time cube.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/fabric/virtual_cube.h"

#include "geospatial/crs/crs_policy.h"
#include "geospatial/fabric/mirror.h"
#include "geospatial/fabric/object_store.h"
#include "geospatial/identity/asset_identity.h"

#include <json/json.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <set>

namespace sicnu::geo
{

namespace
{

/// North-up grid conventions everywhere in this module (D-1005): positive
/// X resolution, negative Y — callers hand raw magnitudes either way.
double positiveScale( double value )
{
  return value < 0.0 ? -value : value;
}

struct AssetNativeGrid
{
  bool ok = false;
  std::string authid;
  std::string wkt;
  double resX = 0.0, resY = 0.0;
  double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
};

/// EN-17-F07 (ADR 0224, reading (a)): semantic CRS identity — authority-labeled
/// CRSs compare by authid; an authority-less WKT's identity is its own text
/// (a parsed authority is honored when GDAL can recover one). Mixed labeled /
/// unlabeled identities never compare equal: equivalence without an authority
/// is a guess, and this layer does not guess.
std::string crsSemanticKey( const std::string &authid, const std::string &wkt )
{
  if ( !authid.empty() )
    return authid;
  if ( !wkt.empty() )
  {
    try
    {
      const CrsInfo parsed = Crs::fromWkt( wkt ).toCrsInfo();
      if ( !parsed.authid.empty() )
        return parsed.authid;
    }
    catch ( const GeoError & )
    {
      // fall through: the WKT text itself is the identity
    }
    return std::string( "wkt:" ) + wkt;
  }
  return std::string();
}

AssetNativeGrid nativeGridOf( const RasterMetadata &metadata )
{
  AssetNativeGrid grid;
  grid.authid = metadata.crs.authid;
  grid.wkt = metadata.crs.wkt;
  if ( metadata.width <= 0 || metadata.height <= 0 || !metadata.hasGeotransform )
    return grid;
  if ( metadata.geotransform[1] == 0.0 )
    return grid;
  // F-S-geospatial-05-05 (#2162): a rotated geotransform (gt[2]/gt[4] != 0)
  // is not north-up — treating it as axis-aligned produced wrong extents and
  // pixel mappings with no typed refusal. No grid is the honest answer.
  if ( metadata.geotransform[2] != 0.0 || metadata.geotransform[4] != 0.0 )
    return grid;
  const std::array<double, 6> &gt = metadata.geotransform;
  grid.resX = positiveScale( gt[1] );
  grid.resY = positiveScale( gt[5] );
  if ( grid.resX == 0.0 || grid.resY == 0.0 )
    return grid;
  grid.minX = gt[0] + ( gt[1] > 0 ? 0.0 : static_cast<double>( metadata.width ) * gt[1] );
  grid.maxX = gt[0] + ( gt[1] > 0 ? static_cast<double>( metadata.width ) * gt[1] : 0.0 );
  grid.minY = std::min( gt[3], gt[3] + static_cast<double>( metadata.height ) * gt[5] );
  grid.maxY = std::max( gt[3], gt[3] + static_cast<double>( metadata.height ) * gt[5] );
  grid.ok = true;
  return grid;
}

/// D-1007: deterministic quality order — (cloudCover asc, undeclared last),
/// (instant desc), (id asc), (input order). Total and stable.
std::vector<std::size_t> selectionOrder( const std::vector<AssetRecord> &assets,
                                         const VirtualCubeQuality &quality )
{
  std::vector<std::size_t> order( assets.size() );
  for ( std::size_t i = 0; i < order.size(); ++i )
    order[i] = i;
  // Epoch-nanos instants (never string ordering — same-second values with
  // different fraction shapes would order inversely as strings).
  std::vector<std::int64_t> instants( assets.size(), 0 );
  std::vector<bool> dated( assets.size(), false );
  for ( std::size_t i = 0; i < assets.size(); ++i )
  {
    const InstantParse parse = parseIso8601Instant( assets[i].datetimeUtc );
    if ( parse.ok )
    {
      instants[i] = parse.epochNanos;
      dated[i] = true;
    }
  }
  std::stable_sort( order.begin(), order.end(), [ & ]( std::size_t a, std::size_t b ) {
    if ( quality.byCloudCoverAscending )
    {
      const bool aHas = assets[a].hasCloudCover;
      const bool bHas = assets[b].hasCloudCover;
      if ( aHas != bHas )
        return aHas;   // declared cover first, undeclared last
      if ( aHas && assets[a].cloudCover != assets[b].cloudCover )
        return assets[a].cloudCover < assets[b].cloudCover;
    }
    if ( quality.byNewestFirst && dated[a] != dated[b] )
    {
      return static_cast<bool>( dated[a] );   // dated first, undated last
    }
    if ( quality.byNewestFirst && dated[a] && dated[b] && instants[a] != instants[b] )
      return instants[a] > instants[b];   // newest first, exact nanos
    if ( assets[a].id != assets[b].id )
      return assets[a].id < assets[b].id;
    return false;   // input order (stable_sort keeps it)
  } );
  return order;
}

/// The canonical band role resolver: a role match wins, the fixed index
/// falls back. Returns 0 when neither resolves (caller records failure).
int resolveBandIndex( const RasterMetadata &metadata, const VirtualCubeReadOptions &options,
                      std::string &how )
{
  if ( !options.bandRole.empty() )
  {
    for ( const BandInfo &band : metadata.bands )
      if ( band.role == options.bandRole )
      {
        how = "role:" + options.bandRole;
        return band.index;
      }
  }
  if ( options.bandIndex >= 1 && options.bandIndex <= static_cast<int>( metadata.bands.size() ) )
  {
    how = "index";
    return options.bandIndex;
  }
  return 0;
}

/// Band metadata resolved by the recorded GDAL index — never by vector
/// position (a degraded dataset may carry padded/partial band records).
const BandInfo *bandInfoByIndex( const RasterMetadata &metadata, int band )
{
  for ( const BandInfo &info : metadata.bands )
    if ( info.index == band )
      return &info;
  return nullptr;
}

} // namespace

// --- grid ------------------------------------------------------------------

bool VirtualCubeGrid::valid() const
{
  return crs.valid && scaleX > 0.0 && scaleY > 0.0 && maxX > minX && maxY > minY;
}

int VirtualCubeGrid::width() const
{
  if ( !valid() )
    throw GeoError( ErrorCode::InvalidArgument, "cube grid is not valid" );
  // Every bounds check downstream sits on these ints — a crafted extent/scale
  // ratio past int range must be a typed refusal, not a silent wrap (UB).
  const long long cells = std::llround( ( maxX - minX ) / scaleX );
  if ( cells < 0 || cells > static_cast<long long>( std::numeric_limits<int>::max() ) )
    throw GeoError( ErrorCode::InvalidArgument,
                    "cube grid extent/scale implies more than INT_MAX columns" );
  return static_cast<int>( cells );
}

int VirtualCubeGrid::height() const
{
  if ( !valid() )
    throw GeoError( ErrorCode::InvalidArgument, "cube grid is not valid" );
  const long long cells = std::llround( ( maxY - minY ) / scaleY );
  if ( cells < 0 || cells > static_cast<long long>( std::numeric_limits<int>::max() ) )
    throw GeoError( ErrorCode::InvalidArgument,
                    "cube grid extent/scale implies more than INT_MAX rows" );
  return static_cast<int>( cells );
}

Json::Value VirtualCubeGrid::toJson() const
{
  Json::Value json;
  json["explicit"] = explicitGrid;
  json["crs"] = crs.authid.empty() ? crs.wkt : crs.authid;
  json["scaleX"] = scaleX;
  json["scaleY"] = scaleY;
  Json::Value extent( Json::arrayValue );
  extent.append( minX );
  extent.append( minY );
  extent.append( maxX );
  extent.append( maxY );
  json["extent"] = extent;
  return json;
}

VirtualCubeGrid VirtualCubeGrid::fromJson( const Json::Value &json )
{
  VirtualCubeGrid grid;
  grid.explicitGrid = true;
  grid.crs.valid = !json["crs"].asString().empty();
  grid.crs.authid = json["crs"].asString();
  grid.scaleX = json["scaleX"].asDouble();
  grid.scaleY = json["scaleY"].asDouble();
  const Json::Value &extent = json["extent"];
  if ( extent.isArray() && extent.size() == 4 )
  {
    grid.minX = extent[0].asDouble();
    grid.minY = extent[1].asDouble();
    grid.maxX = extent[2].asDouble();
    grid.maxY = extent[3].asDouble();
  }
  if ( !grid.valid() )
    throw GeoError( ErrorCode::InvalidArgument, "virtual cube grid JSON is not a valid grid" );
  return grid;
}

const char *overlapPolicyName( OverlapPolicy policy )
{
  return policy == OverlapPolicy::FirstWins ? "first_wins" : "unknown";
}

OverlapPolicy overlapPolicyFromName( const std::string &name )
{
  if ( name == "first_wins" )
    return OverlapPolicy::FirstWins;
  throw GeoError( ErrorCode::InvalidArgument, "unknown overlap policy: " + name );
}

// --- provenance / result ----------------------------------------------------

Json::Value VirtualCubeProvenance::toJson() const
{
  Json::Value json;
  json["assetId"] = assetId;
  json["assetPath"] = ResourceUri::parse( assetPath ).display();
  json["instantUtc"] = instantUtc;
  json["sourceWindow"] = Json::Value( Json::arrayValue );
  json["sourceWindow"].append( sourceWindow.xOff );
  json["sourceWindow"].append( sourceWindow.yOff );
  json["sourceWindow"].append( sourceWindow.width );
  json["sourceWindow"].append( sourceWindow.height );
  Json::Value extent( Json::arrayValue );
  extent.append( targetMinX );
  extent.append( targetMinY );
  extent.append( targetMaxX );
  extent.append( targetMaxY );
  json["targetExtent"] = extent;
  json["contributed"] = contributed;
  json["failed"] = failed;
  if ( !errorText.empty() )
    json["error"] = errorText;
  if ( !mirrorHit.empty() )
    json["mirrorHit"] = ResourceUri::parse( mirrorHit ).display();
  return json;
}

Json::Value VirtualCubeWindowResult::provenanceJson() const
{
  Json::Value array( Json::arrayValue );
  for ( const VirtualCubeProvenance &entry : provenance )
    array.append( entry.toJson() );
  return array;
}

VirtualCubeSourceWindow virtualCubeSourceWindow( const RasterMetadata &metadata, double minX,
                                                 double minY, double maxX, double maxY )
{
  VirtualCubeSourceWindow result;
  if ( metadata.width <= 0 || metadata.height <= 0 || !metadata.hasGeotransform )
    return result;
  const std::array<double, 6> &gt = metadata.geotransform;
  if ( gt[1] == 0.0 || gt[5] == 0.0 )
    return result;
  if ( gt[2] != 0.0 || gt[4] != 0.0 )
    return result; // rotated grids have no axis-aligned source window
  const double srcX0 = ( minX - gt[0] ) / gt[1];
  const double srcX1 = ( maxX - gt[0] ) / gt[1];
  const double srcY0 = ( maxY - gt[3] ) / gt[5];
  const double srcY1 = ( minY - gt[3] ) / gt[5];
  // Clamp in the double domain BEFORE the int cast: a window far outside the
  // asset's pixel space used to wrap through the conversion (UB; x86 wraps
  // low and the clamp rescued it, ARM saturates high and produced a bogus
  // non-empty intersection there). In-range values pass through unchanged;
  // the NaN comparison order keeps a NaN extent on the "too low" side, which
  // the intersection test then drops.
  constexpr double kIntMin = static_cast<double>( std::numeric_limits<int>::min() );
  constexpr double kIntMax = static_cast<double>( std::numeric_limits<int>::max() );
  const auto castClamped = []( double value ) {
    if ( !( value > kIntMin ) )
      return static_cast<int>( kIntMin );
    if ( value >= kIntMax )
      return static_cast<int>( kIntMax );
    return static_cast<int>( value );
  };
  int sx0 = castClamped( std::floor( std::min( srcX0, srcX1 ) ) );
  int sy0 = castClamped( std::floor( std::min( srcY0, srcY1 ) ) );
  int sx1 = castClamped( std::ceil( std::max( srcX0, srcX1 ) ) );
  int sy1 = castClamped( std::ceil( std::max( srcY0, srcY1 ) ) );
  sx0 = std::max( sx0, 0 );
  sy0 = std::max( sy0, 0 );
  sx1 = std::min( sx1, metadata.width );
  sy1 = std::min( sy1, metadata.height );
  if ( sx1 <= sx0 || sy1 <= sy0 )
    return result;
  result.ok = true;
  result.window = RasterWindow { sx0, sy0, sx1 - sx0, sy1 - sy0 };
  return result;
}

// --- build -------------------------------------------------------------------

VirtualCube VirtualCube::build( const std::vector<AssetRecord> &assets, const VirtualCubeGrid &grid,
                                OverlapPolicy overlap, const VirtualCubeQuality &quality,
                                const VirtualCubeBuildOptions &options, const CancelToken &cancel )
{
  if ( assets.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "virtual cube needs at least one asset" );
  if ( grid.explicitGrid && !grid.valid() )
    throw GeoError( ErrorCode::InvalidArgument,
                    "explicit cube grid is not valid (CRS, scales, extent)" );

  VirtualCube cube;
  cube.mOverlap = overlap;

  // Selection order is the overlap priority (D-1006/D-1007).
  const std::vector<std::size_t> order = selectionOrder( assets, quality );
  cube.mAssets.reserve( assets.size() );
  for ( const std::size_t index : order )
  {
    VirtualCubeAssetIndexEntry entry;
    entry.record = assets[index];
    const InstantParse parse = parseIso8601Instant( assets[index].datetimeUtc );
    entry.instantUtc = parse.ok ? instantToUtcString( parse.epochNanos ) : std::string();
    cube.mAssets.push_back( std::move( entry ) );
  }

  // 11.0 (D-1103): the mirror's offline index answers identity + grid facts
  // WITHOUT any open — offline replay builds from recorded facts alone.
  // These entries still participate in grid negotiation (recorded facts,
  // not guesses) and never consume the probe budget.
  if ( !options.mirrorDirectory.empty() )
  {
    for ( VirtualCubeAssetIndexEntry &entry : cube.mAssets )
    {
      MirrorIndexAssetFacts facts;
      if ( !lookupMirrorAsset( options.mirrorDirectory, entry.record.path, facts ) )
        continue;
      entry.fromMirrorIndex = true;
      entry.probed = true;
      entry.readable = facts.hasGrid;
      entry.identityToken = facts.token;
      if ( facts.hasGrid )
      {
        entry.hasGrid = true;
        entry.rasterWidth = facts.rasterWidth;
        entry.rasterHeight = facts.rasterHeight;
        entry.resX = facts.resX;
        entry.resY = facts.resY;
        entry.assetMinX = facts.assetMinX;
        entry.assetMinY = facts.assetMinY;
        entry.assetMaxX = facts.assetMaxX;
        entry.assetMaxY = facts.assetMaxY;
        entry.epsgAuthid = facts.epsgAuthid;
      }
    }
  }

  if ( grid.explicitGrid )
  {
    cube.mGrid = grid;
    cube.mGrid.scaleX = positiveScale( grid.scaleX );
    cube.mGrid.scaleY = positiveScale( grid.scaleY );
    return cube;   // no probe: the caller declared the grid, IO stays lazy
  }

  // Grid negotiation over a BOUNDED metadata probe (declared cost, hard cap).
  int probed = 0;
  VirtualCubeAssetIndexEntry *winner = nullptr;
  AssetNativeGrid winnerGrid;
  // Resolution numbers are only comparable inside one CRS, and the coverage
  // union mixes units otherwise. Two declared, differing authids make the
  // cube unbuildable — typed refusal, never a silently wrong grid (#2162).
  // An asset without a declared CRS is compatible but contributes no claim.
  std::string negotiatedAuthid;
  std::string negotiatedWkt;
  std::string negotiatedKey;
  auto considerCandidate = [ &winner, &winnerGrid, &negotiatedAuthid, &negotiatedWkt,
                             &negotiatedKey ](
                             VirtualCubeAssetIndexEntry &entry,
                             const AssetNativeGrid &native ) {
    // EN-17-F07 (ADR 0224, reading (a)): an authority-less WKT contributes a
    // claim too — the identity is the SEMANTIC key above, not the authid
    // string alone. A labeled candidate adopts its authid as the negotiated
    // identity when the WKT-only claim was first (same key).
    const std::string candidateKey = crsSemanticKey( native.authid, native.wkt );
    if ( !candidateKey.empty() )
    {
      if ( negotiatedKey.empty() )
      {
        negotiatedKey = candidateKey;
        negotiatedAuthid = native.authid;
        negotiatedWkt = native.wkt;
      }
      else if ( candidateKey != negotiatedKey )
        throw GeoError( ErrorCode::Unsupported,
                        "cross-CRS cube: assets disagree on CRS (" +
                          ( negotiatedAuthid.empty() ? negotiatedKey : negotiatedAuthid ) +
                          " vs " +
                          ( native.authid.empty() ? candidateKey : native.authid ) + ")" );
      else if ( negotiatedAuthid.empty() && !native.authid.empty() )
        negotiatedAuthid = native.authid;
    }
    const bool better = winner == nullptr || native.resX < winnerGrid.resX ||
                        ( native.resX == winnerGrid.resX && native.resY < winnerGrid.resY ) ||
                        ( native.resX == winnerGrid.resX && native.resY == winnerGrid.resY &&
                          ( native.authid < winnerGrid.authid ||
                            ( native.authid == winnerGrid.authid &&
                              entry.record.id < winner->record.id ) ) );
    if ( better )
    {
      winner = &entry;
      winnerGrid = native;
    }
  };
  for ( VirtualCubeAssetIndexEntry &entry : cube.mAssets )
  {
    if ( entry.hasGrid )
    {
      // Facts recorded by the offline index (or anything already known):
      // participate in negotiation with zero IO. entry.resY carries the
      // RAW geotransform[5] (negative for north-up); comparisons use the
      // positive magnitude (D-1005 conventions).
      AssetNativeGrid native;
      native.ok = true;
      native.resX = entry.resX;
      native.resY = positiveScale( entry.resY );
      native.minX = entry.assetMinX;
      native.minY = entry.assetMinY;
      native.maxX = entry.assetMaxX;
      native.maxY = entry.assetMaxY;
      native.authid = entry.epsgAuthid;
      considerCandidate( entry, native );
      continue;
    }
    if ( probed >= options.probeLimit )
      break;
    if ( cancel.cancelled() )
      throw GeoError( ErrorCode::Cancelled, "virtual cube build cancelled during grid probe" );
    ++probed;
    entry.probed = true;
    AssetNativeGrid native;
    bool nativeReady = false;
    try
    {
      const RasterReader reader = RasterReader::open( fabricCachedPath( entry.record.path ) );
      const RasterMetadata &probedMetadata = reader.metadata();
      native = nativeGridOf( probedMetadata );
      entry.readable = true;
      entry.rasterWidth = probedMetadata.width;
      entry.rasterHeight = probedMetadata.height;
      if ( native.ok )
      {
        entry.hasGrid = true;
        // Origin (gt[0], gt[3]) and signed pixel sizes — the same spelling
        // the offline index records. Geographic extrema are the wrong origin
        // once y pixel size is positive or x pixel size is negative; replay
        // rebuilds the geotransform from assetMinX / assetMaxY.
        const std::array<double, 6> &gt = probedMetadata.geotransform;
        entry.resX = gt[1];
        entry.resY = gt[5];
        entry.assetMinX = gt[0];
        entry.assetMaxY = gt[3];
        entry.assetMaxX = gt[0] + static_cast<double>( probedMetadata.width ) * gt[1];
        entry.assetMinY = gt[3] + static_cast<double>( probedMetadata.height ) * gt[5];
        entry.epsgAuthid = native.authid;
        nativeReady = true;
      }
    }
    catch ( const GeoError &error )
    {
      entry.readable = false;
      entry.probeError = error.what();
    }
    // Negotiation runs OUTSIDE the probe catch: a cross-CRS refusal is a
    // whole-cube contract violation, not "this one asset was unreadable"
    // (it used to be swallowed as a probe error and negotiation continued).
    if ( nativeReady )
      considerCandidate( entry, native );
  }

  if ( winner == nullptr )
    throw GeoError( ErrorCode::Unsupported,
                    "cube grid could not be derived: no probed asset carries resolution facts "
                    "(declare an explicit grid)" );
  cube.mGrid.explicitGrid = false;
  // EN-17-F07 (ADR 0224, reading (a)): validity follows the negotiated SEMANTIC
  // identity — an authority-less WKT keeps the cube valid with the WKT
  // retained in CrsInfo (no longer dropped).
  cube.mGrid.crs.valid = !negotiatedKey.empty();
  cube.mGrid.crs.authid = negotiatedAuthid;
  cube.mGrid.crs.wkt = negotiatedWkt;
  cube.mGrid.scaleX = winnerGrid.resX;
  cube.mGrid.scaleY = winnerGrid.resY;
  // Coverage = union of geographic extents. assetMinX/assetMaxY store the
  // geotransform origin, so a positive pixel height (south-up) or a negative
  // pixel width leaves the far corner on the "min" side — take both corners.
  double minX = 0, minY = 0, maxX = 0, maxY = 0;
  bool first = true;
  for ( const VirtualCubeAssetIndexEntry &entry : cube.mAssets )
  {
    if ( !entry.hasGrid )
      continue;
    const double xLo = std::min( entry.assetMinX, entry.assetMaxX );
    const double xHi = std::max( entry.assetMinX, entry.assetMaxX );
    const double yLo = std::min( entry.assetMinY, entry.assetMaxY );
    const double yHi = std::max( entry.assetMinY, entry.assetMaxY );
    if ( first )
    {
      minX = xLo;
      minY = yLo;
      maxX = xHi;
      maxY = yHi;
      first = false;
      continue;
    }
    minX = std::min( minX, xLo );
    minY = std::min( minY, yLo );
    maxX = std::max( maxX, xHi );
    maxY = std::max( maxY, yHi );
  }
  cube.mGrid.minX = minX;
  cube.mGrid.minY = minY;
  cube.mGrid.maxX = maxX;
  cube.mGrid.maxY = maxY;
  return cube;
}

Json::Value VirtualCube::describeJson() const
{
  Json::Value json;
  json["grid"] = mGrid.toJson();
  json["overlap"] = overlapPolicyName( mOverlap );
  json["assetCount"] = static_cast<Json::UInt64>( mAssets.size() );
  Json::Value assetsArray( Json::arrayValue );
  std::uint64_t probed = 0, readable = 0, undated = 0;
  for ( const VirtualCubeAssetIndexEntry &entry : mAssets )
  {
    probed += entry.probed ? 1 : 0;
    readable += entry.readable ? 1 : 0;
    undated += entry.instantUtc.empty() ? 1 : 0;
    if ( static_cast<int>( assetsArray.size() ) < 64 )   // bounded preview
    {
      Json::Value asset;
      asset["id"] = entry.record.id;
      asset["instantUtc"] = entry.instantUtc;
      asset["probed"] = entry.probed;
      asset["readable"] = entry.readable;
      asset["hasGrid"] = entry.hasGrid;
      assetsArray.append( asset );
    }
  }
  json["assetsPreview"] = assetsArray;
  json["probed"] = probed;
  json["readable"] = readable;
  json["undated"] = undated;
  return json;
}

// --- window read --------------------------------------------------------------

VirtualCubeWindowResult VirtualCube::readWindow( int xOff, int yOff, int width, int height,
                                                 const VirtualCubeReadOptions &options,
                                                 const CancelToken &cancel ) const
{
  if ( width <= 0 || height <= 0 )
    throw GeoError( ErrorCode::InvalidArgument, "cube window size must be positive" );
  // Subtraction form: xOff + width can overflow int (UB) before the
  // comparison ever runs; these four comparisons cannot.
  if ( xOff < 0 || yOff < 0 || xOff > mGrid.width() || width > mGrid.width() - xOff ||
       yOff > mGrid.height() || height > mGrid.height() - yOff )
    throw GeoError( ErrorCode::InvalidArgument,
                    "cube window escapes the grid extent (clamp explicitly if intended)" );

  VirtualCubeWindowResult result;
  result.width = width;
  result.height = height;
  result.values.assign( static_cast<std::size_t>( width ) * height, 0.0 );
  std::vector<std::uint8_t> filled( static_cast<std::size_t>( width ) * height, 0 );

  // Target extent of the window (north-up grid, positive scales).
  const double targetMinX = mGrid.minX + xOff * mGrid.scaleX;
  const double targetMaxX = mGrid.minX + ( xOff + width ) * mGrid.scaleX;
  const double targetMinY = mGrid.maxY - ( yOff + height ) * mGrid.scaleY;
  const double targetMaxY = mGrid.maxY - yOff * mGrid.scaleY;



  bool noDataSet = false;

  // Mirror lookups need identity tokens; resolve lazily per asset (fail-
  // closed: an unprovable asset simply never mirror-hits).
  std::map<std::string, std::string> mirrorTokens;

  // FirstWins scatter (D-1006): every target cell whose source pixel exists
  // (NN at the cell center — deterministic, documented, no resampling
  // kernel) and is not yet filled takes this asset's stored value.
  // Declared-NoData source pixels never WIN — they leave the hole open for
  // a later asset (mask-aware filling). Returns true when at least one
  // cell was written.
  auto ensureNoData = [ & ]( const BandInfo &bandInfo ) {
    if ( noDataSet )
      return;
    result.gridNoData = bandInfo.hasNoData && !bandInfo.noDataIsNaN ? bandInfo.noDataValue
                                                                    : -9999.0;
    result.noDataIsNaN = bandInfo.hasNoData && bandInfo.noDataIsNaN;
    // The hole fill IS the NoData consumers publish (F-S-geospatial-05-01):
    // io:cube_window / the CLI cube window stamp the output band NoData from
    // noDataIsNaN and write window.values verbatim, so a band that declares
    // NaN NoData must be filled with NaN. Filling those holes with the -9999
    // placeholder instead turned "no observation" into a valid measurement
    // sitting next to a NaN NoData declaration.
    const double fill = bandInfo.hasNoData && bandInfo.noDataIsNaN
                          ? std::numeric_limits<double>::quiet_NaN()
                          : result.gridNoData;
    result.values.assign( static_cast<std::size_t>( width ) * height, fill );
    noDataSet = true;
  };
  auto scatterInto = [ & ]( const std::vector<double> &sourceValues,
                            const RasterWindow &sourceReadWindow, const BandInfo &bandInfo,
                            const std::array<double, 6> &gt ) -> bool {
    ensureNoData( bandInfo );
    // A zero or non-finite axis scale is not a source grid. Do not divide:
    // this asset contributes nothing.
    if ( !std::isfinite( gt[1] ) || gt[1] == 0.0 || !std::isfinite( gt[5] ) ||
         gt[5] == 0.0 )
      return false;
    bool contributedAny = false;
    // Same domain as castClamped in virtualCubeSourceWindow. The floored
    // coordinate must be finite, strictly greater than int-min, and below
    // int-max. Outside that the int cast is undefined; skip the pixel.
    const auto sourcePixel = []( double fractional, int &pixel ) -> bool {
      const double floored = std::floor( fractional );
      constexpr double kIntMin = static_cast<double>( std::numeric_limits<int>::min() );
      constexpr double kIntMax = static_cast<double>( std::numeric_limits<int>::max() );
      if ( !std::isfinite( floored ) || !( floored > kIntMin ) || floored >= kIntMax )
        return false;
      pixel = static_cast<int>( floored );
      return true;
    };
    for ( int ty = 0; ty < height; ++ty )
    {
      const double worldY = targetMaxY - ( ty + 0.5 ) * mGrid.scaleY;
      const double fy = ( worldY - gt[3] ) / gt[5];
      int sy = 0;
      if ( !sourcePixel( fy, sy ) )
        continue;
      if ( sy < sourceReadWindow.yOff || sy >= sourceReadWindow.yOff + sourceReadWindow.height )
        continue;
      for ( int tx = 0; tx < width; ++tx )
      {
        if ( filled[static_cast<std::size_t>( ty ) * width + tx] )
          continue;
        const double worldX = targetMinX + ( tx + 0.5 ) * mGrid.scaleX;
        const double fx = ( worldX - gt[0] ) / gt[1];
        int sx = 0;
        if ( !sourcePixel( fx, sx ) )
          continue;
        if ( sx < sourceReadWindow.xOff || sx >= sourceReadWindow.xOff + sourceReadWindow.width )
          continue;
        const std::size_t sourceIndex =
          static_cast<std::size_t>( sy - sourceReadWindow.yOff ) * sourceReadWindow.width +
          ( sx - sourceReadWindow.xOff );
        const double value = sourceValues[sourceIndex];
        if ( bandInfo.hasNoData && bandSentinelMatches( bandInfo, value ) )
          continue;
        result.values[static_cast<std::size_t>( ty ) * width + tx] = value;
        filled[static_cast<std::size_t>( ty ) * width + tx] = 1;
        contributedAny = true;
      }
    }
    return contributedAny;
  };


  for ( const VirtualCubeAssetIndexEntry &entry : mAssets )
  {
    if ( cancel.cancelled() )
      throw GeoError( ErrorCode::Cancelled, "cube window read cancelled" );

    VirtualCubeProvenance provenance;
    provenance.assetId = entry.record.id;
    provenance.assetPath = entry.record.path;
    provenance.instantUtc = entry.instantUtc;
    provenance.targetMinX = targetMinX;
    provenance.targetMinY = targetMinY;
    provenance.targetMaxX = targetMaxX;
    provenance.targetMaxY = targetMaxY;

    // Intersection test on the record's declared bbox (index facts). A
    // bbox-less asset is not proof of either coverage or non-coverage;
    // silently dropping it would leave an unexplained hole, so surface it
    // as a typed per-asset failure instead of opening it speculatively
    // (F-S-geospatial-05-06 / #2162).
    if ( !entry.record.hasBbox )
    {
      provenance.failed = true;
      provenance.errorText = "asset declares no bbox/coverage; cannot prove window intersection";
      result.provenance.push_back( std::move( provenance ) );
      continue;
    }
    if ( entry.record.maxX <= targetMinX || entry.record.minX >= targetMaxX ||
         entry.record.maxY <= targetMinY || entry.record.minY >= targetMaxY )
    {
      // Declared bbox never intersects the window: the asset is NOT
      // consulted (nothing opened, nothing read) and earns no provenance.
      continue;
    }

    try
    {
      // CRS contract (D-1005) hoisted ABOVE the mirror branch (review R13):
      // a known-CRS asset that differs from the grid is refused identically
      // online and offline — a mirror hit must not smuggle a misaligned
      // raster past the guard the online path enforces.
      // EN-17-F07 (ADR 0224): the guard compares SEMANTIC identities — an
      // authority-less grid WKT no longer lets labeled assets slip through
      // (their keys can never match an unlabeled identity).
      if ( mGrid.crs.valid && !entry.epsgAuthid.empty() &&
           crsSemanticKey( entry.epsgAuthid, std::string() ) !=
             crsSemanticKey( mGrid.crs.authid, mGrid.crs.wkt ) )
      {
        provenance.failed = true;
        provenance.errorText = "asset CRS " + entry.epsgAuthid + " differs from grid CRS " +
                               mGrid.crs.authid + " (reproject upstream — io:warp/io:reproject)";
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }

      // --- Mirror-first (11.0, D-1103): when the mirror's offline index can
      // resolve this window, the remote asset is NEVER opened — a full-hit
      // replay performs zero network work (the 10.0 ordering defect: the
      // asset open used to precede the mirror consult, making offline
      // replay unreachable). Requires the default band shape (index 1, no
      // role — mirrors materialize band 1) and recorded grid facts.
      if ( !options.mirrorDirectory.empty() && options.bandRole.empty() &&
           options.bandIndex == 1 && entry.hasGrid )
      {
        RasterMetadata facts;
        facts.width = entry.rasterWidth;
        facts.height = entry.rasterHeight;
        facts.hasGeotransform = true;
        facts.geotransform = { entry.assetMinX, entry.resX, 0.0, entry.assetMaxY, 0.0, entry.resY };
        facts.crs.valid = !entry.epsgAuthid.empty();
        facts.crs.authid = entry.epsgAuthid;
        const VirtualCubeSourceWindow mapped = virtualCubeSourceWindow(
          facts, targetMinX, targetMinY, targetMaxX, targetMaxY );
        if ( mapped.ok )
        {
          const MirrorArtifactHit hit = resolveMirrorArtifact(
            options.mirrorDirectory, entry.record.path, mapped.window, "band1",
            options.maxMirrorAgeSeconds );
          if ( hit.hit )
          {
            RasterReader mirrored = RasterReader::open( hit.file );
            const RasterMetadata &mirroredMeta = mirrored.metadata();
            // The chunk file holds pixels of the ASSET window mapped.window
            // at its own (0,0) (review R13): read chunk-locally, but bound
            // the scatter by the ASSET-pixel window (offsets preserved,
            // extent clamped to the buffer) so the world→source indices
            // index the buffer correctly for EVERY chunk, not just the
            // origin one.
            const int chunkWidth =
              std::min( mapped.window.width, mirroredMeta.width );
            const int chunkHeight =
              std::min( mapped.window.height, mirroredMeta.height );
            const std::vector<double> chunkValues =
              mirrored.readWindow( { 1 }, { 0, 0, chunkWidth, chunkHeight },
                                   options.maxWindowBytes );
            if ( mirroredMeta.bands.empty() )
              throw GeoError( ErrorCode::InvalidMetadata,
                              "mirrored chunk carries no band metadata" );
            const BandInfo &bandInfo = mirroredMeta.bands.front();
            provenance.mirrorHit = hit.file;
            provenance.sourceWindow = mapped.window;
            provenance.contributed = scatterInto(
              chunkValues,
              RasterWindow { mapped.window.xOff, mapped.window.yOff, chunkWidth, chunkHeight },
              bandInfo, facts.geotransform );
            result.provenance.push_back( std::move( provenance ) );
            continue;
          }
          // miss / expired / corrupt: fall through to the normal open path —
          // the failure stays honest (per-asset provenance on the origin).
        }
      }

      RasterReader reader = RasterReader::open( fabricCachedPath( entry.record.path ) );
      const RasterMetadata &metadata = reader.metadata();

      // CRS contract (D-1005): the cube is not a warp engine (the
      // entry-facts guard above already refuses recorded-CRS mismatches;
      // this open-side check still covers unrecorded/undeclared shapes).
      // EN-17-F07 (ADR 0224): semantic comparison — the asset's own WKT
      // participates when its authid is empty, so an authority-less asset
      // matching the grid's authority-less WKT is accepted, and any
      // labeled-vs-unlabeled mix is refused (never guessed). A CRS-less
      // asset stays compatible (it contributes no claim to negotiate).
      const std::string assetCrsKey = crsSemanticKey( metadata.crs.authid, metadata.crs.wkt );
      if ( mGrid.crs.valid && !assetCrsKey.empty() &&
           assetCrsKey != crsSemanticKey( mGrid.crs.authid, mGrid.crs.wkt ) )
      {
        provenance.failed = true;
        provenance.errorText = "asset CRS " + metadata.crs.authid + " differs from grid CRS " +
                               mGrid.crs.authid + " (reproject upstream — io:warp/io:reproject)";
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }

      std::string bandHow;
      const int band = resolveBandIndex( metadata, options, bandHow );
      if ( band == 0 )
      {
        provenance.failed = true;
        provenance.errorText = "band not resolvable (role '" + options.bandRole + "', index " +
                               std::to_string( options.bandIndex ) + ")";
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }

      // Source pixel window covering the target extent — the shared
      // source-window math (its double-domain clamps keep far-away extents
      // from wrapping through the double→int casts; the same predicates are
      // checked in its head — keep the two in step).
      const std::array<double, 6> &gt = metadata.geotransform;
      if ( metadata.width <= 0 || !metadata.hasGeotransform || gt[1] == 0.0 || gt[5] == 0.0 )
      {
        provenance.failed = true;
        provenance.errorText = "asset carries no usable geotransform";
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }
      // virtualCubeSourceWindow also returns !ok for a rotated grid. That is
      // not a non-overlap: leaving failed false dropped the scene while a
      // north-up neighbour kept the window successful.
      if ( gt[2] != 0.0 || gt[4] != 0.0 )
      {
        provenance.failed = true;
        provenance.errorText = "asset grid is rotated and not axis-aligned";
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }
      const VirtualCubeSourceWindow sourceWindowResult =
        virtualCubeSourceWindow( metadata, targetMinX, targetMinY, targetMaxX, targetMaxY );
      if ( !sourceWindowResult.ok )
      {
        // North-up extent misses the window: the asset was consulted and
        // contributed nothing. Not a failure.
        result.provenance.push_back( std::move( provenance ) );
        continue;
      }
      const RasterWindow sourceWindow = sourceWindowResult.window;
      provenance.sourceWindow = sourceWindow;

      // Mirror hit (needs the source window for the key).
      std::string mirrorHitPath;
      if ( !options.mirrorDirectory.empty() )
      {
        std::string token = entry.identityToken;
        if ( token.empty() )
        {
          const auto cached = mirrorTokens.find( entry.record.id );
          if ( cached == mirrorTokens.end() )
          {
            // A failed identity probe (offline remote, unreadable file)
            // means NO mirror key — the asset falls through to the normal
            // read path and fails there with its own typed error. Never a
            // guess, never a walk-aborting throw.
            try
            {
              token = fabricAssetIdentity( entry.record.path, AssetIdentityOptions{} ).token;
            }
            catch ( const GeoError & )
            {
              token.clear();
            }
            mirrorTokens[entry.record.id] = token;
          }
          else
            token = cached->second;
        }
        // Mirrors materialize band 1 (the mirror walk's selector) — a
        // window resolved to any other band must not consume those bytes.
        if ( !token.empty() && band == 1 )
        {
          // 11.0 key basis first (credential-free index key), then the
          // 10.0 raw-path key — both spellings resolve in one lookup so
          // v1 manifests keep replaying after the materializer upgrade.
          const std::string indexKey = fabricMirrorIndexKey( entry.record.path );
          const std::string key =
            fabricChunkMirrorKey( token, indexKey, sourceWindow, "band1" );
          std::string skippedCorrupt;
          std::string hit =
            resolveMirrorHit( options.mirrorDirectory, token, key, &skippedCorrupt );
          if ( hit.empty() )
          {
            const std::string legacyKey =
              fabricChunkMirrorKey( token, entry.record.path, sourceWindow, "band1" );
            if ( legacyKey != key )
              hit = resolveMirrorHit( options.mirrorDirectory, token, legacyKey,
                                      &skippedCorrupt );
          }
          if ( !hit.empty() )
          {
            mirrorHitPath = hit;
            provenance.mirrorHit = hit;
          }
        }
      }

      // No mirror hit: the already-open asset reader is the source. A hit
      // opens the mirrored chunk raster, which holds the chunk window; its
      // own metadata may pad to block boundaries — clamp. The mirrored
      // reader is declared at THIS scope (not inside the branch): its
      // NoData facts are copied out and referenced by the scatter below —
      // a branch-scoped reader here used to leave `bandInfo` dangling.
      RasterWindow readWindow = sourceWindow;
      std::vector<double> values;
      RasterReader mirroredReader;
      bool sourceHasNoData = false;
      bool sourceNoDataIsNaN = false;
      double sourceNoDataValue = 0.0;
      // swarm-review GEO-4: the scatter's BandInfo is built by hand, and it
      // used to omit dtype — bandSentinelMatches then skipped its Float32
      // narrowing comparison (#874) and a float-quantized sentinel matched
      // nothing, marking NoData pixels valid. Carry the source band's dtype
      // out of both branches (same copy-out discipline as the NoData facts:
      // the mirrored reader dies with this scope).
      std::string sourceDtype;
      if ( mirrorHitPath.empty() )
      {
        values = reader.readWindow( { band }, readWindow, options.maxWindowBytes );
        const BandInfo *bandInfo = bandInfoByIndex( metadata, band );
        if ( !bandInfo )
          throw GeoError( ErrorCode::InvalidMetadata,
                          "band " + std::to_string( band ) + " carries no band metadata" );
        sourceHasNoData = bandInfo->hasNoData;
        sourceNoDataIsNaN = bandInfo->noDataIsNaN;
        sourceNoDataValue = bandInfo->noDataValue;
        sourceDtype = bandInfo->dtype;
      }
      else
      {
        mirroredReader = RasterReader::open( mirrorHitPath );
        readWindow = RasterWindow { 0, 0, std::min( sourceWindow.width, mirroredReader.metadata().width ),
                                    std::min( sourceWindow.height, mirroredReader.metadata().height ) };
        values = mirroredReader.readWindow( { 1 }, readWindow, options.maxWindowBytes );
        if ( mirroredReader.metadata().bands.empty() )
          throw GeoError( ErrorCode::InvalidMetadata,
                          "mirrored chunk carries no band metadata" );
        const BandInfo &bandInfo = mirroredReader.metadata().bands.front();
        sourceHasNoData = bandInfo.hasNoData;
        sourceNoDataIsNaN = bandInfo.noDataIsNaN;
        sourceNoDataValue = bandInfo.noDataValue;
        sourceDtype = bandInfo.dtype;
        // The scatter maps world → ASSET pixels; the chunk buffer is
        // chunk-local. Bound the scatter by the chunk's ASSET-pixel window
        // (review R13): origin-only chunks worked by accident before.
        readWindow = RasterWindow { sourceWindow.xOff, sourceWindow.yOff,
                                    readWindow.width, readWindow.height };
      }

      // Both branches materialize `values` for exactly this read: count the
      // source bytes once, after the branch, so the budget report sees the
      // real origin traffic (not the output window area).
      result.sourceBytes +=
        static_cast<std::uint64_t>( values.size() ) * static_cast<std::uint64_t>( sizeof( double ) );

      if ( !noDataSet )
      {
        result.gridNoData = sourceHasNoData && !sourceNoDataIsNaN ? sourceNoDataValue : -9999.0;
        result.noDataIsNaN = sourceHasNoData && sourceNoDataIsNaN;
        // Same NaN-NoData hole discipline as ensureNoData above: a NaN NoData
        // band publishes NaN holes, never the -9999 placeholder.
        const double fill = sourceHasNoData && sourceNoDataIsNaN
                              ? std::numeric_limits<double>::quiet_NaN()
                              : result.gridNoData;
        result.values.assign( static_cast<std::size_t>( width ) * height, fill );
        noDataSet = true;
      }

      // FirstWins scatter (shared lambda above).
      BandInfo scatterBandInfo;
      scatterBandInfo.index = band;
      scatterBandInfo.dtype = sourceDtype;
      scatterBandInfo.hasNoData = sourceHasNoData;
      scatterBandInfo.noDataValue = sourceNoDataValue;
      scatterBandInfo.noDataIsNaN = sourceNoDataIsNaN;
      provenance.contributed = scatterInto( values, readWindow, scatterBandInfo, gt );
      result.provenance.push_back( std::move( provenance ) );
    }
    catch ( const GeoError &error )
    {
      provenance.failed = true;
      provenance.errorText = error.what();
      result.provenance.push_back( std::move( provenance ) );
    }
  }

  if ( !noDataSet )
  {
    // No asset could even declare a NoData: the window is honestly empty.
    result.gridNoData = -9999.0;
    result.values.assign( static_cast<std::size_t>( width ) * height, result.gridNoData );
  }
  return result;
}

} // namespace sicnu::geo
