// conversation_list_widget.h — copilot session workbench list (GOAL 04
// WP D). One row per stored conversation of the current project: restore
// entry, branch (fork into a NEW conversation — the original is never
// rewritten) and export (Markdown / JSON, payload delivered through the
// exportRequested signal; the dock routes it to an operator-chosen file —
// GOAL autonomy default 5). The widget is a thin shell over
// ConversationCheckpointStore; no checkpoint semantics live here.
#ifndef SICNU_AGENT_WIDGETS_CONVERSATION_LIST_WIDGET_H
#define SICNU_AGENT_WIDGETS_CONVERSATION_LIST_WIDGET_H

#include <QWidget>

#include "agent/runtime/conversation_checkpoint_store.h"

class QComboBox;
class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace sicnu::agent
{

class ConversationListWidget : public QWidget
{
    Q_OBJECT

  public:
    explicit ConversationListWidget( QWidget *parent = nullptr );

    /// The dock's checkpointStore() is a value factory (the store is a
    /// stateless directory handle) — the widget keeps its own copy.
    void setStore( const runtime::ConversationCheckpointStore &store );
    /// The project whose conversations are listed. Empty = unsaved project
    /// (dock-lifetime identity). Triggers refresh().
    void setProjectId( const QString &projectId );
    /// Marks the row for @p conversationId as the active conversation.
    void setActiveConversation( const QString &conversationId );

    /// Re-lists the store. Public for the offscreen test.
    void refresh();

  signals:
    /// Restore entry: the dock switches its conversation identity to
    /// @p conversationId and runs its existing restore flow.
    void restoreRequested( const QString &conversationId );
    /// Branch: the dock generates a new conversation id and calls the
    /// store's fork; @p sourceConversationId is the selected conversation and
    /// @p messageId is the selected branch anchor (empty = latest checkpoint).
    void forkRequested( const QString &sourceConversationId, const QString &messageId );
    /// Export: @p markdown selects Markdown (true) or JSON (false); the
    /// payload bytes are delivered for the dock to write to the
    /// operator-chosen path.
    void exportRequested( const QString &conversationId, bool markdown,
                          const QByteArray &payload );
    /// Human-readable action outcome (fork committed, export refused, …)
    /// for the dock's inline status surface.
    void actionNotice( const QString &message );

  private slots:
    void restoreSelected();
    void forkSelected();
    void exportSelectedMarkdown();
    void exportSelectedJson();

  private:
    QString selectedConversationId() const;
    QString selectedMessageId() const;
    void refreshMessages();
    void updateButtons();

    runtime::ConversationCheckpointStore m_store{ QStringLiteral( "/" ) }; // stateless directory handle
    bool m_hasStore = false;
    QString m_projectId;
    QString m_activeConversationId;
    QListWidget *m_list = nullptr;
    QComboBox *m_messageCombo = nullptr;
    QPushButton *m_restoreButton = nullptr;
    QPushButton *m_forkButton = nullptr;
    QPushButton *m_exportMarkdownButton = nullptr;
    QPushButton *m_exportJsonButton = nullptr;
};

} // namespace sicnu::agent

#endif // SICNU_AGENT_WIDGETS_CONVERSATION_LIST_WIDGET_H
