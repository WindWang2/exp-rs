// rs_classifier_setup_bar.h — Phase 10A Task 10.8.
//
// Bottom-toolbar widget exposing the supervised/unsupervised classifier
// choice + band picker + train ratio + Apply / Quick-preview / Cross-validate
// buttons. Mirrors the ClassifierBar component in design.html.
//
// v1: bands picked via a comma-separated QLineEdit (1-based GDAL indices).
//     RF / Mahalanobis / UNet algorithm buttons are present but disabled to
//     telegraph that they ship in a later phase.
#pragma once

#include <QString>
#include <QVector>
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QToolButton;

enum class RsClassifierKind
{
  NormalBayes = 0,
  SvmRbf,
  KMeans,
};

class RsClassifierSetupBar : public QWidget
{
    Q_OBJECT
  public:
    explicit RsClassifierSetupBar( QWidget *parent = nullptr );

    RsClassifierKind currentKind() const { return mKind; }
    void setCurrentKind( RsClassifierKind kind );
    QVector<int> selectedBands() const;
    /**
     * swarm-review APP-R-6: false when the band editor holds a token that is
     * not a positive integer. Callers must refuse the run instead of falling
     * back to the default bands (the old silent substitution).
     */
    bool bandSelectionValid() const;
    double trainRatio() const;
    void setTrainRatio( double ratio );
    QString outputPath() const;

    /// Edge / NoData options for classify + training sample filter.
    bool useSourceNodata() const;
    void setUseSourceNodata( bool on );
    QString ignoreValuesText() const;
    void setIgnoreValuesText( const QString &text );
    /// 0 = AnyBand, 1 = AllBands
    int ignoreMatchMode() const;
    void setIgnoreMatchMode( int mode );

    void setSourceBands( int count );
    int sourceBands() const { return mSourceBands; }

    void setOutputPath( const QString &path );

    /// swarm-review APP-R-6: mark the band editor invalid (tooltip + red border)
    /// and return false, or clear the marker and return true. Public because
    /// the band-selection contract requires CALLERS to gate runs through it
    /// (#2310 UI-11-F04).
    bool ensureBandsValid();

  signals:
    void applyRequested();
    void previewRequested();
    void crossValidateRequested();

  private:
    void buildLayout();
    /// Mark / clear the band editor's invalid state (APP-R-6).
    void setBandsInvalid( bool invalid, const QString &error );

    RsClassifierKind mKind = RsClassifierKind::NormalBayes;
    int mSourceBands = 0;

    QToolButton *mBtnNormalBayes = nullptr;
    QToolButton *mBtnSvm = nullptr;
    QToolButton *mBtnKMeans = nullptr;
    QToolButton *mBtnRfDisabled = nullptr;
    QToolButton *mBtnMahaDisabled = nullptr;
    QToolButton *mBtnUnetDisabled = nullptr;

    QLineEdit *mBandsEdit = nullptr;
    QDoubleSpinBox *mTrainRatioSpin = nullptr;
    QLineEdit *mOutputEdit = nullptr;
    QCheckBox *mUseSrcNodataCheck = nullptr;
    QLineEdit *mIgnoreValuesEdit = nullptr;
    QComboBox *mIgnoreModeCombo = nullptr;
    QPushButton *mBtnApply = nullptr;
    QPushButton *mBtnPreview = nullptr;
    QPushButton *mBtnCv = nullptr;
};
