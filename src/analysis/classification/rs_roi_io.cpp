// rs_roi_io.cpp — Phase 10A: ESRI Shapefile (via QgsVectorFileWriter) + sidecar JSON
#include "rs_roi_io.h"
#include "rs_roi_collection.h"
#include "rs_class_def.h"
#include "rs_roi.h"

#include "platform/durable_sidecar.h"

#include "geospatial/util/atomic_fs.h"

#include "qgsvectorfilewriter.h"
#include "qgsvectorlayer.h"
#include "qgsfeature.h"
#include "qgsfeatureiterator.h"
#include "qgsfields.h"
#include "qgsfield.h"
#include "qgscoordinatereferencesystem.h"
#include "qgscoordinatetransformcontext.h"
#include "qgscoordinatetransform.h"
#include "qgsproject.h"
#include "qgis.h"
#include "qgsexception.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <QtGlobal>

namespace
{
  QString sidecarPath( const QString &shp )
  {
    QFileInfo fi( shp );
    return fi.absolutePath() + QStringLiteral( "/" ) + fi.completeBaseName() + QStringLiteral( ".classes.json" );
  }

  QByteArray serializeSidecar( const RsRoiCollection &col )
  {
    QJsonArray arr;
    const QHash<int, RsClassDef> defs = col.classDefs();
    // Sort by id for stable on-disk order.
    QList<int> ids = defs.keys();
    std::sort( ids.begin(), ids.end() );
    for ( int id : ids )
    {
      const RsClassDef &d = defs.value( id );
      QJsonObject o;
      o[QStringLiteral( "id" )] = d.id();
      o[QStringLiteral( "name" )] = d.name();
      o[QStringLiteral( "color" )] = d.color().name();
      arr.append( o );
    }
    QJsonObject root;
    root[QStringLiteral( "version" )] = 1;
    root[QStringLiteral( "classes" )] = arr;
    return QJsonDocument( root ).toJson();
  }

  bool readSidecar( const QString &shp, RsRoiCollection &col )
  {
    // R6: resolve main -> .last-good with a typed source, so a torn main
    // (a kill mid-save used to leave one) recovers from the generation the
    // last successful write rotated. Missing stays a plain no-op.
    const sicnu::platform::sidecar::ReadResult read = sicnu::platform::sidecar::read(
      sidecarPath( shp ).toUtf8().constData(),
      sicnu::platform::sidecar::kDefaultLastGoodSuffix );
    using sicnu::platform::sidecar::ReadSource;
    if ( read.source == ReadSource::Missing )
      return true; // missing sidecar is OK; classes stay empty
    if ( read.source == ReadSource::Corrupt ) {
      qWarning() << "RsRoiIO: sidecar unreadable for" << sidecarPath( shp )
                 << read.error.c_str();
      return false;
    }
    if ( read.source == ReadSource::LastGood ) {
      // #2969: recovered bytes are NOT the current generation — the main
      // sidecar was missing or unreadable and these class definitions come
      // from the last successful rotation. Surface the degraded recovery
      // instead of silently presenting them as business truth.
      qWarning() << "RsRoiIO: main sidecar missing/unreadable for" << sidecarPath( shp )
                 << "— class definitions RECOVERED from the last-good snapshot"
                 << "and may be stale; re-save the ROIs to republish the current generation."
                 << read.error.c_str();
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(
      QByteArray( read.bytes.data(), static_cast<int>( read.bytes.size() ) ), &err );
    if ( err.error != QJsonParseError::NoError || !doc.isObject() ) {
      qWarning() << "RsRoiIO: sidecar parse error:" << err.errorString();
      return false;
    }
    // Version gate, same fail-closed discipline as the scaler/model
    // sidecars: v1 is the only format the writer emits; a newer version is
    // refused instead of fail-open misread.
    const int version = doc.object().value( QStringLiteral( "version" ) ).toInt( 1 );
    if ( version != 1 ) {
      qWarning() << "RsRoiIO: sidecar version" << version << "is not supported";
      return false;
    }
    const QJsonArray arr = doc.object().value( QStringLiteral( "classes" ) ).toArray();
    for ( const auto &v : arr )
    {
      const QJsonObject o = v.toObject();
      // A missing/non-integral id used to coerce to class 0 through
      // toInt(), silently re-keying the class definitions. The id is the
      // sidecar's primary key — refuse the corrupt entry typed.
      const QJsonValue idVal = o.value( QStringLiteral( "id" ) );
      const double idD = idVal.toDouble( -1.0 );
      const int id = static_cast<int>( idD );
      if ( !idVal.isDouble() || static_cast<double>( id ) != idD ) {
        qWarning() << "RsRoiIO: sidecar class entry without a valid integer id in" << sidecarPath( shp );
        return false;
      }
      col.setClassDef( RsClassDef(
        id,
        o.value( QStringLiteral( "name" ) ).toString(),
        QColor( o.value( QStringLiteral( "color" ) ).toString() )
      ) );
    }
    return true;
  }
} // namespace

bool RsRoiIO::save( const QString &shp, const RsRoiCollection &col, const QgsCoordinateReferenceSystem &crs )
{
  // Field schema — `cls_id` chosen to avoid OGR reserved keyword risk (spec §4.7).
  QgsFields fields;
  fields.append( QgsField( QStringLiteral( "cls_id" ), QMetaType::Type::Int ) );
  fields.append( QgsField( QStringLiteral( "px_count" ), QMetaType::Type::LongLong ) );

  QgsVectorFileWriter::SaveVectorOptions opts;
  opts.driverName = QStringLiteral( "ESRI Shapefile" );
  opts.fileEncoding = QStringLiteral( "UTF-8" );

  // Write in the caller's CRS when valid (typically the source raster CRS).
  // Fallback to EPSG:4326 only when no CRS is supplied — geometries are still
  // written as-is (no synthetic transform to lon/lat).
  QgsCoordinateReferenceSystem destCrs = crs;
  if ( !destCrs.isValid() )
  {
    destCrs = QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) );
    qWarning() << "RsRoiIO::save: no CRS supplied; writing shapefile as EPSG:4326";
  }

  // #2792: the shapefile group and its .classes.json sidecar publish as one
  // transaction. The old flow wrote the shapefile directly at the target —
  // a disk-full or I/O error mid-export replaced the user's good ROI set
  // with a partial file, and a sidecar failure left the new shapes paired
  // with the previous generation's class definitions. Everything is staged
  // under unique names first; the group publishes sidecars-first/main-last
  // with rollback, so any failure keeps the old group intact.
  const std::string targetShp = shp.toStdString();
  const std::string stagedShp = sicnu::geo::atomic_fs::reservedStagedPathFor( targetShp );
  const QString stagedShpQ = QString::fromStdString( stagedShp );

  QgsVectorFileWriter *writer = QgsVectorFileWriter::create(
    stagedShpQ, fields, Qgis::WkbType::Polygon, destCrs,
    QgsCoordinateTransformContext(), opts );

  if ( !writer )
    return false;
  if ( writer->hasError() != QgsVectorFileWriter::NoError )
  {
    delete writer;
    sicnu::geo::atomic_fs::discardStaged( stagedShp );
    return false;
  }

  // Geometries are already in destCrs (caller contract); no transform on write.
  for ( int i = 0; i < col.size(); ++i )
  {
    const RsRoi &roi = col.at( i );
    QgsFeature feat( fields );
    feat.setGeometry( roi.geometry() );
    feat.setAttribute( QStringLiteral( "cls_id" ), roi.classId() );
    feat.setAttribute( QStringLiteral( "px_count" ),
                       static_cast<qint64>( roi.pixelIndices().size() ) );
    if ( !writer->addFeature( feat ) )
    {
      delete writer;
      sicnu::geo::atomic_fs::discardStaged( stagedShp );
      return false;
    }
  }
  delete writer; // flushes the file

  // Stage the sidecar bytes beside the shapefile group so they ride the same
  // publication instead of landing on the target out of transaction.
  const QString targetSidecar = sidecarPath( shp );
  const std::string stagedSidecar =
    sicnu::geo::atomic_fs::reservedStagedPathFor( targetSidecar.toStdString() );
  const QByteArray sidecarBytes = serializeSidecar( col );
  {
    QFile stagedFile( QString::fromStdString( stagedSidecar ) );
    if ( !stagedFile.open( QIODevice::WriteOnly | QIODevice::Truncate )
         || stagedFile.write( sidecarBytes ) != sidecarBytes.size() )
    {
      sicnu::geo::atomic_fs::removeFileQuiet( stagedSidecar );
      sicnu::geo::atomic_fs::discardStaged( stagedShp );
      return false;
    }
    stagedFile.close();
    try
    {
      sicnu::geo::atomic_fs::fsyncFile( stagedSidecar );
    }
    catch ( const std::exception & )
    {
      sicnu::geo::atomic_fs::removeFileQuiet( stagedSidecar );
      sicnu::geo::atomic_fs::discardStaged( stagedShp );
      return false;
    }
  }

  // Publish: shapefile group sidecars first, the classes.json next, the main
  // .shp last (its presence marks a complete group). publishStagedMembers
  // rolls back already-published members when any rename fails.
  std::vector<std::pair<std::string, std::string>> members;
  const QFileInfo targetInfo( shp );
  const std::string targetStem = ( targetInfo.absolutePath() + QStringLiteral( "/" )
                                   + targetInfo.completeBaseName() ).toStdString();
  const QFileInfo stagedInfo( stagedShpQ );
  const std::string stagedStem = ( stagedInfo.absolutePath() + QStringLiteral( "/" )
                                   + stagedInfo.completeBaseName() ).toStdString();
  for ( const std::string &stagedSibling : sicnu::geo::atomic_fs::sidecarsFor( stagedShp ) )
  {
    if ( !sicnu::geo::atomic_fs::fileExists( stagedSibling ) )
      continue;
    members.emplace_back( stagedSibling, targetStem + stagedSibling.substr( stagedStem.size() ) );
  }
  members.emplace_back( stagedSidecar, targetSidecar.toStdString() );
  members.emplace_back( stagedShp, targetShp );
  try
  {
    sicnu::geo::atomic_fs::publishStagedMembers( members );
  }
  catch ( const std::exception &e )
  {
    qWarning() << "RsRoiIO::save: group publish failed for" << shp << e.what();
    sicnu::geo::atomic_fs::removeFileQuiet( stagedSidecar );
    sicnu::geo::atomic_fs::discardStaged( stagedShp );
    return false;
  }

  // #2969: rotate the last-good recovery copy with the SAME payload that
  // just committed. The transactional rewrite (#2792) dropped the rotation
  // channel, so a pre-existing "<name>.classes.json.last-good" froze at
  // whatever generation it was written and readSidecar could later recover
  // stale class definitions as if they were current. The rotation is
  // best-effort — the main group is already committed — exactly the
  // durable_sidecar contract ("last-good may lag main, never lead").
  {
    sicnu::platform::sidecar::WriteRequest rotation;
    rotation.targetPath = targetSidecar.toStdString()
                          + sicnu::platform::sidecar::kDefaultLastGoodSuffix;
    rotation.bytes = std::string( sidecarBytes.constData(),
                                  static_cast<std::size_t>( sidecarBytes.size() ) );
    rotation.lastGoodSuffix.clear(); // no nested rotation of the copy itself
    const sicnu::platform::sidecar::WriteResult rotated =
      sicnu::platform::sidecar::write( rotation );
    if ( !rotated )
      qWarning() << "RsRoiIO::save: last-good rotation failed for" << targetSidecar
                 << rotated.error.c_str();
  }
  return true;
}

bool RsRoiIO::load( const QString &shp, RsRoiCollection &col, const QgsCoordinateReferenceSystem &targetCrs )
{
  if ( !QFile::exists( shp ) )
    return false;

  QgsVectorLayer layer( shp, QStringLiteral( "rois" ), QStringLiteral( "ogr" ) );
  if ( !layer.isValid() )
    return false;

  // Restore class defs first (sidecar is best-effort — missing is OK).
  if ( !readSidecar( shp, col ) )
    return false;

  // Transform from the layer's native CRS into the caller's target CRS
  // (typically the source raster CRS). Skip when target is invalid or equal.
  const QgsCoordinateReferenceSystem layerCrs = layer.crs();
  QgsCoordinateTransform trans;
  bool doTransform = false;
  if ( targetCrs.isValid() && layerCrs.isValid() && targetCrs != layerCrs )
  {
    trans = QgsCoordinateTransform( layerCrs, targetCrs, QgsProject::instance() );
    doTransform = true;
  }

  QgsFeature feat;
  QgsFeatureIterator it = layer.getFeatures();
  while ( it.nextFeature( feat ) )
  {
    // cls_id is the class membership of every training pixel this ROI
    // contributes: a missing/non-convertible attribute must not coerce to
    // class 0 through toInt() — that silently relabels the feature and
    // poisons every model trained on it. Refuse the load typed instead.
    const QVariant clsVal = feat.attribute( QStringLiteral( "cls_id" ) );
    if ( !clsVal.isValid() || clsVal.isNull() || !clsVal.canConvert<int>() )
    {
      qWarning() << "RsRoiIO::load: feature" << feat.id()
                 << "has a missing or non-integer cls_id in" << shp;
      return false;
    }
    bool clsOk = false;
    const int clsId = clsVal.toInt( &clsOk );
    if ( !clsOk )
    {
      qWarning() << "RsRoiIO::load: feature" << feat.id()
                 << "cls_id is not convertible to int in" << shp;
      return false;
    }
    QgsGeometry geom = feat.geometry();
    if ( doTransform )
    {
      try
      {
        geom.transform( trans );
      }
      catch ( QgsCsException &e )
      {
        // #2793/#2853: skipping the feature and still returning true made
        // callers replace the whole ROI set with a silently partial one —
        // training samples vanished with a success banner. The cls_id
        // discipline above is the file's own contract: refuse the load.
        qWarning() << "RsRoiIO::load: CRS transform failed for feature"
                    << feat.id() << ":" << e.what();
        return false;
      }
    }
    // Pixel indices are NOT persisted — caller must recompute against current raster.
    col.appendRoi( RsRoi( clsId, geom, QVector<quint64>() ) );
  }
  return true;
}
