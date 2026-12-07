#pragma once

#include <QObject>
#include "core/interfaces/sicnu_plugin_interface.h"

class QgsLayerTree;
class QgsLayerTreeModel;
class SicnuMainWindow;

class LayerTreePlugin : public QObject, public SicnuPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID SicnuPluginInterface_iid)
    Q_INTERFACES(SicnuPluginInterface)

public:
    explicit LayerTreePlugin(QObject *parent = nullptr);

    QString name() const override { return "LayerTree"; }
    QString description() const override { return "Layer tree panel with context menu"; }
    QString version() const override { return "1.0.0"; }
    QIcon icon() const override;

    bool initialize(SicnuAppInterface *iface) override;
    void unload() override;

    QWidget *createWidget(QWidget *parent) override;
    QList<QAction*> menuActions() override;

private:
    QgsLayerTreeModel *m_model = nullptr;
    /// Empty model installed on the view during unload. QgsLayerTreeViewBase
    /// has no null branch (it dereferences the argument), so the view's
    /// pointer is detached by replacing it with a valid empty tree.
    QgsLayerTreeModel *m_detachedModel = nullptr;
    QgsLayerTree *m_detachedRoot = nullptr;
    class QgsLayerTreeView *m_layerTreeView = nullptr;
};
