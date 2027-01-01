// main_window_vector.cpp — Vector layer editing actions
#include "main_window.h"

#include <QFileInfo>
#include <QMessageBox>
#include <QStatusBar>

#include <qgsproject.h>
#include <qgsvectorlayer.h>
#include <qgsmaplayer.h>
#include <qgsmapcanvas.h>
#include <qgsnewvectorlayerdialog.h>
#include <qgsattributetabledialog.h>
#include <qgsattributetablefiltermodel.h>
#include <qgslayertreegroup.h>

#include "active_view_host.h"
#include "project_context.h"
#include "qgsclipboard.h"

#include "data/data_manager.h"

#include "qgsmaptooladdfeature.h"
#include "qgsmaptooladdpart.h"
#include "qgsmaptooladdring.h"
#include "qgsmaptoolmovefeature.h"
#include "qgsmaptoolrotatefeature.h"
#include "qgsmaptoolscalefeature.h"
#include "qgsmaptooloffsetcurve.h"
#include "qgsmaptoolreshape.h"
#include "qgsmaptoolsplitfeatures.h"
#include "qgsmaptoolsplitparts.h"
#include "qgsmaptoolsimplify.h"
#include "qgsmaptoolreverseline.h"
#include "qgsmaptoolfillring.h"
#include "qgsmaptooldeletepart.h"
#include "qgsmaptooldeletering.h"
#include "qgsmaptooltrimextendfeature.h"
#include "qgsmaptoolchamferfillet.h"
#include "qgsmaptoolfeaturearray.h"
#include "selecttools/qgsmaptoolselect.h"
#include "vertextool/qgsvertextool.h"

bool QgisDesktopWindow::checkUnsavedChanges()
{
    // Check for unsaved vector edits
    const QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
    for (QgsMapLayer *layer : layers)
    {
        QgsVectorLayer *vl = qobject_cast<QgsVectorLayer *>(layer);
        if (vl && vl->isEditable() && vl->isModified())
        {
            int res = QMessageBox::warning(this, tr("Unsaved Changes"),
                tr("Layer '%1' has unsaved edits. Save before proceeding?").arg(vl->name()),
                QMessageBox::SaveAll | QMessageBox::Discard | QMessageBox::Cancel);
            if (res == QMessageBox::Cancel)
                return false;
            if (res == QMessageBox::SaveAll)
            {
                // Save all modified vector layers — fail closed on commit
                // errors (#1084): a dropped return used to discard edits silently.
                // Iterate by id and re-resolve each layer: a commit relocates
                // (and destroys) sibling Display Layers of the same asset, so
                // the remaining snapshot pointers may be freed (review R16-D R1).
                QStringList editableIds;
                for (QgsMapLayer *l : layers)
                {
                    QgsVectorLayer *v = qobject_cast<QgsVectorLayer *>(l);
                    if (v && v->isEditable() && v->isModified())
                        editableIds.append( v->id() );
                }
                for (const QString &layerId : editableIds)
                {
                    QgsVectorLayer *v = qobject_cast<QgsVectorLayer *>(
                        QgsProject::instance()->mapLayer( layerId ) );
                    if (!v || !v->isEditable() || !v->isModified())
                        continue; // relocated across an earlier commit
                    if ( !v->commitChanges() )
                    {
                        QMessageBox::warning(
                            this, tr( "Save Edits" ),
                            tr( "Failed to save edits on layer '%1':\n%2" )
                                .arg( v->name(),
                                      v->commitErrors().join( QLatin1Char( '\n' ) ) ) );
                        return false;
                    }
                    // Commit advances the asset revision, which may
                    // relocate (and destroy) this layer's Display Layer —
                    // release the lease and do not touch v afterwards.
                    commitEditLease( v );
                }
            }
            else
            {
                // #1840: rollback destroys sibling layers; iterate ids and re-resolve.
                QStringList discardIds;
                for (QgsMapLayer *l : layers)
                {
                    QgsVectorLayer *v = qobject_cast<QgsVectorLayer *>(l);
                    if (v && v->isEditable())
                        discardIds.append( v->id() );
                }
                for (const QString &layerId : discardIds)
                {
                    QgsVectorLayer *v = qobject_cast<QgsVectorLayer *>(
                        QgsProject::instance()->mapLayer( layerId ) );
                    if (!v || !v->isEditable())
                        continue; // relocated across an earlier rollback
                    v->rollBack();
                    rollbackEditLease( v );
                }
            }
            break;
        }
    }

    // Check for unsaved project (prompt even when no path yet — unsaved new projects)
    if (QgsProject::instance()->isDirty())
    {
        int res = QMessageBox::question(this, tr("Save Project"),
            tr("The project has been modified. Save changes?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if (res == QMessageBox::Cancel)
            return false;
        if (res == QMessageBox::Save)
        {
            // Empty path → Save As; if user cancels Save As, abort the close/action.
            if (QgsProject::instance()->fileName().isEmpty())
            {
                saveProjectAs();
                if (QgsProject::instance()->fileName().isEmpty())
                    return false;
            }
            else
            {
                // #1747: same save preflight as saveProject — a direct
                // write() here would still fire writeProject (whose
                // downgrade refusal cannot abort) and overwrite the file
                // with no SICNU block during close.
                if (refuseUnserializableProjectData())
                    return false; // the user must resolve the governance state first
                // A failed write must not report the close as clean (#1934):
                // the caller would discard the session believing it was saved.
                if (!QgsProject::instance()->write())
                {
                    setProperty( "sicnuPendingProjectSaveNotice", QString() );
                    QMessageBox::warning(
                        this, tr("Save Project"),
                        tr("Failed to save project:\n%1").arg(QgsProject::instance()->fileName()) );
                    statusBar()->showMessage( tr( "Failed to save project" ), 4000 );
                    return false;
                }
                statusBar()->showMessage( tr( "Project saved" ), 3000 );
                const QString projectSaveNotice =
                    property( "sicnuPendingProjectSaveNotice" ).toString();
                setProperty( "sicnuPendingProjectSaveNotice", QString() );
                if ( !projectSaveNotice.isEmpty() )
                    QMessageBox::warning( this, tr( "Mission Context" ), projectSaveNotice );
                // Same as saveProject: a committed project supersedes the
                // autosave. A failed write leaves the sidecar in place.
                clearAutosaveSidecar(QgsProject::instance()->fileName());
            }
        }
        else
        {
            // Discarded project edits must not be offered after a later crash.
            clearAutosaveSidecar(QgsProject::instance()->fileName());
        }
    }

    return true;
}
void QgisDesktopWindow::undo()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (vl && vl->undoStack())
        vl->undoStack()->undo();
    else
        statusBar()->showMessage(tr("Nothing to undo"), 2000);
}

void QgisDesktopWindow::redo()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (vl && vl->undoStack())
        vl->undoStack()->redo();
    else
        statusBar()->showMessage(tr("Nothing to redo"), 2000);
}
void QgisDesktopWindow::cutFeatures()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (!vl || !vl->isEditable()) {
        statusBar()->showMessage(tr("Select an editable vector layer to cut"), 2000);
        return;
    }
    if (vl->selectedFeatureIds().isEmpty()) {
        statusBar()->showMessage(tr("No features selected to cut"), 2000);
        return;
    }
    m_clipboard->replaceWithCopyOf(vl);
    vl->beginEditCommand(tr("Cut features"));
    int deletedCount = 0;
    const bool deleted = vl->deleteSelectedFeatures(&deletedCount);
    if (deleted && deletedCount > 0) {
        vl->endEditCommand();
        statusBar()->showMessage(tr("Cut %1 feature(s)").arg(deletedCount), 2000);
    } else {
        // The clipboard holds a copy but the layer still contains the
        // features: claiming "Cut N" here is the classic silent partial
        // failure of the cut contract — report the delete half honestly
        // instead (deliberately without a feature count: the clipboard copy
        // may hold fewer than the selection, e.g. stale deleted features).
        vl->destroyEditCommand();
        QMessageBox::warning(this, tr("Cut Features"),
            tr("Failed to remove the cut features from layer '%1'.\n"
               "The clipboard holds a copy of the selection; the layer still contains the features.")
                .arg(vl->name()));
        statusBar()->showMessage(
            tr("Cut failed — a copy is on the clipboard but the features were not removed from %1")
                .arg(vl->name()), 5000);
    }
}

void QgisDesktopWindow::copyFeatures()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (!vl) {
        statusBar()->showMessage(tr("Select a vector layer to copy features"), 2000);
        return;
    }
    if (vl->selectedFeatureIds().isEmpty()) {
        statusBar()->showMessage(tr("No features selected to copy"), 2000);
        return;
    }
    m_clipboard->replaceWithCopyOf(vl);
    statusBar()->showMessage(tr("Copied %1 feature(s)").arg(vl->selectedFeatureCount()), 2000);
}

void QgisDesktopWindow::pasteFeatures()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (!vl || !vl->isEditable()) {
        statusBar()->showMessage(tr("Select an editable vector layer to paste"), 2000);
        return;
    }
    QgsFeatureList features = m_clipboard->transformedCopyOf(vl->crs(), vl->fields());
    if (features.isEmpty()) {
        statusBar()->showMessage(tr("Clipboard contains no compatible features to paste"), 2000);
        return;
    }
    vl->beginEditCommand(tr("Paste features"));
    int landed = 0;
    for (QgsFeature &f : features) {
        f.setId(FID_NULL);
        if (vl->addFeature(f))
            ++landed;
    }
    if (landed > 0)
        vl->endEditCommand();
    else
        vl->destroyEditCommand(); // nothing landed: no undo step, no "Pasted N"
    if (landed == features.size()) {
        statusBar()->showMessage(tr("Pasted %1 feature(s)").arg(landed), 2000);
    } else {
        QMessageBox::warning(this, tr("Paste Features"),
            tr("Pasted %1 of %2 feature(s) from the clipboard. Features with "
               "incompatible attributes or geometries were rejected by the layer.")
                .arg(landed).arg(features.size()));
        statusBar()->showMessage(
            tr("Pasted %1 of %2 feature(s)").arg(landed).arg(features.size()), 5000);
    }
}

void QgisDesktopWindow::selectAll()
{
    QgsVectorLayer *vl = qobject_cast<QgsVectorLayer*>(activeLayer());
    if (vl) {
        vl->selectAll();
        statusBar()->showMessage(tr("Selected %1 feature(s)").arg(vl->selectedFeatureCount()), 2000);
    } else {
        statusBar()->showMessage(tr("Select a vector layer to select features"), 2000);
    }
}
// ── Vector Editing Actions ─────────────────────────────────────────────────

void QgisDesktopWindow::newVectorLayer()
{
    QString errorMessage;
    QString enc;
    QString fileName = QgsNewVectorLayerDialog::execAndCreateLayer(errorMessage, this, QString(), &enc);
    if (fileName.isEmpty())
        return;

    // Register and display through the project Data Context so the new vector
    // layer becomes a Data Asset with a main-view Display Layer.
    const auto loaded = m_activeViewHost->loadLayer( fileName );
    if ( loaded )
    {
        statusBar()->showMessage(tr("Created new layer: %1").arg(fileName), 5000);
    }
    else
    {
        QStringList reasons;
        for ( const sicnu::data::Diagnostic &diagnostic : loaded.diagnostics() )
        {
            if ( !diagnostic.message.isEmpty() )
                reasons.append( diagnostic.message );
        }
        const QString detail = reasons.isEmpty()
                                   ? tr( "unknown error" )
                                   : reasons.join( QLatin1Char( '\n' ) );
        QMessageBox::warning(
            this, tr( "New Vector Layer" ),
            tr( "The layer file was created, but it could not be loaded:\n%1" ).arg( detail ) );
    }
}

QgsVectorLayer *QgisDesktopWindow::currentVectorLayer()
{
    QgsMapLayer *layer = m_mapCanvas->currentLayer();
    return qobject_cast<QgsVectorLayer*>(layer);
}

namespace
{
/// Geometry requirement per digitizing tool (WKB geometry type bit set).
/// Tools operate at use time only in QGIS — the enablement contract must
/// match or the action is enabled-but-will-fail (R16-D T07 WP-3).
quint32 editingToolGeometryMask( const QString &actionName )
{
    // Rings are holes inside polygons — polygon geometry only.
    if ( actionName == QLatin1String( "mActionAddRing" ) ||
         actionName == QLatin1String( "mActionFillRing" ) ||
         actionName == QLatin1String( "mActionDeleteRing" ) )
        return ( 1u << static_cast<int>( Qgis::GeometryType::Polygon ) );
    if ( actionName == QLatin1String( "mActionReverseLine" ) )
        return ( 1u << static_cast<int>( Qgis::GeometryType::Line ) );
    // Trim/extend squares line ends AND polygon boundaries (the tool's
    // FeatureFilter accepts any edge match — polygon rings included; review
    // R18-D R1 P1); chamfer/fillet squares corners of both.
    if ( actionName == QLatin1String( "mActionTrimExtendFeature" ) ||
         actionName == QLatin1String( "mActionChamferFillet" ) )
        return ( 1u << static_cast<int>( Qgis::GeometryType::Line ) ) |
               ( 1u << static_cast<int>( Qgis::GeometryType::Polygon ) );
    // Offset curve offsets lines AND polygon boundaries (the tool carries a
    // polygon mode); split/reshape/simplify operate on line/polygon geometry.
    if ( actionName == QLatin1String( "mActionOffsetCurve" ) ||
         actionName == QLatin1String( "mActionSplitFeatures" ) ||
         actionName == QLatin1String( "mActionReshape" ) ||
         actionName == QLatin1String( "mActionSimplify" ) )
        return ( 1u << static_cast<int>( Qgis::GeometryType::Line ) ) |
               ( 1u << static_cast<int>( Qgis::GeometryType::Polygon ) );
    // Geometry-agnostic (select/capture/node/move/rotate/delete-part/scale/
    // split-part/add-part/feature-array).
    return 0u;
}

/// Publish why an editing action is unavailable (R16-D T07 WP-2): the
/// reason rides the tooltip (kept restorable via the base tooltip property)
/// and the sicnu/unavailableReason property the ribbon can project.
void setActionUnavailableReason( QAction *a, const QString &reason )
{
    if ( !a )
        return;
    QString base = a->property( "sicnu/baseToolTip" ).toString();
    if ( base.isEmpty() )
    {
        base = a->toolTip();
        a->setProperty( "sicnu/baseToolTip", base );
    }
    if ( reason.isEmpty() )
    {
        a->setToolTip( base );
        a->setProperty( "sicnu/unavailableReason", QVariant() );
    }
    else
    {
        a->setToolTip( QStringLiteral( "%1\n(%2)" ).arg( base, reason ) );
        a->setProperty( "sicnu/unavailableReason", reason );
    }
}
} // namespace

void QgisDesktopWindow::updateEditingUI(QgsVectorLayer *vlayer)
{
    bool editing = vlayer && vlayer->isEditable();
    if (m_toggleEditingAction) m_toggleEditingAction->setChecked(editing);
    if (m_saveEditsAction)
    {
        setActionUnavailableReason(
            m_saveEditsAction,
            editing ? QString()
                    : tr( "No editable vector layer — start editing first" ) );
        m_saveEditsAction->setEnabled(editing);
    }
    quint32 layerGeometryMask = 0u;
    if ( editing && vlayer )
        layerGeometryMask = 1u << static_cast<int>( vlayer->geometryType() );
    // R18-D: the Digitizing MENU twins (m_menuDigitizingActions) ride the
    // exact same gate as the toolbar actions — one contract, both entries.
    // R19-03: the Edit menu's session commands (Cut/Paste/Delete Selected)
    // join the same contract; they are geometry-agnostic, so their mask is
    // 0 and only the session/read-only clauses apply.
    const QList<QAction *> gatedActions =
      m_editingToolActions + m_menuDigitizingActions + m_editingSessionMenuActions;
    for (QAction *a : gatedActions)
    {
        // WP07 (R28-T04 A2): plain feature selection is NOT an edit-session
        // command — QGIS semantics keep it available on any vector layer
        // (read-only included). The old gate disabled Select whenever
        // editing was off, stricter than the gate's stated purpose.
        if ( a->objectName() == QLatin1String( "mActionSelectRectangle" )
             || a->objectName() == QLatin1String( "mActionSelectMenu" ) )
        {
            const bool hasVector = vlayer != nullptr;
            setActionUnavailableReason(
              a, hasVector ? QString() : tr( "Needs a vector layer" ) );
            a->setEnabled( hasVector );
            continue;
        }
        QString reason;
        if ( !editing )
            reason = tr( "No editable vector layer — start editing first" );
        else if ( vlayer && vlayer->readOnly() )
            reason = tr( "Layer is read-only (edited in another view)" );
        else
        {
            const quint32 required = editingToolGeometryMask( a->objectName() );
            if ( required && !( required & layerGeometryMask ) )
            {
                const bool wantsLine =
                  required & ( 1u << static_cast<int>( Qgis::GeometryType::Line ) );
                const bool wantsPolygon =
                  required & ( 1u << static_cast<int>( Qgis::GeometryType::Polygon ) );
                reason = tr( "Needs a %1 layer" )
                           .arg( wantsLine && wantsPolygon ? tr( "line or polygon" )
                                                           : wantsPolygon ? tr( "polygon" )
                                                                          : tr( "line" ) );
            }
        }
        setActionUnavailableReason( a, reason );
        a->setEnabled( reason.isEmpty() );
    }
}

QAction *QgisDesktopWindow::editingAction( const QString &name ) const
{
    for ( QAction *a : m_editingToolActions )
    {
        if ( a && a->objectName() == name )
            return a;
    }
    // R18-D: the Digitizing menu twins share the gate (and the test surface).
    for ( QAction *a : m_menuDigitizingActions )
    {
        if ( a && a->objectName() == name )
            return a;
    }
    // R19-03: the Edit menu's session commands (no toolbar twins).
    for ( QAction *a : m_editingSessionMenuActions )
    {
        if ( a && a->objectName() == name )
            return a;
    }
    return nullptr;
}

bool QgisDesktopWindow::confirmSaveEdits(QgsVectorLayer *vl)
{
    if (!vl || !vl->isEditable())
        return true;

    if (vl->isModified()) {
        int res = QMessageBox::question(this, tr("Unsaved Edits"),
            tr("Layer '%1' has unsaved edits. Save changes before switching?").arg(vl->name()),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if (res == QMessageBox::Cancel)
            return false;
        if (res == QMessageBox::Save)
        {
            // #1084: match toggleEditing()/saveEdits() — surface commitErrors
            // and abort the switch instead of pretending the save succeeded.
            if ( !vl->commitChanges() )
            {
                QMessageBox::warning(
                    this, tr( "Save Edits" ),
                    tr( "Failed to save edits on layer '%1':\n%2" )
                        .arg( vl->name(),
                              vl->commitErrors().join( QLatin1Char( '\n' ) ) ) );
                return false;
            }
            // The commit may relocate (and destroy) this layer's Display
            // Layer: release the lease, then never touch vl again.
            const QString resolvedId = vl->id();
            const QString resolvedName = vl->name();
            commitEditLease( vl );
            QgsMapLayer *replacement =
                QgsProject::instance()->mapLayer( resolvedId );
            QgsVectorLayer *resolved =
                qobject_cast<QgsVectorLayer *>( replacement );
            updateEditingUI( resolved ? resolved : nullptr );
            if ( !resolved )
                statusBar()->showMessage(
                    tr( "Edits saved for %1 — layer data was refreshed" )
                        .arg( resolvedName ), 4000 );
            return true;
        }
        else
        {
            vl->rollBack();
            // rollbackEditLease retries deferred relocations, which may
            // relocate (and destroy) THIS layer synchronously — snapshot
            // identity and re-resolve (review R16-D R2 P1; same hazard the
            // Save path above already handles).
            const QString discardId = vl->id();
            rollbackEditLease( vl );
            vl = qobject_cast<QgsVectorLayer *>(
                QgsProject::instance()->mapLayer( discardId ) );
        }
    } else {
        vl->rollBack();
        const QString discardId = vl->id();
        rollbackEditLease( vl );
        vl = qobject_cast<QgsVectorLayer *>(
            QgsProject::instance()->mapLayer( discardId ) );
    }
    updateEditingUI(vl);
    return true;
}

void QgisDesktopWindow::toggleEditing()
{
    QgsVectorLayer *vlayer = currentVectorLayer();
    if (!vlayer) {
        // Check if any layer is selected in the tree
        for (QgsMapLayer *layer : selectedLayers()) {
            vlayer = qobject_cast<QgsVectorLayer*>(layer);
            if (vlayer) break;
        }
    }
    if (!vlayer) {
        statusBar()->showMessage(tr("No vector layer selected"), 3000);
        return;
    }

    if (vlayer->isEditable()) {
        // Snapshot identity up front: a successful commit releases the
        // Edit Lease, which fires assetChanged and may relocate (destroy)
        // this layer's Display Layer before the epilogue touches it again.
        const QString stoppedLayerId = vlayer->id();
        const QString stoppedLayerName = vlayer->name();
        bool stoppedLayerAlive = true;
        if (vlayer->isModified()) {
            int res = QMessageBox::question(this, tr("Stop Editing"),
                tr("Do you want to save changes to %1?").arg(vlayer->name()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            if (res == QMessageBox::Cancel) return;
            if (res == QMessageBox::Save) {
                if (vlayer->commitChanges()) {
                    commitEditLease(vlayer);
                    stoppedLayerAlive =
                        QgsProject::instance()->mapLayer( stoppedLayerId ) != nullptr;
                } else {
                    // #1084 pattern (saveEdits()/confirmSaveEdits()): surface
                    // commitErrors() instead of falling through. QGIS keeps
                    // the layer in edit mode when a commit fails, so the
                    // status must not claim "Stopped editing" while the
                    // edits are still buffered.
                    const QString commitDetails = vlayer->commitErrors().isEmpty()
                        ? tr("The data source rejected the commit.")
                        : vlayer->commitErrors().join(QLatin1Char('\n'));
                    QMessageBox::warning(
                        this, tr("Save Edits"),
                        tr("Failed to save edits on layer '%1':\n%2")
                            .arg(vlayer->name(), commitDetails));
                    updateEditingUI(vlayer);
                    statusBar()->showMessage(
                        tr("Commit failed — still editing %1 (edits are buffered, not saved)")
                            .arg(vlayer->name()), 5000);
                    return;
                }
            }
            else {
                vlayer->rollBack();
                rollbackEditLease(vlayer);
            }
        }
        else
        {
            vlayer->rollBack();
            rollbackEditLease(vlayer);
        }
        if ( stoppedLayerAlive )
        {
            if ( QgsMapLayer *resolved = QgsProject::instance()->mapLayer( stoppedLayerId ) )
            {
                vlayer = qobject_cast<QgsVectorLayer *>( resolved );
                // A replacement that is no longer a vector layer must follow
                // the same refreshed/dropped path as a missing layer; otherwise
                // `vlayer` is null while stoppedLayerAlive stays true and the
                // status message below dereferences it (clang-analyzer P1).
                if ( !vlayer )
                    stoppedLayerAlive = false;
                else
                    vlayer->triggerRepaint();
            }
            else
            {
                stoppedLayerAlive = false;
            }
        }
        if ( !stoppedLayerAlive )
        {
            // The committed layer was refreshed by the data authority: its
            // replacement carries the new revision.
            updateEditingUI( nullptr );
            statusBar()->showMessage(
                tr( "Stopped editing %1 — layer data was refreshed" )
                    .arg( stoppedLayerName ), 4000 );
            return;
        }
    } else {
        // Acquire the exclusive Edit Lease before entering edit mode. A Display
        // Layer backed by a Data Asset may only be edited by one view at a time;
        // layers without an Asset ID (external/standard) keep QGIS behavior.
        if (!acquireEditLease(vlayer, /*showConflictWarning=*/true))
            return;
        if (!vlayer->startEditing())
        {
            // APP-10 (R18-D): a refused start must not keep the lease (the
            // asset would stay locked against every other view, including
            // this one) nor report "Stopped editing" — nothing was stopped.
            // rollbackEditLease retries deferred relocations, which may
            // relocate (destroy) this layer synchronously: snapshot identity
            // and re-resolve (same hazard the discard path handles above).
            const QString refusedId = vlayer->id();
            const QString refusedName = vlayer->name();
            rollbackEditLease(vlayer);
            vlayer = qobject_cast<QgsVectorLayer *>(
                QgsProject::instance()->mapLayer(refusedId));
            updateEditingUI(vlayer);
            statusBar()->showMessage(
                tr("Failed to start editing %1 — the layer is read-only or the "
                   "provider refused (no edit session was started)")
                    .arg(refusedName), 5000);
            return;
        }
    }

    // Defensive against any re-resolve above returning a non-vector layer.
    if (!vlayer)
    {
        updateEditingUI(nullptr);
        return;
    }
    updateEditingUI(vlayer);
    statusBar()->showMessage(tr("%1 editing %2")
        .arg(vlayer->isEditable() ? "Started" : "Stopped")
        .arg(vlayer->name()), 3000);
}

void QgisDesktopWindow::saveEdits()
{
    QgsVectorLayer *vlayer = currentVectorLayer();
    if (!vlayer || !vlayer->isEditable()) return;

    if (!vlayer->commitChanges()) {
        QMessageBox::warning(this, tr("Save Edits"),
            tr("Failed to save edits: %1").arg(vlayer->commitErrors().join("\n")));
        // APP-9A (#1084 family): the failed commit must not fall through to
        // the "Edits saved" status below — the layer is still in edit mode
        // with the edits buffered, and the status bar must say that.
        statusBar()->showMessage(
            tr("Failed to save edits for %1 — edits are still buffered")
                .arg(vlayer->name()),
            5000);
        return;
    }
    else {
        // Committing advances the Asset Revision and releases the Edit Lease;
        // re-acquire it because saving stays in edit mode. The commit may
        // relocate (and destroy) this layer's Display Layer — re-resolve by
        // id and re-point the session at the replacement, never at a freed
        // pointer.
        const QString savedLayerId = vlayer->id();
        const QString savedLayerName = vlayer->name();
        // The commit's assetChanged may relocate the Display Layer: the
        // replacement QGIS layer carries the same sicnu/displayLayerId, so
        // the session re-points at it instead of a freed pointer.
        const QString savedDisplayLayerId =
            vlayer->customProperty( QStringLiteral( "sicnu/displayLayerId" ) ).toString();
        commitEditLease(vlayer);
        vlayer = qobject_cast<QgsVectorLayer *>(
            QgsProject::instance()->mapLayer( savedLayerId ) );
        if ( !vlayer && !savedDisplayLayerId.isEmpty() )
        {
            for ( QgsMapLayer *candidate : QgsProject::instance()->mapLayers() )
            {
                if ( candidate->customProperty(
                         QStringLiteral( "sicnu/displayLayerId" ) ).toString()
                     == savedDisplayLayerId )
                {
                    vlayer = qobject_cast<QgsVectorLayer *>( candidate );
                    break;
                }
            }
        }
        if ( !vlayer )
        {
            // No replacement found (display layer removed across the commit
            // window): the edit session ended with the swap.
            statusBar()->showMessage(
                tr( "Edits saved for %1 — layer data was refreshed" )
                    .arg( savedLayerName ), 4000 );
            return;
        }
        if ( !acquireEditLease( vlayer, /*showConflictWarning=*/false ) )
        {
            // Re-acquisition failed (another view took the lease across the
            // commit window): stay out of edit mode rather than edit unlocked.
            statusBar()->showMessage(
                tr( "Edits saved for %1 — another view is editing it now" )
                    .arg( savedLayerName ), 5000 );
            updateEditingUI( vlayer );
            return;
        }
    }
    if ( !vlayer->startEditing() )
    {
        // The save itself succeeded, but a provider/read-only refusal here
        // must not leave the re-acquired lease stranded or report the edit
        // session as active. rollbackEditLease may relocate the layer, so
        // re-resolve before updating the UI (same contract as toggleEditing).
        const QString restartLayerId = vlayer->id();
        const QString restartLayerName = vlayer->name();
        rollbackEditLease( vlayer );
        vlayer = qobject_cast<QgsVectorLayer *>(
            QgsProject::instance()->mapLayer( restartLayerId ) );
        updateEditingUI( vlayer );
        statusBar()->showMessage(
            tr( "Edits saved for %1 — editing could not be restarted" )
                .arg( restartLayerName ), 5000 );
        return;
    }
    statusBar()->showMessage(tr("Edits saved for %1").arg(vlayer->name()), 3000);
}

void QgisDesktopWindow::addFeature() { m_mapCanvas->setMapTool(m_addFeatureTool); }
void QgisDesktopWindow::moveFeature() { m_mapCanvas->setMapTool(m_moveFeatureTool); }
void QgisDesktopWindow::rotateFeature() { m_mapCanvas->setMapTool(m_rotateFeatureTool); }
void QgisDesktopWindow::scaleFeature() { m_mapCanvas->setMapTool(m_scaleFeatureTool); }
void QgisDesktopWindow::offsetCurve() { m_mapCanvas->setMapTool(m_offsetCurveTool); }
void QgisDesktopWindow::reshapeGeometry() { m_mapCanvas->setMapTool(m_reshapeTool); }
void QgisDesktopWindow::splitFeatures() { m_mapCanvas->setMapTool(m_splitFeaturesTool); }
void QgisDesktopWindow::splitParts() { m_mapCanvas->setMapTool(m_splitPartsTool); }
void QgisDesktopWindow::simplifyFeature() { m_mapCanvas->setMapTool(m_simplifyTool); }
void QgisDesktopWindow::reverseLine() { m_mapCanvas->setMapTool(m_reverseLineTool); }
void QgisDesktopWindow::addRing() { m_mapCanvas->setMapTool(m_addRingTool); }
void QgisDesktopWindow::addPart() { m_mapCanvas->setMapTool(m_addPartTool); }
void QgisDesktopWindow::fillRing() { m_mapCanvas->setMapTool(m_fillRingTool); }
void QgisDesktopWindow::deletePart() { m_mapCanvas->setMapTool(m_deletePartTool); }
void QgisDesktopWindow::deleteRing() { m_mapCanvas->setMapTool(m_deleteRingTool); }
void QgisDesktopWindow::trimExtendFeature() { m_mapCanvas->setMapTool(m_trimExtendTool); }
void QgisDesktopWindow::chamferFillet() { m_mapCanvas->setMapTool(m_chamferFilletTool); }
void QgisDesktopWindow::featureArray() { m_mapCanvas->setMapTool(m_featureArrayTool); }
void QgisDesktopWindow::vertexTool() { m_mapCanvas->setMapTool(m_vertexTool); }
void QgisDesktopWindow::selectFeatures() { m_mapCanvas->setMapTool(m_selectTool); }

void QgisDesktopWindow::deleteSelectedFeatures()
{
    QgsVectorLayer *vlayer = currentVectorLayer();
    if (!vlayer) {
        // Try selected layers from tree
        for (QgsMapLayer *layer : selectedLayers()) {
            vlayer = qobject_cast<QgsVectorLayer*>(layer);
            if (vlayer) break;
        }
    }
    if (!vlayer || !vlayer->isEditable()) {
        statusBar()->showMessage(tr("Select an editable vector layer first"), 3000);
        return;
    }
    // Copy by value: deleteFeatures() subtracts the ids from the layer's own
    // selection set, which this reference would alias ("Deleted 0" forever).
    const QgsFeatureIds ids = vlayer->selectedFeatureIds();
    if (ids.isEmpty()) {
        statusBar()->showMessage(tr("No features selected"), 3000);
        return;
    }
    // One edit command for the whole batch: a single "Delete features" undo
    // step (the buffer deletes feature-by-feature otherwise), destroyed and
    // rolled back wholesale when the provider rejects the deletes.
    vlayer->beginEditCommand(tr("Delete features"));
    if (vlayer->deleteFeatures(ids)) {
        vlayer->endEditCommand();
        statusBar()->showMessage(tr("Deleted %1 feature(s)").arg(ids.size()), 3000);
    } else {
        vlayer->destroyEditCommand();
        QMessageBox::warning(this, tr("Delete Features"),
            tr("Failed to delete the selected features from layer '%1'.\n"
               "The delete was rolled back — the layer still contains the features.")
                .arg(vlayer->name()));
        statusBar()->showMessage(
            tr("Failed to delete %1 feature(s) from %2 — the features are still in the layer")
                .arg(ids.size()).arg(vlayer->name()), 5000);
    }
}

void QgisDesktopWindow::openAttributeTable()
{
    QgsVectorLayer *vlayer = currentVectorLayer();
    if (!vlayer) {
        for (QgsMapLayer *layer : selectedLayers()) {
            vlayer = qobject_cast<QgsVectorLayer*>(layer);
            if (vlayer) break;
        }
    }
    if (!vlayer) {
        statusBar()->showMessage(tr("No vector layer selected"), 3000);
        return;
    }
    QgsAttributeTableDialog *dlg = new QgsAttributeTableDialog(vlayer, QgsAttributeTableFilterModel::ShowAll, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
}

// --- Edit Lease helpers -----------------------------------------------------
// A Display Layer backed by a Data Asset carries its Asset ID as a custom
// property. Editing such a layer requires the exclusive Edit Lease from the
// Data Manager; layers without an Asset ID keep native QGIS editing behavior.
//
// The layer that acquires the Edit Lease is the edit owner and stays editable.
// Every other Display Layer of the same asset is read-only for the duration of
// the edit session, per the one-edit-lease-per-asset rule.

// SicnuEditLeaseCoordinator override (W1b): the attribute table, the
// QgisApp facade and the ported map tools end edit sessions outside the
// shell menu path; the coordinator seam hands them the same lease-aware
// bracket the menu slots implement, so no UI entry point can strand a
// lease. commitEditLease()/rollbackEditLease() below ARE the overrides
// (identical signatures); acquireEditLease below IS the override too —
// the two-argument shell method with the conflict-dialog flag defaulted
// for coordinator callers (R2-P3-4: the re-acquire paths pass false so a
// cross-commit-window conflict reports through the status bar like the
// shell's own saveEdits(), not a modal mid-save).

void QgisDesktopWindow::setAssetLayersReadOnly( const sicnu::data::AssetId &assetId,
                                                QgsVectorLayer *exceptLayer,
                                                bool readOnly )
{
    if ( assetId.isNull() )
        return;

    const QString assetKey = assetId.toString();
    if ( readOnly )
    {
        auto &priorStates = m_editLeasePriorReadOnly[assetKey];
        for ( QgsMapLayer *layer : QgsProject::instance()->mapLayers() )
        {
            auto *otherVector = qobject_cast<QgsVectorLayer *>( layer );
            if ( !otherVector || otherVector == exceptLayer )
                continue;
            const auto otherAsset = sicnu::data::AssetId::fromString(
                otherVector->customProperty( QStringLiteral( "sicnu/assetId" ) ).toString() );
            if ( otherAsset && *otherAsset == assetId )
            {
                priorStates.emplace( otherVector->id(), otherVector->readOnly() );
                otherVector->setReadOnly( true );
            }
        }
        return;
    }

    const auto statesIt = m_editLeasePriorReadOnly.find( assetKey );
    if ( statesIt == m_editLeasePriorReadOnly.end() )
        return;

    for ( QgsMapLayer *layer : QgsProject::instance()->mapLayers() )
    {
        auto *otherVector = qobject_cast<QgsVectorLayer *>( layer );
        if ( !otherVector || otherVector == exceptLayer )
            continue;
        const auto otherAsset = sicnu::data::AssetId::fromString(
            otherVector->customProperty( QStringLiteral( "sicnu/assetId" ) ).toString() );
        if ( otherAsset && *otherAsset == assetId )
        {
            const auto priorIt = statesIt->second.find( otherVector->id() );
            if ( priorIt != statesIt->second.end() )
                otherVector->setReadOnly( priorIt->second );
        }
    }
    m_editLeasePriorReadOnly.erase( statesIt );
}

bool QgisDesktopWindow::acquireEditLease( QgsVectorLayer *vlayer,
                                          bool showConflictWarning )
{
    if ( !m_projectContext || !vlayer )
        return true; // No data context: nothing to lease against.

    const auto assetId = sicnu::data::AssetId::fromString(
        vlayer->customProperty( QStringLiteral( "sicnu/assetId" ) ).toString() );
    if ( !assetId )
        return true; // External / standard layer: native QGIS editing.

    sicnu::data::DataManager &dataManager = m_projectContext->dataManager();
    const auto asset = dataManager.asset( *assetId );
    if ( !asset )
        return true;

    auto acquired = dataManager.acquire(
        sicnu::data::AssetRef{ *assetId, asset->revision() },
        sicnu::data::AssetUse{ sicnu::data::LeaseKind::Edit,
                               QStringLiteral( "Vector edit session" ) } );
    if ( acquired )
    {
        // Hold the lease for the session: the RAII handle must outlive this
        // call or the one-editor-per-asset contract never applies and every
        // commit below reports no_edit_lease.
        m_editLeases[vlayer->id()] = acquired.take();
        // This layer becomes the edit owner; all other Display Layers of the
        // same asset become read-only.
        setAssetLayersReadOnly( *assetId, vlayer, true );
        return true;
    }

    if ( showConflictWarning )
    {
        QMessageBox::warning(
            this, tr( "Start Editing" ),
            tr( "%1 is being edited in another view.\n"
                "Commit or roll back that edit session before editing here." )
                .arg( vlayer->name() ) );
    }
    return false;
}

void QgisDesktopWindow::commitEditLease( QgsVectorLayer *vlayer )
{
    if ( !m_projectContext || !vlayer )
        return;

    const auto assetId = sicnu::data::AssetId::fromString(
        vlayer->customProperty( QStringLiteral( "sicnu/assetId" ) ).toString() );
    if ( !assetId )
        return;

    // Snapshot identity: a successful commitEdit emits assetChanged, which
    // may relocate (and destroy) this layer's Display Layer synchronously —
    // vlayer must not be touched after the call (review R16-D R1 P1).
    const QString layerId = vlayer->id();
    const QString layerName = vlayer->name();

    const bool committed =
        static_cast<bool>( m_projectContext->dataManager().commitEdit( *assetId ) );
    if ( !committed )
    {
        statusBar()->showMessage(
            tr( "Asset revision did not advance for %1 — other views may show "
                "stale data until the next change" )
                .arg( layerName ),
            5000 );
    }
    // The stored handle releases the data-layer lease either way; commitEdit
    // already consumed it on success (dropping it again is a no-op release).
    m_editLeases.erase( layerId );
    // The edit session ended; other Display Layers of the asset are editable
    // again, and a relocation deferred by the edit session can proceed.
    setAssetLayersReadOnly( *assetId, nullptr, false );
    if ( m_projectContext )
        m_projectContext->displayManager().retryPendingRelocations( *assetId );
}

void QgisDesktopWindow::rollbackEditLease( QgsVectorLayer *vlayer )
{
    if ( !m_projectContext || !vlayer )
        return;

    const auto assetId = sicnu::data::AssetId::fromString(
        vlayer->customProperty( QStringLiteral( "sicnu/assetId" ) ).toString() );
    if ( !assetId )
        return;

    ( void ) m_projectContext->dataManager().rollbackEdit( *assetId );
    m_editLeases.erase( vlayer->id() );
    setAssetLayersReadOnly( *assetId, nullptr, false );
    // Rollback emits no assetChanged (data unchanged on disk), so a
    // relocation deferred by the edit session would never retry on its own.
    m_projectContext->displayManager().retryPendingRelocations( *assetId );
}

void QgisDesktopWindow::releaseEditLeaseForLayer( const QString &qgisLayerId )
{
    // A removed layer cannot end its session through the normal slots: drop
    // the stored handle (releasing the data-layer lease) so the asset does
    // not stay locked against the next editor. Sibling Display Layers that
    // were marked read-only for the session become editable again (the
    // lease itself carries the asset id — the layer is going away).
    const auto it = m_editLeases.find( qgisLayerId );
    if ( it == m_editLeases.end() )
        return;
    const sicnu::data::AssetId assetId = it->second.assetId();
    m_editLeases.erase( it );
    if ( !assetId.isNull() && m_projectContext )
    {
        setAssetLayersReadOnly( assetId, nullptr, false );
        m_projectContext->displayManager().retryPendingRelocations( assetId );
    }
}
