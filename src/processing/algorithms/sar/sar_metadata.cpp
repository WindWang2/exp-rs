// src/processing/algorithms/sar/sar_metadata.cpp
#include "operators/algorithms/sar/sar_metadata.h"

#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster/gdal_multiband_block_stream.h"

#include <gdal.h>

#include <QFile>
#include <QStringList>
#include <QTextStream>

#include <cmath>
#include <optional>

namespace sicnu::sar
{

bool isSarRadiometricState( const QString &state )
{
  const QString s = state.trimmed().toLower();
  // "digital_number" is the optical vocabulary token on the shared
  // SICNU_RADIOMETRIC_STATE key — not a SAR calibration state.
  return s == QLatin1String( "sigma0" ) || s == QLatin1String( "gamma0" ) ||
         s == QLatin1String( "beta0" ) || s == QLatin1String( "dn" );
}

bool isSarDerivedState( const QString &state )
{
  const QString s = state.trimmed().toLower();
  return s == QLatin1String( kDerivedPairMetricState ) ||
         s == QLatin1String( kDerivedTextureState );
}

QString datasetMeta( const GdalDatasetWrapper &ds, const char *key )
{
  if ( !ds.isValid() )
    return QString();
  const char *value =
    GDALGetMetadataItem( static_cast<GDALDatasetH>( ds.dataset() ), key, nullptr );
  return value ? QString::fromUtf8( value ) : QString();
}

std::optional<double> datasetMetaDouble( const GdalDatasetWrapper &ds, const char *key )
{
  const QString raw = datasetMeta( ds, key ).trimmed();
  if ( raw.isEmpty() )
    return std::nullopt;
  bool ok = false;
  const double value = raw.toDouble( &ok );
  if ( !ok || !std::isfinite( value ) )
    return std::nullopt;
  return value;
}

double demUnitScaleFromName( const QString &declaredUnit, QString *appliedUnit )
{
    // Trim: a declared " feet" (leading/trailing whitespace from a hand-edited
    // or generated sidecar) must resolve like "feet", not fall through to the
    // assumed-metres branch.
    //
    // #1739: alias table is case/whitespace tolerant and covers the common
    // non-metre DEM units; an UNRECOGNIZED non-empty declaration must not
    // silently scale as metres (declared "cm" used to apply 1.0 → 100×
    // heights). Unknown names keep scale 1.0 but mark the resolved label so
    // operators can refuse (isKnownDemUnitName).
    const QString unit = declaredUnit.trimmed().toLower();
    double scale = 1.0;
    QString resolved = QStringLiteral( "meters" );
    if ( unit.isEmpty() || unit == QLatin1String( "meters" )
         || unit == QLatin1String( "metres" ) || unit == QLatin1String( "meter" )
         || unit == QLatin1String( "metre" ) || unit == QLatin1String( "m" ) )
    {
        scale = 1.0;
        resolved = QStringLiteral( "meters" );
    }
    else if ( unit == QLatin1String( "feet" ) || unit == QLatin1String( "foot" )
              || unit == QLatin1String( "ft" ) )
    {
        scale = 0.3048;
        resolved = QStringLiteral( "feet" );
    }
    else if ( unit == QLatin1String( "us_survey_foot" )
              || unit == QLatin1String( "survey_foot" )
              || unit == QLatin1String( "survey foot" )
              || unit == QLatin1String( "us survey foot" )
              || unit == QLatin1String( "us-ft" ) )
    {
        scale = 1200.0 / 3937.0;
        resolved = QStringLiteral( "us_survey_foot" );
    }
    else if ( unit == QLatin1String( "inches" ) || unit == QLatin1String( "inch" )
              || unit == QLatin1String( "in" ) )
    {
        scale = 0.0254;
        resolved = QStringLiteral( "inches" );
    }
    else if ( unit == QLatin1String( "decimeters" ) || unit == QLatin1String( "decimetres" )
              || unit == QLatin1String( "decimeter" ) || unit == QLatin1String( "decimetre" )
              || unit == QLatin1String( "dm" ) )
    {
        scale = 0.1;
        resolved = QStringLiteral( "decimeters" );
    }
    else if ( unit == QLatin1String( "centimeters" ) || unit == QLatin1String( "centimetres" )
              || unit == QLatin1String( "centimeter" ) || unit == QLatin1String( "centimetre" )
              || unit == QLatin1String( "cm" ) )
    {
        scale = 0.01;
        resolved = QStringLiteral( "centimeters" );
    }
    else if ( unit == QLatin1String( "millimeters" ) || unit == QLatin1String( "millimetres" )
              || unit == QLatin1String( "millimeter" ) || unit == QLatin1String( "millimetre" )
              || unit == QLatin1String( "mm" ) )
    {
        scale = 0.001;
        resolved = QStringLiteral( "millimeters" );
    }
    else if ( unit == QLatin1String( "kilometers" ) || unit == QLatin1String( "kilometres" )
              || unit == QLatin1String( "kilometer" ) || unit == QLatin1String( "kilometre" )
              || unit == QLatin1String( "km" ) )
    {
        scale = 1000.0;
        resolved = QStringLiteral( "kilometers" );
    }
    else
    {
        resolved = QStringLiteral( "meters (assumed; declared '" ) + unit + "')";
    }
    if ( appliedUnit )
        *appliedUnit = resolved;
    return scale;
}

bool isKnownDemUnitName( const QString &unit )
{
    QString applied;
    demUnitScaleFromName( unit, &applied );
    return !applied.contains( QLatin1String( "assumed" ) );
}

double demUnitScaleToMetres( const GdalDatasetWrapper &ds, QString *appliedUnit )
{
    return demUnitScaleFromName( datasetMeta( ds, "SICNU_DEM_UNIT" ), appliedUnit );
}

double linearToDb( double power )
{
  return 10.0 * std::log10( power );
}

double dbToLinear( double db )
{
  return std::pow( 10.0, db / 10.0 );
}

QString normalizeCalibration( const QString &token )
{
  const QString t = token.trimmed().toLower();
  if ( t == QLatin1String( "sigma0" ) || t == QLatin1String( "sigma_naught" ) ||
       t == QLatin1String( "sigma" ) )
    return QStringLiteral( "sigma0" );
  if ( t == QLatin1String( "gamma0" ) || t == QLatin1String( "gamma" ) )
    return QStringLiteral( "gamma0" );
  if ( t == QLatin1String( "beta0" ) || t == QLatin1String( "beta" ) )
    return QStringLiteral( "beta0" );
  // SAR DN only — optical "digital_number" must not bridge into this vocabulary.
  if ( t == QLatin1String( "dn" ) )
    return QStringLiteral( "dn" );
  return QString();
}

void writeSarDatasetMetadata( void *datasetHandle,
                              const QString &calibration,
                              const QString &domain,
                              const QString &polarizations,
                              const QString &sensor,
                              double incidenceDeg,
                              double headingDeg )
{
  GDALDatasetH ds = static_cast<GDALDatasetH>( datasetHandle );
  if ( !ds )
    return;
  GDALSetMetadataItem( ds, kModalityKey, "sar", nullptr );
  if ( !calibration.isEmpty() )
    GDALSetMetadataItem( ds, kCalibrationKey, calibration.toUtf8().constData(), nullptr );
  if ( !domain.isEmpty() )
    GDALSetMetadataItem( ds, kDomainKey, domain.toUtf8().constData(), nullptr );
  if ( !polarizations.isEmpty() )
    GDALSetMetadataItem( ds, kPolarizationsKey, polarizations.toUtf8().constData(), nullptr );
  if ( !sensor.isEmpty() )
    GDALSetMetadataItem( ds, kSensorKey, sensor.toUtf8().constData(), nullptr );
  if ( incidenceDeg > 0.0 )
    GDALSetMetadataItem( ds, kIncidenceKey,
                         QString::number( incidenceDeg, 'g', 10 ).toUtf8().constData(), nullptr );
  if ( headingDeg != 0.0 )
    GDALSetMetadataItem( ds, kHeadingKey,
                         QString::number( headingDeg, 'g', 10 ).toUtf8().constData(), nullptr );
}

void writeSarOutputMetadata( GdalStreamingOutput &output,
                             const QString &calibration,
                             const QString &domain,
                             const QString &polarizations,
                             const QString &sensor,
                             double incidenceDeg,
                             double headingDeg )
{
  if ( !output.isOpen() )
    return;
  output.setMetadataItem( QString::fromLatin1( kModalityKey ), QStringLiteral( "sar" ) );
  if ( !calibration.isEmpty() )
    output.setMetadataItem( QString::fromLatin1( kCalibrationKey ), calibration );
  if ( !domain.isEmpty() )
    output.setMetadataItem( QString::fromLatin1( kDomainKey ), domain );
  if ( !polarizations.isEmpty() )
    output.setMetadataItem( QString::fromLatin1( kPolarizationsKey ), polarizations );
  if ( !sensor.isEmpty() )
    output.setMetadataItem( QString::fromLatin1( kSensorKey ), sensor );
  if ( incidenceDeg > 0.0 )
    output.setMetadataItem( QString::fromLatin1( kIncidenceKey ),
                            QString::number( incidenceDeg, 'g', 10 ) );
  if ( headingDeg != 0.0 )
    output.setMetadataItem( QString::fromLatin1( kHeadingKey ), QString::number( headingDeg, 'g', 10 ) );
}

QString readCalibration( const GdalDatasetWrapper &ds )
{
  return normalizeCalibration( datasetMeta( ds, kCalibrationKey ) );
}

QString declaredCalibrationToken( const GdalDatasetWrapper &ds )
{
  return datasetMeta( ds, kCalibrationKey ).trimmed().toLower();
}

SarStateRead readDeclaredSarState( const GdalDatasetWrapper &ds )
{
  SarStateRead read;
  read.calibration = datasetMeta( ds, kCalibrationKey ).trimmed().toLower();
  read.state = datasetMeta( ds, kRadiometricStateKey ).trimmed().toLower();
  if ( !read.calibration.isEmpty() && !read.state.isEmpty() )
  {
    read.conflict = read.calibration != read.state;
    read.token = read.calibration;
    return read;
  }
  read.token = read.calibration.isEmpty() ? read.state : read.calibration;
  return read;
}

QString recognizedSarState( const GdalDatasetWrapper &ds )
{
  const SarStateRead read = readDeclaredSarState( ds );
  if ( read.conflict || read.token.isEmpty() )
    return QString();
  const QString canonical = normalizeCalibration( read.token );
  if ( !canonical.isEmpty() )
    return canonical;
  if ( isSarDerivedState( read.token ) )
    return read.token;
  return QString();
}

SarStateCheck checkDeclaredState( const GdalDatasetWrapper &ds, const QString &required,
                                  QString *reason )
{
  const SarStateRead read = readDeclaredSarState( ds );
  if ( read.conflict )
  {
    if ( reason )
      *reason = QStringLiteral(
                    "input declares conflicting SICNU_SAR_CALIBRATION='%1' and "
                    "SICNU_RADIOMETRIC_STATE='%2'; refusing to guess the radiometric state" )
                    .arg( read.calibration, read.state );
    return SarStateCheck::Refused;
  }
  if ( read.token.isEmpty() )
    return SarStateCheck::OkUndeclared;

  const QString canonical = normalizeCalibration( read.token );
  if ( canonical.isEmpty() )
  {
    if ( reason )
    {
      if ( isSarDerivedState( read.token ) )
        *reason = QStringLiteral(
                      "input declares the derived SAR product '%1' (pair metric / texture), "
                      "which carries no backscatter calibration; this operator requires %2 "
                      "linear power" )
                      .arg( read.token, required );
      else
        *reason = QStringLiteral(
                      "input declares the unrecognized radiometric state token '%1' "
                      "(SICNU_SAR_CALIBRATION / SICNU_RADIOMETRIC_STATE); refusing to "
                      "guess the radiometric state" )
                      .arg( read.token );
    }
    return SarStateCheck::Refused;
  }
  if ( canonical != required )
  {
    if ( reason )
      *reason = QStringLiteral(
                    "input declares SICNU_SAR_CALIBRATION=%1 but this operator requires %2 "
                    "linear power; convert with rs:sar_backscatter (or re-run "
                    "rs:sar_calibrate on the DN product) first" )
                    .arg( canonical, required );
    return SarStateCheck::Refused;
  }
  return SarStateCheck::Ok;
}

bool parseCalibrationLut( const QString &path, int expectedRows, std::vector<double> *values,
                          QString *error )
{
  if ( expectedRows <= 0 )
  {
    if ( error )
      *error = QStringLiteral( "calibration LUT check: raster has no rows" );
    return false;
  }
  QFile file( path );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot open calibration LUT '%1'" ).arg( path );
    return false;
  }
  // The sidecar is data-controlled (declared metadata), so bound the work
  // before reading anything: one value per row, and a generous per-value
  // budget. A file that cannot possibly be a row-exact LUT is refused on its
  // size, never materialized.
  const qint64 maxBytes = static_cast<qint64>( expectedRows ) * 256 + 4096;
  if ( file.size() > maxBytes )
  {
    if ( error )
      *error = QStringLiteral(
                   "calibration LUT '%1' is %2 bytes, beyond the %3-row per-row byte budget" )
                   .arg( path )
                   .arg( file.size() )
                   .arg( expectedRows );
    return false;
  }

  // Streamed line-by-line with an early exit: the count must match exactly,
  // so a surplus row is knowable before the whole file is parsed.
  values->clear();
  values->reserve( static_cast<size_t>( expectedRows ) );
  QTextStream stream( &file );
  int lineNumber = 0;
  while ( stream.atEnd() == false )
  {
    const QString line = stream.readLine().trimmed();
    ++lineNumber;
    if ( values->size() >= static_cast<size_t>( expectedRows ) )
    {
      if ( error )
        *error = QStringLiteral(
                     "calibration LUT '%1' declares more than %2 values; one value per input "
                     "row is required (no interpolation is applied)" )
                     .arg( path )
                     .arg( expectedRows );
      return false;
    }
    if ( line.isEmpty() )
    {
      // A trailing newline is the only tolerated blank.
      if ( lineNumber == 1 && stream.atEnd() )
        break;
      if ( error )
        *error = QStringLiteral( "calibration LUT '%1' has an empty line at row %2" )
                     .arg( path )
                     .arg( lineNumber );
      return false;
    }
    bool ok = false;
    const double value = line.toDouble( &ok );
    if ( !ok || !std::isfinite( value ) || value <= 0.0 )
    {
      if ( error )
        *error = QStringLiteral( "calibration LUT '%1' row %2 is not a finite positive number: '%3'" )
                     .arg( path )
                     .arg( lineNumber )
                     .arg( line );
      return false;
    }
    values->push_back( value );
  }
  if ( stream.status() != QTextStream::Ok )
  {
    if ( error )
      *error = QStringLiteral( "calibration LUT '%1' could not be read (I/O error at row %2)" )
                   .arg( path )
                   .arg( lineNumber );
    return false;
  }
  if ( static_cast<int>( values->size() ) != expectedRows )
  {
    if ( error )
      *error = QStringLiteral(
                   "calibration LUT '%1' declares %2 values but the raster has %3 rows; one "
                   "value per input row is required (no interpolation is applied)" )
                   .arg( path )
                   .arg( static_cast<int>( values->size() ) )
                   .arg( expectedRows );
    return false;
  }
  return true;
}

QString readDomain( const GdalDatasetWrapper &ds )
{
  const QString d = datasetMeta( ds, kDomainKey ).trimmed().toLower();
  if ( d == QLatin1String( "db" ) || d == QLatin1String( "decibels" ) )
    return QStringLiteral( "db" );
  if ( d == QLatin1String( "linear_power" ) || d == QLatin1String( "linear" ) )
    return QStringLiteral( "linear_power" );
  return QString();
}


QString effectiveBandRadiometricState( const GdalDatasetWrapper &ds, int band1Based )
{
  const QString map = datasetMeta( ds, kGeocodeBandStatesKey ).trimmed();
  if ( !map.isEmpty() && band1Based >= 1 )
  {
    // EN-03-F14: SkipEmptyParts shifted later bands onto the blank slot
    // ("sigma0,,mask_class" became [sigma0, mask_class]).
    const QStringList parts = map.split( QLatin1Char( ',' ), Qt::KeepEmptyParts );
    if ( band1Based <= parts.size() )
    {
      const QString token = parts[band1Based - 1].trimmed().toLower();
      if ( !token.isEmpty() )
        return token;
    }
  }
  return recognizedSarState( ds );
}

bool bandIsBackscatterState( const GdalDatasetWrapper &ds, int band1Based )
{
  // "Undeclared" and "declared but unrecognized" are different states: the
  // recognized-token projection drops unknown/derived/conflicting tokens to
  // an empty string, and reading that emptiness as the legacy undeclared
  // case let speckle/texture consume e.g. a pair-metric band or a typo'd
  // calibration token as if it were backscatter power. Only a genuinely
  // absent declaration returns true here.
  const auto isPower = []( const QString &token ) {
    const QString canonical = normalizeCalibration( token );
    return canonical == QLatin1String( "sigma0" ) || canonical == QLatin1String( "gamma0" )
           || canonical == QLatin1String( "beta0" ) || canonical == QLatin1String( "dn" );
  };

  const QString map = datasetMeta( ds, kGeocodeBandStatesKey ).trimmed();
  if ( !map.isEmpty() && band1Based >= 1 )
  {
    // EN-03-F14: keep blank slots so band i stays band i. An empty slot
    // inherits the dataset token instead of being treated as power.
    const QStringList parts = map.split( QLatin1Char( ',' ), Qt::KeepEmptyParts );
    if ( band1Based <= parts.size() )
    {
      const QString token = parts[band1Based - 1].trimmed().toLower();
      if ( !token.isEmpty() )
        return isPower( token );
    }
  }
  const SarStateRead read = readDeclaredSarState( ds );
  if ( read.conflict )
    return false; // conflicting declarations: never guess a power state
  if ( read.token.isEmpty() )
    return true; // undeclared legacy: caller decides
  return isPower( read.token );
}

} // namespace sicnu::sar
