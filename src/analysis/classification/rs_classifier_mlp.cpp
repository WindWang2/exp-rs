// rs_classifier_mlp.cpp — OBIA Artificial Neural Network (ANN_MLP) classifier backend.
#include "rs_classifier_mlp.h"
#include "sicnu_logging.h"
#include "rs_classifier_labels_sidecar.h"
#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <vector>

RsMlpBackend::RsMlpBackend( int hiddenLayerSize, int maxIter )
  : mHiddenLayerSize( std::max( 1, hiddenLayerSize ) )
{
  m_clf = cv::ml::ANN_MLP::create();
  m_clf->setActivationFunction( cv::ml::ANN_MLP::SIGMOID_SYM, 1.0, 1.0 );
  m_clf->setTermCriteria( cv::TermCriteria( cv::TermCriteria::MAX_ITER + cv::TermCriteria::EPS, maxIter, 0.01 ) );
  m_clf->setTrainMethod( cv::ml::ANN_MLP::RPROP, 0.1 );
}

bool RsMlpBackend::fit( const cv::Mat &X, const cv::Mat &y )
{
  if ( X.empty() || y.empty() || X.rows != y.rows || !m_clf )
    return false;

  // Validate y's type/shape before the label sweep below (same guard as
  // RsClassifierKMeans::fit): at<int> on a non-CV_32S or multi-column
  // matrix is a type-punning read — 1.0f's bit pattern reads as 1065353216
  // and the one-hot mapping silently trains against garbage class ids.
  if ( y.type() != CV_32S || y.cols != 1 )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Classification,
                     QStringLiteral( "MLP::fit — label matrix must be single-column CV_32S: got %1x%2 (type %3)" )
                       .arg( y.rows ).arg( y.cols ).arg( y.type() ) );
    return false;
  }

  // Capture the distinct training labels in ascending order so the network's
  // output columns map back onto true class ids deterministically (and
  // independent of whether labels happen to be 0-based or 1-based).
  std::vector<int> labels;
  labels.reserve( y.rows );
  for ( int i = 0; i < y.rows; ++i )
    labels.push_back( y.at<int>( i, 0 ) );
  std::sort( labels.begin(), labels.end() );
  labels.erase( std::unique( labels.begin(), labels.end() ), labels.end() );
  const int numClasses = std::max( 2, static_cast<int>( labels.size() ) );

  mClassLabels = cv::Mat( numClasses, 1, CV_32S );
  for ( int c = 0; c < static_cast<int>( labels.size() ); ++c )
    mClassLabels.at<int>( c, 0 ) = labels[c];
  // Pad with sentinel ids if the training set happened to have <2 distinct
  // labels (ANN_MLP requires ≥2 outputs); those columns are never the argmax.
  for ( int c = static_cast<int>( labels.size() ); c < numClasses; ++c )
    mClassLabels.at<int>( c, 0 ) = labels.empty() ? 0 : labels.front();

  cv::Mat layerSizes( 1, 3, CV_32S );
  layerSizes.at<int>( 0, 0 ) = X.cols;
  layerSizes.at<int>( 0, 1 ) = mHiddenLayerSize;
  layerSizes.at<int>( 0, 2 ) = numClasses;
  m_clf->setLayerSizes( layerSizes );

  // One-hot encode: column c is hot iff y[i] == mClassLabels[c].
  cv::Mat responses = cv::Mat::zeros( y.rows, numClasses, CV_32F );
  for ( int i = 0; i < y.rows; ++i )
  {
    const int cls = y.at<int>( i, 0 );
    auto it = std::lower_bound( labels.begin(), labels.end(), cls );
    if ( it != labels.end() && *it == cls )
      responses.at<float>( i, static_cast<int>( it - labels.begin() ) ) = 1.0f;
  }

  try
  {
    if ( !m_clf->train( X, cv::ml::ROW_SAMPLE, responses ) )
      return false;
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsMlpBackend::fit — OpenCV error:" << e.what();
    return false;
  }

  // Sanity probe: OpenCV's ANN_MLP is known to produce all-NaN output models
  // on some builds (notably OpenCV 5.0.0 with SIGMOID_SYM + RPROP/BACKPROP),
  // making every downstream prediction meaningless. Detect that here and fail
  // fit() loudly rather than silently shipping a broken model.
  cv::Mat probe;
  m_clf->predict( X.row( 0 ), probe );
  if ( probe.empty() )
    return false;
  bool anyFinite = false;
  for ( int c = 0; c < probe.cols; ++c )
  {
    if ( std::isfinite( probe.at<float>( 0, c ) ) )
    {
      anyFinite = true;
      break;
    }
  }
  if ( !anyFinite )
  {
    qWarning() << "RsMlpBackend::fit — trained model produces non-finite output "
                  "(known OpenCV ANN_MLP issue); refusing to report a fitted model";
    mClassLabels.release();
    m_clf = nullptr; // drop the NaN model so isFitted()/predict() report unfit
    return false;
  }
  return true;
}

cv::Mat RsMlpBackend::predict( const cv::Mat &X ) const
{
  // ANN_MLP::predict writes a [N × numClasses] float activation matrix; the
  // base CvBackend::predict would convertTo(CV_32S) that, yielding nonsense
  // class ids. Argmax each row and map back through mClassLabels instead.
  cv::Mat out;
  if ( X.empty() || !m_clf || !m_clf->isTrained() || mClassLabels.empty() )
    return out;
  try
  {
    cv::Mat raw;
    m_clf->predict( X, raw );
    if ( raw.empty() || raw.rows != X.rows )
      return out;
    out = cv::Mat( raw.rows, 1, CV_32S );
    for ( int i = 0; i < raw.rows; ++i )
    {
      int bestCol = 0;
      float bestVal = raw.at<float>( i, 0 );
      for ( int c = 1; c < raw.cols; ++c )
      {
        if ( raw.at<float>( i, c ) > bestVal )
        {
          bestVal = raw.at<float>( i, c );
          bestCol = c;
        }
      }
      out.at<int>( i, 0 ) = mClassLabels.at<int>( bestCol, 0 );
    }
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsMlpBackend::predict — error:" << e.what();
    out = cv::Mat();
  }
  return out;
}

cv::Mat RsMlpBackend::predictProbabilities( const cv::Mat &X ) const
{
  cv::Mat probs;
  if ( X.empty() || !m_clf || !m_clf->isTrained() )
    return probs;

  try
  {
    cv::Mat rawOutput;
    m_clf->predict( X, rawOutput );
    if ( rawOutput.empty() )
      return probs;

    const int numOut = rawOutput.cols;
    probs = cv::Mat::zeros( X.rows, numOut, CV_32F );
    for ( int i = 0; i < X.rows; ++i )
    {
      float maxVal = -1e9f;
      for ( int c = 0; c < numOut; ++c )
      {
        float val = rawOutput.at<float>( i, c );
        if ( std::isfinite( val ) )
          maxVal = std::max( maxVal, val );
      }
      if ( maxVal < -1e8f )
        maxVal = 0.0f;

      float sumExp = 0.0f;
      for ( int c = 0; c < numOut; ++c )
      {
        float val = rawOutput.at<float>( i, c );
        float eVal = 0.0f;
        if ( std::isfinite( val ) )
        {
          float diff = val - maxVal;
          eVal = std::exp( std::clamp( diff, -20.0f, 0.0f ) );
        }
        probs.at<float>( i, c ) = eVal;
        sumExp += eVal;
      }
      if ( sumExp > 1e-6f )
      {
        for ( int c = 0; c < numOut; ++c )
          probs.at<float>( i, c ) /= sumExp;
      }
      else
      {
        for ( int c = 0; c < numOut; ++c )
          probs.at<float>( i, c ) = 1.0f / numOut;
      }
    }
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsMlpBackend::predictProbabilities — error:" << e.what();
    probs = cv::Mat();
  }
  return probs;
}

bool RsMlpBackend::predictWithProbabilities( const cv::Mat &X, cv::Mat &outLabels,
                                             cv::Mat &outProbs ) const
{
  outLabels.release();
  outProbs.release();
  if ( X.empty() || !m_clf || !m_clf->isTrained() || mClassLabels.empty() )
    return false;
  try
  {
    cv::Mat raw;
    m_clf->predict( X, raw );
    if ( raw.empty() || raw.rows != X.rows )
      return false;
    const int n = raw.rows;
    const int k = raw.cols;
    outLabels.create( n, 1, CV_32S );
    outProbs.create( n, k, CV_32F );
    for ( int i = 0; i < n; ++i )
    {
      // argmax + softmax from same raw row
      float maxVal = raw.at<float>( i, 0 );
      for ( int c = 1; c < k; ++c )
        maxVal = std::max( maxVal, raw.at<float>( i, c ) );
      if ( !std::isfinite( maxVal ) )
        maxVal = 0.0f;
      float sumExp = 0.0f;
      for ( int c = 0; c < k; ++c )
      {
        float v = raw.at<float>( i, c );
        float diff = std::isfinite( v ) ? ( v - maxVal ) : -20.0f;
        diff = std::clamp( diff, -20.0f, 0.0f );
        float e = std::exp( diff );
        outProbs.at<float>( i, c ) = e;
        sumExp += e;
      }
      if ( sumExp > 1e-6f )
        for ( int c = 0; c < k; ++c )
          outProbs.at<float>( i, c ) /= sumExp;
      else
        for ( int c = 0; c < k; ++c )
          outProbs.at<float>( i, c ) = 1.0f / k;
      int bestCol = 0;
      float bestVal = raw.at<float>( i, 0 );
      for ( int c = 1; c < k; ++c )
        if ( raw.at<float>( i, c ) > bestVal )
        {
          bestVal = raw.at<float>( i, c );
          bestCol = c;
        }
      outLabels.at<int>( i, 0 ) = mClassLabels.at<int>( bestCol, 0 );
    }
    return true;
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsMlpBackend::predictWithProbabilities — error:" << e.what();
    outLabels.release();
    outProbs.release();
    return false;
  }
}

bool RsMlpBackend::save( const QString &path ) const
{
  if ( !RsClassifierCvBackend<cv::ml::ANN_MLP>::save( path ) )
    return false;
  // #1175: fail-closed labels sidecar (see RF).
  if ( mClassLabels.empty() )
    return true;
  QJsonArray arr;
  for ( int i = 0; i < mClassLabels.rows; ++i )
    arr.append( mClassLabels.at<int>( i, 0 ) );
  if ( !sicnu::classification::labels_sidecar::writePair(
         path, QJsonDocument( arr ) ) )
  {
    QFile::remove( path );
    return false;
  }
  return true;
}

bool RsMlpBackend::load( const QString &path )
{
  if ( !RsClassifierCvBackend<cv::ml::ANN_MLP>::load( path ) )
    return false;
  QJsonArray arr;
  using LS = sicnu::classification::labels_sidecar::LoadStatus;
  const LS status = sicnu::classification::labels_sidecar::loadArray( path, arr );
  if ( status == LS::Failed )
    return false;
  if ( status == LS::LegacyMissing )
  {
    // A legacy model carries no label mapping of its own. Whatever
    // mClassLabels a previous fit()/load() left on this instance belongs to
    // a DIFFERENT model — keeping it would map the new network's output
    // columns through the old label space (and out of bounds when the new
    // output layer is wider). Drop it: predict() then returns empty (the
    // no-labels guard) instead of wrong labels, matching a fresh instance.
    mClassLabels.release();
    return true;
  }
  // F-S-analysis-03-03: the sidecar is external data. A short (stale, or
  // hand-paired) array must not be trusted: predict() indexes mClassLabels
  // by the network's output column, so a shorter array is an out-of-bounds
  // read and a permuted one relabels every column. The output layer size is
  // the authority on how many ids the pair can hold (fit() writes exactly
  // one id per output column, including the <2-distinct-labels pad).
  const cv::Mat layerSizes = m_clf->getLayerSizes();
  const int outputColumns = layerSizes.empty() ? 0 : layerSizes.at<int>( 0, layerSizes.cols - 1 );
  if ( outputColumns > 0 && outputColumns != static_cast<int>( arr.size() ) )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Classification,
                     QStringLiteral( "MLP::load — labels sidecar holds %1 ids but the network has %2 output columns" )
                       .arg( arr.size() ).arg( outputColumns ) );
    mClassLabels.release();
    m_clf = nullptr; // fail closed: a half-paired model must not report fitted
    return false;
  }
  mClassLabels.create( static_cast<int>( arr.size() ), 1, CV_32S );
  for ( int i = 0; i < arr.size(); ++i )
    mClassLabels.at<int>( i, 0 ) = arr[i].toInt();
  return true;
}

// F12 — RsClassOrder accessor: ascending training class ids captured at
// fit() (one-hot column order). Empty when unfitted or for legacy loads
// without the labels sidecar. The <2-distinct-labels fit() pad repeats
// labels.front() to satisfy ANN_MLP's >= 2 outputs; the pad column is
// never a real class ("never the argmax"), so it must not leak into the
// order — RsClassOrder::isValid rejects duplicates and the sidecar
// round-trip would otherwise reject the model it just saved.
QVector<int> RsMlpBackend::classOrder() const
{
  QVector<int> order;
  order.reserve( static_cast<int>( mClassLabels.total() ) );
  for ( int i = 0; i < mClassLabels.rows; ++i )
  {
    const int id = mClassLabels.at<int>( i, 0 );
    if ( order.isEmpty() || order.last() != id )
      order.append( id );
  }
  return order;
}
