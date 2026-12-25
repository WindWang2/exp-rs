#include "rs_classification_project.h"

#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
constexpr int kCurrentVersion = 1;

QString modeOrDefault( const QString &mode )
{
  if ( mode == QLatin1String( "expert" ) )
    return QStringLiteral( "expert" );
  // Empty or absent → wizard (default).
  if ( mode.isEmpty() || mode == QLatin1String( "wizard" ) )
    return QStringLiteral( "wizard" );
  // Any other value is passed through verbatim so a mode written by a newer
  // version round-trips a load/save cycle; consumers normalize anything that
  // is not exactly "expert" to wizard on load.
  return mode;
}
} // namespace

bool RsClassificationProject::save( const QString &path,
                                    const RsClassificationProjectData &data )
{
  if ( path.isEmpty() )
    return false;

  QJsonObject root;
  root.insert( QStringLiteral( "version" ),
               data.version > 0 ? data.version : kCurrentVersion );
  root.insert( QStringLiteral( "workflowStep" ), data.workflowStep );
  root.insert( QStringLiteral( "workflowMode" ), modeOrDefault( data.workflowMode ) );
  root.insert( QStringLiteral( "sourceRasterPath" ), data.sourceRasterPath );
  root.insert( QStringLiteral( "roisPath" ), data.roisPath );
  root.insert( QStringLiteral( "classifiedRasterPath" ), data.classifiedRasterPath );
  root.insert( QStringLiteral( "postProcessRasterPath" ), data.postProcessRasterPath );
  root.insert( QStringLiteral( "postProcessVectorPath" ), data.postProcessVectorPath );
  root.insert( QStringLiteral( "evaluateReviewed" ), data.evaluateReviewed );
  root.insert( QStringLiteral( "accuracySource" ), data.accuracySource );
  if ( data.overallAccuracy >= 0.0 )
    root.insert( QStringLiteral( "overallAccuracy" ), data.overallAccuracy );
  if ( data.kappa >= 0.0 )
    root.insert( QStringLiteral( "kappa" ), data.kappa );
  if ( data.sourceRasterSizeBytes > 0 )
    root.insert( QStringLiteral( "sourceRasterSizeBytes" ), data.sourceRasterSizeBytes );
  if ( data.sourceRasterMtime > 0 )
    root.insert( QStringLiteral( "sourceRasterMtime" ), data.sourceRasterMtime );

  // Atomic save: a crash or full disk mid-write must never destroy the
  // pre-existing project — QSaveFile stages the bytes and commits with a
  // rename, so the old file survives any failure (X-EN-04-F17).
  QSaveFile f( path );
  if ( !f.open( QIODevice::WriteOnly ) )
    return false;
  const QByteArray bytes = QJsonDocument( root ).toJson( QJsonDocument::Indented );
  if ( f.write( bytes ) != bytes.size() )
  {
    f.cancelWriting();
    return false;
  }
  return f.commit();
}

bool RsClassificationProject::load( const QString &path,
                                    RsClassificationProjectData &data )
{
  // Reset to defaults so missing keys stay backward-compatible.
  data = RsClassificationProjectData{};

  if ( path.isEmpty() )
    return false;

  QFile f( path );
  if ( !f.open( QIODevice::ReadOnly ) )
    return false;

  const QJsonDocument doc = QJsonDocument::fromJson( f.readAll() );
  if ( !doc.isObject() )
    return false;

  const QJsonObject root = doc.object();

  // Version gate, consistent with the model sidecar loader: only the known
  // format version is accepted. A newer (or corrupt) version is refused
  // instead of fail-open misreading fields whose semantics may have changed.
  // A missing key keeps the legacy default so earliest-generation files load.
  const int version = root.value( QStringLiteral( "version" ) ).toInt( kCurrentVersion );
  if ( version != kCurrentVersion )
    return false;
  data.version = version;
  data.workflowStep = root.value( QStringLiteral( "workflowStep" ) ).toInt( 0 );
  data.workflowMode = root.value( QStringLiteral( "workflowMode" ) ).toString();
  if ( data.workflowMode.isEmpty() )
    data.workflowMode = QStringLiteral( "wizard" );

  data.sourceRasterPath =
    root.value( QStringLiteral( "sourceRasterPath" ) ).toString();
  data.roisPath = root.value( QStringLiteral( "roisPath" ) ).toString();
  data.classifiedRasterPath =
    root.value( QStringLiteral( "classifiedRasterPath" ) ).toString();
  data.postProcessRasterPath =
    root.value( QStringLiteral( "postProcessRasterPath" ) ).toString();
  data.postProcessVectorPath =
    root.value( QStringLiteral( "postProcessVectorPath" ) ).toString();

  data.evaluateReviewed =
    root.value( QStringLiteral( "evaluateReviewed" ) ).toBool( false );
  data.accuracySource =
    root.value( QStringLiteral( "accuracySource" ) ).toString();

  if ( root.contains( QStringLiteral( "overallAccuracy" ) ) )
    data.overallAccuracy =
      root.value( QStringLiteral( "overallAccuracy" ) ).toDouble( -1.0 );
  if ( root.contains( QStringLiteral( "kappa" ) ) )
    data.kappa = root.value( QStringLiteral( "kappa" ) ).toDouble( -1.0 );

  if ( root.contains( QStringLiteral( "sourceRasterSizeBytes" ) ) )
    data.sourceRasterSizeBytes =
      root.value( QStringLiteral( "sourceRasterSizeBytes" ) ).toInteger( 0 );
  if ( root.contains( QStringLiteral( "sourceRasterMtime" ) ) )
    data.sourceRasterMtime =
      root.value( QStringLiteral( "sourceRasterMtime" ) ).toInteger( 0 );

  return true;
}
