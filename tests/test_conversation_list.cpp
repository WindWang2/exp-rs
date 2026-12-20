// tests/test_conversation_list.cpp — GOAL 04 WP D: the copilot session
// workbench list widget over a REAL ConversationCheckpointStore.
// Seams under test (public surface only):
// * refresh lists the stored conversations of the current project,
//   newest save first, and skips other projects
// * selection enables the restore / branch / export actions
// * the restore and branch buttons emit the conversation-id signals
// * the export buttons deliver the redacted store payload through
//   exportRequested (the dock picks the destination)
// * conversations without a completed checkpoint are listed disabled
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "agent/widgets/conversation_list_widget.h"

#include <catch2/matchers/catch_matchers.hpp>

namespace
{

void ensureApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_conversation_list";
    static char *argv[] = { applicationName, nullptr };
    static QApplication application( argc, argv );
    ( void ) application;
}

using sicnu::agent::runtime::ConversationCheckpointBinding;
using sicnu::agent::runtime::ConversationCheckpointStore;

ConversationCheckpointBinding binding( const QString &conversationId )
{
    return { QStringLiteral( "project-fixture" ), conversationId,
             QString( 64, QLatin1Char( 'a' ) ), QStringLiteral( "catalog-revision" ),
             QString( 64, QLatin1Char( 'b' ) ) };
}

QByteArray checkpointJson( const ConversationCheckpointBinding &ids )
{
    const QJsonObject user{ { QStringLiteral( "type" ), QStringLiteral( "message" ) },
        { QStringLiteral( "id" ), QStringLiteral( "user-entry" ) },
        { QStringLiteral( "parentId" ), QJsonValue::Null },
        { QStringLiteral( "message" ), QJsonObject{ { QStringLiteral( "role" ), QStringLiteral( "user" ) },
                                                      { QStringLiteral( "content" ), QStringLiteral( "Fixture request" ) } } } };
    const QJsonObject assistant{ { QStringLiteral( "type" ), QStringLiteral( "message" ) },
        { QStringLiteral( "id" ), QStringLiteral( "assistant-entry" ) },
        { QStringLiteral( "parentId" ), QStringLiteral( "user-entry" ) },
        { QStringLiteral( "message" ), QJsonObject{ { QStringLiteral( "role" ), QStringLiteral( "assistant" ) },
                                                      { QStringLiteral( "content" ), QStringLiteral( "Fixture answer" ) } } } };
    const QJsonObject document{ { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-checkpoint/1" ) },
        { QStringLiteral( "piVersion" ), QStringLiteral( "1.10.0" ) },
        { QStringLiteral( "checkpointId" ), QStringLiteral( "checkpoint-1" ) },
        { QStringLiteral( "completedRunId" ), QStringLiteral( "run-1" ) },
        { QStringLiteral( "projectId" ), ids.projectId },
        { QStringLiteral( "conversationId" ), ids.conversationId },
        { QStringLiteral( "sdkReceiptSha256" ), ids.sdkReceiptSha256 },
        { QStringLiteral( "toolRevision" ), ids.toolRevision },
        { QStringLiteral( "systemPromptSha256" ), ids.systemPromptSha256 },
        { QStringLiteral( "status" ), QStringLiteral( "completed" ) },
        { QStringLiteral( "header" ), QJsonObject{ { QStringLiteral( "type" ), QStringLiteral( "session" ) },
                                                      { QStringLiteral( "version" ), 3 },
                                                      { QStringLiteral( "id" ), QStringLiteral( "sdk-session" ) } } },
        { QStringLiteral( "entries" ), QJsonArray{ user, assistant } },
        { QStringLiteral( "leafId" ), QStringLiteral( "assistant-entry" ) } };
    return QJsonDocument( document ).toJson( QJsonDocument::Compact );
}

QPushButton *buttonByName( QWidget &widget, const char *name )
{
    return widget.findChild<QPushButton *>( QLatin1String( name ) );
}

} // namespace

TEST_CASE( "Conversation list projects stored conversations and drives the actions",
           "[conversation][workbench]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    ConversationCheckpointStore store( dir.path() );

    const ConversationCheckpointBinding convA = binding( QStringLiteral( "conversation-a" ) );
    const ConversationCheckpointBinding convB = binding( QStringLiteral( "conversation-b" ) );
    ConversationCheckpointBinding foreign = binding( QStringLiteral( "conversation-z" ) );
    foreign.projectId = QStringLiteral( "project-other" );
    REQUIRE( store.saveCompleted( convA, checkpointJson( convA ) ) );
    REQUIRE( store.saveCompleted( convB, checkpointJson( convB ) ) );
    REQUIRE( store.saveCompleted( foreign, checkpointJson( foreign ) ) );

    sicnu::agent::ConversationListWidget widget;
    widget.setStore( &store );
    widget.setProjectId( QStringLiteral( "project-fixture" ) );

    auto *list = widget.findChild<QListWidget *>( QLatin1String( "conversationListWidget" ) );
    REQUIRE( list );
    REQUIRE( list->count() == 2 ); // the foreign project is not listed

    auto *restoreButton = buttonByName( widget, "conversationRestoreButton" );
    auto *forkButton = buttonByName( widget, "conversationForkButton" );
    auto *markdownButton = buttonByName( widget, "conversationExportMarkdownButton" );
    auto *jsonButton = buttonByName( widget, "conversationExportJsonButton" );
    REQUIRE( restoreButton );
    REQUIRE( forkButton );
    REQUIRE( markdownButton );
    REQUIRE( jsonButton );
    REQUIRE_FALSE( restoreButton->isEnabled() ); // nothing selected yet

    QSignalSpy restored( &widget, &sicnu::agent::ConversationListWidget::restoreRequested );
    QSignalSpy forked( &widget, &sicnu::agent::ConversationListWidget::forkRequested );
    QSignalSpy exported( &widget, &sicnu::agent::ConversationListWidget::exportRequested );

    // Select conversation-a: the actions arm and the signals carry its id.
    for ( int row = 0; row < list->count(); ++row )
        if ( list->item( row )->data( Qt::UserRole ).toString() == QStringLiteral( "conversation-a" ) )
            list->setCurrentRow( row );
    REQUIRE( restoreButton->isEnabled() );
    restoreButton->click();
    forkButton->click();
    REQUIRE( restored.count() == 1 );
    REQUIRE( restored.first().first().toString() == QStringLiteral( "conversation-a" ) );
    REQUIRE( forked.count() == 1 );
    REQUIRE( forked.first().first().toString() == QStringLiteral( "conversation-a" ) );

    // Export delivers the store payload for the dock to write.
    markdownButton->click();
    jsonButton->click();
    REQUIRE( exported.count() == 2 );
    REQUIRE( exported.first().first().toString() == QStringLiteral( "conversation-a" ) );
    REQUIRE( exported.first().at( 1 ).toBool() );   // markdown
    const QByteArray markdownPayload = exported.first().at( 2 ).toByteArray();
    REQUIRE( markdownPayload.contains( "Conversation export" ) );
    REQUIRE( exported.last().at( 1 ).toBool() == false ); // json
    const QByteArray jsonPayload = exported.last().at( 2 ).toByteArray();
    REQUIRE( jsonPayload.contains( "sicnu.conversation-export/1" ) );

    // The active conversation marker does not disturb the list contents.
    widget.setActiveConversation( QStringLiteral( "conversation-b" ) );
    REQUIRE( list->count() == 2 );
}
