// tests/test_conversation_fork_export.cpp — GOAL 04 WP D: the fork/export
// store seam (ConversationCheckpointStore additions).
// Seams under test (public surface only):
// * forkConversation derives a NEW conversation file with the same history;
//   the source bytes are never rewritten (byte-for-byte verified)
// * a forked conversation loads through its own binding
// * refusals: missing source, same-id fork, interrupted (unacknowledged)
//   checkpoint → checkpoint_interruption_pending (branch from the most
//   recent valid checkpoint instead — GOAL autonomy default 2)
// * exportConversation produces both sicnu.conversation-export/1 forms from
//   the same document; credential-like keys are redacted and machine-absolute
//   paths reduced to basenames while URL schemes are preserved
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>

#include "agent/runtime/conversation_checkpoint_store.h"

namespace
{

void application()
{
    if ( QCoreApplication::instance() )
        return;
    static int argc = 1;
    static char name[] = "test_conversation_fork_export";
    static char *argv[] = { name, nullptr };
    new QCoreApplication( argc, argv );
}

using sicnu::agent::runtime::ConversationCheckpointBinding;
using sicnu::agent::runtime::ConversationCheckpointStore;

ConversationCheckpointBinding binding( const QString &conversationId )
{
    return { QStringLiteral( "project-fixture" ), conversationId,
             QString( 64, QLatin1Char( 'a' ) ), QStringLiteral( "catalog-revision" ),
             QString( 64, QLatin1Char( 'b' ) ) };
}

QByteArray checkpointJson( const ConversationCheckpointBinding &ids,
                           const QString &assistantText = QStringLiteral( "Fixture answer" ),
                           bool includeSensitive = false )
{
    QJsonArray content{ QJsonObject{ { QStringLiteral( "type" ), QStringLiteral( "text" ) },
        { QStringLiteral( "text" ), assistantText } } };
    if ( includeSensitive )
        content.append( QJsonObject{ { QStringLiteral( "type" ), QStringLiteral( "tool_call" ) },
            { QStringLiteral( "api_key" ), QStringLiteral( "sk-secret-4242" ) },
            { QStringLiteral( "privateKey" ), QStringLiteral( "-----BEGIN RSA…" ) },
            { QStringLiteral( "workspacePath" ), QStringLiteral( "/home/kevin/raster/scene.tif" ) },
            { QStringLiteral( "url" ), QStringLiteral( "https://example.com/data.tif" ) } } );
    const QJsonObject user{ { QStringLiteral( "type" ), QStringLiteral( "message" ) },
        { QStringLiteral( "id" ), QStringLiteral( "user-entry" ) },
        { QStringLiteral( "parentId" ), QJsonValue::Null },
        { QStringLiteral( "message" ), QJsonObject{ { QStringLiteral( "role" ), QStringLiteral( "user" ) },
                                                      { QStringLiteral( "content" ), QStringLiteral( "Fixture request" ) } } } };
    const QJsonObject assistant{ { QStringLiteral( "type" ), QStringLiteral( "message" ) },
        { QStringLiteral( "id" ), QStringLiteral( "assistant-entry" ) },
        { QStringLiteral( "parentId" ), QStringLiteral( "user-entry" ) },
        { QStringLiteral( "message" ), QJsonObject{ { QStringLiteral( "role" ), QStringLiteral( "assistant" ) },
                                                      { QStringLiteral( "content" ), content } } } };
    const QJsonObject document{ { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-checkpoint/1" ) },
        { QStringLiteral( "piVersion" ), QStringLiteral( "1.11.0" ) },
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

QString findFile( const QString &root, const QString &conversationId )
{
    const auto files =
        QDir( root ).entryList( { QStringLiteral( "*.conversation.json" ) }, QDir::Files );
    for ( const QString &file : files )
    {
        QFile handle( QDir( root ).filePath( file ) );
        if ( !handle.open( QIODevice::ReadOnly ) )
            continue;
        const QJsonObject envelope =
            QJsonDocument::fromJson( handle.readAll() ).object();
        if ( envelope.value( QStringLiteral( "conversationId" ) ).toString()
             == conversationId )
            return QDir( root ).filePath( file );
    }
    return {};
}

QByteArray readAllBytes( const QString &path )
{
    QFile handle( path );
    REQUIRE( handle.open( QIODevice::ReadOnly ) );
    return handle.readAll();
}

} // namespace

TEST_CASE( "Fork derives a new conversation file without rewriting the source",
           "[conversation][fork]" )
{
    application();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    ConversationCheckpointStore store( dir.path() );

    const ConversationCheckpointBinding source = binding( QStringLiteral( "conversation-a" ) );
    REQUIRE( store.saveCompleted( source, checkpointJson( source ) ) );
    const QString sourcePath = findFile( dir.path(), QStringLiteral( "conversation-a" ) );
    REQUIRE( !sourcePath.isEmpty() );
    const QByteArray before = readAllBytes( sourcePath );

    const auto fork = store.forkConversation( QStringLiteral( "project-fixture" ),
                                              QStringLiteral( "conversation-a" ),
                                              QStringLiteral( "conversation-fork" ) );
    REQUIRE( fork.error.isEmpty() );
    REQUIRE( fork.committed );
    REQUIRE( fork.newConversationId == QStringLiteral( "conversation-fork" ) );

    // Byte-for-byte: the original is never rewritten.
    REQUIRE( readAllBytes( sourcePath ) == before );

    // The fork lists as its own conversation and loads through its own
    // binding with the shared history and the rewritten conversation id.
    const auto loaded = store.load( binding( QStringLiteral( "conversation-fork" ) ) );
    REQUIRE( loaded.error.isEmpty() );
    REQUIRE( loaded.found );
    const QJsonObject checkpoint =
        QJsonDocument::fromJson( loaded.checkpointJson ).object();
    REQUIRE( checkpoint.value( QStringLiteral( "conversationId" ) ).toString()
             == QStringLiteral( "conversation-fork" ) );
    REQUIRE( checkpoint.value( QStringLiteral( "entries" ) ).toArray().size() == 2 );

    // Refusals.
    REQUIRE( store.forkConversation( QStringLiteral( "project-fixture" ),
                                     QStringLiteral( "conversation-missing" ),
                                     QStringLiteral( "conversation-x" ) )
                 .error
             == QStringLiteral( "checkpoint_not_found" ) );
    REQUIRE( store.forkConversation( QStringLiteral( "project-fixture" ),
                                     QStringLiteral( "conversation-a" ),
                                     QStringLiteral( "conversation-a" ) )
                 .error
             == QStringLiteral( "checkpoint_fork_same_conversation" ) );
    // Interrupted (unacknowledged) checkpoints refuse — branch from the most
    // recent valid checkpoint instead (GOAL autonomy default 2).
    REQUIRE( store.markRunStarted( source, QStringLiteral( "run-2" ) ) );
    REQUIRE( store.forkConversation( QStringLiteral( "project-fixture" ),
                                     QStringLiteral( "conversation-a" ),
                                     QStringLiteral( "conversation-y" ) )
                 .error
             == QStringLiteral( "checkpoint_interruption_pending" ) );
}

TEST_CASE( "Export produces redacted Markdown and JSON from the same document",
           "[conversation][export]" )
{
    application();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    ConversationCheckpointStore store( dir.path() );

    const ConversationCheckpointBinding source = binding( QStringLiteral( "conversation-a" ) );
    REQUIRE( store.saveCompleted(
        source,
        checkpointJson( source,
                        QStringLiteral( "Service https://host.example/data/scene.tif and "
                                        "/home/kevin/scratch/out.png done.\n"
                                        "## injected heading\n```\nstill message text\n```" ),
                        /*includeSensitive=*/true ) ) );

    const auto markdown =
        store.exportConversation( QStringLiteral( "project-fixture" ),
                                  QStringLiteral( "conversation-a" ), /*markdown=*/true );
    REQUIRE( markdown.error.isEmpty() );
    const QString markdownText = QString::fromUtf8( markdown.payload );
    REQUIRE( markdownText.contains( QStringLiteral( "sicnu.conversation-export/1" ) ) );
    REQUIRE( markdownText.contains( QStringLiteral( "## user" ) ) );
    REQUIRE( markdownText.contains( QStringLiteral( "## assistant" ) ) );
    REQUIRE( markdownText.contains( QStringLiteral( "Fixture request" ) ) );
    // The assistant text cites a nested URL and an absolute path; the URL
    // must survive whole while the path reduces to its basename (review
    // 2-P2-3 — the pre-fix scrub mangled "https://host/data/x" into
    // "https://hostx").
    REQUIRE( markdownText.contains(
        QStringLiteral( "Service https://host.example/data/scene.tif and out.png done." ) ) );
    REQUIRE_FALSE( markdownText.contains( QStringLiteral( "/home/kevin" ) ) );
    // Body content is fenced as data: a message heading/code fence cannot
    // forge the archive's own Markdown structure (review #2 P3). The fence
    // is four backticks because the body itself contains a three-backtick
    // run.
    REQUIRE( markdownText.contains( QStringLiteral( "````\nService " ) ) );
    REQUIRE( markdownText.contains( QStringLiteral( "## injected heading\n```\n"
                                                    "still message text\n```\n````" ) ) );

    const auto json = store.exportConversation( QStringLiteral( "project-fixture" ),
                                                QStringLiteral( "conversation-a" ),
                                                /*markdown=*/false );
    REQUIRE( json.error.isEmpty() );
    const QJsonObject document =
        QJsonDocument::fromJson( json.payload ).object();
    REQUIRE( document.value( QStringLiteral( "schema" ) ).toString()
             == QStringLiteral( "sicnu.conversation-export/1" ) );
    REQUIRE( document.value( QStringLiteral( "format" ) ).toString() == QStringLiteral( "json" ) );
    REQUIRE( document.value( QStringLiteral( "checkpoint" ) ).isObject() );

    // Redaction: credential keys are masked and machine paths reduced to
    // their basenames in BOTH forms. The mask marker itself only appears in
    // the JSON form — Markdown renders message text only, so the redacted
    // tool block is not rendered at all (its secret never appears either).
    const QByteArray markdownBytes = markdown.payload;
    const QByteArray jsonBytes = json.payload;
    for ( const QByteArray *payload : { &markdownBytes, &jsonBytes } )
    {
        REQUIRE_FALSE( payload->contains( "sk-secret-4242" ) );
        REQUIRE_FALSE( payload->contains( "/home/kevin" ) );
        REQUIRE( payload->contains( "scene.tif" ) );
    }
    // The URL rides the tool_call block, which only the JSON form carries —
    // and it must survive the scrub with its scheme intact.
    REQUIRE( jsonBytes.contains( "[redacted]" ) );
    REQUIRE( jsonBytes.contains( "https://example.com/data.tif" ) );
    // The camelCase credential key is redacted like its snake_case form
    // (review 2-P2-1) — the whole RSA armor would otherwise ride the export.
    REQUIRE_FALSE( jsonBytes.contains( "BEGIN RSA" ) );
    // The nested URL in the message text survives in the JSON form too, and
    // the embedded machine path kept only its basename in both forms.
    REQUIRE( jsonBytes.contains( "https://host.example/data/scene.tif" ) );
    REQUIRE( jsonBytes.contains( "and out.png done." ) );
    REQUIRE_FALSE( jsonBytes.contains( "/home/kevin" ) );

    // Refusals: missing conversation; a foreign project+conversation pair
    // resolves to a different (nonexistent) storage file.
    REQUIRE( store.exportConversation( QStringLiteral( "project-fixture" ),
                                       QStringLiteral( "conversation-missing" ), false )
                 .error
             == QStringLiteral( "checkpoint_not_found" ) );
    REQUIRE( store.exportConversation( QStringLiteral( "project-other" ),
                                       QStringLiteral( "conversation-a" ), false )
                 .error
             == QStringLiteral( "checkpoint_not_found" ) );
}

TEST_CASE( "Message-anchored fork retains only the selected ancestor chain",
           "[conversation][fork][message]" )
{
    application();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    ConversationCheckpointStore store( dir.path() );

    const ConversationCheckpointBinding source = binding( QStringLiteral( "conversation-a" ) );
    QJsonObject document = QJsonDocument::fromJson( checkpointJson( source ) ).object();
    QJsonArray entries = document.value( QStringLiteral( "entries" ) ).toArray();
    entries.append( QJsonObject{ { QStringLiteral( "type" ), QStringLiteral( "message" ) },
        { QStringLiteral( "id" ), QStringLiteral( "side-entry" ) },
        { QStringLiteral( "parentId" ), QStringLiteral( "user-entry" ) },
        { QStringLiteral( "message" ), QJsonObject{ { QStringLiteral( "role" ), QStringLiteral( "assistant" ) },
                                                      { QStringLiteral( "content" ), QStringLiteral( "Side branch" ) } } } } );
    document.insert( QStringLiteral( "entries" ), entries );
    REQUIRE( store.saveCompleted( source, QJsonDocument( document ).toJson( QJsonDocument::Compact ) ) );
    const QString sourcePath = findFile( dir.path(), QStringLiteral( "conversation-a" ) );
    REQUIRE( !sourcePath.isEmpty() );
    const QByteArray before = readAllBytes( sourcePath );

    const QList<sicnu::agent::runtime::ConversationMessageSummary> messages =
        store.listMessages( QStringLiteral( "project-fixture" ), QStringLiteral( "conversation-a" ) );
    REQUIRE( messages.size() == 2 );
    REQUIRE( messages[0].id == QStringLiteral( "user-entry" ) );
    REQUIRE( messages[1].id == QStringLiteral( "assistant-entry" ) );

    const auto fork = store.forkConversation( QStringLiteral( "project-fixture" ),
                                              QStringLiteral( "conversation-a" ),
                                              QStringLiteral( "conversation-from-user" ),
                                              QStringLiteral( "user-entry" ) );
    REQUIRE( fork.error.isEmpty() );
    REQUIRE( fork.committed );
    REQUIRE( readAllBytes( sourcePath ) == before );

    const auto loaded = store.load( binding( QStringLiteral( "conversation-from-user" ) ) );
    REQUIRE( loaded.error.isEmpty() );
    REQUIRE( loaded.found );
    const QJsonObject checkpoint = QJsonDocument::fromJson( loaded.checkpointJson ).object();
    REQUIRE( checkpoint.value( QStringLiteral( "leafId" ) ).toString()
             == QStringLiteral( "user-entry" ) );
    REQUIRE( checkpoint.value( QStringLiteral( "entries" ) ).toArray().size() == 1 );
    REQUIRE( checkpoint.value( QStringLiteral( "entries" ) ).toArray()[0]
                 .toObject().value( QStringLiteral( "id" ) ).toString()
             == QStringLiteral( "user-entry" ) );

    // An off-chain/unknown anchor refuses instead of silently branching from
    // the leaf — the UI directs the operator to the most recent valid one.
    REQUIRE( store.forkConversation( QStringLiteral( "project-fixture" ),
                                     QStringLiteral( "conversation-a" ),
                                     QStringLiteral( "conversation-bad-anchor" ),
                                     QStringLiteral( "missing-entry" ) )
                 .error
             == QStringLiteral( "checkpoint_fork_message_invalid" ) );
    // A valid message on a stale side branch is not selectable either: the
    // store enforces membership in the current leaf chain.
    REQUIRE( store.forkConversation( QStringLiteral( "project-fixture" ),
                                     QStringLiteral( "conversation-a" ),
                                     QStringLiteral( "conversation-side-anchor" ),
                                     QStringLiteral( "side-entry" ) )
                 .error
             == QStringLiteral( "checkpoint_fork_message_invalid" ) );
}
