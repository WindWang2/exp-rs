#pragma once

#include "qgsgeoref_shell_window.h"
#include "rs_georef_mode_toggle.h"

class RsTwinCanvasSyncController;
class QgsRasterLayer;

/**
 * Image Registration · Image 2 Image shell.
 * Horizontal SRC | REF canvases, SIFT match, no RPC method/DEM.
 */
class QgsGeoreferencerMainWindow : public QgsGeorefShellWindow
{
    Q_OBJECT

  public:
    explicit QgsGeoreferencerMainWindow( QgisInterface *iface, QWidget *parent = nullptr );
    ~QgsGeoreferencerMainWindow() override;

    /// Destination canvas for MapCoords pick (always REF on I2I).
    QgsMapCanvas *pickCanvas() const { return mDstCanvas; }
    /// Compatibility with older tests: mode argument is ignored (I2I is fixed).
    QgsMapCanvas *pickCanvasForMode( RsGeorefModeToggle::Mode ) const { return mDstCanvas; }

  public slots:
    void loadReferenceRaster();
    bool loadReferenceRaster( const QString &path );
    void loadReferenceFromProjectLayer();

  protected:
    QString shellId() const override { return QStringLiteral( "i2i" ); }
    QString windowHelpText() const override;
    void captureShellSpecific( RsGeoreferencingSession::WorkflowSnapshot &s ) const override;
    void applyShellSpecific( const RsGeoreferencingSession::WorkflowSnapshot &s ) override;
    bool hasDestReady() const override;
    void updateToolAvailability() override;

  private slots:
    void runSiftMatch();
    void runTemplateMatch();

  private:
    void setupMenus();
    void setupToolbars();
    void setupCentralWidget();

    QToolBar *mToolBar = nullptr;
    QAction *mSyncZoomAction = nullptr;
    QAction *mSiftAction = nullptr;
    QAction *mTemplateMatchAction = nullptr;
    QAction *mOpenRefFileAction = nullptr;
    QAction *mOpenRefLayerAction = nullptr;
    RsTwinCanvasSyncController *mSyncCtl = nullptr;
    QString mRefRasterPath;
    QgsRasterLayer *mRefRaster = nullptr; // non-owning; in mLayerStore
    QVector<long> mActiveMatchTaskIds;
};
