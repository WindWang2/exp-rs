// src/processing/algorithms/temporal/temporal_collection.cpp
#include "platform/jsonio.h"
#include "operators/algorithms/temporal/temporal_collection.h"

#include "spatiotemporal_contracts.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <gdal.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <sstream>

namespace sicnu::temporal
{

namespace
{
constexpr int kDescriptorVersion = 1;

// asInt() throws outside int. Integral JSON values only: accepting a real
// 2.5 and truncating it to 2 silently rewrites the descriptor contract.
bool strictIntIfFits( const Json::Value &value, int *out )
{
  if ( !value.isIntegral() || value.isBool() )
    return false;
  if ( value.isUInt64() )
  {
    const Json::UInt64 number = value.asUInt64();
    if ( number > static_cast<Json::UInt64>( std::numeric_limits<int>::max() ) )
      return false;
    *out = static_cast<int>( number );
    return true;
  }
  if ( !value.isInt64() )
    return false;
  const Json::Int64 number = value.asInt64();
  if ( number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max() )
    return false;
  *out = static_cast<int>( number );
  return true;
}

QString datasetMetadataItem( const GdalDatasetWrapper &ds, const char *key )
{
  if ( !ds.isValid() )
    return {};
  const char *value = GDALGetMetadataItem( static_cast<GDALDatasetH>( ds.dataset() ),
                                           key, nullptr );
  return value ? QString::fromUtf8( value ) : QString();
}
} // namespace

Json::Value TemporalSceneRef::toJson() const
{
  Json::Value v( Json::objectValue );
  v["path"] = path.toStdString();
  if ( !assetId.isEmpty() )
    v["asset_id"] = assetId.toStdString();
  if ( !assetRevision.isEmpty() )
    v["asset_revision"] = assetRevision.toStdString();
  if ( time.valid )
  {
    v["time"] = time.iso.toStdString();
    v["time_precision"] = time.precision == TimePrecision::DateTime ? "datetime" : "date";
  }
  v["time_source"] = timeSource.toStdString();
  if ( !platform.isEmpty() )
    v["platform"] = platform.toStdString();
  if ( !processingLevel.isEmpty() )
    v["processing_level"] = processingLevel.toStdString();
  if ( !bandOverrides.empty() )
  {
    Json::Value bands( Json::objectValue );
    for ( const auto &kv : bandOverrides )
      bands[kv.first.toStdString()] = kv.second;
    v["bands"] = bands;
  }
  if ( qualityBand > 0 )
    v["quality_band"] = qualityBand;
  if ( maskBand > 0 )
    v["mask_band"] = maskBand;
  // EN-04-F04: derivedBand pins a precomputed sample band. Omitting it made
  // save/load reset the pin to 0 and re-apply physical-band scale.
  if ( derivedBand > 0 )
    v["derived_band"] = derivedBand;
  // Multimodal observation contract (goal §11): optional additive fields,
  // serialized only when claimed so legacy descriptors stay byte-stable.
  if ( !modality.isEmpty() )
    v["modality"] = modality.toStdString();
  if ( !sensor.isEmpty() )
    v["sensor"] = sensor.toStdString();
  if ( !bandRoles.isEmpty() )
  {
    Json::Value roles( Json::arrayValue );
    for ( const QString &role : bandRoles )
      roles.append( role.toStdString() );
    v["band_roles"] = roles;
  }
  if ( !polarizations.isEmpty() )
  {
    Json::Value pol( Json::arrayValue );
    for ( const QString &p : polarizations )
      pol.append( p.toStdString() );
    v["polarizations"] = pol;
  }
  if ( resolutionMeters > 0.0 )
    v["resolution_m"] = resolutionMeters;
  if ( !radiometricState.isEmpty() )
    v["radiometric_state"] = radiometricState.toStdString();
  if ( cloudCoverPercent >= 0.0 )
    v["cloud_cover_percent"] = cloudCoverPercent;
  v["index"] = originalIndex;
  return v;
}

TemporalSceneRef TemporalSceneRef::fromJson( const Json::Value &v, QString *error )
{
  TemporalSceneRef s;
  if ( !v.isObject() || !v.isMember( "path" ) || !v["path"].isString() )
  {
    if ( error )
      *error = QStringLiteral( "scene entry needs a string 'path'" );
    return s;
  }
  auto requireStr = [&]( const char *key, QString *out ) {
    if ( !v.isMember( key ) )
      return true;
    if ( !v[key].isString() )
    {
      if ( error )
        *error = QStringLiteral( "scene '%1' must be a string" ).arg( QLatin1String( key ) );
      return false;
    }
    *out = QString::fromStdString( v[key].asString() );
    return true;
  };
  auto requireInt = [&]( const char *key, int *out ) {
    if ( !v.isMember( key ) )
      return true;
    if ( strictIntIfFits( v[key], out ) )
      return true;
    if ( error )
      *error = QStringLiteral( "scene '%1' must be an integer" ).arg( QLatin1String( key ) );
    return false;
  };

  s.path = QString::fromStdString( v["path"].asString() );
  if ( s.path.isEmpty() )
  {
    if ( error )
      *error = QStringLiteral( "scene 'path' must be non-empty" );
    return s;
  }
  if ( !requireStr( "asset_id", &s.assetId ) || !requireStr( "asset_revision", &s.assetRevision ) ||
       !requireStr( "time_source", &s.timeSource ) || !requireStr( "platform", &s.platform ) ||
       !requireStr( "processing_level", &s.processingLevel ) ||
       !requireInt( "quality_band", &s.qualityBand ) || !requireInt( "mask_band", &s.maskBand ) ||
       !requireInt( "derived_band", &s.derivedBand ) ||
       !requireInt( "index", &s.originalIndex ) )
    return s;
  if ( v.isMember( "time" ) )
  {
    if ( !v["time"].isString() )
    {
      if ( error )
        *error = QStringLiteral( "scene 'time' must be a string" );
      return s;
    }
    s.time = parseAcquisitionTime( QString::fromStdString( v["time"].asString() ) );
    // Preserve a serialized time_source ("metadata"/"explicit"/...): the
    // descriptor round-trip must be byte-stable or record-vs-file descriptor
    // comparison (fingerprint identity, project reopen) breaks. "descriptor"
    // is only the default for documents that did not carry the provenance.
    if ( s.timeSource.isEmpty() )
      s.timeSource = QStringLiteral( "descriptor" );
  }
  if ( v.isMember( "bands" ) )
  {
    if ( !v["bands"].isObject() )
    {
      if ( error )
        *error = QStringLiteral( "scene 'bands' must be an object of role->band" );
      return s;
    }
    for ( auto it = v["bands"].begin(); it != v["bands"].end(); ++it )
    {
      int band = 0;
      if ( !strictIntIfFits( *it, &band ) )
      {
        if ( error )
          *error = QStringLiteral( "scene 'bands.%1' must be an integer" )
                       .arg( QString::fromStdString( it.name() ) );
        return s;
      }
      s.bandOverrides[QString::fromStdString( it.name() )] = band;
    }
  }
  // Multimodal observation contract (goal §11): optional additive fields.
  // Unknown keys are ignored (forward compatibility); known keys are
  // type-checked so a malformed contract fails loudly instead of silently
  // degrading to the optical default.
  if ( !requireStr( "modality", &s.modality ) || !requireStr( "sensor", &s.sensor )
       || !requireStr( "radiometric_state", &s.radiometricState ) )
    return s;
  const auto requireStrList = [&]( const char *key, QStringList *out ) {
    if ( !v.isMember( key ) )
      return true;
    if ( !v[key].isArray() )
    {
      if ( error )
        *error = QStringLiteral( "scene '%1' must be an array of strings" )
                     .arg( QLatin1String( key ) );
      return false;
    }
    for ( const auto &item : v[key] )
    {
      if ( !item.isString() )
      {
        if ( error )
          *error = QStringLiteral( "scene '%1' must be an array of strings" )
                       .arg( QLatin1String( key ) );
        return false;
      }
      out->append( QString::fromStdString( item.asString() ) );
    }
    return true;
  };
  if ( !requireStrList( "band_roles", &s.bandRoles )
       || !requireStrList( "polarizations", &s.polarizations ) )
    return s;
  if ( v.isMember( "resolution_m" ) )
  {
    if ( !v["resolution_m"].isNumeric() )
    {
      if ( error )
        *error = QStringLiteral( "scene 'resolution_m' must be a number" );
      return s;
    }
    s.resolutionMeters = v["resolution_m"].asDouble();
  }
  if ( v.isMember( "cloud_cover_percent" ) )
  {
    if ( !v["cloud_cover_percent"].isNumeric() )
    {
      if ( error )
        *error = QStringLiteral( "scene 'cloud_cover_percent' must be a number" );
      return s;
    }
    s.cloudCoverPercent = v["cloud_cover_percent"].asDouble();
  }
  return s;
}

bool inspectScene( const QString &path, const QString &explicitTime,
                   TemporalSceneRef *out, QString *error )
{
  ensureGdalInit();
  out->path = path;
  GdalDatasetWrapper ds;
  if ( !ds.open( path ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot open raster: %1" ).arg( path );
    return false;
  }

  out->platform = datasetMetadataItem( ds, "SICNU_SPACECRAFT" );
  out->processingLevel = datasetMetadataItem( ds, "SICNU_PROCESSING_LEVEL" );

  // Multimodal observation contract (Platform 3.0): product metadata fills the
  // multimodal fields ONLY when the caller did not claim them inline, so an
  // explicit scene declaration always wins and legacy descriptors are stable.
  if ( out->sensor.isEmpty() )
    out->sensor = datasetMetadataItem( ds, "SICNU_SENSOR" );
  if ( out->radiometricState.isEmpty() )
    out->radiometricState = datasetMetadataItem( ds, "SICNU_RADIOMETRIC_STATE" );
  if ( out->polarizations.isEmpty() )
  {
    const QString pol = datasetMetadataItem( ds, "SICNU_POLARIZATIONS" );
    if ( !pol.isEmpty() )
    {
      const QStringList tokens =
        pol.split( ',', Qt::SkipEmptyParts );
      for ( const QString &t : tokens )
        out->polarizations << t.trimmed();
    }
  }
  if ( out->modality.isEmpty() )
  {
    const QString declared = datasetMetadataItem( ds, "SICNU_MODALITY" );
    if ( !declared.isEmpty() )
    {
      out->modality = declared;
    }
    else
    {
      const Modality inferred = inferModalityFromClues(
        out->platform, out->sensor, out->radiometricState, out->bandRoles );
      if ( inferred != Modality::Unknown )
        out->modality = modalityToString( inferred );
    }
  }

  if ( !explicitTime.isEmpty() )
  {
    out->time = parseAcquisitionTime( explicitTime );
    out->timeSource = QStringLiteral( "explicit" );
    if ( !out->time.valid && error )
      *error = QStringLiteral( "invalid explicit time '%1' for %2" ).arg( explicitTime, path );
    return out->time.valid;
  }

  const QString meta = datasetMetadataItem( ds, "SICNU_ACQUISITION_DATE" );
  if ( !meta.isEmpty() )
  {
    out->time = parseAcquisitionTime( meta );
    if ( out->time.valid )
    {
      out->timeSource = QStringLiteral( "metadata" );
      return true;
    }
  }

  out->time = timeFromFilename( path );
  if ( out->time.valid )
  {
    out->timeSource = QStringLiteral( "filename" );
    return true;
  }
  out->timeSource = QString();
  return true; // opened fine; time missing is a preflight issue, not an open failure
}

bool TemporalSceneRef::parseInline( const Json::Value &entry, int index,
                                    TemporalSceneRef *out, QString *error,
                                    bool inspectRaster )
{
  if ( !out )
    return false;

  QString path;
  QString explicitTime;
  TemporalSceneRef s;
  s.originalIndex = index;

  if ( entry.isString() )
  {
    path = QString::fromStdString( entry.asString() );
  }
  else if ( entry.isObject() && entry.isMember( "path" ) && entry["path"].isString() )
  {
    path = QString::fromStdString( entry["path"].asString() );
    if ( entry.isMember( "time" ) )
    {
      if ( !entry["time"].isString() )
      {
        if ( error )
          *error = QStringLiteral( "scene 'time' must be a string" );
        return false;
      }
      explicitTime = QString::fromStdString( entry["time"].asString() );
    }

    if ( entry.isMember( "bands" ) )
    {
      if ( !entry["bands"].isObject() )
      {
        if ( error )
          *error = QStringLiteral( "scene 'bands' must be an object of role->band" );
        return false;
      }
      for ( auto it = entry["bands"].begin(); it != entry["bands"].end(); ++it )
      {
        int band = 0;
        if ( !strictIntIfFits( *it, &band ) )
        {
          if ( error )
            *error = QStringLiteral( "scene 'bands.%1' must be an integer" )
                       .arg( QString::fromStdString( it.name() ) );
          return false;
        }
        s.bandOverrides[QString::fromStdString( it.name() )] = band;
      }
    }

    if ( entry.isMember( "quality_band" ) )
    {
      int band = 0;
      if ( !strictIntIfFits( entry["quality_band"], &band ) )
      {
        if ( error )
          *error = QStringLiteral( "scene 'quality_band' must be an integer" );
        return false;
      }
      s.qualityBand = band;
    }
    if ( entry.isMember( "mask_band" ) )
    {
      int band = 0;
      if ( !strictIntIfFits( entry["mask_band"], &band ) )
      {
        if ( error )
          *error = QStringLiteral( "scene 'mask_band' must be an integer" );
        return false;
      }
      s.maskBand = band;
    }
    if ( entry.isMember( "derived_band" ) )
    {
      int band = 0;
      if ( !strictIntIfFits( entry["derived_band"], &band ) )
      {
        if ( error )
          *error = QStringLiteral( "scene 'derived_band' must be an integer" );
        return false;
      }
      s.derivedBand = band;
    }
    if ( entry.isMember( "asset_id" ) && entry["asset_id"].isString() )
      s.assetId = QString::fromStdString( entry["asset_id"].asString() );
    if ( entry.isMember( "asset_revision" ) && entry["asset_revision"].isString() )
      s.assetRevision = QString::fromStdString( entry["asset_revision"].asString() );

    // EN-04-F08: a present field with the wrong JSON type used to be dropped
    // while parseInline still returned true. fromJson rejects the same shape.
    if ( entry.isMember( "modality" ) )
    {
      if ( !entry["modality"].isString() )
      {
        if ( error )
          *error = QStringLiteral( "scene 'modality' must be a string" );
        return false;
      }
      s.modality = QString::fromStdString( entry["modality"].asString() );
    }
    if ( entry.isMember( "sensor" ) )
    {
      if ( !entry["sensor"].isString() )
      {
        if ( error )
          *error = QStringLiteral( "scene 'sensor' must be a string" );
        return false;
      }
      s.sensor = QString::fromStdString( entry["sensor"].asString() );
    }
    if ( entry.isMember( "radiometric_state" ) && entry["radiometric_state"].isString() )
      s.radiometricState = QString::fromStdString( entry["radiometric_state"].asString() );
    if ( entry.isMember( "resolution_m" ) && entry["resolution_m"].isNumeric() )
      s.resolutionMeters = entry["resolution_m"].asDouble();
    if ( entry.isMember( "cloud_cover_percent" ) && entry["cloud_cover_percent"].isNumeric() )
      s.cloudCoverPercent = entry["cloud_cover_percent"].asDouble();
    if ( entry.isMember( "polarizations" ) )
    {
      if ( !entry["polarizations"].isArray() )
      {
        if ( error )
          *error = QStringLiteral( "scene 'polarizations' must be an array of strings" );
        return false;
      }
      for ( const auto &p : entry["polarizations"] )
      {
        if ( !p.isString() )
        {
          if ( error )
            *error = QStringLiteral( "scene 'polarizations' must be an array of strings" );
          return false;
        }
        s.polarizations.append( QString::fromStdString( p.asString() ) );
      }
    }
    if ( entry.isMember( "band_roles" ) && entry["band_roles"].isArray() )
    {
      for ( const auto &r : entry["band_roles"] )
      {
        if ( r.isString() )
          s.bandRoles.append( QString::fromStdString( r.asString() ) );
      }
    }
  }
  else
  {
    if ( error )
      *error = QStringLiteral( "scene entry must be a path string or object with 'path'" );
    return false;
  }

  if ( path.trimmed().isEmpty() )
  {
    if ( error )
      *error = QStringLiteral( "scene 'path' must not be empty" );
    return false;
  }

  if ( inspectRaster )
  {
    QString inspectErr;
    if ( !inspectScene( path, explicitTime, &s, &inspectErr ) )
    {
      if ( error )
        *error = inspectErr;
      return false;
    }
    if ( !s.time.valid && !explicitTime.isEmpty() )
    {
      if ( error )
        *error = QStringLiteral( "invalid explicit time '%1' for %2" ).arg( explicitTime, path );
      return false;
    }
  }
  else
  {
    s.path = path;
    if ( !explicitTime.isEmpty() )
    {
      s.time = parseAcquisitionTime( explicitTime );
      s.timeSource = QStringLiteral( "explicit" );
    }
  }

  *out = std::move( s );
  return true;
}

bool TemporalCollection::fromInlineScenes( const Json::Value &scenesJson,
                                          TemporalCollection *out,
                                          QString *error,
                                          const Json::Value &timesJson,
                                          const Json::Value &globalBandsJson,
                                          const QString &name,
                                          bool inspectRasters )
{
  if ( !scenesJson.isArray() || scenesJson.empty() )
  {
    if ( error )
      *error = QStringLiteral( "'scenes' must be a non-empty array" );
    return false;
  }

  TemporalCollection collection;
  collection.setName( name );
  const int sceneCount = static_cast<int>( scenesJson.size() );
  collection.scenes().reserve( sceneCount );

  for ( int i = 0; i < sceneCount; ++i )
  {
    TemporalSceneRef s;
    QString itemErr;
    if ( !TemporalSceneRef::parseInline( scenesJson[i], i, &s, &itemErr, inspectRasters ) )
    {
      if ( error )
        *error = QStringLiteral( "scenes[%1]: %2" ).arg( i ).arg( itemErr );
      return false;
    }
    collection.scenes().push_back( std::move( s ) );
  }

  if ( timesJson.isArray() && !timesJson.empty() )
  {
    if ( static_cast<int>( timesJson.size() ) != sceneCount )
    {
      if ( error )
        *error = QStringLiteral( "'times' length (%1) must match 'scenes' length (%2)" )
                   .arg( timesJson.size() ).arg( sceneCount );
      return false;
    }
    for ( int i = 0; i < sceneCount; ++i )
    {
      const auto &t = timesJson[i];
      if ( !t.isString() )
      {
        if ( error )
          *error = QStringLiteral( "times[%1] must be a string" ).arg( i );
        return false;
      }
      const QString iso = QString::fromStdString( t.asString() );
      if ( iso.isEmpty() )
        continue;
      collection.scenes()[i].time = parseAcquisitionTime( iso );
      collection.scenes()[i].timeSource = QStringLiteral( "explicit" );
      if ( !collection.scenes()[i].time.valid )
      {
        if ( error )
          *error = QStringLiteral( "invalid time '%1' for scene %2" ).arg( iso ).arg( i );
        return false;
      }
    }
  }

  if ( globalBandsJson.isObject() && !globalBandsJson.empty() )
  {
    for ( TemporalSceneRef &s : collection.scenes() )
    {
      for ( auto it = globalBandsJson.begin(); it != globalBandsJson.end(); ++it )
      {
        int band = 0;
        if ( strictIntIfFits( *it, &band ) && band > 0 )
        {
          const QString role = QString::fromStdString( it.name() );
          if ( s.bandOverrides.find( role ) == s.bandOverrides.end() )
            s.bandOverrides[role] = band; // scene-specific declarations win over global defaults
        }
      }
    }
  }

  collection.sortScenes();
  if ( out )
    *out = std::move( collection );
  return true;
}

TemporalCollection TemporalCollection::fromScenePaths( const QStringList &paths,
                                                       const QStringList &explicitTimes,
                                                       const QString &name )
{
  TemporalCollection c;
  c.m_name = name;
  c.m_scenes.reserve( paths.size() );
  for ( int i = 0; i < paths.size(); ++i )
  {
    TemporalSceneRef s;
    const QString explicitTime = i < explicitTimes.size() ? explicitTimes.at( i ) : QString();
    QString err;
    inspectScene( paths.at( i ), explicitTime, &s, &err );
    s.originalIndex = i;
    c.m_scenes.push_back( std::move( s ) );
  }
  c.sortScenes();
  return c;
}

void TemporalCollection::sortScenes()
{
  std::stable_sort( m_scenes.begin(), m_scenes.end(),
                    []( const TemporalSceneRef &a, const TemporalSceneRef &b ) {
                      if ( a.time.valid != b.time.valid )
                        return a.time.valid && !b.time.valid; // valid times first
                      if ( a.time.valid && a.time.epochMillis != b.time.epochMillis )
                        return a.time.epochMillis < b.time.epochMillis;
                      return a.originalIndex < b.originalIndex;
                    } );
}

int TemporalCollection::applyDuplicatePolicy( DuplicatePolicy policy, QStringList *droppedPaths )
{
  int dropped = 0;
  if ( policy == DuplicatePolicy::KeepAll )
    return 0;
  QVector<TemporalSceneRef> unique;
  unique.reserve( m_scenes.size() );
  for ( const TemporalSceneRef &s : m_scenes )
  {
    const bool dup = !unique.isEmpty() && s.time.valid &&
                     unique.last().time.valid &&
                     unique.last().time.epochMillis == s.time.epochMillis;
    if ( dup )
    {
      ++dropped;
      if ( droppedPaths )
        droppedPaths->append( s.path );
    }
    else
    {
      unique.push_back( s );
    }
  }
  m_scenes = unique;
  return dropped;
}

QString TemporalCollection::timeRangeStartIso() const
{
  for ( const TemporalSceneRef &s : m_scenes )
    if ( s.time.valid )
      return s.time.iso;
  return {};
}

QString TemporalCollection::timeRangeEndIso() const
{
  for ( int i = m_scenes.size() - 1; i >= 0; --i )
    if ( m_scenes.at( i ).time.valid )
      return m_scenes.at( i ).time.iso;
  return {};
}

Json::Value TemporalCollection::toJson() const
{
  Json::Value v( Json::objectValue );
  v["version"] = kDescriptorVersion;
  v["name"] = m_name.toStdString();
  v["duplicate_policy"] = m_duplicatePolicy == DuplicatePolicy::Reject ? "reject" : "keep_all";
  Json::Value scenes( Json::arrayValue );
  for ( const TemporalSceneRef &s : m_scenes )
    scenes.append( s.toJson() );
  v["scenes"] = scenes;
  return v;
}

bool TemporalCollection::fromJson( const Json::Value &v, TemporalCollection *out, QString *error )
{
  if ( !v.isObject() || !v.isMember( "scenes" ) || !v["scenes"].isArray() )
  {
    if ( error )
      *error = QStringLiteral( "not a temporal collection descriptor (missing scenes array)" );
    return false;
  }
  TemporalCollection c;
  if ( v.isMember( "version" ) )
  {
    int versionInt = 0;
    const bool fits = strictIntIfFits( v["version"], &versionInt );
    if ( !fits || versionInt > kDescriptorVersion )
    {
      if ( error )
      {
        QString shown = QStringLiteral( "?" );
        if ( fits )
          shown = QString::number( versionInt );
        else if ( v["version"].isNumeric() )
        {
          const double number = v["version"].asDouble();
          if ( std::isfinite( number ) )
            shown = QString::number( number );
        }
        *error = QStringLiteral( "unsupported collection descriptor version %1 (supported: %2)" )
                     .arg( shown )
                     .arg( kDescriptorVersion );
      }
      return false;
    }
  }
  if ( v.isMember( "name" ) && !v["name"].isString() )
  {
    if ( error )
      *error = QStringLiteral( "'name' must be a string" );
    return false;
  }
  if ( v.isMember( "name" ) )
    c.m_name = QString::fromStdString( v["name"].asString() );
  if ( v.isMember( "duplicate_policy" ) && !v["duplicate_policy"].isString() )
  {
    if ( error )
      *error = QStringLiteral( "'duplicate_policy' must be a string" );
    return false;
  }
  if ( v.isMember( "duplicate_policy" ) )
  {
    bool ok = false;
    c.m_duplicatePolicy = duplicatePolicyFromString(
      QString::fromStdString( v["duplicate_policy"].asString() ), &ok );
    if ( !ok )
    {
      if ( error )
        *error = QStringLiteral( "'duplicate_policy' must be keep_all or reject" );
      return false;
    }
  }
  for ( const Json::Value &sv : v["scenes"] )
  {
    QString err;
    TemporalSceneRef s = TemporalSceneRef::fromJson( sv, &err );
    if ( !err.isEmpty() || s.path.isEmpty() )
    {
      if ( error )
        *error = err.isEmpty()
                     ? QStringLiteral( "scene entry needs a string 'path'" )
                     : QStringLiteral( "scene %1: %2" ).arg( s.path.isEmpty() ? QString() : s.path ).arg( err );
      return false;
    }
    c.m_scenes.push_back( std::move( s ) );
  }
  c.sortScenes();
  if ( out )
    *out = std::move( c );
  return true;
}

bool TemporalCollection::save( const QString &filePath ) const
{
  // EN-04-F07: Truncate plus QFile::remove on a short write deleted a
  // previously good descriptor. Stage the new bytes and commit only if the
  // write completes.
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  std::unique_ptr<Json::StreamWriter> writer( builder.newStreamWriter() );
  std::ostringstream oss;
  const int jsonWriteStatus = writer->write( toJson(), &oss );
  if ( jsonWriteStatus != 0 || !oss )
    return false;
  const std::string encoded = oss.str();
  QSaveFile f( filePath );
  if ( !f.open( QIODevice::WriteOnly | QIODevice::Text ) )
    return false;
  const qint64 wrote = f.write( encoded.data(), static_cast<qint64>( encoded.size() ) );
  if ( wrote != static_cast<qint64>( encoded.size() ) )
  {
    f.cancelWriting();
    return false;
  }
  return f.commit();
}

bool TemporalCollection::load( const QString &filePath, TemporalCollection *out, QString *error )
{
  QFile f( filePath );
  if ( !f.open( QIODevice::ReadOnly | QIODevice::Text ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot open collection descriptor: %1" ).arg( filePath );
    return false;
  }
  constexpr qint64 kMaxDescriptorBytes = 64 * 1024 * 1024;
  const QByteArray raw = f.read( kMaxDescriptorBytes + 1 );
  if ( raw.size() > kMaxDescriptorBytes )
  {
    if ( error )
      *error = QStringLiteral( "collection descriptor exceeds the 64 MiB size limit: %1" ).arg( filePath );
    return false;
  }
  // #2759: bounded parse — depth pin + byte cap. The QFile read above is
  // bounded too, so the cap constrains peak memory rather than only the
  // already-materialized parser input.
  Json::Value v;
  std::string parseErr;
  if ( !sicnu::jsonio::parseBounded( std::string_view( raw.constData(), static_cast<std::size_t>( raw.size() ) ), v, &parseErr, 128, 64 * 1024 * 1024 ) )
  {
    if ( error )
      *error = QStringLiteral( "invalid collection JSON: %1" ).arg( QString::fromStdString( parseErr ) );
    return false;
  }
  return fromJson( v, out, error );
}

DuplicatePolicy duplicatePolicyFromString( const QString &token, bool *ok )
{
  const QString t = token.trimmed().toLower();
  if ( t == QLatin1String( "keep_all" ) || t.isEmpty() )
  {
    if ( ok )
      *ok = true;
    return DuplicatePolicy::KeepAll;
  }
  if ( t == QLatin1String( "reject" ) || t == QLatin1String( "reject_duplicate" ) )
  {
    if ( ok )
      *ok = true;
    return DuplicatePolicy::Reject;
  }
  if ( ok )
    *ok = false;
  return DuplicatePolicy::KeepAll;
}

} // namespace sicnu::temporal
