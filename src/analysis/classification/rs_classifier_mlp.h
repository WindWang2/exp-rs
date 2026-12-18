// rs_classifier_mlp.h — OBIA Artificial Neural Network (cv::ml::ANN_MLP)
// classifier backend.
//
// ANN_MLP emits a raw [N × numClasses] activation matrix, not class ids, so
// this backend overrides both fit() (to one-hot encode labels into a stable
// column order and capture that order) and predict() (to argmax the output
// back onto true class ids). predictProbabilities() softmaxes the activations.
// Non-finite activations are not candidates. A row with none is labeled -1,
// not mClassLabels[0]: class 0 is a real trained id, and the classification
// pipeline remaps any negative prediction to the unclassified sentinel.
#pragma once

#include "qgis_analysis_export.h"
#include "rs_classifier_cv_backend.h"

#include <opencv2/ml.hpp>

#include <cmath>

/// Hard label for one ANN output row (CV_32F, one row). Only finite scores
/// compete; ties keep the earlier column (strict >). Returns -1 when the
/// row has no finite score or the winning column is outside \a classLabels.
/// -1 is not a class (#2738).
inline int rsMlpHardLabelForRow( const cv::Mat &row, const cv::Mat &classLabels )
{
  if ( row.empty() || row.type() != CV_32F || row.rows < 1
       || classLabels.empty() || classLabels.type() != CV_32S )
    return -1;

  const float *vals = row.ptr<float>( 0 );
  int bestCol = -1;
  float bestVal = 0.0f;
  for ( int c = 0; c < row.cols; ++c )
  {
    const float val = vals[c];
    if ( std::isfinite( val ) && ( bestCol < 0 || val > bestVal ) )
    {
      bestVal = val;
      bestCol = c;
    }
  }
  if ( bestCol < 0 || bestCol >= classLabels.rows )
    return -1;
  return classLabels.at<int>( bestCol, 0 );
}

class QGIS_ANALYSIS_EXPORT RsMlpBackend : public RsClassifierCvBackend<cv::ml::ANN_MLP>
{
  public:
    explicit RsMlpBackend( int hiddenLayerSize = 16, int maxIter = 500 );

    bool fit( const cv::Mat &X, const cv::Mat &y ) override;
    cv::Mat predict( const cv::Mat &X ) const override;
    cv::Mat predictProbabilities( const cv::Mat &X ) const override;
    bool predictWithProbabilities( const cv::Mat &X, cv::Mat &outLabels,
                                   cv::Mat &outProbs ) const override;
    bool save( const QString &path ) const override;
    bool load( const QString &path ) override;
    bool supportsProbabilities() const override { return true; }
    /// F12: ascending training class ids — probability column order.
    QVector<int> classOrder() const override;
    QString name() const override { return QStringLiteral( "Neural Network (MLP)" ); }

  private:
    int mHiddenLayerSize = 16;
    /// Distinct training class ids in ascending order; column c of the ANN's
    /// output corresponds to mClassLabels[c]. Captured at fit() time.
    cv::Mat mClassLabels;
};
