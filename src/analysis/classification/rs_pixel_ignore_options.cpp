// rs_pixel_ignore_options.cpp
#include "rs_pixel_ignore_options.h"

#include "sicnu_logging.h"

#include <QStringList>

#include <cmath>

#include <gdal_priv.h>

void rsCollectBandNodata( GDALDataset *ds, const QVector<int> &bandIndices,
                          const RsPixelIgnoreOptions &options,
                          std::vector<bool> &bandHasNodata,
                          std::vector<float> &bandNodata )
{
  const size_t B = static_cast<size_t>( bandIndices.size() );
  bandHasNodata.assign( B, false );
  bandNodata.assign( B, 0.f );
  if ( !ds || !options.useSourceNodata )
    return;
  for ( int bi = 0; bi < bandIndices.size(); ++bi )
  {
    int success = 0;
    const double nd = ds->GetRasterBand( bandIndices[bi] )->GetNoDataValue( &success );
    if ( !success )
      continue;
    // F-S-analysis-03-04: bandNodata is float-typed (see the header). A
    // double sentinel outside the float range narrows to ±Inf, and
    // nearlyEqual() would then match every finite pixel (|v - Inf| <= Inf),
    // silently treating the whole raster as NoData. A non-finite sentinel is
    // already covered by the ignoreNaN gate — a float pixel can only equal it
    // when it is itself non-finite — so never record it as a comparable
    // sentinel.
    const float narrowed = static_cast<float>( nd );
    if ( !std::isfinite( nd ) || !std::isfinite( narrowed ) )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "Band %1 NoData %2 cannot be represented as float; "
                                      "source-NoData comparison skipped for this band" )
                        .arg( bandIndices[bi] ).arg( nd ) );
      continue;
    }
    bandHasNodata[static_cast<size_t>( bi )] = true;
    bandNodata[static_cast<size_t>( bi )] = narrowed;
  }
}

void RsPixelIgnoreOptions::setIgnoreValuesFromText( const QString &text )
{
  ignoreValues.clear();
  const QStringList parts = text.split( QLatin1Char( ',' ), Qt::SkipEmptyParts );
  for ( const QString &p : parts )
  {
    bool ok = false;
    const double v = p.trimmed().toDouble( &ok );
    if ( ok )
      ignoreValues.push_back( v );
  }
}

QString RsPixelIgnoreOptions::ignoreValuesText() const
{
  QStringList parts;
  for ( double v : ignoreValues )
  {
    if ( std::floor( v ) == v && std::abs( v ) < 1e12 )
      parts << QString::number( static_cast<qint64>( v ) );
    else
      parts << QString::number( v, 'g', 12 );
  }
  return parts.join( QLatin1Char( ',' ) );
}
