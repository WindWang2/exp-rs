// rs_roi_io.cpp — Phase 10A: ESRI Shapefile (via QgsVectorFileWriter) + sidecar JSON
#include "rs_roi_io.h"
#include "rs_roi_collection.h"
#include "rs_class_def.h"
#include "rs_roi.h"

#include "platform/durable_sidecar.h"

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

  bool writeSidecar( const QString &shp, const RsRoiCollection &col )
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

    // R6: the sidecar write authority (temp + fsync + atomic publish +
    // .last-good rotation). The old open+truncate QFile write could leave a
    // torn sidecar on a kill mid-write even after the F-S-analysis-04-03
    // short-write check, because the truncation of the target happened at
    // open() — before a single byte of the new generation was durable.
    const QByteArray bytes = QJsonDocument( root ).toJson();
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
      { sidecarPath( shp ).toUtf8().constData(),
        std::string( bytes.constData(), static_cast<std::size_t>( bytes.size() ) ),
        sicnu::platform::sidecar::kDefaultLastGoodSuffix } );
    if ( !result ) {
      qWarning() << "RsRoiIO: sidecar write failed for" << sidecarPath( shp )
                 << sicnu::platform::sidecar::writeStatusName( result.status )
                 << result.error.c_str();
      return false;
    }
    return true;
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

  QgsVectorFileWriter *writer = QgsVectorFileWriter::create(
    shp, fields, Qgis::WkbType::Polygon, destCrs,
    QgsCoordinateTransformContext(), opts );

  if ( !writer )
    return false;
  if ( writer->hasError() != QgsVectorFileWriter::NoError )
  {
    delete writer;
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
      return false;
    }
  }
  delete writer; // flushes the file

  return writeSidecar( shp, col );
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
        qWarning() << "RsRoiIO::load: CRS transform failed for feature"
                    << feat.id() << ":" << e.what();
        continue;
      }
    }
    // Pixel indices are NOT persisted — caller must recompute against current raster.
    col.appendRoi( RsRoi( clsId, geom, QVector<quint64>() ) );
  }
  return true;
}
