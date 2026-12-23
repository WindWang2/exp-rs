// rs_classifier_random_forest.cpp — OBIA Random Forest classifier backend.
#include "rs_classifier_random_forest.h"
#include "rs_classifier_labels_sidecar.h"
#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <vector>

RsRandomForestBackend::RsRandomForestBackend( int numTrees, int maxDepth, int minSampleCount )
{
  m_clf = cv::ml::RTrees::create();
  m_clf->setMaxDepth( maxDepth );
  m_clf->setMinSampleCount( minSampleCount );
  m_clf->setTermCriteria( cv::TermCriteria( cv::TermCriteria::MAX_ITER + cv::TermCriteria::EPS, numTrees, 0.01 ) );
}

bool RsRandomForestBackend::fit( const cv::Mat &X, const cv::Mat &y )
{
  // RTrees::getVotes returns vote counts as a function of column index, not
  // class id — so we must capture the distinct training labels here to map
  // probability columns back onto the true class space at predict time.
  cv::Mat uniqueLabels;
  try
  {
    cv::Mat yT;
    y.reshape( 1, y.total() ).convertTo( yT, CV_64F );
    std::vector<double> labels( yT.begin<double>(), yT.end<double>() );
    std::sort( labels.begin(), labels.end() );
    labels.erase( std::unique( labels.begin(), labels.end() ), labels.end() );
    uniqueLabels = cv::Mat( static_cast<int>( labels.size() ), 1, CV_32S );
    for ( size_t i = 0; i < labels.size(); ++i )
      uniqueLabels.at<int>( static_cast<int>( i ), 0 ) = static_cast<int>( labels[i] );
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsRandomForestBackend::fit — label capture failed:" << e.what();
    return false;
  }

  if ( !RsClassifierCvBackend<cv::ml::RTrees>::fit( X, y ) )
    return false;

  mClassLabels = uniqueLabels;
  return true;
}

QVector<int> RsRandomForestBackend::classOrder() const
{
  QVector<int> order;
  order.reserve( static_cast<int>( mClassLabels.total() ) );
  for ( int i = 0; i < mClassLabels.rows; ++i )
    order.append( mClassLabels.at<int>( i, 0 ) );
  return order;
}

QVector<double> RsRandomForestBackend::featureImportances() const
{
  QVector<double> importances;
  if ( !m_clf || !m_clf->isTrained() )
    return importances;
  try
  {
    // RTrees::getVarImportance() is non-const in the OpenCV API but is
    // logically const (reads trained-tree statistics); mirror the
    // const_cast pattern already used by the save() boilerplate above.
    cv::Mat imp = const_cast<cv::Ptr<cv::ml::RTrees> &>( m_clf )->getVarImportance();
    if ( imp.empty() )
      return importances;
    importances.reserve( imp.cols );
    for ( int i = 0; i < imp.cols; ++i )
    {
      const double v = std::max( 0.0, static_cast<double>( imp.at<float>( 0, i ) ) );
      importances.append( v );
    }
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsRandomForestBackend::featureImportances — error:" << e.what();
    importances.clear();
  }
  return importances;
}

cv::Mat RsRandomForestBackend::predictProbabilities( const cv::Mat &X ) const
{
  cv::Mat probs;
  if ( X.empty() || !m_clf || !m_clf->isTrained() )
    return probs;

  // Verify the trained label space matches getVotes' first row. RTrees reports
  // class ids in row 0 of the votes matrix; if they disagree with what we
  // captured at fit() we cannot safely map columns, so bail out rather than
  // emit a speculative guess.
  try
  {
    cv::Mat votes;
    m_clf->getVotes( X, votes, 0 );

    // votes layout: rows = (1 header) + nSamples, cols = nClasses.
    // Row 0: class ids. Rows 1..n: per-sample raw tree-vote counts.
    if ( votes.empty() || votes.rows < 2 || votes.cols < 1 )
      return probs;

    const int nClasses = votes.cols;
    if ( mClassLabels.total() != static_cast<size_t>( nClasses ) )
    {
      qWarning() << "RsRandomForestBackend::predictProbabilities — label space mismatch:"
                 << mClassLabels.total() << "trained vs" << nClasses << "votes columns";
      return probs;
    }
    // The promised row-0 identity check: count alone would pass a model
    // whose vote columns follow a different class order than the ids
    // captured at fit() (a foreign OpenCV build or a hand-paired sidecar),
    // silently mapping every column to the wrong class id.
    for ( int c = 0; c < nClasses; ++c )
    {
      if ( votes.at<int>( 0, c ) != mClassLabels.at<int>( c, 0 ) )
      {
        qWarning() << "RsRandomForestBackend::predictProbabilities — votes header"
                   << "class id" << votes.at<int>( 0, c ) << "at column" << c
                   << "does not match trained label" << mClassLabels.at<int>( c, 0 )
                   << "; refusing to map columns speculatively";
        probs.release();
        return probs;
      }
    }

    const int nSamples = votes.rows - 1;
    probs = cv::Mat::zeros( nSamples, nClasses, CV_32F );
    for ( int i = 0; i < nSamples; ++i )
    {
      double totalVotes = 0.0;
      for ( int c = 0; c < nClasses; ++c )
        totalVotes += votes.at<int>( i + 1, c );
      if ( totalVotes <= 0.0 )
        continue; // leave row at uniform 0 — caller treats empty probs defensively
      for ( int c = 0; c < nClasses; ++c )
        probs.at<float>( i, c ) = static_cast<float>( votes.at<int>( i + 1, c ) / totalVotes );
    }
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsRandomForestBackend::predictProbabilities — error:" << e.what();
    probs = cv::Mat();
  }
  return probs;
}

bool RsRandomForestBackend::predictWithProbabilities( const cv::Mat &X, cv::Mat &outLabels,
                                                      cv::Mat &outProbs ) const
{
  outLabels.release();
  outProbs.release();
  if ( X.empty() || !m_clf || !m_clf->isTrained() )
    return false;
  try
  {
    cv::Mat votes;
    m_clf->getVotes( X, votes, 0 );
    if ( votes.empty() || votes.rows < 2 || votes.cols < 1 )
      return false;
    const int nClasses = votes.cols;
    if ( mClassLabels.total() != static_cast<size_t>( nClasses ) )
      return false;
    // Same row-0 identity check as predictProbabilities: a count match is
    // not a column-order match. Mapping bestCol through a permuted header
    // would emit the wrong class id on the primary predict path.
    for ( int c = 0; c < nClasses; ++c )
    {
      if ( votes.at<int>( 0, c ) != mClassLabels.at<int>( c, 0 ) )
      {
        qWarning() << "RsRandomForestBackend::predictWithProbabilities — votes header"
                   << "class id" << votes.at<int>( 0, c ) << "at column" << c
                   << "does not match trained label" << mClassLabels.at<int>( c, 0 )
                   << "; refusing to map columns speculatively";
        return false;
      }
    }
    const int nSamples = votes.rows - 1;
    outLabels.create( nSamples, 1, CV_32S );
    outProbs.create( nSamples, nClasses, CV_32F );
    for ( int i = 0; i < nSamples; ++i )
    {
      double totalVotes = 0.0;
      int bestCol = 0;
      int bestVotes = votes.at<int>( i + 1, 0 );
      for ( int c = 0; c < nClasses; ++c )
      {
        const int v = votes.at<int>( i + 1, c );
        totalVotes += v;
        if ( v > bestVotes )
        {
          bestVotes = v;
          bestCol = c;
        }
      }
      outLabels.at<int>( i, 0 ) = mClassLabels.at<int>( bestCol, 0 );
      if ( totalVotes <= 0.0 )
      {
        for ( int c = 0; c < nClasses; ++c )
          outProbs.at<float>( i, c ) = 0.0f;
      }
      else
      {
        for ( int c = 0; c < nClasses; ++c )
          outProbs.at<float>( i, c ) = static_cast<float>( votes.at<int>( i + 1, c ) / totalVotes );
      }
    }
    return true;
  }
  catch ( const cv::Exception &e )
  {
    qWarning() << "RsRandomForestBackend::predictWithProbabilities — error:" << e.what();
    outLabels.release();
    outProbs.release();
    return false;
  }
}

bool RsRandomForestBackend::save( const QString &path ) const
{
  // #1175: {model, labels} is one fail-closed pair — never leave a model
  // without its stamped sidecar when labels were trained.
  if ( mClassLabels.empty() )
    return RsClassifierCvBackend<cv::ml::RTrees>::save( path );
  QJsonArray arr;
  for ( int i = 0; i < mClassLabels.rows; ++i )
    arr.append( mClassLabels.at<int>( i, 0 ) );
  // #2841: model and pair stage+publish as one rollback-protected group —
  // neither generation is destroyed before the new one is complete.
  return sicnu::classification::labels_sidecar::writeModelAndPair(
           path, QJsonDocument( arr ),
           [this]( const QString &stagedPath ) {
             return RsClassifierCvBackend<cv::ml::RTrees>::save( stagedPath );
           } );
}

bool RsRandomForestBackend::load( const QString &path )
{
  if ( !RsClassifierCvBackend<cv::ml::RTrees>::load( path ) )
    return false;
  QJsonArray arr;
  using LS = sicnu::classification::labels_sidecar::LoadStatus;
  const LS status = sicnu::classification::labels_sidecar::loadArray( path, arr );
  if ( status == LS::Failed )
    return false;
  if ( status == LS::LegacyMissing )
    return true;
  mClassLabels.create( static_cast<int>( arr.size() ), 1, CV_32S );
  for ( int i = 0; i < arr.size(); ++i )
    mClassLabels.at<int>( i, 0 ) = arr[i].toInt();
  return true;
}
