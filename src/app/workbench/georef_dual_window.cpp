// georef_dual_window.cpp — D14 Package G implementation (ADR 0159).
#include "app/workbench/georef_dual_window.h"

#include "app/map_tools/swipe_map_tool.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QSplitter>
#include <QPushButton>
#include <QTableWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <qgsmapcanvas.h>
#include <qgsmaptool.h>
#include <qgspointxy.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>
#include <qgsrubberband.h>
#include <qgsvertexmarker.h>

#include <cmath>

#include <QHash>

namespace rs::app {

namespace {

void showRmse(QLabel* label, bool fitted, double rmse)
{
    if (!label)
        return;
    if (fitted)
        label->setText(GeorefDualWindow::tr("RMSE: %1 px").arg(rmse, 0, 'f', 4));
    else
        label->setText(GeorefDualWindow::tr("RMSE: — (no fit)"));
}

/// Drop the canvas layer so a rejected path cannot keep displaying the
/// previous image as if it were the one just requested.
void clearCanvasLayer(QgsMapCanvas* canvas, QPointer<QgsRasterLayer>& layer)
{
    if (canvas) {
        canvas->stopRenderingAndSettle();
        canvas->setLayers({});
    }
    if (layer)
        layer->deleteLater();
    layer = nullptr;
}

constexpr int kThrottleMilliseconds = 16; // 60 fps cap

/// Combo index -> transform model (labelled in buildUi).
rs::algorithms::TransformModel modelForIndex(int index)
{
    switch (index) {
    case 0: return rs::algorithms::TransformModel::Translation;
    case 1: return rs::algorithms::TransformModel::Similarity;
    case 2: return rs::algorithms::TransformModel::Affine;
    case 3: return rs::algorithms::TransformModel::Polynomial2;
    case 4: return rs::algorithms::TransformModel::Polynomial3;
    default: return rs::algorithms::TransformModel::Projective;
    }
}

struct CrosshairMarkers
{
    QgsVertexMarker *source = nullptr;
    QgsVertexMarker *reference = nullptr;
};

QHash<GeorefDualWindow *, CrosshairMarkers> &crosshairRegistry()
{
    static QHash<GeorefDualWindow *, CrosshairMarkers> registry;
    return registry;
}

} // namespace

GeorefDualWindow::GeorefDualWindow(QWidget* parent)
    : QMainWindow(parent)
{
    buildUi();

    mSyncThrottleTimer.setSingleShot(true);
    mSyncThrottleTimer.setInterval(kThrottleMilliseconds);
    connect(&mSyncThrottleTimer, &QTimer::timeout,
            this, &GeorefDualWindow::applyPendingExtentSync);

    if (mSourceCanvas) {
        connect(mSourceCanvas, &QgsMapCanvas::extentsChanged, this, [this] {
            scheduleExtentSync(true);
        });
    }
    if (mReferenceCanvas) {
        connect(mReferenceCanvas, &QgsMapCanvas::extentsChanged, this, [this] {
            scheduleExtentSync(false);
        });
        // Cursor crosshair mirroring.
        mReferenceCanvas->viewport()->installEventFilter(this);
    }
    if (mSourceCanvas)
        mSourceCanvas->viewport()->installEventFilter(this);
}

GeorefDualWindow::~GeorefDualWindow()
{
    const auto crosshair = crosshairRegistry().take( this );
    delete crosshair.source;
    delete crosshair.reference;
    // Destroy the swipe tool while the canvas scene is still alive: its
    // destructor deletes a canvas item owned by that scene, so it must not
    // outlive QgsMapCanvas teardown (deleteLater would run too late).
    if (mSwipeTool) {
        delete mSwipeTool;
        mSwipeTool = nullptr;
    }
}

void GeorefDualWindow::buildUi()
{
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* splitter = new QSplitter(Qt::Horizontal, central);
    mSourceCanvas = new QgsMapCanvas(splitter);
    mSourceCanvas->setCanvasColor(Qt::black);
    mReferenceCanvas = new QgsMapCanvas(splitter);
    mReferenceCanvas->setCanvasColor(Qt::black);
    splitter->addWidget(mSourceCanvas);
    splitter->addWidget(mReferenceCanvas);
    layout->addWidget(splitter, /*stretch=*/1);

    auto* controls = new QWidget(central);
    auto* controlsLayout = new QHBoxLayout(controls);
    mModelCombo = new QComboBox(controls);
    mModelCombo->addItems({tr("Translation"), tr("Similarity"), tr("Affine"),
                           tr("Polynomial 2"), tr("Polynomial 3"), tr("Projective")});
    mModelCombo->setCurrentIndex(2); // Affine
    connect(mModelCombo, &QComboBox::currentIndexChanged,
            this, &GeorefDualWindow::onTransformModelChanged);
    controlsLayout->addWidget(mModelCombo);

    // #2311 X-UI-06-F03: the viewport sync machinery (cursor crosshair,
    // extent sync, throttle, reentrancy guard) was fully implemented but
    // unreachable in production — nothing ever moved mSyncMode off None.
    auto* syncCombo = new QComboBox(controls);
    syncCombo->addItems({tr("Sync: Off"), tr("Sync: Crosshair"),
                         tr("Sync: Extent"), tr("Sync: Full")});
    connect(syncCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        switch (index) {
        case 1: setSyncMode(ViewportSyncMode::CursorCrosshairSync); break;
        case 2: setSyncMode(ViewportSyncMode::ExtentSync); break;
        case 3: setSyncMode(ViewportSyncMode::FullLock); break;
        default: setSyncMode(ViewportSyncMode::None); break;
        }
    });
    controlsLayout->addWidget(syncCombo);

    auto* loadSourceBtn = new QPushButton(tr("Load Source..."), controls);
    connect(loadSourceBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Load source image"), QString(),
            tr("Raster Files (*.tif *.tiff *.img *.dat *.vrt);;All Files (*)"));
        if (!path.isEmpty())
            loadSourceImage(path);
    });
    controlsLayout->addWidget(loadSourceBtn);
    auto* loadReferenceBtn = new QPushButton(tr("Load Reference..."), controls);
    connect(loadReferenceBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Load reference image"), QString(),
            tr("Raster Files (*.tif *.tiff *.img *.dat *.vrt);;All Files (*)"));
        if (!path.isEmpty())
            loadReferenceImage(path);
    });
    controlsLayout->addWidget(loadReferenceBtn);

    auto* addGcpBtn = new QPushButton(tr("Add GCP Pair..."), controls);
    connect(addGcpBtn, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Add GCP pair"));
        auto* form = new QFormLayout(&dialog);
        const auto makeSpin = [&dialog] {
            auto* spin = new QDoubleSpinBox(&dialog);
            spin->setRange(-1e12, 1e12);
            spin->setDecimals(6);
            return spin;
        };
        auto* sx = makeSpin(); auto* sy = makeSpin();
        auto* rx = makeSpin(); auto* ry = makeSpin();
        form->addRow(tr("Source X"), sx);
        form->addRow(tr("Source Y"), sy);
        form->addRow(tr("Reference X"), rx);
        form->addRow(tr("Reference Y"), ry);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted)
            onAddGcpPoint(QgsPointXY(sx->value(), sy->value()), QgsPointXY(rx->value(), ry->value()));
    });
    controlsLayout->addWidget(addGcpBtn);
    auto* deleteGcpBtn = new QPushButton(tr("Delete Selected GCP"), controls);
    connect(deleteGcpBtn, &QPushButton::clicked, this, [this] {
        if (mGcpTable && mGcpTable->currentRow() >= 0)
            onDeleteGcpPoint(mGcpTable->currentRow());
    });
    controlsLayout->addWidget(deleteGcpBtn);
    auto* warpBtn = new QPushButton(tr("Execute Warp"), controls);
    connect(warpBtn, &QPushButton::clicked, this, &GeorefDualWindow::onExecuteWarpClicked);
    controlsLayout->addWidget(warpBtn);
    auto* swipeBtn = new QPushButton(tr("Swipe"), controls);
    swipeBtn->setCheckable(true);
    connect(swipeBtn, &QPushButton::toggled, this, &GeorefDualWindow::onToggleSwipeComparison);
    controlsLayout->addWidget(swipeBtn);

    mRmseLabel = new QLabel(tr("RMSE: -"), controls);
    controlsLayout->addWidget(mRmseLabel);

    layout->addWidget(controls);

    mGcpTable = new QTableWidget(0, 6, central);
    mGcpTable->setHorizontalHeaderLabels({tr("ID"), tr("Src X"), tr("Src Y"),
                                          tr("Ref X"), tr("Ref Y"), tr("Residual")});
    mGcpTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(mGcpTable);

    setCentralWidget(central);
}

void GeorefDualWindow::loadSourceImage(const QString& filePath)
{
    if (filePath.isEmpty())
        return;
    auto* layer = new QgsRasterLayer(filePath, QStringLiteral("source"));
    if (!layer->isValid()) {
        const QString detail = layer->error().message(QgsErrorMessage::Text);
        delete layer;
        clearCanvasLayer(mSourceCanvas.data(), mSourceLayer);
        if (mRmseLabel) {
            mRmseLabel->setText(detail.isEmpty()
                                    ? tr("Source image failed to load: %1").arg(filePath)
                                    : tr("Source image failed to load: %1 — %2").arg(filePath, detail));
        }
        return;
    }
    layer->setParent(this); // window object tree owns the layer
    if (mSourceCanvas) {
        // Settle rendering before the displayed layer is swapped out: the
        // parallel job snapshots the layer list by raw pointer and its worker
        // threads keep reading it after a non-blocking stop (#1050).
        mSourceCanvas->stopRenderingAndSettle();
        mSourceCanvas->setLayers({layer});
        mSourceCanvas->zoomToFullExtent();
    }
    if (mSourceLayer)
        mSourceLayer->deleteLater(); // canvas does not take ownership
    mSourceLayer = layer;
    showRmse(mRmseLabel, mFitted.success, mDisplayedRmse);
}

void GeorefDualWindow::loadReferenceImage(const QString& filePath)
{
    if (filePath.isEmpty())
        return;
    auto* layer = new QgsRasterLayer(filePath, QStringLiteral("reference"));
    if (!layer->isValid()) {
        const QString detail = layer->error().message(QgsErrorMessage::Text);
        delete layer;
        clearCanvasLayer(mReferenceCanvas.data(), mReferenceLayer);
        if (mRmseLabel) {
            mRmseLabel->setText(
                detail.isEmpty()
                    ? tr("Reference image failed to load: %1").arg(filePath)
                    : tr("Reference image failed to load: %1 — %2").arg(filePath, detail));
        }
        return;
    }
    layer->setParent(this); // window object tree owns the layer
    if (mReferenceCanvas) {
        // #1050: same blocking settle as the source canvas — deleteLater on a
        // layer a render worker still reads is a use-after-free.
        mReferenceCanvas->stopRenderingAndSettle();
        mReferenceCanvas->setLayers({layer});
        mReferenceCanvas->zoomToFullExtent();
    }
    if (mReferenceLayer)
        mReferenceLayer->deleteLater(); // canvas does not take ownership
    mReferenceLayer = layer;
    showRmse(mRmseLabel, mFitted.success, mDisplayedRmse);
}

void GeorefDualWindow::setSyncMode(ViewportSyncMode mode)
{
    mSyncMode = mode;
}

ViewportSyncMode GeorefDualWindow::syncMode() const noexcept
{
    return mSyncMode;
}

void GeorefDualWindow::setResidualAmplification(double factor)
{
    mResidualAmplification = std::max(0.0, factor);
    updateResidualBand();
}

double GeorefDualWindow::residualAmplification() const noexcept
{
    return mResidualAmplification;
}

QgsMapCanvas* GeorefDualWindow::sourceCanvas() const noexcept
{
    return mSourceCanvas.data();
}

QgsMapCanvas* GeorefDualWindow::referenceCanvas() const noexcept
{
    return mReferenceCanvas.data();
}

int GeorefDualWindow::gcpTableRowCount() const
{
    return mGcpTable ? mGcpTable->rowCount() : 0;
}

double GeorefDualWindow::displayedGlobalRmse() const
{
    return mDisplayedRmse;
}

bool GeorefDualWindow::isApplyingSync() const noexcept
{
    return mApplyingSync;
}

bool GeorefDualWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseMove &&
        (mSyncMode == ViewportSyncMode::CursorCrosshairSync ||
         mSyncMode == ViewportSyncMode::FullLock)) {
        auto* viewport = qobject_cast<QWidget*>(watched);
        QgsMapCanvas* moved = nullptr;
        if (mSourceCanvas && viewport == mSourceCanvas->viewport())
            moved = mSourceCanvas;
        else if (mReferenceCanvas && viewport == mReferenceCanvas->viewport())
            moved = mReferenceCanvas;
        if (moved) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const QgsPointXY point = moved->getCoordinateTransform()->toMapCoordinates(
                mouse->position().toPoint());
            updateCrosshair(moved, point);
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void GeorefDualWindow::updateCrosshair(QgsMapCanvas* moved, const QgsPointXY& point)
{
    if (!moved)
        return;
    QgsMapCanvas* target = nullptr;
    if (moved == mSourceCanvas) {
        target = mReferenceCanvas;
        emit crosshairPositionChanged(point, QgsPointXY());
    } else if (moved == mReferenceCanvas) {
        target = mSourceCanvas;
        emit crosshairPositionChanged(QgsPointXY(), point);
    }
    if (!target)
        return;
    CrosshairMarkers &markers = crosshairRegistry()[this];
    QgsVertexMarker *&marker = target == mReferenceCanvas ? markers.reference : markers.source;
    if (!marker) {
        marker = new QgsVertexMarker(target);
        marker->setIconType(QgsVertexMarker::ICON_CROSS);
        marker->setIconSize(14);
        marker->setColor(QColor(0, 220, 120));
        marker->setPenWidth(2);
    }
    marker->setCenter(point);
    marker->show();
    target->refresh();
}

void GeorefDualWindow::scheduleExtentSync(bool fromSource)
{
    if (mApplyingSync)
        return; // strict reentrancy guard: drop the echo event
    if (mSyncMode != ViewportSyncMode::ExtentSync && mSyncMode != ViewportSyncMode::FullLock)
        return;
    mApplyingSync = true;
    mPendingFromSource = fromSource;
    mSyncThrottleTimer.start();
}

void GeorefDualWindow::applyPendingExtentSync()
{
    // The guard stays up while setExtent fires the mirrored extentsChanged,
    // so the echo handler drops the event instead of recursing.
    QgsMapCanvas* source = mPendingFromSource ? mSourceCanvas.data() : mReferenceCanvas.data();
    QgsMapCanvas* target = mPendingFromSource ? mReferenceCanvas.data() : mSourceCanvas.data();
    if (source && target) {
        const QgsRectangle extent = source->extent();
        target->setExtent(extent, true); // preserve scale
        target->refresh();
    }
    mApplyingSync = false;
}

void GeorefDualWindow::onAddGcpPoint(const QgsPointXY& srcPt, const QgsPointXY& refPt)
{
    rs::core::GcpPoint point;
    // Monotonic serial: size()+1 would collide after any deletion and
    // silently wedge the add-point flow.
    point.id = QStringLiteral("GCP_%1").arg(mNextGcpSerial++);
    while (mGcpManager.findPoint(point.id).has_value())
        point.id = QStringLiteral("GCP_%1").arg(mNextGcpSerial++);
    point.sourceX = srcPt.x();
    point.sourceY = srcPt.y();
    point.targetX = refPt.x();
    point.targetY = refPt.y();
    if (!mGcpManager.addPoint(point))
        return;
    refitTransform();
    refreshGcpTable();
    updateResidualBand();
}

void GeorefDualWindow::onDeleteGcpPoint(int rowIndex)
{
    if (!mGcpTable || rowIndex < 0 || rowIndex >= mGcpTable->rowCount())
        return;
    const QString id = mGcpTable->item(rowIndex, 0)->text();
    if (!mGcpManager.removePoint(id))
        return;
    refitTransform();
    refreshGcpTable();
    updateResidualBand();
}

void GeorefDualWindow::onTransformModelChanged(int modelIndex)
{
    mModel = modelForIndex(modelIndex);
    refitTransform();
    refreshGcpTable();
    updateResidualBand();
}

void GeorefDualWindow::refitTransform()
{
    const auto src = mGcpManager.activePoints();
    std::vector<std::pair<double, double>> sourcePts;
    std::vector<std::pair<double, double>> targetPts;
    sourcePts.reserve(src.size());
    targetPts.reserve(src.size());
    for (const auto& point : src) {
        sourcePts.emplace_back(point.sourceX, point.sourceY);
        targetPts.emplace_back(point.targetX, point.targetY);
    }

    mDisplayedRmse = 0.0;
    mFitted = rs::algorithms::TransformResult{};
    if (sourcePts.size() >= static_cast<size_t>(
                                rs::algorithms::GeometricTransform::minPointsRequired(mModel))) {
        try {
            mFitted = rs::algorithms::GeometricTransform::solve(mModel, sourcePts, targetPts);
        } catch (const std::invalid_argument&) {
            mFitted = rs::algorithms::TransformResult{};
        }
        if (mFitted.success) {
            std::vector<std::pair<double, double>> transformed;
            transformed.reserve(sourcePts.size());
            for (const auto& [u, v] : sourcePts)
                transformed.push_back(
                    rs::algorithms::GeometricTransform::applyForward(mFitted, u, v));
            mGcpManager.updateResiduals(transformed);
            mDisplayedRmse = mGcpManager.computeGlobalRmse();
        }
    }
    if (!mFitted.success) {
        // A failed/underspecified fit has no residual field. Clear the prior
        // solve's values so neither the table nor the rubber band presents
        // stale evidence as current.
        for (rs::core::GcpPoint point : mGcpManager.allPoints()) {
            point.residualX = 0.0;
            point.residualY = 0.0;
            point.residualTotal = 0.0;
            mGcpManager.updatePoint(point);
        }
    }
    // Zero is a legitimate exact fit; only the absence of a successful
    // solve is "no fit".
    showRmse(mRmseLabel, mFitted.success, mDisplayedRmse);
}

void GeorefDualWindow::refreshGcpTable()
{
    if (!mGcpTable)
        return;
    const auto points = mGcpManager.allPoints();
    const double rmse = mGcpManager.computeGlobalRmse();

    mGcpTable->setRowCount(static_cast<int>(points.size()));
    for (int row = 0; row < static_cast<int>(points.size()); ++row) {
        const auto& point = points[static_cast<size_t>(row)];
        const auto cell = [this, row](int column, const QString& text) {
            auto* item = new QTableWidgetItem(text);
            mGcpTable->setItem(row, column, item);
            return item;
        };
        cell(0, point.id);
        cell(1, QString::number(point.sourceX, 'f', 3));
        cell(2, QString::number(point.sourceY, 'f', 3));
        cell(3, QString::number(point.targetX, 'f', 3));
        cell(4, QString::number(point.targetY, 'f', 3));
        auto* residualItem = cell(5, mFitted.success ? QString::number(point.residualTotal, 'f', 4)
                                                      : QStringLiteral("—"));
        // Gross-blunder highlight: residual beyond three sigma of the fit.
        // Base brush comes from the palette (theme-correct under dark QSS;
        // hardcoded white used to glare there).
        if (mFitted.success && point.enabled && rmse > 0.0 && point.residualTotal > 3.0 * rmse)
            residualItem->setBackground(Qt::red);
        else
            residualItem->setBackground(mGcpTable->palette().base());
    }
}

void GeorefDualWindow::updateResidualBand()
{
    if (!mReferenceCanvas)
        return;
    if (!mResidualBand) {
        mResidualBand = new QgsRubberBand(mReferenceCanvas, Qgis::GeometryType::Line);
        mResidualBand->setColor(Qt::red);
        mResidualBand->setWidth(2);
    }
    mResidualBand->reset(Qgis::GeometryType::Line);
    if (mResidualAmplification <= 0.0) {
        mReferenceCanvas->refresh();
        return;
    }
    if (!mFitted.success) {
        mReferenceCanvas->refresh();
        return;
    }
    for (const auto& point : mGcpManager.activePoints()) {
        const QgsPointXY base(point.targetX, point.targetY);
        const QgsPointXY tip(point.targetX + mResidualAmplification * point.residualX,
                             point.targetY + mResidualAmplification * point.residualY);
        mResidualBand->addPoint(base, false);
        mResidualBand->addPoint(tip, true);
    }
    mReferenceCanvas->refresh();
}

void GeorefDualWindow::onExecuteWarpClicked()
{
    // Refit and report the achieved RMSE. GeoTIFF export is deliberately NOT
    // performed here: warp execution and product writing are owned by the
    // georeferencing session / task pipeline (ADR 0020 executor seam), so the
    // emitted path stays empty until that hand-off exists.
    refitTransform();
    emit rectificationFinished(QString(), mDisplayedRmse);
}

void GeorefDualWindow::onToggleSwipeComparison(bool enabled)
{
    if (!mSourceCanvas || !mReferenceCanvas)
        return;
    // UI3-03-F03: the layer bindings are re-applied on EVERY enable, not
    // only at tool creation — a Load Source/Reference reload clears the
    // QPointer to the old layer, and a swipe tool created before the
    // reload used to keep the stale (or null) layers for the rest of the
    // session.
    if (enabled) {
        if (!mSwipeTool)
            mSwipeTool = new SwipeMapTool(mReferenceCanvas);
        if (mSourceLayer)
            static_cast<SwipeMapTool*>(mSwipeTool.data())->setBaseLayer(mSourceLayer);
        if (mReferenceLayer)
            static_cast<SwipeMapTool*>(mSwipeTool.data())->setCompareLayer(mReferenceLayer);
        mReferenceCanvas->setMapTool(mSwipeTool);
    } else if (mSwipeTool) {
        mReferenceCanvas->unsetMapTool(mSwipeTool);
    }
}

} // namespace rs::app
