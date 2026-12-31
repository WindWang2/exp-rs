// rs_object_classify.cpp — Object-level train/predict on feature rows.
#include "rs_object_classify.h"
#include "rs_hungarian_assignment.h"

#include <QHash>
#include <QSet>

#include <cmath>
#include <limits>

#ifdef SICNU_HAS_OPENCV

RsObjectClassifyResult RsObjectClassify::classify(
    const cv::Mat &X,
    const QVector<quint32> &segmentIds,
    const QMap<quint32, int> &trainingLabels,
    RsClassifierBackend &backend,
    bool enableScaling,
    RsFeatureScaler::Method scalingMethod )
{
  RsObjectClassifyResult result;

  if ( X.empty() || segmentIds.isEmpty() || X.rows != segmentIds.size() )
  {
    result.errorMessage = QStringLiteral( "classify: invalid inputs or row mismatch" );
    return result;
  }
  // EN-30-F03: the public API trains/predicts in CV_32F. A CV_64F/CV_32S X
  // used to be silently converted on the train copy while the prediction
  // matrix kept its original type — the OpenCV models then saw mismatched
  // depth between fit and predict. Refuse typed inputs instead.
  if ( X.type() != CV_32F )
  {
    result.errorMessage = QStringLiteral( "classify: X must be CV_32F (got type %1)" )
                            .arg( X.type() );
    return result;
  }

  std::vector<int> trainRows;
  std::vector<int> trainYvals;
  for ( int i = 0; i < segmentIds.size(); ++i )
  {
    quint32 sId = segmentIds[i];
    if ( trainingLabels.contains( sId ) )
    {
      trainRows.push_back( i );
      trainYvals.push_back( trainingLabels[sId] );
    }
  }

  result.labeledCount = static_cast<int>( trainRows.size() );
  if ( trainRows.empty() )
  {
    result.errorMessage = QStringLiteral( "classify: no training samples found in matrix" );
    return result;
  }

  const int nFeatures = X.cols;
  cv::Mat trainX( static_cast<int>( trainRows.size() ), nFeatures, CV_32F );
  cv::Mat trainY( static_cast<int>( trainRows.size() ), 1, CV_32S );
  for ( int i = 0; i < static_cast<int>( trainRows.size() ); ++i )
  {
    X.row( trainRows[static_cast<size_t>( i )] ).copyTo( trainX.row( i ) );
    trainY.at<int>( i, 0 ) = trainYvals[static_cast<size_t>( i )];
  }

  cv::Mat fitX = trainX;
  cv::Mat predX = X;
  if ( enableScaling )
  {
    // Fail closed on scaler fit (rs_classification_pipeline discipline): a
    // non-finite training feature refuses here with the scaler-attributed
    // diagnostic, instead of surfacing later as a misleading "backend
    // training failed" (#1461).
    if ( !result.scaler.fit( trainX, scalingMethod ) )
    {
      result.errorMessage = QStringLiteral(
                                "classify: feature scaler fit failed — training features are empty, "
                                "not CV_32F, or contain non-finite values (NoData/NaN/Inf leaked "
                                "into the feature matrix)" );
      return result;
    }
    fitX = result.scaler.transform( trainX );
    predX = result.scaler.transform( X );
  }

  if ( !backend.isFitted() )
  {
    if ( !backend.fit( fitX, trainY ) )
    {
      result.errorMessage = QStringLiteral( "classify: backend training failed" );
      return result;
    }
  }

  // Hungarian cluster→class remap for needsLabelRemap backends (KMeans).
  // classify() is always a train+predict workflow (no training rows is
  // already a hard error above), so a missing remap is never benign: raw
  // cluster ids are arbitrary labels outside the training class space, and
  // emitting them as classes with ok=true is mislabeled output. Any failure
  // here — exception or a degenerate/empty assignment — is a hard typed
  // error, not a silent fall-through.
  QHash<int, int> kmeansRemap;
  if ( backend.needsLabelRemap() )
  {
    QString remapFailure;
    try
    {
      cv::Mat trainPred = backend.predict( fitX );
      if ( !trainPred.empty() && trainPred.rows == trainY.rows )
      {
        QSet<int> trueSet, clusterSet;
        for ( int i = 0; i < trainY.rows; ++i )
          trueSet.insert( trainY.at<int>( i, 0 ) );
        for ( int i = 0; i < trainPred.rows; ++i )
          clusterSet.insert( trainPred.at<int>( i, 0 ) );
        if ( !trueSet.isEmpty() )
        {
          QList<int> tList( trueSet.begin(), trueSet.end() );
          QList<int> cList( clusterSet.begin(), clusterSet.end() );
          std::sort( tList.begin(), tList.end() );
          std::sort( cList.begin(), cList.end() );
          const int N = tList.size();
          const int M = cList.size();
          cv::Mat cost = cv::Mat::zeros( N, M, CV_64F );
          for ( int i = 0; i < trainY.rows; ++i )
          {
            const int ti = tList.indexOf( trainY.at<int>( i, 0 ) );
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
    }
    catch ( const cv::Exception &ex )
    {
      remapFailure = QString::fromUtf8( ex.what() );
    }
    catch ( ... )
    {
      remapFailure = QStringLiteral( "unknown exception" );
    }
    if ( remapFailure.isEmpty() && kmeansRemap.isEmpty() )
    {
      remapFailure = QStringLiteral(
        "training-set re-prediction produced no usable cluster→class assignment" );
    }
    if ( !remapFailure.isEmpty() )
    {
      result.errorMessage = QStringLiteral( "classify: label remap failed for a "
                                            "needsLabelRemap backend — %1" )
                              .arg( remapFailure );
      return result;
    }
  }

  cv::Mat predictions = backend.predict( predX );
  if ( predictions.empty() || predictions.rows != X.rows )
  {
    result.errorMessage = QStringLiteral( "classify: prediction failed" );
    return result;
  }
  if ( !kmeansRemap.isEmpty() )
  {
    for ( int i = 0; i < predictions.rows; ++i )
    {
      const int raw = predictions.at<int>( i, 0 );
      // Unmapped clusters received no Hungarian assignment (no labeled
      // training segment fell in them) and must surface as unclassified 0 —
      // the pixel pipeline's discipline (rs_classification_pipeline.cpp
      // kmeansRemap.value(v, unclassified)). Passing the raw cluster id
      // through used to leak ids outside the training label space into the
      // class raster and the classes statistics.
      predictions.at<int>( i, 0 ) = kmeansRemap.value( raw, 0 );
    }
  }

  cv::Mat probs;
  // Prefer combined predictWithProbabilities when available; entropy is
  // permutation-invariant so we keep probs as-is (remapped labels via kmeansRemap).
  {
    cv::Mat combinedLabels, combinedProbs;
    if ( backend.predictWithProbabilities( predX, combinedLabels, combinedProbs )
         && combinedLabels.rows == X.rows )
    {
      // combinedLabels already contains remapped ids for MLP/RF; for KMeans
      // predictWithProbabilities is not implemented, so this branch not taken.
      probs = combinedProbs;
    }
    else
    {
      probs = backend.predictProbabilities( predX );
    }
  }
  for ( int i = 0; i < segmentIds.size(); ++i )
  {
    result.segmentClasses[segmentIds[i]] = predictions.at<int>( i, 0 );

    double entropy = 0.0;
    bool haveRowProbs = false;
    if ( !probs.empty() && probs.rows == segmentIds.size() && probs.cols > 0 )
    {
      double sumP = 0.0;
      for ( int k = 0; k < probs.cols; ++k )
      {
        double p = std::max( 0.0, static_cast<double>( probs.at<float>( i, k ) ) );
        sumP += p;
      }
      if ( sumP > 1e-6 )
      {
        haveRowProbs = true;
        for ( int k = 0; k < probs.cols; ++k )
        {
          double p = std::max( 0.0, static_cast<double>( probs.at<float>( i, k ) ) ) / sumP;
          if ( p > 1e-12 )
            entropy -= p * std::log2( p );
        }
      }
    }
    // F-S-analysis-06-01: a backend without probability output (SVM, KMeans)
    // or a row with no probability mass is NOT perfect confidence — 0 bits of
    // entropy would claim exactly that in the uncertainty CSV. Report the
    // entropy as unknown (NaN) instead.
    result.segmentUncertainties[segmentIds[i]] =
      haveRowProbs ? entropy : std::numeric_limits<double>::quiet_NaN();
  }

  result.predictedCount = segmentIds.size();
  result.ok = true;
  return result;
}

#endif // SICNU_HAS_OPENCV
