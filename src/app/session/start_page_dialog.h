// start_page_dialog.h — startup start page (GOAL 02 WP-C,
// session-resilience track). Four entries: 新建工程 / 打开工程 / 最近工程 /
// 快速体检. The dialog is a pure chooser: it emits signals and lets the
// shell route them through its own slots (single code path per capability —
// ui-architecture §1); it opens nothing itself. Recent entries come from
// the Qt-free RecentProjects store with read-time missing marks; pinned
// entries are listed first.
#ifndef SICNU_APP_SESSION_START_PAGE_DIALOG_H
#define SICNU_APP_SESSION_START_PAGE_DIALOG_H

#include <QDialog>

#include <string>
#include <vector>

#include "app/session/recent_projects.h"

class QListWidget;
class QListWidgetItem;
class QLabel;

namespace sicnu::app::session
{

class StartPageDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit StartPageDialog( QWidget *parent = nullptr );

    /// The path the user picked from the 最近工程 list (empty unless
    /// projectChosen fired).
    QString chosenProjectPath() const { return m_chosenProjectPath; }

  signals:
    /// 新建工程 → shell routes through its own new-project slot.
    void newProjectRequested();
    /// 打开工程 → shell routes through its own open slot.
    void openProjectRequested();
    /// 快速体检 → shell shows/raises the Data Doctor dock.
    void quickCheckupRequested();
    /// A recent entry was activated (missing entries cannot fire).
    void projectChosen( const QString &projectPath );

  private slots:
    void onRecentActivated( QListWidgetItem *item );

  private:
    QString m_chosenProjectPath;
    QListWidget *m_recentList = nullptr;
    QLabel *m_recentHint = nullptr;
    std::vector<RecentProjectEntry> m_entries;
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_START_PAGE_DIALOG_H
