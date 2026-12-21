// shortcut_editor_dialog.h — keyboard shortcut editor (GOAL 02 WP-D,
// session-resilience track). Lists the window's named, shortcut-bearing
// QActions; search, per-row rebind via QKeySequenceEdit, live conflict
// highlighting, restore-to-factory; persists to
// preferences/shortcuts/<action-objectName> (GOAL autonomy default 1) and
// applies to the live actions on accept.
//
// Authority note: CommandRegistry keeps owning canonical command shortcuts;
// this editor is the persistence/application layer for the menu/toolbar
// QAction population (DECISIONS D-014). The registry's own duplicate gate
// (test_shortcut_conflicts) is untouched.
#ifndef SICNU_APP_SESSION_SHORTCUT_EDITOR_DIALOG_H
#define SICNU_APP_SESSION_SHORTCUT_EDITOR_DIALOG_H

#include <QDialog>
#include <QKeySequence>
#include <QMap>

class QLabel;
class QLineEdit;
class QTableWidget;
class QKeySequenceEdit;

namespace sicnu::app::session
{

class ShortcutEditorDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit ShortcutEditorDialog( QWidget *parent = nullptr );

    /// Reads the persisted overrides (preferences/shortcuts/*) and applies
    /// them to the named QActions under @p window. Called once from the
    /// window constructor, after the menus exist. Exposed statically so the
    /// persistence round trip is testable without the dialog.
    static void applyPersistedShortcuts( QWidget *window );

    /// Persisted override for @p objectName (empty = none).
    static QString persistedShortcut( const QString &objectName );
    static void setPersistedShortcut( const QString &objectName,
                                      const QString &portableSequence );

    /// Number of rows currently flagged as conflicts (test seam).
    int conflictCount() const;

  private slots:
    void onFilterChanged( const QString &text );
    void onSequenceEdited();
    void onRestoreRow();
    void onRestoreAll();
    void onAccept();

  private:
    void populate();
    void refreshConflicts();
    /// Factory sequence of @p action, captured before any persisted
    /// override was applied (the shell snapshots it at construction).
    QKeySequence factorySequence( QAction *action ) const;

    struct Row
    {
      QAction *action = nullptr;
      QKeySequenceEdit *editor = nullptr;
      QPushButton *resetButton = nullptr;
    };
    Row *rowForEditor( QObject *editor );

    QLineEdit *m_filter = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_conflictLabel = nullptr;
    QPushButton *m_restoreAllButton = nullptr;
    /// factory objectName → sequence, snapshotted at shell construction.
    QMap<QString, QKeySequence> m_factoryShortcuts;
    QList<Row> m_rows;
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_SHORTCUT_EDITOR_DIALOG_H
