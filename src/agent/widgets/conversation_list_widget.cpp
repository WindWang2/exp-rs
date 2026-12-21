// conversation_list_widget.cpp — see conversation_list_widget.h.
#include "agent/widgets/conversation_list_widget.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace sicnu::agent
{
namespace
{

QString rowText( const runtime::ConversationSummary &summary )
{
    const QString mode = summary.restoreMode.isEmpty()
                             ? QStringLiteral( "?" )
                             : summary.restoreMode;
    return QStringLiteral( "%1 · %2 · %3 · %4 KiB" )
        .arg( summary.conversationId.left( 13 ),
              summary.status.isEmpty() ? QStringLiteral( "?" ) : summary.status,
              mode,
              QString::number( summary.sizeBytes / 1024 ) );
}

} // namespace

ConversationListWidget::ConversationListWidget( QWidget *parent )
    : QWidget( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 0, 0, 0, 0 );

    auto *hint = new QLabel( tr( "Stored conversations of this project. Branching derives a NEW "
                                 "conversation from the selected checkpoint; the original is never rewritten." ),
                             this );
    hint->setWordWrap( true );
    layout->addWidget( hint );

    m_list = new QListWidget( this );
    m_list->setObjectName( QStringLiteral( "conversationListWidget" ) );
    m_list->setSelectionMode( QAbstractItemView::SingleSelection );
    layout->addWidget( m_list, 1 );

    auto *branchRow = new QHBoxLayout();
    auto *branchLabel = new QLabel( tr( "Branch from message" ), this );
    branchRow->addWidget( branchLabel );
    m_messageCombo = new QComboBox( this );
    m_messageCombo->setObjectName( QStringLiteral( "conversationMessageCombo" ) );
    branchRow->addWidget( m_messageCombo, 1 );
    layout->addLayout( branchRow );

    auto *buttons = new QHBoxLayout();
    m_restoreButton = new QPushButton( tr( "Restore" ), this );
    m_restoreButton->setObjectName( QStringLiteral( "conversationRestoreButton" ) );
    buttons->addWidget( m_restoreButton );
    m_forkButton = new QPushButton( tr( "Branch" ), this );
    m_forkButton->setObjectName( QStringLiteral( "conversationForkButton" ) );
    buttons->addWidget( m_forkButton );
    m_exportMarkdownButton = new QPushButton( tr( "Export Markdown" ), this );
    m_exportMarkdownButton->setObjectName( QStringLiteral( "conversationExportMarkdownButton" ) );
    buttons->addWidget( m_exportMarkdownButton );
    m_exportJsonButton = new QPushButton( tr( "Export JSON" ), this );
    m_exportJsonButton->setObjectName( QStringLiteral( "conversationExportJsonButton" ) );
    buttons->addWidget( m_exportJsonButton );
    buttons->addStretch( 1 );
    layout->addLayout( buttons );

    connect( m_list, &QListWidget::itemDoubleClicked, this,
             [this]( QListWidgetItem * ) { restoreSelected(); } );
    connect( m_list, &QListWidget::itemSelectionChanged, this,
             [this]
             {
               refreshMessages();
               updateButtons();
             } );
    connect( m_restoreButton, &QPushButton::clicked, this, &ConversationListWidget::restoreSelected );
    connect( m_forkButton, &QPushButton::clicked, this, &ConversationListWidget::forkSelected );
    connect( m_exportMarkdownButton, &QPushButton::clicked, this,
             &ConversationListWidget::exportSelectedMarkdown );
    connect( m_exportJsonButton, &QPushButton::clicked, this,
             &ConversationListWidget::exportSelectedJson );
    updateButtons();
}

void ConversationListWidget::setStore( const runtime::ConversationCheckpointStore &store )
{
    m_store = store;
    m_hasStore = true;
    refresh();
}

void ConversationListWidget::setProjectId( const QString &projectId )
{
    m_projectId = projectId;
    refresh();
}

void ConversationListWidget::setActiveConversation( const QString &conversationId )
{
    m_activeConversationId = conversationId;
    for ( int row = 0; row < m_list->count(); ++row )
    {
        QListWidgetItem *item = m_list->item( row );
        const QString id = item->data( Qt::UserRole ).toString();
        item->setText( rowText( m_list->item( row )->data( Qt::UserRole + 1 )
                                   .value<runtime::ConversationSummary>() )
                       + ( id == m_activeConversationId ? QStringLiteral( "  ●" ) : QString() ) );
    }
}

void ConversationListWidget::refresh()
{
    m_list->clear();
    m_messageCombo->clear();
    if ( !m_hasStore )
    {
        updateButtons();
        return;
    }
    const QList<runtime::ConversationSummary> summaries = m_store.listConversations( m_projectId );
    for ( const runtime::ConversationSummary &summary : summaries )
    {
        auto *item = new QListWidgetItem( rowText( summary ), m_list );
        item->setData( Qt::UserRole, summary.conversationId );
        item->setData( Qt::UserRole + 1, QVariant::fromValue( summary ) );
        if ( summary.conversationId == m_activeConversationId )
            item->setText( item->text() + QStringLiteral( "  ●" ) );
        if ( summary.status != QLatin1String( "completed" ) )
            item->setFlags( item->flags() & ~Qt::ItemIsEnabled );
    }
    refreshMessages();
    updateButtons();
}

QString ConversationListWidget::selectedConversationId() const
{
    QListWidgetItem *item = m_list->currentItem();
    return item ? item->data( Qt::UserRole ).toString() : QString();
}

QString ConversationListWidget::selectedMessageId() const
{
    return m_messageCombo->currentData().toString();
}

void ConversationListWidget::refreshMessages()
{
    m_messageCombo->clear();
    m_messageCombo->addItem( tr( "Latest checkpoint" ), QString() );
    const QString conversationId = selectedConversationId();
    if ( conversationId.isEmpty() || !m_hasStore )
        return;
    const QList<runtime::ConversationMessageSummary> messages =
        m_store.listMessages( m_projectId, conversationId );
    for ( const runtime::ConversationMessageSummary &message : messages )
    {
        m_messageCombo->addItem(
            QStringLiteral( "%1: %2" ).arg( message.role, message.preview ), message.id );
    }
}

void ConversationListWidget::updateButtons()
{
    const bool enabled = !selectedConversationId().isEmpty() && m_hasStore;
    m_restoreButton->setEnabled( enabled );
    m_forkButton->setEnabled( enabled );
    m_exportMarkdownButton->setEnabled( enabled );
    m_exportJsonButton->setEnabled( enabled );
}

void ConversationListWidget::restoreSelected()
{
    const QString conversationId = selectedConversationId();
    if ( conversationId.isEmpty() || !m_hasStore )
        return;
    emit restoreRequested( conversationId );
}

void ConversationListWidget::forkSelected()
{
    const QString conversationId = selectedConversationId();
    if ( conversationId.isEmpty() || !m_hasStore )
        return;
    emit forkRequested( conversationId, selectedMessageId() );
}

void ConversationListWidget::exportSelectedMarkdown()
{
    const QString conversationId = selectedConversationId();
    if ( conversationId.isEmpty() || !m_hasStore )
        return;
    const auto result =
        m_store.exportConversation( m_projectId, conversationId, /*markdown=*/true );
    if ( !result )
    {
        emit actionNotice( tr( "Export refused: %1" ).arg( result.error ) );
        return;
    }
    emit exportRequested( conversationId, /*markdown=*/true, result.payload );
}

void ConversationListWidget::exportSelectedJson()
{
    const QString conversationId = selectedConversationId();
    if ( conversationId.isEmpty() || !m_hasStore )
        return;
    const auto result =
        m_store.exportConversation( m_projectId, conversationId, /*markdown=*/false );
    if ( !result )
    {
        emit actionNotice( tr( "Export refused: %1" ).arg( result.error ) );
        return;
    }
    emit exportRequested( conversationId, /*markdown=*/false, result.payload );
}

} // namespace sicnu::agent
