/***************************************************************************
  tests/agent/test_mcp_prompts.cpp — MCP prompts surface (track 02 WP B).

  Seams under test (public surface only):
  * prompts/list over the harness recipe catalog: descriptors, pagination
    (numeric cursor, typed -32602 refusals, 100-per-page cap), totals
  * prompts/get: name contract ("recipe/<id>"), unknown-name -32602, slot
    validation (unknown argument / missing required slot → -32602), bounded
    path-safe render text, 64 KiB render cap → -32000
  * initialize advertises the prompts capability
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QFile>

#include <json/json.h>

#include <filesystem>
#include <set>
#include <fstream>
#include <string>

#include "agent/mcp_server.h"
#include "agent/harness/recipe_catalog.h"

namespace fs = std::filesystem;

namespace
{
class TestMcpPromptsServer : public McpServer
{
  public:
    QVariantMap lastResult;
    int lastErrorCode = 0;
    QString lastErrorMessage;

    TestMcpPromptsServer()
    {
        // The server gates every non-initialize request with -32002 (#701.7),
        // so the tests drive an initialized server from the start (the
        // capability test below sends its own initialize explicitly).
        QVariantMap initReq;
        initReq[QStringLiteral( "id" )] = 1;
        initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
        initReq[QStringLiteral( "params" )] = QVariantMap();
        handleRequest( initReq );
        QVariantMap notifReq;
        notifReq[QStringLiteral( "method" )] = QStringLiteral( "notifications/initialized" );
        handleRequest( notifReq );
        lastErrorCode = 0;
        lastErrorMessage.clear();
    }

    void sendRequest( const QVariantMap &req )
    {
        lastResult.clear();
        lastErrorCode = 0;
        lastErrorMessage.clear();
        handleRequest( req );
    }

    void sendResponse( const QVariant &id, const QVariantMap &result ) override
    {
        Q_UNUSED( id );
        lastResult = result;
    }

    void sendError( const QVariant &id, int code, const QString &message ) override
    {
        Q_UNUSED( id );
        lastErrorCode = code;
        lastErrorMessage = message;
    }
};

/// The recipe catalog is a process-wide singleton: every test pins the
/// directory it needs and restores the repo catalog afterwards.
class CatalogGuard
{
  public:
    explicit CatalogGuard( const std::string &directory )
    {
        auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
        m_previous = catalog.directory();
        catalog.setDirectory( directory );
        catalog.reload();
    }
    ~CatalogGuard()
    {
        auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
        if ( m_previous.empty() )
            catalog.setDirectory( std::string() );
        else
            catalog.setDirectory( m_previous );
        catalog.reload();
    }
    CatalogGuard( const CatalogGuard & ) = delete;
    CatalogGuard &operator=( const CatalogGuard & ) = delete;

  private:
    std::string m_previous;
};

std::string repoRecipeDir()
{
    return std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes";
}

/// First descriptor that DECLARES at least one slot — the catalog is sorted
/// by id, but slot-less recipes exist and the slot-contract tests need one
/// with a declared argument.
QVariantMap firstDescriptorWithRequiredSlot( const QVariantMap &result )
{
    const QVariantList prompts = result.value( QStringLiteral( "prompts" ) ).toList();
    for ( const QVariant &entry : prompts )
    {
        const QVariantMap prompt = entry.toMap();
        for ( const QVariant &argument : prompt.value( QStringLiteral( "arguments" ) ).toList() )
            if ( argument.toMap().value( QStringLiteral( "required" ) ).toBool() )
                return prompt;
    }
    return {};
}
QVariantMap firstDescriptorWithArguments( const QVariantMap &result )
{
    const QVariantList prompts = result.value( QStringLiteral( "prompts" ) ).toList();
    for ( const QVariant &entry : prompts )
    {
        const QVariantMap prompt = entry.toMap();
        const QVariantList arguments = prompt.value( QStringLiteral( "arguments" ) ).toList();
        if ( !arguments.isEmpty() )
            return prompt;
    }
    return {};
}
} // namespace

TEST_CASE( "prompts/list projects the recipe catalog with honest pagination", "[mcp][prompts][list]" )
{
    CatalogGuard guard( repoRecipeDir() );
    TestMcpPromptsServer server;

    server.sendRequest( QVariantMap{ { "id", 1 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantList prompts = server.lastResult.value( QStringLiteral( "prompts" ) ).toList();
    const int total = server.lastResult.value( QStringLiteral( "total" ) ).toInt();
    // The default request answers one full page (kDefaultPromptsPerPage) plus
    // the honest catalog total — never a claim that the page IS the catalog.
    CHECK( prompts.size() >= 50 );
    CHECK( total >= prompts.size() );
    CHECK( total > 0 );
    for ( const QVariant &entry : prompts )
    {
        const QVariantMap prompt = entry.toMap();
        const QString name = prompt.value( QStringLiteral( "name" ) ).toString();
        CHECK( name.startsWith( QStringLiteral( "recipe/" ) ) );
        CHECK_FALSE( prompt.value( QStringLiteral( "title" ) ).toString().isEmpty() );
        CHECK( prompt.value( QStringLiteral( "arguments" ) ).canConvert<QVariantList>() );
    }

    // Walking the whole catalog by cursor visits every prompt exactly once.
    const QVariantList firstPageNames = [ &prompts ] {
        QVariantList names;
        for ( const QVariant &entry : prompts )
            names.append( entry.toMap().value( QStringLiteral( "name" ) ).toString() );
        return names;
    }();
    std::set<QString> seen;
    for ( const QVariant &name : firstPageNames )
        seen.insert( name.toString() );
    int walkCursor = server.lastResult.value( QStringLiteral( "nextCursor" ) ).toInt();
    int walkGuard = 0;
    while ( walkCursor > 0 && walkGuard++ < 1000 )
    {
        server.sendRequest( QVariantMap{ { "id", 6 },
                                         { "method", "prompts/list" },
                                         { "params", QVariantMap{ { "cursor", walkCursor } } } } );
        REQUIRE( server.lastErrorCode == 0 );
        for ( const QVariant &entry : server.lastResult.value( QStringLiteral( "prompts" ) ).toList() )
        {
            const QString name = entry.toMap().value( QStringLiteral( "name" ) ).toString();
            CHECK( seen.insert( name ).second ); // no duplicates across pages
        }
        if ( server.lastResult.contains( QStringLiteral( "nextCursor" ) ) )
            walkCursor = server.lastResult.value( QStringLiteral( "nextCursor" ) ).toInt();
        else
            break;
    }
    CHECK( static_cast<int>( seen.size() ) == total ); // every prompt was visited

    // Some descriptor exposes the slot contract (name + required flag).
    const QVariantMap descriptor = firstDescriptorWithArguments( server.lastResult );
    REQUIRE_FALSE( descriptor.isEmpty() );
    const QVariantMap firstArgument =
        descriptor.value( QStringLiteral( "arguments" ) ).toList().first().toMap();
    CHECK_FALSE( firstArgument.value( QStringLiteral( "name" ) ).toString().isEmpty() );
    CHECK( firstArgument.contains( QStringLiteral( "required" ) ) );

    // Paged read: deterministic slices with a numeric nextCursor.
    server.sendRequest( QVariantMap{ { "id", 2 },
                                     { "method", "prompts/list" },
                                     { "params", QVariantMap{ { "limit", 5 } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    CHECK( server.lastResult.value( QStringLiteral( "count" ) ).toInt() == 5 );
    CHECK( server.lastResult.value( QStringLiteral( "cursor" ) ).toInt() == 0 );
    const int nextCursor = server.lastResult.value( QStringLiteral( "nextCursor" ) ).toInt();
    CHECK( nextCursor == 5 );

    server.sendRequest( QVariantMap{ { "id", 3 },
                                     { "method", "prompts/list" },
                                     { "params", QVariantMap{ { "limit", 5 },
                                                              { "cursor", 5 } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    CHECK( server.lastResult.value( QStringLiteral( "cursor" ) ).toInt() == 5 );
    CHECK( server.lastResult.value( QStringLiteral( "prompts" ) ).toList().size() == 5 );

    // The page-size cap holds even when the client asks for more.
    server.sendRequest( QVariantMap{ { "id", 4 },
                                     { "method", "prompts/list" },
                                     { "params", QVariantMap{ { "limit", 5000 } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    CHECK( server.lastResult.value( QStringLiteral( "count" ) ).toInt() <= 100 );

    // A non-numeric cursor is a typed client-contract refusal (R18-C C01).
    server.sendRequest( QVariantMap{ { "id", 5 },
                                     { "method", "prompts/list" },
                                     { "params", QVariantMap{ { "cursor", "abc" } } } } );
    CHECK( server.lastErrorCode == -32602 );
    CHECK( server.lastErrorMessage.contains( QStringLiteral( "cursor" ) ) );
}

TEST_CASE( "prompts/get validates the name and the slot contract", "[mcp][prompts][get]" )
{
    CatalogGuard guard( repoRecipeDir() );
    TestMcpPromptsServer server;

    // Unknown name (well-formed prefix) is a typed -32602.
    server.sendRequest( QVariantMap{ { "id", 10 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", "recipe/does_not_exist" } } } } );
    CHECK( server.lastErrorCode == -32602 );

    // A name without the recipe/ prefix is refused the same way.
    server.sendRequest( QVariantMap{ { "id", 11 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", "nope" } } } } );
    CHECK( server.lastErrorCode == -32602 );

    // Missing name entirely is a protocol fault.
    server.sendRequest( QVariantMap{ { "id", 12 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{} } } );
    CHECK( server.lastErrorCode == -32602 );

    // Grab a real descriptor with declared slots: an unknown argument must
    // be refused, and a REQUIRED slot left unbound must be refused.
    server.sendRequest( QVariantMap{ { "id", 13 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantMap descriptor = firstDescriptorWithRequiredSlot( server.lastResult );
    REQUIRE_FALSE( descriptor.isEmpty() ); // a required slot must exist to refuse
    const std::string promptName =
        descriptor.value( QStringLiteral( "name" ) ).toString().toStdString();

    server.sendRequest( QVariantMap{ { "id", 14 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", QString::fromStdString( promptName ) },
                                                              { "arguments", QVariantMap{ { "not_a_slot", "x" } } } } } } );
    CHECK( server.lastErrorCode == -32602 );
    CHECK( server.lastErrorMessage.contains( QStringLiteral( "not_a_slot" ) ) );

    server.sendRequest( QVariantMap{ { "id", 15 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", QString::fromStdString( promptName ) },
                                                              { "arguments", QVariantMap{} } } } } );
    CHECK( server.lastErrorCode == -32602 );
    CHECK( server.lastErrorMessage.contains( QStringLiteral( "Required recipe slot" ) ) );
}

TEST_CASE( "prompts/get renders a bounded, path-safe message for a valid request", "[mcp][prompts][render]" )
{
    CatalogGuard guard( repoRecipeDir() );
    TestMcpPromptsServer server;

    server.sendRequest( QVariantMap{ { "id", 20 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantMap firstPrompt = firstDescriptorWithArguments( server.lastResult );
    REQUIRE_FALSE( firstPrompt.isEmpty() );

    // Render the first slot-declaring descriptor binding ALL its declared
    // slots (optional ones included) with plain reference strings.
    QVariantMap arguments;
    const QVariantList slotList = firstPrompt.value( QStringLiteral( "arguments" ) ).toList();
    REQUIRE_FALSE( slotList.isEmpty() );
    for ( const QVariant &slotEntry : slotList )
        arguments.insert( slotEntry.toMap().value( QStringLiteral( "name" ) ).toString(),
                          QStringLiteral( "fixture_dataset.tif" ) );

    server.sendRequest( QVariantMap{ { "id", 21 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", firstPrompt.value( QStringLiteral( "name" ) ) },
                                                              { "arguments", arguments } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantList messages = server.lastResult.value( QStringLiteral( "messages" ) ).toList();
    REQUIRE( messages.size() == 1 );
    const QVariantMap message = messages.first().toMap();
    CHECK( message.value( QStringLiteral( "role" ) ).toString() == QStringLiteral( "user" ) );
    const QVariantMap content = message.value( QStringLiteral( "content" ) ).toMap();
    CHECK( content.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "text" ) );
    const QString text = content.value( QStringLiteral( "text" ) ).toString();
    CHECK_FALSE( text.isEmpty() );
    CHECK( text.size() <= 64 * 1024 );

    // Path safety by construction: the render never adds absolute paths, and
    // argument echoes are verbatim (so nothing the caller did not send).
    CHECK_FALSE( text.contains( QStringLiteral( "/home/" ) ) );
    CHECK_FALSE( text.contains( QStringLiteral( "/tmp/" ) ) );
    CHECK( text.contains( QStringLiteral( "fixture_dataset.tif" ) ) );
    CHECK( text.contains( QStringLiteral( "Steps:" ) ) );
}

TEST_CASE( "prompts/get refuses renders beyond the 64 KiB budget", "[mcp][prompts][oversize]" )
{
    const QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string recipeDir = ( fs::path( dir.path().toStdString() ) / "recipes" ).string();
    fs::create_directories( recipeDir );

    // A synthetic recipe whose description alone exceeds the render budget.
    Json::Value recipe( Json::objectValue );
    recipe["kind"] = "harness_recipe";
    recipe["schema_version"] = "1.0";
    recipe["recipe_id"] = "oversize_probe";
    recipe["title"] = "Oversize probe";
    recipe["description"] = std::string( 70 * 1024, 'x' );
    recipe["steps"] = Json::Value( Json::arrayValue );
    recipe["outputs"] = Json::Value( Json::arrayValue );
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    const std::string body = Json::writeString( builder, recipe );
    const std::string path = ( fs::path( recipeDir ) / "oversize_probe.json" ).string();
    {
        std::ofstream out( path, std::ios::binary );
        out << body;
    }

    CatalogGuard guard( recipeDir );
    TestMcpPromptsServer server;
    server.sendRequest( QVariantMap{ { "id", 30 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", "recipe/oversize_probe" } } } } );
    CHECK( server.lastErrorCode == -32000 );
    CHECK( server.lastErrorMessage.contains( QStringLiteral( "budget" ) ) );
}

TEST_CASE( "initialize advertises the prompts capability", "[mcp][prompts][initialize]" )
{
    TestMcpPromptsServer server;
    server.sendRequest( QVariantMap{ { "id", 40 },
                                     { "method", "initialize" },
                                     { "params", QVariantMap{ { "protocolVersion", "2024-11-05" } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantMap capabilities = server.lastResult.value( QStringLiteral( "capabilities" ) ).toMap();
    CHECK( capabilities.contains( QStringLiteral( "prompts" ) ) );
    CHECK( capabilities.contains( QStringLiteral( "tools" ) ) );
}
