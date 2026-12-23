/***************************************************************************
  rs_classifier_labels_sidecar.h — fail-closed {model, .labels.json} pair (#1175).
  A NEW-format save always stamps `<model>.labels.required`. Load fails closed
  when the stamp is present but the sidecar is missing/malformed; absence of
  both files remains the legacy-tolerant path.
 ***************************************************************************/
#pragma once

#include "geospatial/util/atomic_fs.h"
#include <QFile>

#include <utility>
#include <QJsonArray>
#include <QJsonDocument>
#include <QString>

namespace sicnu::classification::labels_sidecar
{

inline QString sidecarPath( const QString &modelPath )
{
  return modelPath + QStringLiteral( ".labels.json" );
}

inline QString requiredStampPath( const QString &modelPath )
{
  return modelPath + QStringLiteral( ".labels.required" );
}

/// Full {model, labels-pair} transactional save (#2841): the caller's model
/// writer (e.g. cv::Algorithm::save) receives a STAGED path, so neither the
/// model nor the pair ever overwrites the previous generation in place. All
/// three members publish through one rollback-protected, journaled member
/// publish — writePair() failing no longer deletes the new model over the
/// corpse of the old one. The pair lands before the model: the model file
/// itself is the load-time gate (a missing/corrupt model fails the cv load
/// before labels are ever consulted), so it publishes last.
/// Returns false with everything cleaned up on any failure; the previous
/// generation stays untouched throughout.
template <typename WriteModel>
inline bool writeModelAndPair( const QString &modelPath, const QJsonDocument &doc,
                               WriteModel &&writeModel )
{
  const QString side = sidecarPath( modelPath );
  const QString stamp = requiredStampPath( modelPath );
  const std::string target = modelPath.toStdString();
  const std::string stagedModel =
    sicnu::geo::atomic_fs::reservedStagedPathFor( target );
  const std::string stagedSide =
    sicnu::geo::atomic_fs::reservedStagedPathFor( side.toStdString() );
  const std::string stagedStamp =
    sicnu::geo::atomic_fs::reservedStagedPathFor( stamp.toStdString() );

  auto discardStaged = [&] {
    sicnu::geo::atomic_fs::removeFileQuiet( stagedModel );
    sicnu::geo::atomic_fs::removeFileQuiet( stagedSide );
    sicnu::geo::atomic_fs::removeFileQuiet( stagedStamp );
  };

  if ( !writeModel( QString::fromStdString( stagedModel ) ) )
  {
    discardStaged();
    return false;
  }
  {
    QFile f( QString::fromStdString( stagedSide ) );
    if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    {
      discardStaged();
      return false;
    }
    const QByteArray bytes = doc.toJson( QJsonDocument::Compact );
    if ( f.write( bytes ) != bytes.size() || !f.flush() )
    {
      f.close();
      discardStaged();
      return false;
    }
  }
  {
    QFile st( QString::fromStdString( stagedStamp ) );
    if ( !st.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    {
      discardStaged();
      return false;
    }
    if ( st.write( "1", 1 ) != 1 || !st.flush() )
    {
      st.close();
      discardStaged();
      return false;
    }
  }
  try
  {
    sicnu::geo::atomic_fs::fsyncFile( stagedModel );
    sicnu::geo::atomic_fs::fsyncFile( stagedSide );
    sicnu::geo::atomic_fs::fsyncFile( stagedStamp );
    // Sidecar first, stamp next, model last — with rollback on failure and
    // a publish journal covering the crash window.
    sicnu::geo::atomic_fs::publishStagedMembers( {
      { stagedSide, side.toStdString() },
      { stagedStamp, stamp.toStdString() },
      { stagedModel, target },
    } );
  }
  catch ( const std::exception & )
  {
    discardStaged();
    return false;
  }
  return true;
}

enum class LoadStatus
{
  Ok,            ///< sidecar parsed into @p outArray
  LegacyMissing, ///< no stamp and no sidecar — pre-#1175 model
  Failed,        ///< stamp present but sidecar missing/malformed, or I/O error
};

inline LoadStatus loadArray( const QString &modelPath, QJsonArray &outArray )
{
  outArray = QJsonArray();
  const QString side = sidecarPath( modelPath );
  const QString stamp = requiredStampPath( modelPath );
  const bool stamped = QFile::exists( stamp );
  QFile f( side );
  if ( !f.exists() )
    return stamped ? LoadStatus::Failed : LoadStatus::LegacyMissing;
  if ( !f.open( QIODevice::ReadOnly ) )
    return LoadStatus::Failed;
  const QJsonDocument doc = QJsonDocument::fromJson( f.readAll() );
  if ( !doc.isArray() || doc.array().isEmpty() )
    return stamped ? LoadStatus::Failed : LoadStatus::LegacyMissing;
  outArray = doc.array();
  return LoadStatus::Ok;
}

} // namespace sicnu::classification::labels_sidecar
