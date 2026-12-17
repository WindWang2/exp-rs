/***************************************************************************
  app/dialogs/notification_center_dialog.h — Notification Center panel
  (GOAL 02 WP A).

  Thin Qt shell over the Qt-free NotificationStore (sicnu.notification/1):
  * one row per alert (source · severity · title · detail · time), newest
    first, filtered by source/severity/unacknowledged;
  * acknowledge selected / acknowledge-all / clear acknowledged;
  * the Task Center failed-terminal source is wired here (DECISIONS D-009):
    the dock is constructed once with the main window and keeps receiving
    taskUpdated while hidden, so failures land in the history even when the
    panel is closed;
  * the only writes are notification rows the user (or an alert source)
    produced — no kernel state (ui-architecture §2 panel ownership).
 ***************************************************************************/

#ifndef SICNU_APP_NOTIFICATION_CENTER_DIALOG_H
#define SICNU_APP_NOTIFICATION_CENTER_DIALOG_H

#include <QWidget>

#include <functional>
#include <memory>
#include <string>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTimer;
class QTreeWidget;

namespace sicnu
{
struct AlgorithmTaskInfo;
}

namespace sicnu::app
{

class NotificationCenterDialog : public QWidget
{
    Q_OBJECT

  public:
    explicit NotificationCenterDialog( QWidget *parent = nullptr );
    ~NotificationCenterDialog() override;

    /// Resolves the governance DB path the history should follow (called on
    /// every refresh; empty = keep the current store). Wired by the dock
    /// creator so the panel stays decoupled from ProjectContext.
    void setStorePathProvider( std::function<std::string()> provider );

    /// Re-reads the store path (re-opens when it changed) and repopulates
    /// the list. Public for the offscreen dialog test, like the
    /// observability panel's refreshForTests().
    void refreshForTests();

  protected:
    /// Poll only while visible — same "hidden panels cost nothing" rule as
    /// the observability panel (ui-architecture §36/§38; review R2-14/R3-4).
    void showEvent( QShowEvent *event ) override;
    void hideEvent( QHideEvent *event ) override;

  signals:
    /// Emitted after the user (or a bulk action) changed acknowledgement
    /// state — the dock creator surfaces it on the status bar.
    void notificationActionFeedback( const QString &message );

  public slots:
    /// Task Center failed-terminal source (GOAL source #4). Public so the
    /// dialog test can drive it without touching the TaskCenter singleton.
    void onTaskUpdated( const sicnu::AlgorithmTaskInfo &info );

  private slots:
    void refresh();
    void acknowledgeSelected();
    void acknowledgeAll();
    void clearAcknowledged();
    /// GOAL 02 WP-B: assembles the one-shot support bundle behind a
    /// file dialog (the only write target is the operator-chosen path;
    /// never uploaded).
    void createSupportBundle();

  private:
    void rebuildSourceFilter();
    QString currentSourceFilter() const;
    QString currentSeverityFilter() const;

    QComboBox *m_sourceFilter = nullptr;
    QComboBox *m_severityFilter = nullptr;
    QCheckBox *m_unacknowledgedOnly = nullptr;
    QLabel *m_countLabel = nullptr;
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_acknowledgeButton = nullptr;
    QPushButton *m_acknowledgeAllButton = nullptr;
    QPushButton *m_clearButton = nullptr;
    QPushButton *m_bundleButton = nullptr;
    QTimer *m_refreshTimer = nullptr;
    std::function<std::string()> m_storePathProvider;
};

} // namespace sicnu::app

#endif // SICNU_APP_NOTIFICATION_CENTER_DIALOG_H
