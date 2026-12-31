// rs_cross_validation.cpp — Phase 10A.1.2 implementation.
#include "rs_cross_validation.h"
#include "rs_feature_scaler.h"
#include "rs_hungarian_assignment.h"
#include "sicnu_logging.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

RsCrossValidation::Result RsCrossValidation::kFold(
  const cv::Mat &X,
  const cv::Mat &y,
  std::function<std::unique_ptr<RsClassifierBackend>()> factory,
  int k,
  bool scaleFeatures,
  std::function<bool()> isCanceled,
  unsigned int seed )
{
  Result r;
  if ( X.empty() || y.empty() )
  {
    r.errorMessage = QStringLiteral( "Empty training matrix" );
    return r;
  }
  if ( X.rows != y.rows || X.rows < 2 )
  {
    r.errorMessage = QStringLiteral( "Insufficient samples for CV" );
    return r;
  }
  if ( k < 2 )
  {
    r.errorMessage = QStringLiteral( "Fold count k must be >= 2" );
    return r;
  }
  if ( !factory )
  {
    r.errorMessage = QStringLiteral( "No backend factory" );
    return r;
  }

  SICNU_LOG_INFO( SicnuLogTags::Classification, QString( "Starting %1-fold cross-validation: %2 samples, %3 features, scale=%4" )
      .arg( k ).arg( X.rows ).arg( X.cols ).arg( scaleFeatures ? "on" : "off" ) );

  // Group sample indices by class label.
  QHash<int, QVector<int>> byClass;
  for ( int i = 0; i < y.rows; ++i )
    byClass[y.at<int>( i, 0 )].append( i );

  // Consume the shared RNG in ascending class-id order. QHash iteration
  // order is unspecified and differs across Qt versions / key sets, so a
  // hash-ordered pass made each bucket's shuffle depend on how many draws
  // the previously-iterated classes had consumed — the same seed then
  // produced different folds after a Qt upgrade (R26-S5). The sibling
  // RsSpatialCrossValidation::randomFolds already sorts its keys for the
  // same "reproducible from seed" contract.
  QList<int> classIdsSorted = byClass.keys();
  std::sort( classIdsSorted.begin(), classIdsSorted.end() );

  // Shuffle each bucket with a deterministic seed.
  std::mt19937 rng( seed );
  for ( const int cls : classIdsSorted )
  {
    QVector<int> &bucket = byClass[cls];
    // Hand-rolled Fisher-Yates: std::shuffle's permutation is
    // implementation-defined, so the fold assignment would not replay
    // across standard libraries — same discipline as
    // RsSpatialCrossValidation::randomFolds, which shares this
    // "reproducible from seed" contract.
    for ( int i = static_cast<int>( bucket.size() ) - 1; i > 0; --i )
    {
      const int j = static_cast<int>( rng() % static_cast<unsigned int>( i + 1 ) );
      std::swap( bucket[i], bucket[j] );
    }
  }

  // Round-robin assign indices to folds (stratified). A class with fewer
  // than k samples cannot supply a test sample without guaranteeing a wrong
  // answer — the fold's train half has never seen that class — so it stays
  // out of the test halves and joins every fold's train half, as
  // rs_cross_validation.h promises (F-S-analysis-03-01).
  QVector<QVector<int>> foldTest( k );
  QVector<int> trainOnlyIdx;
  for ( const int cls : classIdsSorted )
  {
    const QVector<int> &bucket = byClass.value( cls );
    if ( bucket.size() < k )
    {
      trainOnlyIdx += bucket;
      continue;
    }
    for ( int i = 0; i < bucket.size(); ++i )
      foldTest[i % k].append( bucket[i] );
  }
  bool anyTestSample = false;
  for ( const QVector<int> &fold : foldTest )
  {
    if ( !fold.isEmpty() )
    {
      anyTestSample = true;
      break;
    }
  }
  if ( !anyTestSample )
  {
    r.errorMessage = QStringLiteral( "No class has at least %1 samples; cannot form a test fold" ).arg( k );
    return r;
  }

  QVector<double> accs;
  accs.reserve( k );

  for ( int fi = 0; fi < k; ++fi )
  {
    if ( isCanceled && isCanceled() )
    {
      SICNU_LOG_INFO( SicnuLogTags::Classification,
                      QString( "Cross-validation cancelled before fold %1" ).arg( fi + 1 ) );
      r.errorMessage = QStringLiteral( "Cancelled" );
      return r;
    }

    QVector<int> trainIdx, testIdx;
    testIdx = foldTest[fi];
    for ( int fj = 0; fj < k; ++fj )
    {
      if ( fj == fi )
        continue;
      trainIdx += foldTest[fj];
    }
    trainIdx += trainOnlyIdx;

    if ( trainIdx.isEmpty() || testIdx.isEmpty() )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "CV fold %1 has an empty train or test side; aborting" ).arg( fi + 1 ) );
      r.errorMessage = QStringLiteral( "Fold %1 is degenerate (empty train or test side)" ).arg( fi + 1 );
      return r;
    }

    cv::Mat trainX( trainIdx.size(), X.cols, X.type() );
    cv::Mat trainY( trainIdx.size(), 1, CV_32S );
    for ( int i = 0; i < trainIdx.size(); ++i )
    {
      X.row( trainIdx[i] ).copyTo( trainX.row( i ) );
      trainY.at<int>( i, 0 ) = y.at<int>( trainIdx[i], 0 );
    }
    cv::Mat testX( testIdx.size(), X.cols, X.type() );
    cv::Mat testY( testIdx.size(), 1, CV_32S );
    for ( int i = 0; i < testIdx.size(); ++i )
    {
      X.row( testIdx[i] ).copyTo( testX.row( i ) );
      testY.at<int>( i, 0 ) = y.at<int>( testIdx[i], 0 );
    }

    // Mirror Apply: fit scaler on fold train only, transform train + test.
    if ( scaleFeatures )
    {
      RsFeatureScaler scaler;
      if ( !scaler.fit( trainX ) )
      {
        SICNU_LOG_WARN( SicnuLogTags::Classification,
                        QStringLiteral( "CV fold %1: feature scaler fit failed; aborting" ).arg( fi + 1 ) );
        r.errorMessage = QStringLiteral( "Fold %1: feature scaler fit failed" ).arg( fi + 1 );
        return r;
      }
      trainX = scaler.transform( trainX );
      testX = scaler.transform( testX );
      if ( trainX.empty() || testX.empty() )
      {
        SICNU_LOG_WARN( SicnuLogTags::Classification,
                        QStringLiteral( "CV fold %1: feature scaling produced an empty matrix; aborting" ).arg( fi + 1 ) );
        r.errorMessage = QStringLiteral( "Fold %1: feature scaling produced an empty matrix" ).arg( fi + 1 );
        return r;
      }
    }

    auto backend = factory();
    if ( !backend )
    {
      r.errorMessage = QStringLiteral( "Factory returned null" );
      return r;
    }
    if ( !backend->fit( trainX, trainY ) )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "CV fold %1: backend fit failed; aborting" ).arg( fi + 1 ) );
      r.errorMessage = QStringLiteral( "Fold %1: backend fit failed" ).arg( fi + 1 );
      return r;
    }

    // For clustering backends (e.g. KMeans), remap cluster IDs to true class IDs via Hungarian assignment
    QHash<int, int> clusterRemap;
    if ( backend->needsLabelRemap() )
    {
      try
      {
        cv::Mat trainPred = backend->predict( trainX );
        QSet<int> trueSet, clusterSet;
        for ( int i = 0; i < trainY.rows; ++i )
        {
          const int yVal = trainY.at<int>( i, 0 );
          if ( yVal > 0 )
            trueSet.insert( yVal );
        }
        for ( int i = 0; i < trainPred.rows; ++i )
        {
          const int cVal = trainPred.at<int>( i, 0 );
          if ( cVal > 0 )
            clusterSet.insert( cVal );
        }

        if ( !trueSet.isEmpty() && !clusterSet.isEmpty() )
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
              clusterRemap[cList[clusterIdx]] = tList[i];
          }
        }
      }
      catch ( ... )
      {
        // Hungarian remap failed: predictions stay in cluster-id space and
        // are scored as unclassified below rather than compared raw against
        // class ids (R26-S6).
        SICNU_LOG_WARN( SicnuLogTags::Classification,
                        QStringLiteral( "CV fold %1: cluster remap unavailable; "
                                        "predictions counted as unclassified" )
                          .arg( fi + 1 ) );
      }
    }

    cv::Mat pred;
    try
    {
      pred = backend->predict( testX );
    }
    catch ( ... )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "CV fold %1: predict threw; aborting" ).arg( fi + 1 ) );
      r.errorMessage = QStringLiteral( "Fold %1: predict threw" ).arg( fi + 1 );
      return r;
    }
    if ( pred.empty() || pred.rows != testY.rows )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QStringLiteral( "CV fold %1: predict produced %2 rows for %3 test samples; aborting" )
                        .arg( fi + 1 ).arg( pred.rows ).arg( testY.rows ) );
      r.errorMessage = QStringLiteral( "Fold %1: prediction failed" ).arg( fi + 1 );
      return r;
    }

    int correct = 0;
    for ( int i = 0; i < pred.rows; ++i )
    {
      int pVal = pred.at<int>( i, 0 );
      if ( backend->needsLabelRemap() )
      {
        // Cluster ids live in a different id space than class ids. Without
        // a remap table (Hungarian probe failed) they must never be scored
        // against the true labels — a raw cluster id that happens to equal
        // a class id produced a fake perfect fold (R26-S6). Unclassified 0
        // matches the rs_object_classify discipline instead.
        if ( clusterRemap.isEmpty() )
          pVal = 0;
        else
          pVal = clusterRemap.value( pVal, 0 );
        // EN-30-F08: 0 here means UNCLASSIFIED, never a prediction — the
        // Hungarian targets exclude class 0 by construction, so counting
        // "unclassified == class 0" as a correct vote inflated folds on
        // datasets that legitimately contain a class 0.
        if ( pVal == 0 )
          continue;
      }
      if ( pVal == testY.at<int>( i, 0 ) )
        ++correct;
    }
    accs.append( double( correct ) / pred.rows );
  }

  if ( accs.isEmpty() )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Classification, QString( "Cross-validation: all %1 folds failed" ).arg( k ) );
    r.errorMessage = QStringLiteral( "All folds failed" );
    return r;
  }
  r.foldAccuracies = accs;

  double sum = 0;
  for ( double a : accs )
    sum += a;
  r.meanAccuracy = sum / accs.size();

  double sq = 0;
  for ( double a : accs )
    sq += ( a - r.meanAccuracy ) * ( a - r.meanAccuracy );
  r.stdAccuracy = std::sqrt( sq / accs.size() );

  SICNU_LOG_SUCCESS( SicnuLogTags::Classification, QString( "Cross-validation complete: mean=%1, std=%2, folds=%3" )
      .arg( r.meanAccuracy, 0, 'f', 4 ).arg( r.stdAccuracy, 0, 'f', 4 ).arg( accs.size() ) );
  return r;
}
