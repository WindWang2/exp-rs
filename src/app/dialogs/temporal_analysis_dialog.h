// src/app/dialogs/temporal_analysis_dialog.h
// Temporal Analysis dialog (goal §36/§37) — the UI entry for the temporal
// subsystem, built entirely on the standardized dialog system
// (RasterProcessingDialogBase + SicnuUi helpers + SicnuDialogHelp +
// TaskCenter execution with cancel). Never a custom dialog theme.
#pragma once

#include "raster_processing_dialog_base.h"

#include <QComboBox>

#include <json/json.h>

#include <QStringList>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QTableWidget;
class QStackedWidget;
class QLabel;
class QLineEdit;

#include "data/collection_types.h"
#include "operators/algorithms/temporal/temporal_collection.h"

#include <optional>

namespace sicnu::data { class DataManager; }

/**
 * Multi-date analysis workflow: inspect scenes (acquisition time / platform /
 * grid / QA status), preflight the collection, pick a temporal algorithm
 * (summary / composite / index series / trend / anomaly / point-ROI series),
 * configure parameters and run through the Task Center.
 */
class TemporalAnalysisDialog : public RasterProcessingDialogBase
{
    Q_OBJECT

public:
    explicit TemporalAnalysisDialog( QWidget *parent = nullptr );

    /// False for the CSV-producing series extraction (nothing to load as a
    /// raster layer on accept).
    bool wantsRasterLoad() const { return m_algorithmCombo->currentData().toString() !=
                                         QStringLiteral( "rs:temporal_extract_series" ); }

    /// Every raster output the operator actually produced (primary "output"
    /// plus, for grouped composites, each period file), in production order.
    /// Empty until a run completes; the shell loads these on accept (#719).
    QStringList producedOutputs() const { return m_producedOutputs; }

    void setDataManager( sicnu::data::DataManager *dataManager ) { m_dataManager = dataManager; }
    sicnu::data::DataManager *dataManager() const;

    /// Loads an existing workspace temporal collection into the dialog scenes table.
    bool loadCollection( const sicnu::data::CollectionId &id );

    /// Returns the active collection ID if the run executed against a workspace collection.
    std::optional<sicnu::data::CollectionId> activeCollectionId() const { return m_activeCollectionId; }

    /// Builds the structured TemporalCollection from the current UI state.
    sicnu::temporal::TemporalCollection buildCollectionFromUi() const;

protected:
    QString toolName() const override { return QStringLiteral( "temporal_analysis" ); }
    QString dialogTitle() const override { return tr( "Time Series Analysis" ); }
    bool validateInputs() override;
    void onRun() override;

private slots:
    void addScenes();
    void removeSelectedScenes();
    void runPreflight();
    void filterChanged( const QString &text );
    void algorithmChanged();

private:
    void setupUi();
    void refreshStatusColumn();
    void applyStatusTexts( const QStringList &texts );
    Json::Value buildScenesJson() const;
    QStringList scenePaths() const;
    void collectProducedOutputs( const Json::Value &result );

    QTableWidget *m_sceneTable = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QComboBox *m_algorithmCombo = nullptr;
    QComboBox *m_bandRoleCombo = nullptr;
    QStackedWidget *m_paramStack = nullptr;
    QLabel *m_preflightLabel = nullptr;
    // per-algorithm parameter widgets
    QComboBox *m_indexCombo = nullptr;
    QComboBox *m_compositeMethodCombo = nullptr;
    QComboBox *m_periodCombo = nullptr;
    QComboBox *m_anomalyMethodCombo = nullptr;
    QCheckBox *m_medianCheck = nullptr;
    QLineEdit *m_pointEdit = nullptr;
    QLineEdit *m_polygonEdit = nullptr;
    // Temporal Intelligence 11.0 additions
    QSpinBox *m_seasonalHarmonicsSpin = nullptr;
    QSpinBox *m_seasonalBreaksSpin = nullptr;
    QDoubleSpinBox *m_seasonalAlphaSpin = nullptr;
    QCheckBox *m_seasonalCiCheck = nullptr;
    QSpinBox *m_selectHarmonicsSpin = nullptr;
    QSpinBox *m_selectBreaksSpin = nullptr;
    QComboBox *m_selectPenaltyCombo = nullptr;
    QSpinBox *m_selectCvFoldsSpin = nullptr;
    QSpinBox *m_phenoCyclesSpin = nullptr;
    QDoubleSpinBox *m_phenoCrossingSpin = nullptr;
    QSpinBox *m_phenoMinValidSpin = nullptr;
    QDoubleSpinBox *m_phenoMaxGapSpin = nullptr;
    sicnu::data::DataManager *m_dataManager = nullptr;
    std::optional<sicnu::data::CollectionId> m_activeCollectionId;
    QStringList m_producedOutputs;
    // Bumped on every refresh so an older open cannot paint over a newer one.
    quint64 m_statusGeneration = 0;
    // In-flight status watcher, parented to this dialog. Not touched after
    // the dialog is destroyed (the watcher is a child; the apply slot also
    // checks QPointer).
    QObject *m_statusWatcher = nullptr;
};
