#include "layer_tree_plugin.h"

#include <QMenu>
#include <QAction>
#include <QIcon>

#include <qgsmapcanvas.h>
#include <layertree/qgslayertreeview.h>
#include <layertree/qgslayertreemodel.h>
#include <layertree/qgslayertreeviewdefaultactions.h>
#include <qgsproject.h>
#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgslayertreelayer.h>
#include <qgslayertreenode.h>
#include <qgsmaplayer.h>
#include <qgsrasterlayer.h>
#include <qgsdockwidget.h>

#include "app/active_view_host.h"
#include "app/python/sicnu_app_interface.h"

LayerTreePlugin::LayerTreePlugin(QObject *parent)
    : QObject(parent)
{
}

QIcon LayerTreePlugin::icon() const
{
    return QIcon::fromTheme("layer-tree");
}

bool LayerTreePlugin::initialize(SicnuAppInterface *iface)
{
    if (!iface) {
        qWarning() << "LayerTreePlugin: no SicnuAppInterface provided, initialization failed";
        return false;
    }

    ActiveViewHost *viewHost = iface->activeViewHost();
    QgsLayerTreeView *layerTree = viewHost ? viewHost->layerTreeView() : nullptr;
    if (!layerTree) {
        qWarning() << "LayerTreePlugin: no layer tree view available, initialization failed";
        return false;
    }

    QgsProject *project = QgsProject::instance();
    QgsLayerTree *root = project->layerTreeRoot();

    m_model = new QgsLayerTreeModel(root, this);
    m_model->setFlag(QgsLayerTreeModel::ShowLegend);
    m_model->setFlag(QgsLayerTreeModel::ShowLegendAsTree);
    m_model->setFlag(QgsLayerTreeModel::UseEmbeddedWidgets);
    m_model->setFlag(QgsLayerTreeModel::UseTextFormatting);
    m_model->setFlag(QgsLayerTreeModel::AllowNodeReorder);
    m_model->setFlag(QgsLayerTreeModel::AllowNodeRename);
    m_model->setFlag(QgsLayerTreeModel::AllowNodeChangeVisibility);
    m_model->setFlag(QgsLayerTreeModel::AllowLegendChangeState);
    m_model->setFlag(QgsLayerTreeModel::ActionHierarchical);

    // setLayerTreeModel() installs the model (wrapping it in the layer-tree
    // proxy) — an explicit setModel() on top would build a second proxy and
    // duplicate the signal wiring (#634).
    layerTree->setLayerTreeModel(m_model);
    // A previous unload installed an empty placeholder; the view now points
    // at m_model, so the placeholder pair can be retired.
    if (m_detachedModel) {
        delete m_detachedModel;
        delete m_detachedRoot;
        m_detachedModel = nullptr;
        m_detachedRoot = nullptr;
    }
    layerTree->expandAll();
    m_layerTreeView = layerTree;

    qDebug() << "LayerTreePlugin initialized";
    return true;
}

void LayerTreePlugin::unload()
{
    // DATAPY-12: detach view model before library unload to avoid dangling
    // view holding a model whose vtable is in the unmapped .so.
    // setLayerTreeModel(nullptr) is NOT usable: QgsLayerTreeViewBase
    // dereferences the argument unconditionally (deterministic crash at
    // unload). Install a valid empty tree instead — through the public
    // setModel() overload so the view's item model and proxy are also
    // replaced — then delete this plugin's model.
    if ( m_layerTreeView )
    {
        QgsLayerTree *emptyRoot = new QgsLayerTree();
        auto *emptyModel = new QgsLayerTreeModel( emptyRoot, m_layerTreeView );
        m_layerTreeView->setModel( emptyModel );
        if ( m_detachedModel )
        {
            delete m_detachedModel;
            delete m_detachedRoot;
        }
        m_detachedModel = emptyModel;
        m_detachedRoot = emptyRoot;
        m_layerTreeView = nullptr;
    }
    if ( m_model )
    {
        delete m_model;
        m_model = nullptr;
    }
    qDebug() << "LayerTreePlugin unloaded";
}

QWidget *LayerTreePlugin::createWidget(QWidget *parent)
{
    Q_UNUSED(parent);
    return nullptr;
}

QList<QAction*> LayerTreePlugin::menuActions()
{
    // DATAPY-12: previously returned dead actions with empty lambdas (same
    // class as #215). Return empty list — main window owns these entries.
    return {};
}
