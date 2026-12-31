// Shared toolbox preflight for multi-raster QGIS algorithms.
// Fail closed on grid mismatch (no hidden resample) and resolve the
// numeric domain once per raster for scale-sensitive indices.
#pragma once

#include "data/raster_grid_compat.h"
#include "data/scientific_contracts.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include <processing/qgsprocessingalgorithm.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>
#include <qgsexception.h>

#include <QObject>
#include <QString>

#include <gdal.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sicnu::processing::toolbox
{

inline sicnu::data::RasterGrid gridFromRasterLayer( const QgsRasterLayer *layer )
{
  sicnu::data::RasterGrid grid;
  if ( !layer )
    return grid;
  grid.width = layer->width();
  grid.height = layer->height();
  grid.crsWkt = layer->crs().toWkt();
  const QgsRectangle extent = layer->extent();
  const double px = layer->rasterUnitsPerPixelX();
  const double py = layer->rasterUnitsPerPixelY();
  grid.hasGeoTransform = std::isfinite( px ) && std::isfinite( py ) && px > 0.0 && py > 0.0;
  if ( grid.hasGeoTransform )
  {
    grid.geoTransform = { extent.xMinimum(), px, 0.0, extent.yMaximum(), 0.0, -py };
  }
  return grid;
}

/// Require identical width/height and a compatible geotransform (pixel size +
/// origin) in addition to CRS. Throws QgsProcessingException naming the
/// mismatch — never silently resample onto the reference grid.
inline void requireCompatibleRasterGrid( const QgsRasterLayer *reference,
                                         const QgsRasterLayer *other,
                                         const QString &otherLabel )
{
  if ( !reference || !other )
    return;
  if ( reference->width() != other->width() || reference->height() != other->height() )
  {
    throw QgsProcessingException(
      QObject::tr( "Grid mismatch (%1): raster dimensions differ (%2x%3 vs %4x%5); "
                   "resample to a common grid before combining pixels." )
        .arg( otherLabel )
        .arg( reference->width() )
        .arg( reference->height() )
        .arg( other->width() )
        .arg( other->height() ) );
  }
  const sicnu::data::GridCompatReport report =
    sicnu::data::compareGrids( gridFromRasterLayer( reference ), gridFromRasterLayer( other ) );
  if ( const auto blocking = report.primaryBlocking() )
  {
    throw QgsProcessingException(
      QObject::tr( "Grid mismatch (%1): %2" ).arg( otherLabel, blocking->message ) );
  }
}

namespace detail
{
/// Stored-space SICNU_NUMERIC_OFFSET (#1740) of an open dataset: the
/// band-level stamp wins (a mixed stack stamps only the bands carrying the
/// affine contract), the dataset-level stamp is the fallback — the same
/// precedence rs_spectral_index_operator's readDeclaredOffset uses. Offset-0
/// products leave the key unstamped, so 0.0 means "no affine term".
/// Stamp convention: satellite_products stamps -BOA_ADD_OFFSET (Landsat
/// -ADD/MULT, S2 -(-1000) = +1000) so the universal decode below —
/// (v - offset) * invScale — matches the ESA (DN + BOA_ADD_OFFSET)/Q
/// formula for every family.
inline double declaredNumericOffset( GDALDatasetH ds )
{
  double offset = 0.0;
  bool found = false;
  if ( GDALRasterBandH band = GDALGetRasterBand( ds, 1 ) )
  {
    if ( const char *raw = GDALGetMetadataItem( band, "SICNU_NUMERIC_OFFSET", nullptr ) )
    {
      bool ok = false;
      const double v = QString::fromUtf8( raw ).toDouble( &ok );
      if ( ok && std::isfinite( v ) )
      {
        offset = v;
        found = true;
      }
    }
  }
  if ( !found )
  {
    if ( const char *raw = GDALGetMetadataItem( ds, "SICNU_NUMERIC_OFFSET", nullptr ) )
    {
      bool ok = false;
      const double v = QString::fromUtf8( raw ).toDouble( &ok );
      if ( ok && std::isfinite( v ) )
        offset = v;
    }
  }
  return offset;
}

/// EN-08-F17: exception safety net for a raw GDAL dataset handle. Closes
/// the handle if an exception unwinds between GDALOpen/GDALCreate and the
/// explicit close (the toolbox writers allocate row buffers after
/// GDALCreate — a bad_alloc there used to leak the handle and keep the
/// half-written output open). Handled paths release() first, so their
/// close-then-unlink order and the fail-closed close stay exactly as they
/// were.
struct GdalDatasetScope
{
  GDALDatasetH handle;
  explicit GdalDatasetScope( GDALDatasetH h ) : handle( h ) {}
  GdalDatasetScope( const GdalDatasetScope & ) = delete;
  GdalDatasetScope &operator=( const GdalDatasetScope & ) = delete;
  ~GdalDatasetScope()
  {
    if ( handle )
      GDALClose( handle );
  }
  GDALDatasetH release()
  {
    const GDALDatasetH h = handle;
    handle = nullptr;
    return h;
  }
};
} // namespace detail

/// Resolve the numeric domain of a band set once per raster (#801). When
/// @p declaredOffset is non-null it additionally reports the stored-space
/// SICNU_NUMERIC_OFFSET that belongs with the declared scale (#1740):
/// physical = ( stored - offset ) / scale.
inline sicnu::contracts::NumericDomainContract numericDomainFromLayer(
  const QgsRasterLayer *layer, const float *const *bands, int bandCount, size_t pixelCount,
  double *declaredOffset = nullptr )
{
  using sicnu::contracts::defaultUnitDomain;
  using sicnu::contracts::domainFromDeclaredScale;
  using sicnu::contracts::domainFromMaxAbsSample;

  if ( declaredOffset )
    *declaredOffset = 0.0;

  if ( layer )
  {
    // ensureGdalInit(), not a bare GDALAllRegister(): this probe can run on a
    // JobEngine thread, and the helper is the one place that also caps OpenCV
    // nested parallelism (#692, #1646).
    ensureGdalInit();
    GDALDatasetH ds = GDALOpen( layer->source().toUtf8().constData(), GA_ReadOnly );
    if ( ds )
    {
      // EN-08-F17: the metadata probes (QString allocations) sit between
      // the open and the close — the scope closes on unwinding.
      detail::GdalDatasetScope dsScope( ds );
      double declared = 0.0;
      bool hasDeclared = false;
      if ( const char *raw = GDALGetMetadataItem( ds, "SICNU_NUMERIC_SCALE", nullptr ) )
      {
        bool ok = false;
        const double v = QString::fromUtf8( raw ).toDouble( &ok );
        if ( ok && std::isfinite( v ) && v > 0.0 )
        {
          declared = v;
          hasDeclared = true;
        }
      }
      // The affine term travels with the scale: capture it here (band-level
      // stamp first, dataset-level second) so scale-sensitive indices can
      // subtract it before dividing.
      if ( declaredOffset )
        *declaredOffset = detail::declaredNumericOffset( ds );
      GDALClose( dsScope.release() );
      if ( hasDeclared )
      {
        // The declaration is authoritative only when its reciprocal is
        // representable in the float buffers used by the toolbox. Extremely
        // large divisors underflow to zero (blanking the image); tiny ones
        // overflow to inf. Refuse those declarations and fall through to
        // the sampling rule instead of corrupting every pixel.
        const float inv = static_cast<float>( 1.0 / declared );
        if ( std::isfinite( inv ) && inv > 0.0f )
          return domainFromDeclaredScale( declared );
      }
    }
  }

  double observedMaxAbs = 0.0;
  for ( int b = 0; b < bandCount; ++b )
  {
    const float *samples = bands[b];
    if ( !samples )
      continue;
    for ( size_t i = 0; i < pixelCount; ++i )
    {
      const float v = samples[i];
      if ( std::isfinite( v ) && v > 0.0f )
        observedMaxAbs = std::max( observedMaxAbs, static_cast<double>( v ) );
    }
  }
  if ( observedMaxAbs > 0.0 )
    return domainFromMaxAbsSample( observedMaxAbs );
  return defaultUnitDomain();
}

inline void applyNumericDomain( std::vector<float> &buf,
                                const sicnu::contracts::NumericDomainContract &domain )
{
  if ( !domain.isDnScale() )
    return;
  const float inv = static_cast<float>( 1.0 / domain.divisor );
  if ( !std::isfinite( inv ) || inv <= 0.0f )
    return;
  for ( float &v : buf )
  {
    if ( std::isfinite( v ) )
      v *= inv;
  }
}

/// Stored-space SICNU_NUMERIC_OFFSET of one toolbox band input (#1740):
/// band-level stamp first, dataset-level second; 0.0 when the product
/// carries no affine term. Used by the ratio indices, which have no shared
/// domain to resolve — each participating band is its own layer.
inline double numericOffsetFromLayer( const QgsRasterLayer *layer )
{
  if ( !layer )
    return 0.0;
  // Same ensureGdalInit() probe contract as numericDomainFromLayer above.
  ensureGdalInit();
  GDALDatasetH ds = GDALOpen( layer->source().toUtf8().constData(), GA_ReadOnly );
  if ( !ds )
    return 0.0;
  detail::GdalDatasetScope dsScope( ds ); // EN-08-F17
  const double offset = detail::declaredNumericOffset( ds );
  GDALClose( dsScope.release() );
  return offset;
}

/// Subtract the stored-space offset before any scale division (#1740):
/// physical = ( stored - offset ) / scale. A ratio index cancels the scale
/// in (a-b)/(a+b) but NOT the offset, so every toolbox index path applies
/// this to each participating band first. Sentinel-2 L2A PB >= 04.00 stamps
/// +1000 (ESA decodes rho = (DN + BOA_ADD_OFFSET)/Q with BOA_ADD_OFFSET =
/// -1000, i.e. DN = rho*Q - BOA_ADD_OFFSET = rho*10000 + 1000; the stamp is
/// -BOA_ADD_OFFSET), Landsat 8/9 C2 L2 stamps -ADD/MULT; without the
/// subtraction NDVI on such products is silently wrong: rho_nir 0.4 /
/// rho_red 0.1 stores as DN 5000/2000 on S2, and the offset-blind ratio is
/// (5000-2000)/(5000+2000) = 0.4286 — far from the true NDVI
/// (0.4-0.1)/(0.4+0.1) = 0.6.
inline void applyNumericOffset( std::vector<float> &buf, double offset )
{
  if ( offset == 0.0 )
    return;
  const float off = static_cast<float>( offset );
  for ( float &v : buf )
  {
    if ( std::isfinite( v ) )
      v -= off; // (stored - offset): the stamp is already -BOA_ADD_OFFSET
  }
}

} // namespace sicnu::processing::toolbox
