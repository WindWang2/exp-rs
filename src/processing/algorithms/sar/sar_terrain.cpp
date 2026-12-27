// src/processing/algorithms/sar/sar_terrain.cpp
#include "operators/algorithms/sar/sar_terrain.h"
#include "operators/algorithms/nodata_utils.h"

#include "operators/algorithms/sar/sar_metadata.h"
#include "operators/algorithms/sar/sar_terrain_geometry.h"
#include "data/raster/gdal_block_stream.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster/gdal_multiband_block_stream.h"
#include "data/raster/gdal_window_read.h"

#include <gdal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace sicnu::sar
{

namespace
{
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr double kDegToRad = M_PI / 180.0;

using sicnu::processing::readClampedWindow;
} // namespace


SlopeAspect slopeAspectAt( const float *dem, int bufferWidth, int x, int y,
                           double cellSizeXMeters, double cellSizeYMeters,
                           double demUnitScale )
{
  SlopeAspect out;
  const int i = y * bufferWidth + x;
  const double a = dem[i - bufferWidth - 1] * demUnitScale;
  const double b = dem[i - bufferWidth] * demUnitScale;
  const double c = dem[i - bufferWidth + 1] * demUnitScale;
  const double d = dem[i - 1] * demUnitScale;
  const double e = dem[i] * demUnitScale;
  const double f = dem[i + 1] * demUnitScale;
  const double g = dem[i + bufferWidth - 1] * demUnitScale;
  const double h = dem[i + bufferWidth] * demUnitScale;
  const double k = dem[i + bufferWidth + 1] * demUnitScale;

  // A NoData/NaN hole in the 3×3 window makes every Horn derivative garbage
  // (a -9999 sentinel reads as a cliff): the facet is invalid, not steep.
  for ( const double v : { a, b, c, d, e, f, g, h, k } )
  {
    if ( !std::isfinite( v ) )
    {
      out.valid = false;
      return out;
    }
  }

  // Horn's method: dz/dx, dz/dy over the 3×3 window. Each derivative is
  // normalized by its OWN axis spacing (#855): averaging cellX/cellY into
  // one scalar skewed slope and rotated the downslope aspect on the
  // anisotropic grids that SAR slant/ground-range products routinely have.
  const double dzdx =
    ( ( c + 2.0 * f + k ) - ( a + 2.0 * d + g ) ) / ( 8.0 * cellSizeXMeters );
  const double dzdy =
    ( ( g + 2.0 * h + k ) - ( a + 2.0 * b + c ) ) / ( 8.0 * cellSizeYMeters );

  const double slope = std::atan( std::sqrt( dzdx * dzdx + dzdy * dzdy ) );
  out.slopeDeg = slope / kDegToRad;

  // Aspect: downslope azimuth in degrees from north, clockwise, on a
  // north-up raster (+y north, +x east); downhill direction is (-dzdx, +dzdy).
  if ( slope < 1e-12 )
  {
    out.aspectDeg = -1.0; // flat: aspect undefined
  }
  else
  {
    double aspect = std::atan2( -dzdx, dzdy ) / kDegToRad;
    if ( aspect < 0.0 )
      aspect += 360.0;
    out.aspectDeg = aspect;
  }
  return out;
}

double localIncidenceAngle( double slopeDeg, double aspectDeg, double incidenceDeg,
                            double fromAzimuthDeg )
{
  // Flat ground: θi = θ0 exactly (aspect undefined).
  if ( slopeDeg < 1e-9 || aspectDeg < 0.0 )
    return incidenceDeg;
  const double alpha = slopeDeg * kDegToRad;
  const double theta0 = incidenceDeg * kDegToRad;
  const double deltaBetaPhi = ( aspectDeg - fromAzimuthDeg ) * kDegToRad;
  const double cosThetaI =
    std::cos( alpha ) * std::cos( theta0 ) +
    std::sin( alpha ) * std::sin( theta0 ) * std::cos( deltaBetaPhi );
  return std::acos( std::clamp( cosThetaI, -1.0, 1.0 ) ) / kDegToRad;
}

bool isLayoverOrShadow( double incidenceLocalDeg, double cosThetaMax )
{
  // θi ≥ θmax (beyond ~85°) → shadow; facets facing away fold into the same
  // cos θi ≤ cos θmax bucket because cos(θi>90°) < 0 < cos θmax.
  const double cosThetaI = std::cos( incidenceLocalDeg * kDegToRad );
  return cosThetaI <= cosThetaMax;
}

bool terrainFlattenRaster( const GdalDatasetWrapper &sigma0Ds, int band,
                           const GdalDatasetWrapper &demDs,
                           const TerrainCorrectionOptions &options, float nodata,
                           GdalStreamingOutput &dst, int tileDim,
                           const QString &polarizations, const QString &sensor )
{
  if ( !sigma0Ds.isValid() || !demDs.isValid() )
    return false;
  if ( sigma0Ds.width() != demDs.width() || sigma0Ds.height() != demDs.height() )
    return false;

  // Same-size is not same-grid: a shifted/scaled DEM silently misregisters
  // every pixel. Compare geotransforms (small tolerance for serialization
  // round-trips) and projections before streaming.
  {
    const std::array<double, 6> dataGt = sigma0Ds.geoTransform();
    const std::array<double, 6> demGtLocal = demDs.geoTransform();
    for ( int i = 0; i < 6; ++i )
    {
      if ( std::fabs( dataGt[i] - demGtLocal[i] ) > 1e-9 *
             std::max( 1.0, std::fabs( dataGt[i] ) ) )
        return false;
    }
    const QString dataProj = sigma0Ds.projection();
    const QString demProj = demDs.projection();
    if ( !dataProj.isEmpty() && !demProj.isEmpty() && dataProj != demProj )
      return false;
  }

  // DEM cell size in meters from the geotransform (north-up rasters; rotated
  // grids are rejected upstream by the grid-compatibility layer). Degree
  // cells (geographic DEMs) are rejected: the Horn denominators would be
  // ~10^4x too small and every facet would read as a vertical cliff.
  const std::array<double, 6> demGt = demDs.geoTransform();
  const double cellX = std::fabs( demGt[1] );
  const double cellY = std::fabs( demGt[5] );
  if ( cellX <= 0.0 || cellY <= 0.0 )
    return false;
  // Geographic DEMs (angular units) are rejected: Horn denominators would be
  // ~1e4x too small. Detect a geographic CRS (GEOGCS without PROJCS), not via
  // substring "deg": projected WKT (e.g. UTM) embeds a GEOGCS subunit with
  // UNIT["degree",...] and must not be rejected.
  {
      const QString proj = demDs.projection();
      const bool hasGeog = proj.contains( QLatin1String( "GEOGCS" ), Qt::CaseInsensitive )
                        || proj.contains( QLatin1String( "GEODCRS" ), Qt::CaseInsensitive );
      const bool hasProj = proj.contains( QLatin1String( "PROJCS" ), Qt::CaseInsensitive )
                        || proj.contains( QLatin1String( "PROJCRS" ), Qt::CaseInsensitive );
      if ( hasGeog && !hasProj )
        return false;
  }

  // Map the DEM's declared sentinel to NaN so Horn statistics cannot see it.
  bool demHasNodata = false;
  const double demNodata = demDs.bandNoDataValue( 1, &demHasNodata );
  const float demSentinel =
    demHasNodata && std::isfinite( demNodata ) ? static_cast<float>( demNodata )
                                               : std::numeric_limits<float>::quiet_NaN();

  const int halo = 1; // Horn needs the 8-neighborhood
  const int gammaBand = 1;
  const int maskBand = options.applyShadowMask ? 2 : 0;
  const int incidenceBand = options.writeIncidenceBand ? ( maskBand > 0 ? 3 : 2 ) : 0;

  GdalBlockStream dataStream( sigma0Ds, band, tileDim, tileDim, halo );

  const bool ok = dataStream.forEach(
    [&]( const GdalBlockStream::Tile &tile, const float *pixels ) {
      std::vector<float> demTile;
      if ( !readClampedWindow( demDs, 1, tile.xOffset, tile.yOffset, tile.width, tile.height,
                               halo, demTile ) )
        return false;
      for ( float &v : demTile )
      {
        if ( !std::isfinite( v ) || v == demSentinel )
          v = kNan;
      }

      std::vector<float> gamma( static_cast<size_t>( tile.width ) * tile.height );
      std::vector<float> incidence( static_cast<size_t>( tile.width ) * tile.height );
      std::vector<uint8_t> validity( static_cast<size_t>( tile.width ) * tile.height, 1 );

      const double sinTheta0 = std::sin( options.incidenceDeg * kDegToRad );
      // The illumination azimuth every local-incidence computation consumes:
      // the antenna sits opposite the beam-travel look azimuth (#785). The
      // incidence product band and the flattening/shadow angle MUST agree —
      // feeding the flight heading here rotated RTC by ±90° (regression:
      // "terrainFlattenRaster geometry uses the look azimuth").
      const double fromAzimuthDeg = options.lookAzimuthDeg + 180.0;
      for ( int y = 0; y < tile.height; ++y )
      {
        for ( int x = 0; x < tile.width; ++x )
        {
          const size_t idx = static_cast<size_t>( y ) * tile.width + x;
          const float v = pixels[( y + halo ) * tile.bufferWidth + ( x + halo )];
          if ( sicnu::rs::isNoDataValue( v, nodata ) )
          {
            gamma[idx] = kNan;
            incidence[idx] = kNan;
            validity[idx] = 255;
            continue;
          }
          const SlopeAspect sa = slopeAspectAt( demTile.data(), tile.bufferWidth, x + halo,
                                                y + halo, cellX, cellY,
                                                options.demUnitScale );
          if ( !sa.valid )
          {
            // DEM hole: no meaningful incidence or flattening.
            gamma[idx] = kNan;
            incidence[idx] = kNan;
            validity[idx] = 0;
            continue;
          }
          incidence[idx] = static_cast<float>(
            localIncidenceAngle( sa.slopeDeg, sa.aspectDeg, options.incidenceDeg,
                                 fromAzimuthDeg ) );
          if ( sa.aspectDeg < 0.0 )
          {
            // Flat facet: θi == θ0, so the flattening ratio is 1.
            gamma[idx] = v;
            validity[idx] = 1;
            continue;
          }
          const double thetaI =
            localIncidenceAngle( sa.slopeDeg, sa.aspectDeg, options.incidenceDeg,
                                 fromAzimuthDeg );
          // Geometric layover/shadow classes from the signed range-direction
          // slope (sar_terrain_geometry is the shared authority): the old
          // θi>=85° test caught only grazing/shadow facets and never marked
          // layover at all — a facet facing the radar steeper than the look
          // angle has |θi| = |α−θ0| and stays finite gamma0.
          double dzdx = 0.0;
          double dzdy = 0.0;
          if ( sa.slopeDeg > 0.0 )
          {
            const double slopeRad = sa.slopeDeg * kDegToRad;
            const double aspectRad = sa.aspectDeg * kDegToRad;
            dzdx = -std::tan( slopeRad ) * std::sin( aspectRad );
            dzdy = std::tan( slopeRad ) * std::cos( aspectRad );
          }
          const TerrainGeometryResult geometry =
            terrainGeometry( dzdx, dzdy, options.incidenceDeg, options.lookAzimuthDeg );
          const bool layoverOrShadow =
            geometry.maskClass == TerrainMaskClass::Layover
            || geometry.maskClass == TerrainMaskClass::Shadow;
          // The NaN/validity marking ALWAYS applies; applyShadowMask only
          // controls whether the validity band is written. Turning the option
          // off used to leave back-facing/layover pixels as finite gamma0
          // with no marker at all.
          if ( layoverOrShadow )
          {
            gamma[idx] = kNan;
            validity[idx] = 0;
            continue;
          }
          if ( options.applyFlattening )
          {
            // Radiometric-terrain-correction factor (Ulander 1996; Small
            // 2011 eq. 5): gamma0 = sigma0 · sin θi / sin θ0. The area
            // identity A_t·sinθi = A_el·sinθ0 makes this the factor that
            // returns a homogeneous target to a slope-invariant value;
            // the cosθ0/cosθi form previously applied here is the optical
            // illumination correction and leaves a tanθ0/tanθi bias (up to
            // ~4× on fore-slopes). Mirrors rs:sar_geocode's rtcFactor
            // (sar_geocoding.cpp), so both paths stamp the same gamma0
            // token with the same radiometry (#1146).
            const double sinThetaI = std::sin( thetaI * kDegToRad );
            if ( sinThetaI <= 0.0 || sinTheta0 <= 0.0 )
            {
              gamma[idx] = kNan;
              validity[idx] = 0;
              continue;
            }
            gamma[idx] = static_cast<float>( v * sinThetaI / sinTheta0 );
          }
          else
          {
            gamma[idx] = v;
          }
        }
      }

      if ( !dst.writeTile( gammaBand, tile, gamma.data() ) )
        return false;
      if ( maskBand > 0 && !dst.writeTileRaw( maskBand, tile, validity.data(), GDT_Byte ) )
        return false;
      if ( incidenceBand > 0 && !dst.writeTile( incidenceBand, tile, incidence.data() ) )
        return false;
      return true;
    } );

  if ( ok )
  {
    writeSarOutputMetadata( dst, QStringLiteral( "gamma0" ),
                            QStringLiteral( "linear_power" ), polarizations, sensor,
                            options.incidenceDeg, options.headingDeg );
    // The geometric parameter actually consumed is the look azimuth (#785);
    // stamp it alongside the flight heading.
    dst.setMetadataItem( QString::fromLatin1( kLookAzimuthKey ),
                         QString::number( options.lookAzimuthDeg, 'g', 10 ) );
    dst.setMetadataItem( QStringLiteral( "SICNU_SAR_TERRAIN_CORRECTED" ),
                         options.applyFlattening ? QStringLiteral( "gamma0_rtc" )
                                                 : QStringLiteral( "mask_only" ) );
  }
  return ok;
}

} // namespace sicnu::sar
