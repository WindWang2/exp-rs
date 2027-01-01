// rs_classification_pipeline.cpp — ADR 0019 slice S2: classification pipeline
// core. Ported from the Phase 10A Task 10.8 app-layer task run() body. The
// QgsTask adapter was deleted in ADR 0053 — the GUI now calls this seam
// directly (RsClassificationPipeline::Config, one config vocabulary).

#include "rs_classification_pipeline.h"

#include "rs_class_order.h"
#include "rs_classification_split.h"
#include "rs_classifier_backend_factory.h"
#include "rs_classification_utils.h"
#include "rs_hungarian_assignment.h"
#include "rs_training_data_extraction.h"
#include "sicnu_logging.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "geospatial/util/atomic_fs.h"
#include "platform/durable_sidecar.h" // R6: the single sidecar write authority

#include <cpl_string.h>
#include <gdal_priv.h>

namespace
{

/// ADR 0019 decision 3 — superset sidecar format version.
/// Version 2 (F12) adds the optional classOrder / calibration /
/// featureSchema / training sections; version 1 files remain readable.
constexpr int kSidecarVersion = 2;
/// Version the F12 sections started at — readers accept both.
constexpr int kSidecarVersionV1 = 1;

bool reportProgress( const RsClassificationPipeline::Progress &progress,
                     double fraction, const QString &message )
{
  return !progress || progress( fraction, message );
}

} // namespace

QString RsClassificationPipeline::sidecarPathForModel( const QString &modelPath )
{
  const QFileInfo mi( modelPath );
  return mi.absolutePath() + QLatin1Char( '/' )
         + mi.completeBaseName() + QStringLiteral( ".meta.json" );
}

bool RsClassificationPipeline::saveModelSidecar( const QString &modelPath,
                                                 const QString &methodName,
                                                 const RsFeatureScaler &scaler,
                                                 const QHash<int, QColor> &classColors,
                                                 const QVector<int> &bandIndices,
                                                 const RsAccuracyAssessment::Result &accuracy,
                                                 const QHash<int, int> &kmeansRemap )
{
  SidecarData data;
  data.methodName = methodName;
  data.scaler = scaler;
  data.classColors = classColors;
  data.bandIndices = bandIndices;
  data.accuracy = accuracy;
  data.kmeansRemap = kmeansRemap;
  return saveModelSidecarV2( modelPath, data );
}

bool RsClassificationPipeline::saveModelSidecarV2( const QString &modelPath,
                                                   const SidecarData &data )
{
  QJsonObject root;
  root.insert( QStringLiteral( "version" ), kSidecarVersion );
  root.insert( QStringLiteral( "method" ), data.methodName );
  if ( data.scaler.isFitted() )
    root.insert( QStringLiteral( "scaler" ), data.scaler.toJson() );
  if ( !data.classColors.isEmpty() )
  {
    QList<int> ids = data.classColors.keys();
    std::sort( ids.begin(), ids.end() );
    QJsonArray classes;
    for ( int id : ids )
    {
      QJsonObject c;
      c.insert( QStringLiteral( "id" ), id );
      c.insert( QStringLiteral( "color" ), data.classColors.value( id ).name() );
      classes.append( c );
    }
    root.insert( QStringLiteral( "classes" ), classes );
  }
  // Feature schema: the 1-based training bands. Used to validate the target
  // raster's band count when the model is applied elsewhere.
  if ( !data.bandIndices.isEmpty() )
  {
    QJsonArray features;
    for ( int b : data.bandIndices )
      features.append( b );
    root.insert( QStringLiteral( "features" ), features );
  }
  // Holdout validation metrics (overall accuracy / kappa / per-class P-R-F1).
  if ( !data.accuracy.classIds.isEmpty() )
  {
    QJsonObject validation;
    validation.insert( QStringLiteral( "overallAccuracy" ), data.accuracy.overallAccuracy );
    validation.insert( QStringLiteral( "kappa" ), data.accuracy.kappa );
    QJsonObject perClass;
    for ( int id : data.accuracy.classIds )
    {
      QJsonObject c;
      c.insert( QStringLiteral( "producerAccuracy" ), data.accuracy.producerAcc.value( id, 0.0 ) );
      c.insert( QStringLiteral( "userAccuracy" ), data.accuracy.userAcc.value( id, 0.0 ) );
      c.insert( QStringLiteral( "f1" ), data.accuracy.f1.value( id, 0.0 ) );
      perClass.insert( QString::number( id ), c );
    }
    validation.insert( QStringLiteral( "perClass" ), perClass );
    root.insert( QStringLiteral( "validation" ), validation );
  }

  // Cluster-to-class remap table for backends that need label remapping
  // (KMeans). Persisted so predict-only mode produces correct class IDs (#410).
  if ( !data.kmeansRemap.isEmpty() )
  {
    QJsonObject remapObj;
    for ( auto it = data.kmeansRemap.constBegin(); it != data.kmeansRemap.constEnd(); ++it )
      remapObj.insert( QString::number( it.key() ), it.value() );
    root.insert( QStringLiteral( "clusterRemap" ), remapObj );
  }

  // -- F12 v2 sections (all optional; written only when populated) --------
  if ( !data.classOrder.isEmpty() )
    root.insert( QStringLiteral( "classOrder" ), RsClassOrder::toJsonArray( data.classOrder ) );
  if ( data.calibration.isValid() )
    root.insert( QStringLiteral( "calibration" ), data.calibration.toJson() );
  if ( !data.featureSchema.isEmpty() )
    root.insert( QStringLiteral( "featureSchema" ), data.featureSchema.toJson() );
  if ( data.trainingSampleCount > 0 )
  {
    QJsonObject training;
    training.insert( QStringLiteral( "seed" ), static_cast<int>( data.trainingSeed ) );
    training.insert( QStringLiteral( "trainSamples" ), data.trainingSampleCount );
    root.insert( QStringLiteral( "training" ), training );
  }

  // R6: the sidecar write authority (unique tmp -> fsync -> atomic publish ->
  // .last-good rotation). The plain open+truncate write that used to sit here
  // left the scaler/class metadata torn for a kill mid-write — a killed
  // predict run lost the feature schema and the class palette at once.
  const QByteArray bytes = QJsonDocument( root ).toJson( QJsonDocument::Compact );
  const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
    { sidecarPathForModel( modelPath ).toUtf8().constData(),
      std::string( bytes.constData(), static_cast<std::size_t>( bytes.size() ) ),
      sicnu::platform::sidecar::kDefaultLastGoodSuffix } );
  return static_cast<bool>( result );
}

bool RsClassificationPipeline::loadModelSidecar( const QString &modelPath,
                                                 QString &methodName,
                                                 RsFeatureScaler &scaler,
                                                 QHash<int, QColor> &classColors,
                                                 QVector<int> &bandIndices,
                                                 RsAccuracyAssessment::Result &accuracy,
                                                 QHash<int, int> &kmeansRemap )
{
  methodName.clear();
  scaler = RsFeatureScaler();
  classColors.clear();
  bandIndices.clear();
  accuracy = RsAccuracyAssessment::Result();
  kmeansRemap.clear();

  SidecarData data;
  if ( !loadModelSidecarFull( modelPath, data ) )
    return false;
  methodName = data.methodName;
  scaler = data.scaler;
  classColors = data.classColors;
  bandIndices = data.bandIndices;
  accuracy = data.accuracy;
  kmeansRemap = data.kmeansRemap;
  return true;
}

bool RsClassificationPipeline::loadModelSidecarFull( const QString &modelPath,
                                                     SidecarData &out )
{
  out = SidecarData();

  // R6: the sidecar read authority resolves main -> .last-good with a typed
  // source, so a torn main (a kill mid-save used to leave one) recovers from
  // the generation the last successful save rotated. Missing and Corrupt both
  // stay a plain refusal — the schema/version gate below is unchanged.
  // EN-30-F05: the resolved outcome is carried in out.readStatus so callers
  // can tell "nothing existed" (proceed unscaled) from "something did but
  // was unreadable" (refuse) — and a deleted main with a live .last-good
  // loads instead of degrading to unscaled prediction.
  const sicnu::platform::sidecar::ReadResult read = sicnu::platform::sidecar::read(
    sidecarPathForModel( modelPath ).toUtf8().constData(),
    sicnu::platform::sidecar::kDefaultLastGoodSuffix );
  if ( read.source == sicnu::platform::sidecar::ReadSource::Missing
       || read.source == sicnu::platform::sidecar::ReadSource::Corrupt )
  {
    out.readStatus = read.source == sicnu::platform::sidecar::ReadSource::Missing
                       ? SidecarReadStatus::Missing
                       : SidecarReadStatus::Corrupt;
    return false;
  }
  // From here on an artifact existed: any later refusal is content-level
  // corruption, not absence.
  out.readStatus = SidecarReadStatus::Corrupt;
  const QJsonDocument doc = QJsonDocument::fromJson(
    QByteArray( read.bytes.data(), static_cast<int>( read.bytes.size() ) ) );
  if ( !doc.isObject() )
    return false;
  const QJsonObject root = doc.object();
  const int version = root.value( QStringLiteral( "version" ) ).toInt();
  if ( version != kSidecarVersion && version != kSidecarVersionV1 )
    return false;

  out.methodName = root.value( QStringLiteral( "method" ) ).toString();

  const QJsonValue scalerVal = root.value( QStringLiteral( "scaler" ) );
  if ( scalerVal.isObject() && !out.scaler.fromJson( scalerVal.toObject() ) )
    return false;

  for ( const auto &v : root.value( QStringLiteral( "classes" ) ).toArray() )
  {
    const QJsonObject c = v.toObject();
    const QColor color( c.value( QStringLiteral( "color" ) ).toString() );
    if ( color.isValid() )
      out.classColors.insert( c.value( QStringLiteral( "id" ) ).toInt(), color );
  }

  for ( const auto &v : root.value( QStringLiteral( "features" ) ).toArray() )
  {
    if ( v.isDouble() )
      out.bandIndices.append( v.toInt() );
  }

  const QJsonObject validation = root.value( QStringLiteral( "validation" ) ).toObject();
  if ( !validation.isEmpty() )
  {
    out.accuracy.overallAccuracy = validation.value( QStringLiteral( "overallAccuracy" ) ).toDouble();
    out.accuracy.kappa = validation.value( QStringLiteral( "kappa" ) ).toDouble();
    const QJsonObject perClass = validation.value( QStringLiteral( "perClass" ) ).toObject();
    for ( auto it = perClass.constBegin(); it != perClass.constEnd(); ++it )
    {
      const int id = it.key().toInt();
      const QJsonObject c = it.value().toObject();
      out.accuracy.classIds.append( id );
      out.accuracy.producerAcc.insert( id, c.value( QStringLiteral( "producerAccuracy" ) ).toDouble() );
      out.accuracy.userAcc.insert( id, c.value( QStringLiteral( "userAccuracy" ) ).toDouble() );
      out.accuracy.f1.insert( id, c.value( QStringLiteral( "f1" ) ).toDouble() );
    }
    std::sort( out.accuracy.classIds.begin(), out.accuracy.classIds.end() );
  }

  const QJsonObject remapObj = root.value( QStringLiteral( "clusterRemap" ) ).toObject();
  for ( auto it = remapObj.constBegin(); it != remapObj.constEnd(); ++it )
    out.kmeansRemap.insert( it.key().toInt(), it.value().toInt() );

  if ( version < kSidecarVersion )
    return true; // v1 file: F12 sections absent by definition

  // -- F12 v2 sections (tolerated absent) ---------------------------------
  RsClassOrder::fromJsonArray( root.value( QStringLiteral( "classOrder" ) ).toArray(),
                               out.classOrder );
  // An absent section leaves classOrder empty; a malformed one is rejected.
  if ( root.contains( QStringLiteral( "classOrder" ) ) && out.classOrder.isEmpty() )
    return false;

  const QJsonValue calVal = root.value( QStringLiteral( "calibration" ) );
  if ( calVal.isObject() )
  {
    if ( !out.calibration.fromJson( calVal.toObject() ) )
      return false;
    out.hasCalibration = out.calibration.isValid();
  }

  const QJsonValue schemaVal = root.value( QStringLiteral( "featureSchema" ) );
  if ( schemaVal.isObject() && !out.featureSchema.fromJson( schemaVal.toObject() ) )
    return false;

  const QJsonObject training = root.value( QStringLiteral( "training" ) ).toObject();
  if ( !training.isEmpty() )
  {
    out.trainingSeed = static_cast<unsigned int>(
      training.value( QStringLiteral( "seed" ) ).toInt( 42 ) );
    out.trainingSampleCount = training.value( QStringLiteral( "trainSamples" ) ).toInt( 0 );
  }

  out.readStatus = SidecarReadStatus::Loaded;
  return true;
}

RsClassificationPipelineResult RsClassificationPipeline::run(
  Config config, const Progress &progress )
{
  // Progress milestones (fraction form of the former QgsTask percents):
  // training finishes at 0.30, tile prediction spans 0.30–0.95, and final
  // bookkeeping fills to 1.0.
  constexpr double kProgressAfterTrain   = 0.30;
  constexpr double kProgressPredictSpan  = 0.65;
  constexpr double kProgressComplete     = 1.0;

  RsClassificationPipelineResult result;

  QElapsedTimer timer;
  timer.start();

  QHash<int, int> kmeansRemap;
  // F12: calibration resolved for the predict path (explicit config model
  // wins over the sidecar section).
  RsCalibrationModel appliedCalibration;
  bool hasAppliedCalibration = false;

  // Predict-only mode: auto-load model and sidecar when modelLoadPath is specified
  if ( config.trainX.empty() && !config.modelLoadPath.isEmpty() )
  {
    QString sidecarMethod;
    RsFeatureScaler sidecarScaler;
    QHash<int, QColor> sidecarColors;
    QVector<int> sidecarFeatures;
    RsAccuracyAssessment::Result sidecarAccuracy;
    QHash<int, int> sidecarRemap;
    // EN-30-F05: the resolved read (main -> .last-good) decides, not a
    // QFile::exists probe on the main sidecar — a deleted main with a live
    // .last-good used to fall through to unscaled prediction.
    SidecarData sidecarData;
    SidecarReadStatus sidecarStatus = SidecarReadStatus::Missing;
    if ( !config.modelLoadPath.isEmpty() )
    {
      const bool sidecarLoaded = loadModelSidecarFull( config.modelLoadPath, sidecarData );
      sidecarStatus = sidecarLoaded ? SidecarReadStatus::Loaded : sidecarData.readStatus;
    }

    if ( sidecarStatus == SidecarReadStatus::Corrupt )
    {
      result.ok = false;
      result.error = RsClassificationPipelineResult::Error::ModelSidecarMissing;
      result.errorMessage = QStringLiteral( "Failed to load model sidecar for %1 (corrupted or invalid JSON)" )
                              .arg( config.modelLoadPath );
      return result;
    }
    if ( sidecarStatus == SidecarReadStatus::Loaded )
    {
      sidecarMethod = sidecarData.methodName;
      sidecarScaler = sidecarData.scaler;
      sidecarColors = sidecarData.classColors;
      sidecarFeatures = sidecarData.bandIndices;
      sidecarAccuracy = sidecarData.accuracy;
      sidecarRemap = sidecarData.kmeansRemap;
    }
    else if ( !config.backend )
    {
      result.ok = false;
      result.error = RsClassificationPipelineResult::Error::ModelSidecarMissing;
      result.errorMessage = QStringLiteral( "Model sidecar (.meta.json) missing for: %1" )
                              .arg( config.modelLoadPath );
      return result;
    }
    else
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "Model sidecar missing for %1 — proceeding without metadata (no feature scaling)" )
                        .arg( config.modelLoadPath ) );
    }

    if ( sidecarScaler.isFitted() )
      config.scaler = sidecarScaler;
    if ( config.classColors.isEmpty() )
      config.classColors = sidecarColors;
    if ( !sidecarMethod.isEmpty() )
      config.methodName = sidecarMethod;
    if ( config.bandIndices.isEmpty() )
      config.bandIndices = sidecarFeatures;
    if ( kmeansRemap.isEmpty() )
      kmeansRemap = sidecarRemap;

    // F12: predict-only opt-in for a calibration section stored in the v2
    // sidecar (the explicit config model is resolved after this block and
    // takes precedence).
    if ( config.applySidecarCalibration && sidecarData.hasCalibration )
    {
      appliedCalibration = sidecarData.calibration;
      hasAppliedCalibration = true;
    }

    // Model compatibility check: the target raster's band selection must match
    // the model's training feature schema (when the sidecar records one).
    if ( !sidecarFeatures.isEmpty() && !config.bandIndices.isEmpty()
         && sidecarFeatures != config.bandIndices )
    {
      QStringList modelBands;
      for ( int b : sidecarFeatures )
        modelBands.append( QString::number( b ) );
      QStringList targetBands;
      for ( int b : config.bandIndices )
        targetBands.append( QString::number( b ) );

      result.ok = false;
      result.error = RsClassificationPipelineResult::Error::InvalidBand;
      result.errorMessage = QStringLiteral(
        "Model %1 was trained on %2 features (bands %3) but the target raster "
        "provides %4 bands (%5). Select the same bands before applying the model." )
        .arg( config.modelLoadPath )
        .arg( sidecarFeatures.size() )
        .arg( modelBands.join( QStringLiteral( "," ) ) )
        .arg( config.bandIndices.size() )
        .arg( targetBands.join( QStringLiteral( "," ) ) );
      return result;
    }

    if ( !config.backend )
    {
      // ADR 0061 — backend construction is owned by the factory (single
      // method-name → backend mapping; preserves the historical "bayes"
      // sidecar sniff).
      config.backend = RsClassifierBackendFactory::create( config.methodName );

      if ( !config.backend->load( config.modelLoadPath ) )
      {
        result.ok = false;
        result.error = RsClassificationPipelineResult::Error::ModelOpenFailed;
        result.errorMessage = QStringLiteral( "Failed to load model from %1" ).arg( config.modelLoadPath );
        return result;
      }
    }
  }

  if ( !config.backend )
  {
    result.error = RsClassificationPipelineResult::Error::NoBackend;
    result.errorMessage = QStringLiteral( "No classifier backend supplied" );
    return result;
  }

  // F12: explicit calibration applies in both modes (the caller owns the
  // calibration set); the sidecar calibration section is predict-only.
  if ( config.calibrationModel.isValid() )
  {
    appliedCalibration = config.calibrationModel;
    hasAppliedCalibration = true;
  }

  // Auto-extract training data from vector polygons when specified and trainX is empty
  if ( config.trainX.empty() && !config.trainingVector.isEmpty() )
  {
    RsTrainingDataExtraction::Options exOptions;
    exOptions.maxSamplesPerClass = config.maxSamplesPerClass;
    exOptions.seed = config.seed;
    const RsTrainingDataResult ex = RsTrainingDataExtraction::extractFromVector(
      config.sourceRaster,
      config.bandIndices,
      config.trainingVector,
      config.classField,
      exOptions,
      [&progress]( double fraction, const QString &message ) {
        return reportProgress( progress, 0.15 * fraction, message );
      } );

    if ( !ex.ok )
    {
      result.ok = false;
      result.errorMessage = ex.errorMessage;
      switch ( ex.error )
      {
        case RsTrainingDataResult::Error::RasterOpenFailed:
          result.error = RsClassificationPipelineResult::Error::RasterOpenFailed;
          break;
        case RsTrainingDataResult::Error::InvalidBand:
          result.error = RsClassificationPipelineResult::Error::InvalidBand;
          break;
        case RsTrainingDataResult::Error::RasterReadFailed:
          result.error = RsClassificationPipelineResult::Error::RasterReadFailed;
          break;
        case RsTrainingDataResult::Error::InsufficientSamples:
          result.error = RsClassificationPipelineResult::Error::InsufficientSamples;
          break;
        case RsTrainingDataResult::Error::VectorOpenFailed:
          result.error = RsClassificationPipelineResult::Error::VectorOpenFailed;
          break;
        case RsTrainingDataResult::Error::VectorNoLayers:
          result.error = RsClassificationPipelineResult::Error::VectorNoLayers;
          break;
        case RsTrainingDataResult::Error::ClassFieldNotFound:
          result.error = RsClassificationPipelineResult::Error::ClassFieldNotFound;
          break;
        case RsTrainingDataResult::Error::NoValidPixels:
          result.error = RsClassificationPipelineResult::Error::NoValidPixels;
          break;
        case RsTrainingDataResult::Error::Cancelled:
          result.error = RsClassificationPipelineResult::Error::Cancelled;
          break;
        case RsTrainingDataResult::Error::RasterizeFailed:
          // GDAL-level failure while rasterizing a training geometry —
          // surfaces as a raster read failure, not the vector fallback.
          result.error = RsClassificationPipelineResult::Error::RasterReadFailed;
          break;
        case RsTrainingDataResult::Error::BudgetExceeded:
          // R30-T01 (WP05): typed pass-through — a budget refusal is not a
          // vector problem (the old default sink mislabeled it).
          result.error = RsClassificationPipelineResult::Error::TrainingBudgetExceeded;
          break;
        case RsTrainingDataResult::Error::CrsEstablishFailed:
          // R32-T01 (#2114): typed pass-through — declared-but-unreconcilable
          // CRS pair, refused before any sample was read.
          result.error = RsClassificationPipelineResult::Error::TrainingCrsEstablishFailed;
          break;
        default:
          result.error = RsClassificationPipelineResult::Error::VectorOpenFailed;
          break;
      }
      return result;
    }

    if ( ex.X.rows < 2 )
    {
      result.ok = false;
      result.error = RsClassificationPipelineResult::Error::InsufficientSamples;
      result.errorMessage = QStringLiteral( "Insufficient training samples" );
      return result;
    }

    if ( config.classColors.isEmpty() )
    {
      for ( auto it = ex.classCounts.constBegin(); it != ex.classCounts.constEnd(); ++it )
      {
        config.classColors[it.key()] = rsSynthesizedClassColor( it.key() );
      }
    }

    result.featuresExtracted = ex.featuresRead;
    result.trainSamples = ex.X.rows;
    result.classCount = static_cast<int>( ex.classCounts.size() );
    result.trainSamplesByClass = ex.classCounts;

    cv::Mat trainX = ex.X;
    cv::Mat trainY = ex.y;
    if ( config.testSplit > 0.0 )
    {
      const std::vector<int> &gids = config.groupIds.empty() ? ex.sampleGroupIds : config.groupIds;
      const RsTrainTestSplit split = RsClassificationSplit::stratifiedSplit( ex.X, ex.y, 1.0 - config.testSplit, config.seed, gids );
      trainX = split.trainX;
      trainY = split.trainY;
      config.testX = split.testX;
      config.testY = split.testY;
    }

    if ( config.fitScaler )
    {
      if ( !config.scaler.fit( trainX ) )
      {
        result.ok = false;
        result.error = RsClassificationPipelineResult::Error::ScalingFailed;
        result.errorMessage = QStringLiteral( "Feature scaling failed" );
        return result;
      }
      trainX = config.scaler.transform( trainX );
      if ( !config.testX.empty() )
        config.testX = config.scaler.transform( config.testX );
    }

    config.trainX = trainX;
    config.trainY = trainY;
  }

  // 1. Train — skipped when the backend was loaded from disk
  //    (Phase 10A.1.3). When fit is required, empty trainX/trainY is fatal.
  if ( !config.backend->isFitted() )
  {
    if ( config.trainX.empty() || config.trainY.empty() )
    {
      result.error = RsClassificationPipelineResult::Error::NotFittedNoTrainingData;
      result.errorMessage = QStringLiteral(
        "Backend not fitted and no training data supplied" );
      return result;
    }
    if ( !config.backend->fit( config.trainX, config.trainY ) )
    {
      result.error = RsClassificationPipelineResult::Error::TrainingFailed;
      result.errorMessage = QStringLiteral( "Backend training failed" );
      return result;
    }
  }

  // Optional model persistence — write OpenCV YAML + the superset sidecar
  // (method + scaler + class metadata) next to it so the model-load path can
  // restore both. Hard-fail when modelSavePath is set and either half fails;
  // if the model wrote successfully but the sidecar did not, remove the
  // orphan model so callers never load a model without its matching
  // .meta.json.
  // Hungarian remapping table for backends whose predicted labels are not in
  // the training-label space (K-Means cluster ids 1..K). Built only when the
  // backend declares needsLabelRemap() and training data is available —
  // ADR 0061, the former methodName == "KMeans" branch is gone.
  if ( config.backend->needsLabelRemap() && !config.trainX.empty() && !config.trainY.empty() )
  {
    try
    {
      const cv::Mat trainPred = config.backend->predict( config.trainX );
      QSet<int> trueSet, clusterSet;
      for ( int i = 0; i < config.trainY.rows; ++i )
      {
        const int yVal = config.trainY.at<int>( i, 0 );
        if ( yVal > 0 )
          trueSet.insert( yVal );
      }
      for ( int i = 0; i < trainPred.rows; ++i )
      {
        const int cVal = trainPred.at<int>( i, 0 );
        if ( cVal > 0 )
          clusterSet.insert( cVal );
      }

      if ( !trueSet.isEmpty() )
      {
        QList<int> tList( trueSet.begin(), trueSet.end() );
        QList<int> cList( clusterSet.begin(), clusterSet.end() );
        std::sort( tList.begin(), tList.end() );
        std::sort( cList.begin(), cList.end() );
        const int N = tList.size();
        const int M = cList.size();
        // Rectangular n×m cost (n=true classes, m=clusters). Hungarian pads
        // safely with kPadCost=1e9 when N != M; pad matches return -1.
        cv::Mat cost = cv::Mat::zeros( N, M, CV_64F );
        for ( int i = 0; i < config.trainY.rows; ++i )
        {
          const int ti = tList.indexOf( config.trainY.at<int>( i, 0 ) );
          const int ci = cList.indexOf( trainPred.at<int>( i, 0 ) );
          if ( ti >= 0 && ci >= 0 )
            cost.at<double>( ti, ci ) -= 1.0;
        }

        const QVector<int> assign = RsHungarianAssignment::solve( cost );
        for ( int i = 0; i < N && i < assign.size(); ++i )
        {
          const int clusterIdx = assign[i];
          if ( clusterIdx >= 0 && clusterIdx < M )
            kmeansRemap[cList[clusterIdx]] = tList[i];
        }
      }
    }
    catch ( ... )
    {
      // X-IO-02-F11: this block only runs for SUPERVISED KMeans (it is
      // guarded by non-empty trainX/trainY), so raw cluster IDs are never a
      // legitimate fallback here — they are arbitrary labels that would be
      // published as if they were class IDs. (The unsupervised raw-ID
      // product is legitimate precisely because no training labels exist
      // and this block never runs.) Fail the run instead of fabricating a
      // mislabeled product.
      result.error = RsClassificationPipelineResult::Error::TrainingFailed;
      result.errorMessage = QStringLiteral(
        "KMeans cluster-to-class remapping failed — refusing to publish raw cluster IDs as class labels" );
      SICNU_LOG_ERROR( SicnuLogTags::Classification, result.errorMessage );
      return result;
    }
  }

  // 1b. Phase 10A Task 10.9 + 10A.1.1 — accuracy assessment on the held-out split.
  // NormalBayes / SVM: predictions are already in class-ID space.
  // K-Means: cluster IDs are remapped to true class IDs.
  if ( config.testX.rows > 0 && config.testY.rows > 0 )
  {
    try
    {
      const cv::Mat pred = config.backend->predict( config.testX );
      QVector<int> yt;
      QVector<int> yp;

      if ( config.backend->needsLabelRemap() )
      {
        if ( kmeansRemap.isEmpty() )
        {
          // No cluster->class mapping exists (predict-only without a
          // sidecar clusterRemap, or the Hungarian assignment never ran):
          // the raw 1..K cluster ids are arbitrary labels, so scoring them
          // against true class ids would report a meaningless accuracy.
          // Leave yt empty so no fabricated metrics are published.
          qWarning() << "Accuracy assessment skipped: no cluster-to-class remap available";
        }
        else
        {
          // K-Means: cluster IDs are remapped to true class IDs.
          yt.reserve( config.testY.rows );
          yp.reserve( config.testY.rows );
          for ( int i = 0; i < config.testY.rows; ++i )
          {
            yt.append( config.testY.at<int>( i, 0 ) );
            const int rawPred = pred.at<int>( i, 0 );
            // swarm-review EXP-6: an unmapped cluster falls back to the
            // configured unclassified sentinel, exactly like the Apply path
            // below. The old hard-coded 0 fabricated a class-0 prediction
            // whenever 0 was a real training class, inflating OA/kappa with
            // samples the model never actually classified.
            const int mappedPred = kmeansRemap.value( rawPred,
                                                      config.ignoreOptions.unclassifiedValue );
            yp.append( mappedPred );
          }
        }
      }
      else
      {
        // Supervised: predictions already in class-ID space.
        yt.reserve( pred.rows );
        yp.reserve( pred.rows );
        for ( int i = 0; i < pred.rows; ++i )
        {
          yt.append( config.testY.at<int>( i, 0 ) );
          yp.append( pred.at<int>( i, 0 ) );
        }
      }

      if ( !yt.isEmpty() )
        result.accuracy = RsAccuracyAssessment::compute( yt, yp );
    }
    catch ( const cv::Exception &e )
    {
      qWarning() << "Accuracy assessment failed:" << e.what();
    }
  }

  // Optional model persistence — write OpenCV YAML + the superset sidecar
  // (method + scaler + class metadata + validation metrics) next to it so the
  // model-load path can restore both. Hard-fail when modelSavePath is set and
  // either half fails; if the model wrote successfully but the sidecar did not,
  // remove the orphan model so callers never load a model without its matching
  // .meta.json.
  if ( !config.modelSavePath.isEmpty() )
  {
    if ( !config.backend->save( config.modelSavePath ) )
    {
      // Backends publish transactionally (#2794/#2841): a failed save leaves
      // any pre-existing model generation byte-intact, so there is nothing
      // partial to remove here — deleting the target would only destroy the
      // surviving old model.
      result.error = RsClassificationPipelineResult::Error::ModelSaveFailed;
      result.errorMessage = QStringLiteral( "Failed to save classifier model: %1" )
                              .arg( config.modelSavePath );
      SICNU_LOG_ERROR( SicnuLogTags::Classification, result.errorMessage );
      return result;
    }
    SICNU_LOG_INFO( SicnuLogTags::Classification,
                    QString( "Classifier model saved: %1" )
                      .arg( config.modelSavePath ) );
    // F12 sidecar v2: persist class order, calibration (when configured),
    // the typed feature schema and training provenance next to the model.
    SidecarData sidecarOut;
    sidecarOut.methodName = config.methodName;
    sidecarOut.scaler = config.scaler;
    sidecarOut.classColors = config.classColors;
    sidecarOut.bandIndices = config.bandIndices;
    sidecarOut.accuracy = result.accuracy;
    sidecarOut.kmeansRemap = kmeansRemap;
    sidecarOut.classOrder = config.backend->classOrder();
    sidecarOut.calibration = config.calibrationModel;
    sidecarOut.hasCalibration = config.calibrationModel.isValid();
    sidecarOut.featureSchema = config.featureSchema;
    sidecarOut.trainingSeed = config.seed;
    sidecarOut.trainingSampleCount = config.trainX.rows;
    if ( !saveModelSidecarV2( config.modelSavePath, sidecarOut ) )
    {
      QFile::remove( config.modelSavePath );
      result.error = RsClassificationPipelineResult::Error::SidecarSaveFailed;
      result.errorMessage =
        QStringLiteral( "Failed to save model sidecar: %1 (model file removed)" )
          .arg( sidecarPathForModel( config.modelSavePath ) );
      SICNU_LOG_ERROR( SicnuLogTags::Classification, result.errorMessage );
      return result;
    }
    SICNU_LOG_INFO( SicnuLogTags::Classification,
                    QString( "Model sidecar saved: %1" )
                      .arg( sidecarPathForModel( config.modelSavePath ) ) );
  }

  if ( !reportProgress( progress, kProgressAfterTrain,
                        QStringLiteral( "Training finished" ) ) )
  {
    result.error = RsClassificationPipelineResult::Error::Cancelled;
    result.errorMessage = QStringLiteral( "Cancelled" );
    return result;
  }

  // 2. Open source raster
  GDALAllRegister();
  GDALDataset *srcDs = static_cast<GDALDataset *>(
    GDALOpen( config.sourceRaster.toUtf8().constData(), GA_ReadOnly ) );
  if ( !srcDs )
  {
    result.error = RsClassificationPipelineResult::Error::RasterOpenFailed;
    result.errorMessage = QStringLiteral( "Cannot open source raster: %1" )
                            .arg( config.sourceRaster );
    return result;
  }
  const int srcW = srcDs->GetRasterXSize();
  const int srcH = srcDs->GetRasterYSize();
  double gt[6] = {};
  // Failure still fills the default identity (0,1,0,0,0,1). Publishing that
  // would mark an unreferenced raster as georeferenced.
  const bool hasGeoTransform = srcDs->GetGeoTransform( gt ) == CE_None;
  const char *proj = srcDs->GetProjectionRef();

  // Optional viewport crop (preview). Full-raster Apply leaves crop off.
  const bool crop = config.cropToWindow && config.window.valid
                    && config.window.width() > 0 && config.window.height() > 0;
  // Clamp half-open window into source extents (0,0 / full size when !crop).
  const int x0 = std::clamp( crop ? config.window.x0 : 0, 0, srcW );
  const int y0 = std::clamp( crop ? config.window.y0 : 0, 0, srcH );
  const int x1 = std::clamp( crop ? config.window.x1 : srcW, 0, srcW );
  const int y1 = std::clamp( crop ? config.window.y1 : srcH, 0, srcH );
  if ( x1 <= x0 || y1 <= y0 )
  {
    GDALClose( srcDs );
    result.error = RsClassificationPipelineResult::Error::EmptyCropWindow;
    result.errorMessage = QStringLiteral( "Crop window is empty or outside the source raster" );
    return result;
  }
  const int outW = x1 - x0;
  const int outH = y1 - y0;

  // Pixel-count arithmetic is 64-bit everywhere (#1056): the int product
  // wraps past ~46k×46k and a wrapped count would be published as a
  // successful garbage totalPixels. Windows beyond the int-representable
  // range are rejected up front, before any output is created.
  const qint64 totalPixelCount = static_cast<qint64>( outW ) * static_cast<qint64>( outH );
  if ( totalPixelCount > std::numeric_limits<int>::max() )
  {
    GDALClose( srcDs );
    result.error = RsClassificationPipelineResult::Error::RasterTooLarge;
    result.errorMessage = QStringLiteral(
      "Classification output raster %1x%2 (%3 pixels) exceeds the maximum supported size (%4 pixels)" )
      .arg( outW )
      .arg( outH )
      .arg( totalPixelCount )
      .arg( static_cast<qint64>( std::numeric_limits<int>::max() ) );
    return result;
  }

  // Destination geotransform: shift origin to window top-left pixel.
  // Absent when the source has none — do not invent an identity transform.
  double outGt[6] = { gt[0], gt[1], gt[2], gt[3], gt[4], gt[5] };
  if ( crop && hasGeoTransform )
  {
    outGt[0] = gt[0] + x0 * gt[1] + y0 * gt[2];
    outGt[3] = gt[3] + x0 * gt[4] + y0 * gt[5];
  }

  // Sanity-check requested bands
  const int nBands = srcDs->GetRasterCount();
  for ( int b : config.bandIndices )
  {
    if ( b < 1 || b > nBands )
    {
      GDALClose( srcDs );
      result.error = RsClassificationPipelineResult::Error::InvalidBand;
      result.errorMessage = QStringLiteral( "Band index %1 out of range (1..%2)" )
                              .arg( b )
                              .arg( nBands );
      return result;
    }
  }

  // Max class id drives output datatype: Byte only when all ids fit in 0..255.
  // Never silently clamp large class IDs into uint8, and widen to signed Int32
  // if negative class IDs / unclassified sentinels are present.
  int minClassId = 0;
  int maxClassId = 0;
  bool maxClassIdKnown = false;
  for ( auto it = config.classColors.constBegin(); it != config.classColors.constEnd(); ++it )
  {
    minClassId = std::min( minClassId, it.key() );
    maxClassId = std::max( maxClassId, it.key() );
    maxClassIdKnown = true;
  }
  for ( int i = 0; i < config.trainY.rows; ++i )
  {
    const int id = config.trainY.at<int>( i, 0 );
    minClassId = std::min( minClassId, id );
    maxClassId = std::max( maxClassId, id );
    maxClassIdKnown = true;
  }
  for ( int i = 0; i < config.testY.rows; ++i )
  {
    const int id = config.testY.at<int>( i, 0 );
    minClassId = std::min( minClassId, id );
    maxClassId = std::max( maxClassId, id );
    maxClassIdKnown = true;
  }
  // Predict-only with a missing/partial sidecar carries neither colors nor
  // labels; the loaded model's persisted label space is the last remaining
  // upper bound (#1461).
  for ( int id : config.backend->classOrder() )
  {
    minClassId = std::min( minClassId, id );
    maxClassId = std::max( maxClassId, id );
    maxClassIdKnown = true;
  }
  if ( config.ignoreOptions.unclassifiedValue < 0 )
  {
    minClassId = std::min( minClassId, config.ignoreOptions.unclassifiedValue );
  }
  else if ( maxClassIdKnown )
  {
    // Positive unclassified sentinels are written into every ignored pixel.
    // Leaving them out of the upper bound kept a Byte raster, and GDAL then
    // saturated the sentinel (for example 1000 → 255).
    maxClassId = std::max( maxClassId, config.ignoreOptions.unclassifiedValue );
  }

  GDALDataType outType = GDT_Byte;
  if ( !maxClassIdKnown )
    // Unknown upper bound (predict-only, sidecar absent, backend discloses
    // no label space): widen to Int32 rather than risk silently clamping
    // class IDs > 255 into Byte (#1461).
    outType = GDT_Int32;
  else if ( minClassId < 0 || maxClassId > 65535 )
    outType = GDT_Int32;
  else if ( maxClassId > 255 )
    outType = GDT_UInt16;

  // 3. Create destination GTiff (tiled+DEFLATE by default; fall back on fail)
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  if ( !drv )
  {
    GDALClose( srcDs );
    result.error = RsClassificationPipelineResult::Error::OutputDriverUnavailable;
    result.errorMessage = QStringLiteral( "GTiff driver unavailable" );
    return result;
  }
  const QString tempOutputPath = config.outputRaster + QStringLiteral( ".tmp~%1" ).arg( reinterpret_cast<quintptr>( &config ) );
  const QString tempProbPath = config.probabilityOutput.isEmpty() ? QString() : config.probabilityOutput + QStringLiteral( ".tmp~%1" ).arg( reinterpret_cast<quintptr>( &config ) );
  const QString tempUncPath = config.uncertaintyOutput.isEmpty() ? QString() : config.uncertaintyOutput + QStringLiteral( ".tmp~%1" ).arg( reinterpret_cast<quintptr>( &config ) );

  char **papsz = nullptr;
  for ( const QString &o : config.creationOptions )
    papsz = CSLAddString( papsz, o.toUtf8().constData() );
  GDALDataset *dstDs = drv->Create(
    tempOutputPath.toUtf8().constData(), outW, outH, 1, outType, papsz );
  if ( !dstDs && papsz )
  {
    qWarning() << "RsClassificationPipeline: Create with options failed; retrying without options";
    dstDs = drv->Create(
      tempOutputPath.toUtf8().constData(), outW, outH, 1, outType, nullptr );
  }
  if ( !dstDs )
  {
    CSLDestroy( papsz );
    GDALClose( srcDs );
    // A failed Create can still leave a partial file on disk (mirror of the
    // failWithPartialOutput cleanup that guards every later stage).
    QFile::remove( tempOutputPath );
    result.error = RsClassificationPipelineResult::Error::OutputCreateFailed;
    result.errorMessage = QStringLiteral( "Cannot create output: %1" )
                            .arg( config.outputRaster );
    return result;
  }
  if ( hasGeoTransform )
    dstDs->SetGeoTransform( outGt );
  if ( proj && *proj )
    dstDs->SetProjection( proj );

  // ColorTable is palette-index based and only meaningful for Byte output.
  // Index 0 is reserved for unclassified / NoData (transparent) unless
  // class 0 is an explicitly defined training class (#409).
  if ( outType == GDT_Byte )
  {
    GDALColorTable ct( GPI_RGB );
    if ( !config.classColors.contains( 0 ) )
    {
      GDALColorEntry bg;
      bg.c1 = 0;
      bg.c2 = 0;
      bg.c3 = 0;
      bg.c4 = 0; // alpha 0 → transparent
      ct.SetColorEntry( 0, &bg );
    }
    for ( auto it = config.classColors.constBegin(); it != config.classColors.constEnd(); ++it )
    {
      GDALColorEntry e;
      e.c1 = static_cast<short>( it.value().red() );
      e.c2 = static_cast<short>( it.value().green() );
      e.c3 = static_cast<short>( it.value().blue() );
      e.c4 = 255;
      ct.SetColorEntry( it.key(), &e );
    }
    dstDs->GetRasterBand( 1 )->SetColorTable( &ct );
    dstDs->GetRasterBand( 1 )->SetColorInterpretation( GCI_PaletteIndex );
  }
  const int unclassified = config.ignoreOptions.unclassifiedValue;
  if ( config.ignoreOptions.writeOutputNodata && !config.classColors.contains( unclassified ) )
    dstDs->GetRasterBand( 1 )->SetNoDataValue( unclassified );

  // Optional per-pixel best-class probability raster (Float32, NoData -1).
  // F12: optional 3-band uncertainty raster (entropy / margin / reject mask).
  // Both need a probability-capable backend.
  const bool writeProb = !config.probabilityOutput.isEmpty();
  const bool writeUnc = !config.uncertaintyOutput.isEmpty();
  const bool needProbs = writeProb || writeUnc;
  GDALDataset *probDs = nullptr;
  GDALDataset *uncDs = nullptr;
  if ( needProbs )
  {
    if ( !config.backend || !config.backend->supportsProbabilities() )
    {
      CSLDestroy( papsz );
      GDALClose( srcDs );
      GDALClose( dstDs );
      QFile::remove( tempOutputPath );
      result.error = RsClassificationPipelineResult::Error::PredictionFailed;
      result.errorMessage = QStringLiteral(
        "The selected classifier does not support probability outputs "
        "(use NormalBayes / MLP / RandomForest)" );
      return result;
    }
    if ( writeProb )
    {
      probDs = drv->Create(
        tempProbPath.toUtf8().constData(), outW, outH, 1,
        GDT_Float32, papsz );
      if ( !probDs && papsz )
      {
        probDs = drv->Create(
          tempProbPath.toUtf8().constData(), outW, outH, 1,
          GDT_Float32, nullptr );
      }
      if ( !probDs )
      {
        CSLDestroy( papsz );
        GDALClose( srcDs );
        GDALClose( dstDs );
        QFile::remove( tempOutputPath );
        QFile::remove( tempProbPath );
        result.error = RsClassificationPipelineResult::Error::OutputCreateFailed;
        result.errorMessage = QStringLiteral( "Cannot create probability output: %1" )
                                .arg( config.probabilityOutput );
        return result;
      }
      if ( hasGeoTransform )
        probDs->SetGeoTransform( outGt );
      if ( proj && *proj )
        probDs->SetProjection( proj );
      probDs->GetRasterBand( 1 )->SetNoDataValue( -1.0 );
    }
    if ( writeUnc )
    {
      uncDs = drv->Create(
        tempUncPath.toUtf8().constData(), outW, outH, 3,
        GDT_Float32, papsz );
      if ( !uncDs && papsz )
      {
        uncDs = drv->Create(
          tempUncPath.toUtf8().constData(), outW, outH, 3,
          GDT_Float32, nullptr );
      }
      if ( !uncDs )
      {
        CSLDestroy( papsz );
        GDALClose( srcDs );
        GDALClose( dstDs );
        if ( probDs )
        {
          GDALClose( probDs );
          probDs = nullptr;
        }
        QFile::remove( tempOutputPath );
        if ( !tempProbPath.isEmpty() )
          QFile::remove( tempProbPath );
        QFile::remove( tempUncPath );
        result.error = RsClassificationPipelineResult::Error::OutputCreateFailed;
        result.errorMessage = QStringLiteral( "Cannot create uncertainty output: %1" )
                                .arg( config.uncertaintyOutput );
        return result;
      }
      if ( hasGeoTransform )
        uncDs->SetGeoTransform( outGt );
      if ( proj && *proj )
        uncDs->SetProjection( proj );
      static const char *kUncBandNames[] = {
        "normalised_entropy", "margin", "rejected_mask"
      };
      for ( int b = 1; b <= 3; ++b )
      {
        uncDs->GetRasterBand( b )->SetNoDataValue( -1.0 );
        uncDs->GetRasterBand( b )->SetDescription( kUncBandNames[b - 1] );
      }
    }
  }
  CSLDestroy( papsz );
  papsz = nullptr;

  // Per-band source NoData (optional) + user ignore values → unclassified.
  // ADR 0061 — NoData discovery is owned by rsCollectBandNodata (shared with
  // training-data extraction).
  const int B = config.bandIndices.size();
  std::vector<bool> bandHasNodata;
  std::vector<float> bandNodata;
  rsCollectBandNodata( srcDs, config.bandIndices, config.ignoreOptions,
                       bandHasNodata, bandNodata );

  // Every failure past this point removes the partially-written temporary output.
  const auto failWithPartialOutput = [&result, &srcDs, &dstDs, &probDs, &uncDs, &tempOutputPath, &tempProbPath, &tempUncPath](
    RsClassificationPipelineResult::Error error, const QString &message )
  {
    if ( srcDs )
    {
      GDALClose( srcDs );
      srcDs = nullptr;
    }
    if ( dstDs )
    {
      GDALClose( dstDs );
      dstDs = nullptr;
    }
    if ( probDs )
    {
      GDALClose( probDs );
      probDs = nullptr;
    }
    if ( uncDs )
    {
      GDALClose( uncDs );
      uncDs = nullptr;
    }
    QFile::remove( tempOutputPath );
    if ( !tempProbPath.isEmpty() )
      QFile::remove( tempProbPath );
    if ( !tempUncPath.isEmpty() )
      QFile::remove( tempUncPath );
    result.error = error;
    result.errorMessage = message;
    return result;
  };

  // 4. Tile-streamed predict over [x0,x1)×[y0,y1) in source pixel space;
  // write relative to the destination origin (0,0).
  constexpr int kTileSize = 256;
  // 64-bit tile bookkeeping (#1056): int would overflow long before the
  // per-tile loop above it, corrupting the progress fraction.
  const qint64 totalTiles = std::max<qint64>( 1,
    ( ( static_cast<qint64>( outW ) + kTileSize - 1 ) / kTileSize )
    * ( ( static_cast<qint64>( outH ) + kTileSize - 1 ) / kTileSize ) );
  qint64 doneTiles = 0;

  std::vector<float> tileBuf( static_cast<size_t>( kTileSize ) * kTileSize );
  // Int32 write buffer; GDAL converts to the band datatype on RasterIO.
  std::vector<int32_t> outBuf( static_cast<size_t>( kTileSize ) * kTileSize );
  std::vector<uint8_t> pixelNodata( static_cast<size_t>( kTileSize ) * kTileSize );
  // Probability write buffer (Float32; -1 = ignored pixel) + confidence mean.
  std::vector<float> probBuf( static_cast<size_t>( kTileSize ) * kTileSize, -1.0f );
  // F12 uncertainty write buffers (Float32; -1 = ignored pixel).
  std::vector<float> uncEntropyBuf( static_cast<size_t>( kTileSize ) * kTileSize, -1.0f );
  std::vector<float> uncMarginBuf( static_cast<size_t>( kTileSize ) * kTileSize, -1.0f );
  std::vector<float> uncRejectBuf( static_cast<size_t>( kTileSize ) * kTileSize, -1.0f );
  double confidenceSum = 0.0;
  uint64_t confidenceCount = 0;
  const bool applyCalibration = hasAppliedCalibration;

  for ( int ty = y0; ty < y1; ty += kTileSize )
  {
    const int th = std::min( kTileSize, y1 - ty );
    for ( int tx = x0; tx < x1; tx += kTileSize )
    {
      const int tw = std::min( kTileSize, x1 - tx );
      const int npx = th * tw;

      std::fill( pixelNodata.begin(), pixelNodata.begin() + npx, 0 );

      cv::Mat X( npx, B, CV_32F );
      for ( int bi = 0; bi < B; ++bi )
      {
        const int bandIdx = config.bandIndices[bi];
        const CPLErr err = srcDs->GetRasterBand( bandIdx )->RasterIO(
          GF_Read, tx, ty, tw, th, tileBuf.data(),
          tw, th, GDT_Float32, 0, 0 );
        if ( err != CE_None )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::RasterReadFailed,
            QStringLiteral( "RasterIO read failed at tile (%1,%2)" ).arg( tx ).arg( ty ) );
        }
        for ( int p = 0; p < npx; ++p )
        {
          const float v = tileBuf[static_cast<size_t>( p )];
          X.at<float>( p, bi ) = v;
        }
      }
      // Mark ignore / edge pixels and gather valid pixel indices
      std::vector<int> validIndices;
      validIndices.reserve( static_cast<size_t>( npx ) );
      for ( int p = 0; p < npx; ++p )
      {
        const float *featPtr = X.ptr<float>( p );
        if ( config.ignoreOptions.isIgnorePixel( featPtr, B, bandHasNodata, bandNodata ) )
        {
          pixelNodata[static_cast<size_t>( p )] = 1;
        }
        else
        {
          validIndices.push_back( p );
        }
      }

      cv::Mat pred;
      cv::Mat probs;
      if ( !validIndices.empty() )
      {
        cv::Mat Xc;
        if ( validIndices.size() == static_cast<size_t>( npx ) )
        {
          Xc = X;
        }
        else
        {
          Xc.create( static_cast<int>( validIndices.size() ), B, CV_32F );
          for ( size_t i = 0; i < validIndices.size(); ++i )
          {
            const float *src = X.ptr<float>( validIndices[i] );
            float *dst = Xc.ptr<float>( static_cast<int>( i ) );
            std::memcpy( dst, src, static_cast<size_t>( B ) * sizeof( float ) );
          }
        }

        if ( config.scaler.isFitted() )
        {
          Xc = config.scaler.transform( Xc );
          if ( Xc.empty() )
          {
            return failWithPartialOutput(
              RsClassificationPipelineResult::Error::ScalingFailed,
              QStringLiteral( "Feature scaling failed at tile (%1,%2)" ).arg( tx ).arg( ty ) );
          }
        }

        try
        {
          if ( needProbs )
          {
            if ( !config.backend->predictWithProbabilities( Xc, pred, probs ) )
            {
              pred = config.backend->predict( Xc );
              probs = config.backend->predictProbabilities( Xc );
            }
          }
          else
          {
            pred = config.backend->predict( Xc );
          }
        }
        catch ( const cv::Exception &ex )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::PredictionFailed,
            QStringLiteral( "Classifier prediction threw OpenCV exception: %1" )
              .arg( QString::fromStdString( ex.what() ) ) );
        }
        catch ( ... )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::PredictionFailed,
            QStringLiteral( "Classifier prediction threw unknown exception" ) );
        }

        // Verify prediction output size matches valid pixel count
        if ( pred.rows < static_cast<int>( validIndices.size() ) )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::PredictionSizeMismatch,
            QStringLiteral( "Classifier returned fewer predictions (%1) than expected (%2)" )
              .arg( pred.rows ).arg( validIndices.size() ) );
        }

        // Per-pixel best-class probability (confidence) when requested.
        if ( needProbs )
        {
          if ( probs.empty() || probs.rows < static_cast<int>( validIndices.size() ) )
          {
            return failWithPartialOutput(
              RsClassificationPipelineResult::Error::PredictionFailed,
              QStringLiteral( "Classifier returned no probability output at tile (%1,%2)" )
                .arg( tx ).arg( ty ) );
          }
          // F12: apply the calibration model to the probability matrix used
          // for confidence/uncertainty statistics. Hard labels are NOT
          // re-decided (documented semantics, DECISIONS D-006/D-007).
          if ( applyCalibration )
          {
            // Column COUNT alone is not identity: probability column k refers
            // to class classIds[k] (RsClassOrder contract), so a calibration
            // model fitted on {1,2,3} against a backend trained on {1,2,4}
            // used to pass this gate and silently calibrate class 4's column
            // with class 3's curve — wrong values in every probability,
            // uncertainty band and meanConfidence. The backend's disclosed
            // label space is the ground truth to match.
            const QVector<int> backendOrder = config.backend->classOrder();
            // A backend that discloses no label space (KMeans/ISODATA/KNN/
            // statistical backends, or a legacy model loaded without a labels
            // sidecar) cannot have its identity checked — say so instead of
            // silently degrading to the count-only gate the caller believes
            // was replaced.
            if ( backendOrder.isEmpty() )
            {
              SICNU_LOG_WARN( SicnuLogTags::Classification,
                                 QStringLiteral( "calibration applied but the backend discloses no "
                                                 "class order; only the column count is checked" ) );
            }
            const bool idsMismatch = !backendOrder.isEmpty()
                && backendOrder != appliedCalibration.classIds;
            if ( appliedCalibration.classIds.size() != probs.cols || idsMismatch )
            {
              const auto joinIds = []( const QVector<int> &ids ) {
                QString out;
                for ( int i = 0; i < ids.size(); ++i )
                {
                  if ( i > 0 )
                    out += QLatin1Char( ',' );
                  out += QString::number( ids[i] );
                }
                return out;
              };
              return failWithPartialOutput(
                RsClassificationPipelineResult::Error::PredictionFailed,
                QStringLiteral(
                  "Calibration model class ids [%1] do not match the backend "
                  "label space [%2] (probability columns) at tile (%3,%4)" )
                  .arg( joinIds( appliedCalibration.classIds ),
                        joinIds( backendOrder ) )
                  .arg( tx ).arg( ty ) );
            }
            std::vector<float> raw(
              static_cast<size_t>( probs.rows ) * static_cast<size_t>( probs.cols ) );
            for ( int r = 0; r < probs.rows; ++r )
            {
              const float *row = probs.ptr<float>( r );
              std::memcpy( raw.data() + static_cast<size_t>( r ) * probs.cols, row,
                           static_cast<size_t>( probs.cols ) * sizeof( float ) );
            }
            std::vector<float> calibrated;
            if ( !RsProbabilityCalibrator::apply( appliedCalibration, raw, probs.rows, calibrated ) )
            {
              return failWithPartialOutput(
                RsClassificationPipelineResult::Error::PredictionFailed,
                QStringLiteral( "Calibration application failed at tile (%1,%2)" )
                  .arg( tx ).arg( ty ) );
            }
            cv::Mat calibratedMat( probs.rows, probs.cols, CV_32F, calibrated.data() );
            probs = calibratedMat.clone();
          }
        }
      }

      if ( writeProb )
      {
        std::fill( probBuf.begin(), probBuf.begin() + npx, -1.0f );
      }
      if ( writeUnc )
      {
        std::fill( uncEntropyBuf.begin(), uncEntropyBuf.begin() + npx, -1.0f );
        std::fill( uncMarginBuf.begin(), uncMarginBuf.begin() + npx, -1.0f );
        std::fill( uncRejectBuf.begin(), uncRejectBuf.begin() + npx, -1.0f );
      }

      for ( int p = 0; p < npx; ++p )
      {
        outBuf[static_cast<size_t>( p )] = static_cast<int32_t>( unclassified );
      }

      for ( size_t i = 0; i < validIndices.size(); ++i )
      {
        const int p = validIndices[i];
        int v = pred.at<int>( static_cast<int>( i ), 0 );
        if ( config.backend->needsLabelRemap() )
        {
          v = kmeansRemap.isEmpty() ? v : kmeansRemap.value( v, unclassified );
        }
        if ( v < 0 )
          v = unclassified;
        if ( ( outType == GDT_Byte && ( v < 0 || v > 255 ) ) ||
             ( outType == GDT_UInt16 && ( v < 0 || v > 65535 ) ) )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::PredictionFailed,
            QStringLiteral( "Predicted class ID %1 exceeds output raster data type capacity (%2) — refusing silent truncation" )
              .arg( v ).arg( GDALGetDataTypeName( outType ) ) );
        }
        outBuf[static_cast<size_t>( p )] = static_cast<int32_t>( v );
        if ( needProbs )
        {
          float best = 0.0f;
          for ( int c = 0; c < probs.cols; ++c )
            best = std::max( best, probs.at<float>( static_cast<int>( i ), c ) );
          // A degenerate posterior row (non-finite / unnormalised — e.g. an
          // NB likelihood vector that underflowed to all zeros) is NoData in
          // EVERY probability-derived output: the -1 sentinel in the
          // uncertainty bands AND the probability raster, and it is excluded
          // from meanConfidence. Reporting a fabricated 0.0 confidence would
          // be indistinguishable from a genuine zero-probability pixel.
          const float *probRow = probs.ptr<float>( static_cast<int>( i ) );
          const std::span<const float> rowSpan( probRow, static_cast<size_t>( probs.cols ) );
          double h = 0.0;
          double mOut = 0.0;
          const bool rowWellFormed =
            !probs.empty() && RsUncertainty::entropy( rowSpan, h ) &&
            RsUncertainty::margin( rowSpan, mOut );
          if ( writeProb )
          {
            if ( rowWellFormed )
            {
              probBuf[static_cast<size_t>( p )] = best;
              confidenceSum += best;
              ++confidenceCount;
            }
            else
            {
              probBuf[static_cast<size_t>( p )] = -1.0f;
            }
          }
          if ( writeUnc )
          {
            if ( rowWellFormed )
            {
              // Band 1: entropy normalised to [0,1] by log2(K);
              // band 2: top1−top2 margin; band 3: reject mask.
              const double normalized = RsUncertainty::normalizeEntropy( h, probs.cols );
              double measureValue = normalized;
              if ( config.uncertaintyMeasure == RsUncertainty::Measure::Margin )
                measureValue = mOut;
              else if ( config.uncertaintyMeasure == RsUncertainty::Measure::Confidence )
                measureValue = static_cast<double>( best );
              const bool rejected = config.rejectThreshold >= 0.0 &&
                                    RsUncertainty::isRejected( config.uncertaintyMeasure,
                                                               measureValue, config.rejectThreshold );
              uncEntropyBuf[static_cast<size_t>( p )] = static_cast<float>( normalized );
              uncMarginBuf[static_cast<size_t>( p )] = static_cast<float>( mOut );
              uncRejectBuf[static_cast<size_t>( p )] = rejected ? 1.0f : 0.0f;
            }
            else
            {
              // Malformed probability row (non-finite / unnormalised): write
              // the documented NoData sentinel instead of a bogus value.
              uncEntropyBuf[static_cast<size_t>( p )] = -1.0f;
              uncMarginBuf[static_cast<size_t>( p )] = -1.0f;
              uncRejectBuf[static_cast<size_t>( p )] = -1.0f;
            }
          }
        }
      }
      // Destination offsets are relative to the crop window origin.
      // GDAL converts Int32 buffer to the band datatype (Byte / UInt16 / Int32).
      const int dstX = tx - x0;
      const int dstY = ty - y0;
      const CPLErr wErr = dstDs->GetRasterBand( 1 )->RasterIO(
        GF_Write, dstX, dstY, tw, th, outBuf.data(),
        tw, th, GDT_Int32, 0, 0 );
      if ( wErr != CE_None )
      {
        return failWithPartialOutput(
          RsClassificationPipelineResult::Error::GdalWriteFailed,
          QStringLiteral( "Failed to write label tile to destination dataset at (%1,%2)" )
            .arg( dstX ).arg( dstY ) );
      }
      if ( writeProb )
      {
        const CPLErr pwErr = probDs->GetRasterBand( 1 )->RasterIO(
          GF_Write, dstX, dstY, tw, th, probBuf.data(),
          tw, th, GDT_Float32, 0, 0 );
        if ( pwErr != CE_None )
        {
          return failWithPartialOutput(
            RsClassificationPipelineResult::Error::GdalWriteFailed,
            QStringLiteral( "Failed to write probability tile to destination dataset at (%1,%2)" )
              .arg( dstX ).arg( dstY ) );
        }
      }
      if ( writeUnc )
      {
        float *uncBufs[3] = { uncEntropyBuf.data(), uncMarginBuf.data(), uncRejectBuf.data() };
        for ( int b = 1; b <= 3; ++b )
        {
          const CPLErr uwErr = uncDs->GetRasterBand( b )->RasterIO(
            GF_Write, dstX, dstY, tw, th, uncBufs[b - 1],
            tw, th, GDT_Float32, 0, 0 );
          if ( uwErr != CE_None )
          {
            return failWithPartialOutput(
              RsClassificationPipelineResult::Error::GdalWriteFailed,
              QStringLiteral( "Failed to write uncertainty band %1 tile at (%2,%3)" )
                .arg( b ).arg( dstX ).arg( dstY ) );
          }
        }
      }

      ++doneTiles;
      if ( !reportProgress( progress,
                            kProgressAfterTrain + kProgressPredictSpan * doneTiles / totalTiles,
                            QStringLiteral( "Predicting tiles" ) ) )
      {
        return failWithPartialOutput(
          RsClassificationPipelineResult::Error::Cancelled,
          QStringLiteral( "Cancelled" ) );
      }
    }
  }

  const CPLErr flushDst = dstDs->FlushCache( true );
  const CPLErr flushProb = probDs ? probDs->FlushCache( true ) : CE_None;
  const CPLErr flushUnc = uncDs ? uncDs->FlushCache( true ) : CE_None;

  GDALClose( srcDs );
  srcDs = nullptr;
  GDALClose( dstDs );
  dstDs = nullptr;
  if ( probDs )
  {
    GDALClose( probDs );
    probDs = nullptr;
  }
  if ( uncDs )
  {
    GDALClose( uncDs );
    uncDs = nullptr;
  }

  if ( flushDst != CE_None || flushProb != CE_None || flushUnc != CE_None )
  {
    return failWithPartialOutput(
      RsClassificationPipelineResult::Error::GdalWriteFailed,
      QStringLiteral( "Failed to flush destination dataset cache to disk" ) );
  }

  // #1174: publish the classification trio as one atomic group — dependents
  // (probability / uncertainty) FIRST, label raster LAST as the completeness
  // marker. Crash between renames previously left NEW label + STALE prob.
  {
    std::vector<std::pair<std::string, std::string>> members;
    if ( writeUnc )
      members.emplace_back( tempUncPath.toStdString(), config.uncertaintyOutput.toStdString() );
    if ( writeProb )
      members.emplace_back( tempProbPath.toStdString(), config.probabilityOutput.toStdString() );
    members.emplace_back( tempOutputPath.toStdString(), config.outputRaster.toStdString() );
    try
    {
      // Durability gate (atomic_fs.h contract): flush every staged member
      // that exists before the ordered publish. Existence-guarded: the
      // ordered publish skips missing staged files, and the flush must not
      // narrow that contract.
      for ( const auto &member : members )
      {
        if ( sicnu::geo::atomic_fs::fileExists( member.first ) )
          sicnu::geo::atomic_fs::fsyncFile( member.first );
      }
      sicnu::geo::atomic_fs::publishStagedMembers( members );
    }
    catch ( const sicnu::geo::GeoError &ex )
    {
      QFile::remove( tempOutputPath );
      if ( !tempProbPath.isEmpty() )
        QFile::remove( tempProbPath );
      if ( !tempUncPath.isEmpty() )
        QFile::remove( tempUncPath );
      // Name the member that failed: the group error carries the failing
      // TARGET path, which maps back onto its role so callers (and the UI)
      // can tell a probability/uncertainty failure from a label failure.
      const std::string what = ex.what();
      std::vector<std::pair<std::string, QString>> roles;
      if ( writeUnc )
        roles.emplace_back( config.uncertaintyOutput.toStdString(), QStringLiteral( "uncertainty raster" ) );
      if ( writeProb )
        roles.emplace_back( config.probabilityOutput.toStdString(), QStringLiteral( "probability raster" ) );
      roles.emplace_back( config.outputRaster.toStdString(), QStringLiteral( "label raster" ) );
      QString failedRole;
      size_t bestLength = 0;
      for ( const auto &role : roles )
      {
        if ( !role.first.empty() && role.first.size() > bestLength
             && what.find( role.first ) != std::string::npos )
        {
          failedRole = role.second;
          bestLength = role.first.size();
        }
      }
      result.error = RsClassificationPipelineResult::Error::OutputCreateFailed;
      result.errorMessage =
        failedRole.isEmpty()
          ? QStringLiteral( "Failed to finalize classification outputs: %1" )
              .arg( QString::fromUtf8( ex.what() ) )
          : QStringLiteral( "Failed to finalize classification outputs (%1): %2" )
              .arg( failedRole, QString::fromUtf8( ex.what() ) );
      return result;
    }
  }

  result.totalPixels = totalPixelCount;
  result.durationMs = static_cast<int>( timer.elapsed() );
  result.ok = true;
  result.meanConfidence = confidenceCount > 0 ? confidenceSum / confidenceCount : 0.0;
  reportProgress( progress, kProgressComplete, QStringLiteral( "Classification complete" ) );
  SICNU_LOG_SUCCESS( SicnuLogTags::Classification, QString( "Classification completed: %1 pixels, %2 ms" )
    .arg( result.totalPixels ).arg( result.durationMs ) );
  return result;
}
