// src/processing/features/feature_cube.cpp
#include "feature_cube.h"

#include "processing/gdal/gdal_dataset_wrapper.h"

#include <gdal.h>

#include <cmath>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <sstream>
#include <QJsonDocument>
#include <algorithm>
#include <limits>

namespace sicnu::features
{

namespace
{
constexpr const char *kCubeKey = "SICNU_FEATURE_CUBE";
constexpr const char *kBandIdKey = "SICNU_FEATURE_ID";
constexpr const char *kBandRoleKey = "SICNU_FEATURE_ROLE";
constexpr const char *kBandUnitKey = "SICNU_FEATURE_UNIT";
/// GDAL metadata items live comfortably below 64 KiB; larger contracts spill
/// to the sidecar.
constexpr int kMaxDatasetItemChars = 60000;

Json::Value featureBandToJson( const FeatureBand &b )
{
  Json::Value v( Json::objectValue );
  v["id"] = b.id.toStdString();
  if ( !b.semanticRole.isEmpty() )
    v["role"] = b.semanticRole.toStdString();
  if ( !b.unit.isEmpty() )
    v["unit"] = b.unit.toStdString();
  if ( b.scale != 1.0 )
    v["scale"] = b.scale;
  if ( b.offset != 0.0 )
    v["offset"] = b.offset;
  v["band"] = b.band;
  if ( !b.sourcePath.isEmpty() )
    v["source_path"] = b.sourcePath.toStdString();
  if ( !b.sourceAssetId.isEmpty() )
    v["source_asset_id"] = b.sourceAssetId.toStdString();
  if ( !b.modality.isEmpty() )
    v["modality"] = b.modality.toStdString();
  if ( !b.time.kind.isEmpty() && b.time.kind != QLatin1String( "none" ) )
  {
    Json::Value t( Json::objectValue );
    t["kind"] = b.time.kind.toStdString();
    if ( !b.time.startIso.isEmpty() )
      t["start"] = b.time.startIso.toStdString();
    if ( !b.time.endIso.isEmpty() )
      t["end"] = b.time.endIso.toStdString();
    v["time"] = t;
  }
  if ( !std::isnan( b.nodata ) )
    v["nodata"] = b.nodata;
  return v;
}

bool featureBandFromJson( const Json::Value &v, int index, FeatureBand *out, QString *error )
{
  if ( !v.isObject() || !v.isMember( "id" ) || !v["id"].isString() )
  {
    if ( error )
      *error = QStringLiteral( "feature band %1 needs a string 'id'" ).arg( index );
    return false;
  }
  out->id = QString::fromStdString( v["id"].asString() );
  // asInt() throws outside int; an in-range fraction still truncates.
  out->band = index + 1;
  if ( v.isMember( "band" ) )
  {
    const Json::Value &bandValue = v["band"];
    if ( bandValue.isInt() )
      out->band = bandValue.asInt();
    else if ( bandValue.isNumeric() )
    {
      const double number = bandValue.asDouble();
      if ( std::isfinite( number ) &&
           number >= static_cast<double>( std::numeric_limits<int>::min() ) &&
           number <= static_cast<double>( std::numeric_limits<int>::max() ) )
        out->band = static_cast<int>( number );
    }
  }
  if ( v.isMember( "role" ) && v["role"].isString() )
    out->semanticRole = QString::fromStdString( v["role"].asString() );
  if ( v.isMember( "unit" ) && v["unit"].isString() )
    out->unit = QString::fromStdString( v["unit"].asString() );
  if ( v.isMember( "scale" ) && v["scale"].isNumeric() )
    out->scale = v["scale"].asDouble();
  if ( v.isMember( "offset" ) && v["offset"].isNumeric() )
    out->offset = v["offset"].asDouble();
  if ( v.isMember( "source_path" ) && v["source_path"].isString() )
    out->sourcePath = QString::fromStdString( v["source_path"].asString() );
  if ( v.isMember( "source_asset_id" ) && v["source_asset_id"].isString() )
    out->sourceAssetId = QString::fromStdString( v["source_asset_id"].asString() );
  if ( v.isMember( "modality" ) && v["modality"].isString() )
    out->modality = QString::fromStdString( v["modality"].asString() );
  if ( v.isMember( "time" ) && v["time"].isObject() )
  {
    const Json::Value &t = v["time"];
    if ( t.isMember( "kind" ) && t["kind"].isString() )
      out->time.kind = QString::fromStdString( t["kind"].asString() );
    if ( t.isMember( "start" ) && t["start"].isString() )
      out->time.startIso = QString::fromStdString( t["start"].asString() );
    if ( t.isMember( "end" ) && t["end"].isString() )
      out->time.endIso = QString::fromStdString( t["end"].asString() );
  }
  if ( v.isMember( "nodata" ) && v["nodata"].isNumeric() )
    out->nodata = v["nodata"].asDouble();
  return true;
}

bool writeSidecar( const QString &sidecarPath, const QString &json )
{
  QFile f( sidecarPath );
  if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    return false;
  // write() >= 0 accepts SHORT writes (partial JSON sidecar): require the
  // full payload and a clean flush/close, and remove the partial file on
  // any failure so no plausible-looking sidecar survives (#1043 contract).
  const QByteArray payload = json.toUtf8();
  f.write( payload );
  f.flush();
  f.close();
  const bool wroteAll = f.size() == static_cast<qint64>( payload.size() )
                        && f.error() == QFileDevice::NoError;
  if ( !wroteAll )
  {
    f.remove();
    return false;
  }
  return true;
}
} // namespace

Json::Value FeatureCubeContract::toJson() const
{
  Json::Value v( Json::objectValue );
  v["version"] = version;
  if ( !featureId.isEmpty() )
    v["feature_id"] = featureId.toStdString();
  if ( !generator.isEmpty() )
    v["generator"] = generator.toStdString();
  Json::Value bandsJson( Json::arrayValue );
  for ( const FeatureBand &b : bands )
    bandsJson.append( featureBandToJson( b ) );
  v["bands"] = bandsJson;
  if ( normalization.isObject() && !normalization.empty() )
    v["normalization"] = normalization;
  return v;
}

bool FeatureCubeContract::fromJson( const Json::Value &v, FeatureCubeContract *out,
                                    QString *error )
{
  if ( !out )
  {
    if ( error )
      *error = QStringLiteral( "feature cube contract output is null" );
    return false;
  }

  // Parsing is transactional: callers often reuse a contract object in a
  // retry loop, and a partially populated output is indistinguishable from a
  // valid sparse contract. Reset first, build in a temporary, and publish only
  // after every field and band has been validated.
  *out = FeatureCubeContract();
  FeatureCubeContract parsedContract;

  // R10-A/PR-10: asInt() on a string throws Json::LogicError and on a real
  // silently truncates (1.9 → v1). Require an integer version through the
  // error channel — never an exception, never a truncated accept.
  if ( !v.isObject() || !v.isMember( "version" ) || !v["version"].isInt()
       || v["version"].asInt() != 1 )
  {
    if ( error )
      *error = QStringLiteral( "unsupported feature cube contract version "
                               "(must be the integer 1)" );
    return false;
  }
  if ( v.isMember( "feature_id" ) && v["feature_id"].isString() )
    parsedContract.featureId = QString::fromStdString( v["feature_id"].asString() );
  if ( v.isMember( "generator" ) && v["generator"].isString() )
    parsedContract.generator = QString::fromStdString( v["generator"].asString() );
  if ( v.isMember( "normalization" ) )
  {
    if ( !v["normalization"].isObject() )
    {
      if ( error )
        *error = QStringLiteral( "feature cube contract 'normalization' must be an object" );
      return false;
    }
    parsedContract.normalization = v["normalization"];
  }
  if ( !v.isMember( "bands" ) || !v["bands"].isArray() || v["bands"].empty() )
  {
    if ( error )
      *error = QStringLiteral( "feature cube contract needs a non-empty 'bands' array" );
    return false;
  }
  int index = 0;
  QStringList ids;
  for ( const Json::Value &b : v["bands"] )
  {
    FeatureBand band;
    if ( !featureBandFromJson( b, index, &band, error ) )
      return false;
    if ( ids.contains( band.id ) )
    {
      if ( error )
        *error = QStringLiteral( "duplicate feature id '%1'" ).arg( band.id );
      return false;
    }
    ids << band.id;
    parsedContract.bands.push_back( band );
    ++index;
  }
  *out = parsedContract;
  return true;
}

bool writeFeatureCubeMetadata( void *datasetHandle, const FeatureCubeContract &contract,
                               const QString &sidecarPath, const QString &declaredSidecarName )
{
  GDALDatasetH ds = static_cast<GDALDatasetH>( datasetHandle );
  if ( !ds )
    return false;
  const QString json = QString::fromStdString(
    Json::writeString( Json::StreamWriterBuilder(), contract.toJson() ) );

  // GDALSetMetadataItem reports failure through its CPLErr return. Treat every
  // item write as part of the public write contract instead of inferring
  // success from the absence of a crash or assuming the driver persisted the
  // key.
  const auto setMetadataItem = []( GDALMajorObjectH object, const char *key,
                                   const QByteArray &value ) {
    return GDALSetMetadataItem( object, key, value.constData(), nullptr ) == CE_None;
  };

  if ( json.size() <= kMaxDatasetItemChars )
  {
    if ( !setMetadataItem( ds, kCubeKey, json.toUtf8() ) )
      return false;
  }
  else if ( !sidecarPath.isEmpty() )
  {
    if ( !writeSidecar( sidecarPath, json ) )
      return false;
    Json::Value stub( Json::objectValue );
    stub["version"] = 1;
    // Store only the conventional filename, not the writer's absolute path:
    // a raster and its sidecar must survive being moved together to another
    // directory. The reader resolves the name relative to the raster and
    // still refuses anything outside the adjacent conventional names.
    stub["sidecar"] =
      ( declaredSidecarName.isEmpty() ? QFileInfo( sidecarPath ).fileName()
                                      : declaredSidecarName ).toStdString();
    stub["band_count"] = static_cast<Json::ArrayIndex>( contract.bands.size() );
    const QString stubJson = QString::fromStdString(
      Json::writeString( Json::StreamWriterBuilder(), stub ) );
    if ( !setMetadataItem( ds, kCubeKey, stubJson.toUtf8() ) )
      return false;
  }
  else
  {
    return false;
  }

  // FeatureBand::band is a RASTER band index, so the valid range is the
  // dataset's band count — not contract.bands.size() (the number of declared
  // features), which rejected any band above the feature count
  // (R1-processing-P2-23).
  const int rasterBandCount = GDALGetRasterCount( ds );
  bool wroteAllBandItems = true;
  for ( const FeatureBand &b : contract.bands )
  {
    if ( b.band < 1 || b.band > rasterBandCount )
      continue;
    GDALRasterBandH band = GDALGetRasterBand( ds, b.band );
    if ( !band )
    {
      wroteAllBandItems = false;
      continue;
    }
    if ( !setMetadataItem( band, kBandIdKey, b.id.toUtf8() ) )
      wroteAllBandItems = false;
    if ( !b.semanticRole.isEmpty()
         && !setMetadataItem( band, kBandRoleKey, b.semanticRole.toUtf8() ) )
      wroteAllBandItems = false;
    if ( !b.unit.isEmpty()
         && !setMetadataItem( band, kBandUnitKey, b.unit.toUtf8() ) )
      wroteAllBandItems = false;
  }
  return wroteAllBandItems;
}

bool readFeatureCubeMetadata( const QString &rasterPath, FeatureCubeContract *out,
                              QString *error )
{
  if ( !out )
  {
    if ( error )
      *error = QStringLiteral( "feature cube contract output is null" );
    return false;
  }

  GdalDatasetWrapper ds;
  if ( !ds.open( rasterPath ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot open raster %1" ).arg( rasterPath );
    return false;
  }

  constexpr qint64 kMaxSidecarBytes = 4LL * 1024 * 1024;
  const QFileInfo rasterInfo( rasterPath );
  // Adjacent conventional names: `<raster>.features.json` (writers append
  // the suffix to the output path) and `<stem>.features.json` (the
  // feature-cube suites' fixture uses the stem).
  const QStringList allowedNames{
    rasterInfo.fileName() + QStringLiteral( ".features.json" ),
    rasterInfo.completeBaseName() + QStringLiteral( ".features.json" ) };
  const QString rasterDirCanonical =
    QFileInfo( rasterInfo.canonicalFilePath() ).absolutePath();
  const auto isAdjacentConventionalSidecar = [&]( const QFileInfo &info ) {
    const QString canonical = info.canonicalFilePath();
    return !canonical.isEmpty()
           && QFileInfo( canonical ).absolutePath() == rasterDirCanonical
           && allowedNames.contains( QFileInfo( canonical ).fileName() );
  };
  const auto conventionalSidecarPaths = [&]() {
    QStringList candidates{
      rasterInfo.absoluteFilePath() + QStringLiteral( ".features.json" ),
      rasterInfo.absoluteDir().filePath(
        rasterInfo.completeBaseName() + QStringLiteral( ".features.json" ) ) };
    candidates.removeDuplicates();
    return candidates;
  };

  Json::CharReaderBuilder builder;
  const auto parseJson = [&]( const QByteArray &bytes, Json::Value *target,
                              const QString &label ) {
    std::string parseErrors;
    std::istringstream stream( bytes.toStdString() );
    if ( !Json::parseFromStream( builder, stream, target, &parseErrors ) )
    {
      if ( error )
        *error = QStringLiteral( "invalid %1: %2" )
                   .arg( label, QString::fromStdString( parseErrors ) );
      return false;
    }
    return true;
  };
  const auto readSidecar = [&]( const QString &path, Json::Value *target ) {
    QFile f( path );
    if ( !f.open( QIODevice::ReadOnly ) )
    {
      if ( error )
        *error = QStringLiteral( "feature cube sidecar unreadable: %1" ).arg( path );
      return false;
    }
    const QByteArray sidecarBytes = f.read( kMaxSidecarBytes + 1 );
    if ( sidecarBytes.size() > kMaxSidecarBytes )
    {
      if ( error )
        *error = QStringLiteral( "feature cube sidecar exceeds the size bound: %1" )
                   .arg( path );
      return false;
    }
    return parseJson( sidecarBytes, target, QStringLiteral( "feature cube sidecar" ) );
  };

  Json::Value parsed;
  bool haveContractJson = false;
  const char *raw = GDALGetMetadataItem( static_cast<GDALDatasetH>( ds.dataset() ), kCubeKey, nullptr );
  if ( raw )
  {
    if ( !parseJson( QByteArray( raw ), &parsed, QStringLiteral( "feature cube metadata" ) ) )
      return false;
    haveContractJson = true;
  }
  else
  {
    // Writers can spill the contract to the conventional adjacent sidecar.
    // Reading must mirror that persistence contract even when the dataset has
    // no SICNU_FEATURE_CUBE item at all (for example after a driver dropped or
    // refused dataset-level metadata). Only fixed adjacent names are probed;
    // no path is taken from the raster or its metadata here.
    const QStringList candidates = conventionalSidecarPaths();
    for ( const QString &candidate : candidates )
    {
      const QFileInfo sidecarInfo( candidate );
      if ( !sidecarInfo.isFile() )
        continue;
      if ( !isAdjacentConventionalSidecar( sidecarInfo )
           || sidecarInfo.size() > kMaxSidecarBytes )
      {
        if ( error )
          *error = QStringLiteral( "feature cube sidecar is not an adjacent conventional "
                                   "sidecar or exceeds the size bound: %1" )
                     .arg( candidate );
        return false;
      }
      if ( !readSidecar( sidecarInfo.absoluteFilePath(), &parsed ) )
        return false;
      haveContractJson = true;
      break;
    }
    if ( !haveContractJson )
      return false;
  }

  // Sidecar indirection. The path comes from the raster being inspected, so
  // it is untrusted input: accept only the conventional adjacent names and
  // bound the read (F-S-processing-features-01-01 / R1-processing-P2-29).
  if ( parsed.isObject() && parsed.isMember( "sidecar" ) && parsed["sidecar"].isString() )
  {
    const QString declared = QString::fromStdString( parsed["sidecar"].asString() );
    const QString resolved =
      QFileInfo( declared ).isAbsolute()
        ? QFileInfo( declared ).absoluteFilePath()
        : QFileInfo( rasterInfo.absoluteDir(), declared ).absoluteFilePath();
    const QFileInfo resolvedInfo( resolved );
    QString sidecarToRead;
    if ( resolvedInfo.isFile() && resolvedInfo.isReadable()
         && isAdjacentConventionalSidecar( resolvedInfo )
         && resolvedInfo.size() <= kMaxSidecarBytes )
    {
      sidecarToRead = resolvedInfo.absoluteFilePath();
    }
    else
    {
      // The stub may carry a path captured before the raster was moved, or a
      // relative name whose target is missing. Fall back to the fixed
      // conventional adjacent names rather than losing the contract; those
      // names are trusted by construction and still receive the same
      // canonical-adjacency/readability/size checks.
      for ( const QString &candidate : conventionalSidecarPaths() )
      {
        const QFileInfo candidateInfo( candidate );
        if ( candidateInfo.isFile() && candidateInfo.isReadable()
             && isAdjacentConventionalSidecar( candidateInfo )
             && candidateInfo.size() <= kMaxSidecarBytes )
        {
          sidecarToRead = candidateInfo.absoluteFilePath();
          break;
        }
      }
      if ( sidecarToRead.isEmpty() )
      {
        if ( error )
          *error = QStringLiteral( "feature cube sidecar is not an adjacent conventional "
                                   "sidecar or exceeds the size bound: %1" )
                     .arg( resolved );
        return false;
      }
    }
    if ( !readSidecar( sidecarToRead, &parsed ) )
      return false;
  }

  return FeatureCubeContract::fromJson( parsed, out, error );
}

bool isFeatureCube( const QString &rasterPath )
{
  FeatureCubeContract c;
  return readFeatureCubeMetadata( rasterPath, &c );
}

ModelInputMatch matchesModelInput( const FeatureCubeContract &cube,
                                   const QStringList &requiredBandRoles,
                                   int expectedBandCount, const QString &expectedModality )
{
  ModelInputMatch m;
  QStringList roles;
  for ( const FeatureBand &b : cube.bands )
  {
    if ( !b.semanticRole.isEmpty() )
      roles << b.semanticRole.toLower();
  }

  for ( const QString &required : requiredBandRoles )
  {
    if ( !roles.contains( required.toLower() ) )
    {
      ++m.missingRoles;
      m.problems << QStringLiteral( "cube lacks required role '%1'" ).arg( required );
    }
  }
  if ( expectedBandCount > 0 )
  {
    m.bandCountDelta = cube.bands.size() - expectedBandCount;
    if ( m.bandCountDelta != 0 )
    {
      m.problems << QStringLiteral( "cube has %1 bands, model input expects %2" )
                      .arg( cube.bands.size() )
                      .arg( expectedBandCount );
    }
  }
  if ( !expectedModality.isEmpty() )
  {
    QStringList modalities;
    for ( const FeatureBand &b : cube.bands )
    {
      if ( !b.modality.isEmpty() && !modalities.contains( b.modality ) )
        modalities << b.modality;
    }
    if ( !modalities.contains( expectedModality ) && !modalities.isEmpty() )
      m.problems << QStringLiteral( "cube modalities (%1) do not include model domain '%2'" )
                      .arg( modalities.join( QLatin1String( "/" ) ), expectedModality );
  }
  m.ok = m.problems.isEmpty();
  return m;
}

} // namespace sicnu::features
