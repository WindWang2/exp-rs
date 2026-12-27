#include "active_view_host.h"

#include <utility>

#include <qgsmapcanvas.h>
#include <qgsmessagebar.h>
#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgslayertreelayer.h>
#include <qgslayertreemodel.h>
#include <qgslayertreeview.h>
#include <layertree/qgslayertreeviewdefaultactions.h>
#include <qgsmapoverviewcanvas.h>
#include <qgsproject.h>
#include <qgscoordinatetransform.h>
#include <qgsmaplayer.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <raster/qgsrasterlayerproperties.h>
#include <vector/qgsvectorlayerproperties.h>

#include <QMainWindow>
#include <QPointer>
#include <QMessageBox>
#include <QStatusBar>
#include <QDebug>
#include <QStringList>

#include "data/data_manager.h"
#include "data/source_descriptor.h"

namespace {
void setCanvasExtentTransformed( QgsMapCanvas *canvas, const QgsRectangle &extentIn,
                                 const QgsCoordinateReferenceSystem &srcCrs )
{
    if ( !canvas )
        return;
    QgsRectangle extent = extentIn;
    const QgsCoordinateReferenceSystem canvasCrs = canvas->mapSettings().destinationCrs();
    if ( srcCrs.isValid() && canvasCrs.isValid() && srcCrs != canvasCrs )
    {
        try
        {
            const QgsCoordinateTransform ct( srcCrs, canvasCrs, QgsProject::instance() );
            extent = ct.transformBoundingBox( extent );
        }
        catch ( const QgsCsException & )
        {
            // #1030: fail closed (#1005 sibling). A layer-CRS extent set on a
            // canvas with another CRS is the silent wrong-spatial-product
            // class; leave the canvas extent alone instead.
            qWarning().noquote() << "canvas extent: CRS transform from"
                                 << srcCrs.authid() << "to" << canvasCrs.authid()
                                 << "failed; canvas extent left unchanged";
            return;
        }
    }
    canvas->setExtent( extent );
}

void setCanvasExtentReprojected( QgsMapCanvas *canvas, QgsMapLayer *layer )
{
    if ( !canvas || !layer )
        return;
    setCanvasExtentTransformed( canvas, layer->extent(), layer->crs() );
}
} // namespace

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

ActiveViewHost::ActiveViewHost( QgsMapCanvas *canvas,
                                QgsLayerTreeView *treeView,
                                QgsMapOverviewCanvas *overviewCanvas,
                                sicnu::data::DataManager *dataManager,
                                sicnu::display::QgisDisplayManager *displayManager,
                                sicnu::display::DisplayViewId mainViewId,
                                QWidget *parentWidget )
    : QObject( parentWidget )
    , m_mapCanvas( canvas )
    , m_layerTreeView( treeView )
    , m_overviewCanvas( overviewCanvas )
    , m_dataManager( dataManager )
    , m_displayManager( displayManager )
    , m_mainViewId( mainViewId )
    , m_parentWidget( parentWidget )
    , m_confirmationFn( [parentWidget]( const QString &detailText ) {
        // Default: modal Yes/No confirmation, default No (safety-first).
        // Tests inject a non-interactive answer via setConfirmationFn.
        return QMessageBox::question( parentWidget, QObject::tr( "Remove Layer" ), detailText,
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No )
               == QMessageBox::Yes;
    } )
{
    // The display manager owns the active view id; align it with the main view
    // so both sides start from the same state.
    if ( m_displayManager )
        m_displayManager->setActiveViewId( mainViewId );

    if ( m_mapCanvas && m_overviewCanvas )
    {
        connect( m_mapCanvas, &QgsMapCanvas::layersChanged, this, [this] {
            if ( m_mapCanvas && m_overviewCanvas )
                m_overviewCanvas->setLayers( m_mapCanvas->layers() );
        } );
    }

    // #778 companion: a removed layer leaves QgsMapCanvas::currentLayer()
    // dangling — the canvas is never notified. F-09
    // (ui-backend-state-parity-r4): this write-back is owned by the single
    // selection authority (SelectionContext::handleLayerWillBeRemoved,
    // selection_context.cpp), which is always attached in this window and
    // covers the same removal event. The duplicate second writer here was
    // removed so the canvas cleanup has exactly one author; standalone
    // canvas owners outside a shell window must provide their own guard.
}

ActiveViewHost::~ActiveViewHost() = default;

void ActiveViewHost::pushMessageBarAlert( const QString &title, const QString &text, Qgis::MessageLevel level )
{
    if ( m_messageBar )
    {
        m_messageBar->pushMessage( title, text, level );
    }
}



bool ActiveViewHost::setActiveViewId( sicnu::display::DisplayViewId viewId )
{
    if ( viewId.isNull() || !m_displayManager )
        return false;
    if ( !m_displayManager->view( viewId ).has_value() )
        return false;
    m_displayManager->setActiveViewId( viewId );
    return true;
}

void ActiveViewHost::setExtent( const QgsRectangle &extent )
{
  QgsMapCanvas *canvas = m_displayManager ? m_displayManager->mapCanvas( activeViewId() ) : nullptr;
  if ( !canvas ) canvas = m_mapCanvas;
  if ( canvas )
  {
    canvas->setExtent( extent );
    canvas->refresh();
  }
}

void ActiveViewHost::setCenter( const QgsPointXY &center )
{
  QgsMapCanvas *canvas = m_displayManager ? m_displayManager->mapCanvas( activeViewId() ) : nullptr;
  if ( !canvas ) canvas = m_mapCanvas;
  if ( canvas )
  {
    canvas->setCenter( center );
    canvas->refresh();
  }
}

void ActiveViewHost::setScale( double scale )
{
  QgsMapCanvas *canvas = m_displayManager ? m_displayManager->mapCanvas( activeViewId() ) : nullptr;
  if ( !canvas ) canvas = m_mapCanvas;
  if ( canvas )
  {
    canvas->zoomScale( scale );
  }
}

void ActiveViewHost::zoomToFullExtent()
{
  QgsMapCanvas *canvas = m_displayManager ? m_displayManager->mapCanvas( activeViewId() ) : nullptr;
  if ( !canvas ) canvas = m_mapCanvas;
  if ( canvas )
  {
    canvas->zoomToFullExtent();
  }
}

void ActiveViewHost::refreshCanvas()
{
  QgsMapCanvas *canvas = m_displayManager ? m_displayManager->mapCanvas( activeViewId() ) : nullptr;
  if ( !canvas ) canvas = m_mapCanvas;
  if ( canvas )
  {
    canvas->refresh();
  }
}

// ---------------------------------------------------------------------------
// Layer tree initialization
// ---------------------------------------------------------------------------

void ActiveViewHost::initLayerTree()
{
    QgsProject *project = QgsProject::instance();
    QgsLayerTree *root = project->layerTreeRoot();

    m_layerTreeModel = new QgsLayerTreeModel( root, this );

    m_layerTreeModel->setFlag( QgsLayerTreeModel::ShowLegend );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::ShowLegendAsTree );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::UseEmbeddedWidgets );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::UseTextFormatting );

    m_layerTreeModel->setFlag( QgsLayerTreeModel::AllowNodeReorder );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::AllowNodeRename );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::AllowNodeChangeVisibility );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::AllowLegendChangeState );
    m_layerTreeModel->setFlag( QgsLayerTreeModel::ActionHierarchical );

    m_layerTreeView->setLayerTreeModel( m_layerTreeModel );
    m_layerTreeView->setModel( m_layerTreeModel );
    m_layerTreeView->expandAll();
}

// ---------------------------------------------------------------------------
// Open path / display asset
// ---------------------------------------------------------------------------

sicnu::data::Result<sicnu::display::DisplayLayerId>
ActiveViewHost::openPath( const QString &filePath, const QString &displayName )
{
    sicnu::data::SourceDescriptor source;
    source.canonicalSource = filePath;
    const auto loaded = openSource( std::move( source ), displayName );
    if ( !loaded )
        reportDiagnostics( QObject::tr( "Open Path" ), loaded.diagnostics() );
    return loaded;
}

sicnu::data::Result<sicnu::display::DisplayLayerId>
ActiveViewHost::openRasterPath( const QString &filePath, const QString &displayName )
{
    sicnu::data::SourceDescriptor source;
    source.providerKey = QStringLiteral( "gdal" );
    source.canonicalSource = filePath;
    const auto loaded = openSource( std::move( source ), displayName );
    if ( !loaded )
        reportDiagnostics( QObject::tr( "Open Raster" ), loaded.diagnostics() );
    return loaded;
}

sicnu::data::Result<sicnu::display::DisplayLayerId>
ActiveViewHost::openVectorPath( const QString &filePath, const QString &displayName )
{
    sicnu::data::SourceDescriptor source;
    source.providerKey = QStringLiteral( "ogr" );
    source.canonicalSource = filePath;
    const auto loaded = openSource( std::move( source ), displayName );
    if ( !loaded )
        reportDiagnostics( QObject::tr( "Open Vector" ), loaded.diagnostics() );
    return loaded;
}

sicnu::data::Result<sicnu::display::DisplayLayerId>
ActiveViewHost::displayAsset( sicnu::data::AssetId assetId, bool zoomToLayer )
{
    using sicnu::data::Diagnostic;
    using sicnu::data::DiagnosticSeverity;
    using sicnu::data::Result;
    using sicnu::display::DisplayLayerId;

    if ( !m_mapCanvas || !m_dataManager || !m_displayManager
         || activeViewId().isNull() || assetId.isNull() )
    {
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.context_unavailable" ),
                        QObject::tr( "The active Display View context is unavailable" ),
                        DiagnosticSeverity::Error } );
    }

    if ( !m_dataManager->asset( assetId ).has_value() )
    {
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.asset_missing" ),
                        QObject::tr( "Data Asset is not in the project catalog" ),
                        DiagnosticSeverity::Error } );
    }

    QgsMapCanvas *targetCanvas = m_displayManager->mapCanvas( activeViewId() );
    if ( !targetCanvas )
        targetCanvas = m_mapCanvas;

    const bool hadVisibleLayers = !targetCanvas->layers().isEmpty();
    const QPointer<QgsMapCanvas> targetCanvasGuard( targetCanvas );
    const Result<DisplayLayerId> displayed =
        m_displayManager->addLayer( activeViewId(), assetId );
    if ( !displayed )
        return displayed;

    QgsMapLayer *layer = m_displayManager->mapLayer( displayed.value() );
    const std::optional<sicnu::data::AssetSnapshot> asset =
        m_dataManager->asset( assetId );
    if ( !layer || !asset )
    {
        ( void ) m_displayManager->removeLayer( displayed.value() );
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.display_adapter_missing" ),
                        QObject::tr( "The QGIS display adapter was not created" ),
                        DiagnosticSeverity::Error } );
    }

    placeInTreeGroup( layer, asset->kind() );
    refreshCanvasLayers();
    if ( zoomToLayer || !hadVisibleLayers )
        setCanvasExtentReprojected( targetCanvasGuard.data(), layer );

    if ( targetCanvasGuard )
        targetCanvasGuard->refresh();
    return Result<DisplayLayerId>::success( displayed.value() );
}

sicnu::data::Result<sicnu::display::DisplayLayerId>
ActiveViewHost::openSource( sicnu::data::SourceDescriptor source, const QString &displayName )
{
    using sicnu::data::Diagnostic;
    using sicnu::data::DiagnosticSeverity;
    using sicnu::data::Result;
    using sicnu::display::DisplayLayerId;

    if ( !m_mapCanvas || !m_dataManager || !m_displayManager
         || activeViewId().isNull() )
    {
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.context_unavailable" ),
                        QObject::tr( "The active Display View context is unavailable" ),
                        DiagnosticSeverity::Error } );
    }

    QgsMapCanvas *targetCanvas = m_displayManager->mapCanvas( activeViewId() );
    if ( !targetCanvas )
        targetCanvas = m_mapCanvas;

    const bool hadVisibleLayers = !targetCanvas->layers().isEmpty();
    const sicnu::data::RegisterResult registered =
        m_dataManager->registerSource(
            sicnu::data::RegisterRequest{ std::move( source ) } );
    if ( registered.assetId.isNull() )
    {
        if ( !registered.diagnostics.isEmpty() )
            return Result<DisplayLayerId>::failure( registered.diagnostics );
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.registration_failed" ),
                        QObject::tr( "The source could not be registered" ),
                        DiagnosticSeverity::Error } );
    }

    sicnu::display::AddLayerOptions options;
    options.displayName = displayName;
    const Result<DisplayLayerId> displayed =
        m_displayManager->addLayer( activeViewId(), registered.assetId, options );
    if ( !displayed )
        return displayed;

    QgsMapLayer *layer = m_displayManager->mapLayer( displayed.value() );
    const std::optional<sicnu::data::AssetSnapshot> asset =
        m_dataManager->asset( registered.assetId );
    if ( !layer || !asset )
    {
        ( void ) m_displayManager->removeLayer( displayed.value() );
        return Result<DisplayLayerId>::failure(
            Diagnostic{ QStringLiteral( "view.display_adapter_missing" ),
                        QObject::tr( "The QGIS display adapter was not created" ),
                        DiagnosticSeverity::Error } );
    }

    placeInTreeGroup( layer, asset->kind() );
    refreshCanvasLayers();
    if ( !hadVisibleLayers )
        setCanvasExtentReprojected( targetCanvas, layer );

    if ( auto *win = qobject_cast<QMainWindow *>( m_parentWidget ) )
    {
        if ( auto *raster = qobject_cast<QgsRasterLayer *>( layer ) )
        {
            win->statusBar()->showMessage(
                QObject::tr( "Loaded: %1 (%2x%3, %4 bands)" )
                    .arg( layer->name() )
                    .arg( raster->width() )
                    .arg( raster->height() )
                    .arg( raster->bandCount() ),
                3000 );
        }
        else if ( auto *vector = qobject_cast<QgsVectorLayer *>( layer ) )
        {
            win->statusBar()->showMessage(
                QObject::tr( "Loaded: %1 (%2 features)" )
                    .arg( layer->name() )
                    .arg( vector->featureCount() ),
                3000 );
        }
    }

    return Result<DisplayLayerId>::success( displayed.value(),
                                            registered.diagnostics );
}

void ActiveViewHost::placeInTreeGroup( QgsMapLayer *layer, sicnu::data::AssetKind kind )
{
    if ( !layer )
        return;
    // Tree grouping applies to the main QGIS project tree (main view). Secondary
    // views own independent trees via DisplayManager; host only groups main.
    if ( activeViewId() != m_mainViewId )
        return;

    const QString groupName =
        kind == sicnu::data::AssetKind::Raster
            ? QObject::tr( "Raster Layers" )
            : QObject::tr( "Vector Layers" );
    QgsLayerTree *root = QgsProject::instance()->layerTreeRoot();
    // Insert new node FIRST, then remove old — see QgsLayerTreeRegistryBridge note.
    QgsLayerTreeLayer *oldNode = root->findLayer( layer->id() );
    findOrCreateGroup( groupName )->addLayer( layer );
    if ( oldNode )
    {
        if ( QgsLayerTreeGroup *parent =
                 qobject_cast<QgsLayerTreeGroup *>( oldNode->parent() ) )
            parent->removeChildNode( oldNode );
    }
}

void ActiveViewHost::reportDiagnostics(
    const QString &title,
    const QVector<sicnu::data::Diagnostic> &diagnostics )
{
    QStringList details;
    details.reserve( diagnostics.size() );
    for ( const sicnu::data::Diagnostic &diagnostic : diagnostics )
    {
        details.append( QStringLiteral( "[%1] %2" )
                            .arg( diagnostic.code, diagnostic.message ) );
    }
    if ( details.isEmpty() )
        details.append( QObject::tr( "The operation failed without details" ) );

    if ( m_parentWidget )
        QMessageBox::warning( m_parentWidget, title, details.join( '\n' ) );
    else
        qWarning().noquote() << title << details.join( '\n' );
}

// ---------------------------------------------------------------------------
// Display-layer operations
// ---------------------------------------------------------------------------

void ActiveViewHost::showLayerProperties( QgsMapLayer *layer )
{
    if ( !layer )
        return;

    if ( layer->type() == Qgis::LayerType::Raster )
    {
        QgsRasterLayer *rasterLayer = qobject_cast<QgsRasterLayer *>( layer );
        if ( rasterLayer )
        {
            QgsRasterLayerProperties dialog( rasterLayer, m_mapCanvas, m_parentWidget );
            dialog.exec();
            m_mapCanvas->refresh();
        }
    }
    else if ( layer->type() == Qgis::LayerType::Vector )
    {
        QgsVectorLayer *vectorLayer = qobject_cast<QgsVectorLayer *>( layer );
        if ( vectorLayer )
        {
            QgsVectorLayerProperties dialog( m_mapCanvas, nullptr, vectorLayer, m_parentWidget );
            dialog.exec();
            m_mapCanvas->refresh();
        }
    }
}

void ActiveViewHost::removeLayers( const QList<QgsMapLayer *> &layers )
{
    QList<QgsMapLayer *> selected = layers;
    if ( selected.isEmpty() )
        return;

    // Safety-first: confirm before removing (legacy QGIS layers are removed from project).
    QStringList names;
    for ( QgsMapLayer *layer : selected )
    {
        if ( layer )
            names.append( layer->name() );
    }
    QString detail = selected.size() == 1
                         ? QObject::tr( "Remove the selected layer from the display?\n(The data asset stays in the project; only the display is removed;"
                                        "External QGIS layers will be removed from the project.)" )
                         : QObject::tr( "Remove the selected %1 layers from the display?\n(The data assets stay in the project; only the display is removed;"
                                        "External QGIS layers will be removed from the project.)" ).arg( selected.size() );
    if ( names.size() <= 5 )
        detail += QStringLiteral( "\n\n" ) + names.join( QStringLiteral( "\n" ) );
    else
        detail += QStringLiteral( "\n\n" ) + names.mid( 0, 5 ).join( QStringLiteral( "\n" ) )
                  + QObject::tr( "\n... and %1 more" ).arg( names.size() - 5 );
    // Safety-first: confirm before removing (legacy QGIS layers are
    // removed from project). R2 F-2: this generic confirm was accidentally
    // dropped by the A3 change — restored, chained before the edit-buffer
    // question below.
    if ( !m_confirmationFn( detail ) )
        return;

    // WP07 (R28-T04 A3): removing a layer with unsaved buffer edits used
    // to discard them behind the generic confirm — ask explicitly and
    // roll back the edit session before the layer goes away.
    QStringList modifiedLayers;
    for ( QgsMapLayer *layer : selected )
    {
        auto *vector = qobject_cast<QgsVectorLayer *>( layer );
        if ( vector && vector->isEditable() && vector->isModified() )
            modifiedLayers.append( vector->name() );
    }
    if ( !modifiedLayers.isEmpty()
         && !m_confirmationFn(
              QObject::tr( "The layer(s) %1 have unsaved edits that will be "
                           "DISCARDED when the layer is removed.\nRemove anyway?" )
                .arg( modifiedLayers.join( QStringLiteral( ", " ) ) ) ) )
        return;
    for ( QgsMapLayer *layer : selected )
    {
        auto *vector = qobject_cast<QgsVectorLayer *>( layer );
        if ( vector && vector->isEditable() )
            vector->rollBack();
    }

    if ( m_mapCanvas )
        m_mapCanvas->stopRendering();

    for ( QgsMapLayer *layer : selected )
    {
        // UI-01-F01: skip null elements instead of crashing on layer->id()
        // below — the callers filter today, the loop must not depend on it.
        if ( !layer )
            continue;
        const std::optional<sicnu::display::DisplayLayerId> displayLayerId =
            sicnu::display::DisplayLayerId::fromMapLayer( layer );
        if ( displayLayerId && m_displayManager )
        {
            const sicnu::data::Result<void> removed =
                m_displayManager->removeLayer( *displayLayerId );
            if ( !removed )
                reportDiagnostics( QObject::tr( "Remove Display Layer" ),
                                   removed.diagnostics() );
        }
        else
        {
            // Legacy/external QGIS layers: presentation-only removal.
            // #779 companion: project removal destroys the layer — settle an
            // in-flight canvas render first so its threads cannot touch the
            // doomed layer.
            if ( m_mapCanvas )
                m_mapCanvas->stopRenderingAndSettle();
            QgsProject::instance()->removeMapLayer( layer->id() );
        }
    }
    refreshCanvasLayers();

    if ( auto *win = qobject_cast<QMainWindow *>( m_parentWidget ) )
        win->statusBar()->showMessage( QObject::tr( "Removed from view (data kept)" ), 2000 );
}

void ActiveViewHost::removeSelectedDisplayLayers()
{
    QList<QgsMapLayer *> selected = selectedLayers();
    if ( selected.isEmpty() )
    {
        if ( auto *win = qobject_cast<QMainWindow *>( m_parentWidget ) )
            win->statusBar()->showMessage( QObject::tr( "No layer selected" ), 2000 );
        return;
    }
    removeLayers( selected );
}

void ActiveViewHost::zoomToLayer( QgsMapLayer *layer )
{
    QgsMapCanvas *canvas = activeMapCanvas();
    if ( !canvas )
        return;

    QgsMapLayer *target = layer ? layer : activeLayer();
    if ( !target )
        return;

    setCanvasExtentReprojected( canvas, target );
    canvas->refresh();
}

void ActiveViewHost::zoomToNativeResolution( QgsMapLayer *layer )
{
    QgsMapCanvas *canvas = activeMapCanvas();
    if ( !canvas )
        return;

    QgsMapLayer *target = layer ? layer : activeLayer();
    if ( !target )
        return;

    QgsRasterLayer *rl = qobject_cast<QgsRasterLayer *>( target );
    if ( !rl )
    {
        zoomToLayer( target );
        return;
    }

    // The 1:1 window is computed in layer-CRS units; it must be transformed
    // into the canvas destination CRS before it is applied, exactly like
    // zoomToLayer. Writing layer-CRS units straight into setExtent() silently
    // relocates and rescales the view whenever the two CRS differ (the same
    // wrong-spatial-product class #1030 guards elsewhere).
    double xRes = rl->rasterUnitsPerPixelX();
    double yRes = rl->rasterUnitsPerPixelY();
    QgsRectangle ext = rl->extent();
    double cx = ( ext.xMinimum() + ext.xMaximum() ) / 2.0;
    double cy = ( ext.yMinimum() + ext.yMaximum() ) / 2.0;
    double w = canvas->width() * xRes;
    double h = canvas->height() * yRes;
    setCanvasExtentTransformed( canvas,
                                QgsRectangle( cx - w / 2.0, cy - h / 2.0, cx + w / 2.0, cy + h / 2.0 ),
                                rl->crs() );
    canvas->refresh();
}

void ActiveViewHost::refreshCanvasLayers()
{
    if ( !m_mapCanvas || !m_displayManager )
        return;

    // This host drives the MAIN window's canvas. Layer visibility comes from
    // the tree of the view that OWNS the canvas being driven (#793): for the
    // main view the registered tree is the project root, so its behavior is
    // unchanged. When a secondary view is active, its OWN canvas bridge is
    // the authority — pouring the secondary tree's layer set into the main
    // canvas would replace the main view's content with cloned layer
    // instances (review L P2), so the main canvas is left untouched.
    const sicnu::display::DisplayViewId activeId = m_displayManager->activeViewId();
    if ( !activeId.isNull() && !( activeId == m_mainViewId ) )
        return;

    QgsLayerTree *mainTree = m_displayManager->viewLayerTree( m_mainViewId );
    if ( !mainTree )
        mainTree = QgsProject::instance()->layerTreeRoot();
    const QList<QgsMapLayer *> layers = mainTree->checkedLayers();
    m_mapCanvas->setLayers( layers );

    if ( m_overviewCanvas )
        m_overviewCanvas->setLayers( layers );
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------



QgsMapLayer *ActiveViewHost::activeLayer() const
{
    if ( m_mapCanvas && m_mapCanvas->currentLayer() )
        return m_mapCanvas->currentLayer();
    const QList<QgsMapLayer *> layers = selectedLayers();
    return layers.isEmpty() ? nullptr : layers.first();
}

QList<QgsMapLayer *> ActiveViewHost::selectedLayers() const
{
    QList<QgsMapLayer *> result;
    if ( !m_layerTreeView || !m_layerTreeView->selectionModel() )
        return result;
    QModelIndexList selected = m_layerTreeView->selectionModel()->selectedIndexes();
    for ( const QModelIndex &idx : selected )
    {
        QgsLayerTreeNode *node = m_layerTreeView->index2node( idx );
        if ( node && node->nodeType() == QgsLayerTreeNode::NodeLayer )
        {
            QgsLayerTreeLayer *layerNode = static_cast<QgsLayerTreeLayer *>( node );
            if ( layerNode->layer() )
                result.append( layerNode->layer() );
        }
    }
    return result;
}

QgsLayerTreeGroup *ActiveViewHost::findOrCreateGroup( const QString &name )
{
    QgsLayerTree *root = QgsProject::instance()->layerTreeRoot();
    QgsLayerTreeGroup *group = root->findGroup( name );
    if ( !group )
        group = root->addGroup( name );
    return group;
}
