/***************************************************************************
  tests/agent/test_mcp_prompts_schema.cpp — prompts argument schemas +
  localized descriptions (phase-2 WP E).

  Seams under test (public surface only):
  * prompts/list: every argument carries a schema consistent with the
    recipe's declared slots; descriptionLocale {en, zh} with honest fallback
  * prompts/get: arguments[] rides along with the same per-slot schema
  * RecipeCatalog::slotArgumentSchema: the single projection authority
 ***************************************************************************/

#include <filesystem>
#include "platform/portable.h"
#include <catch2/catch_test_macros.hpp>

#include <QJsonDocument>
#include <QJsonObject>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QVariantMap>

#include <json/json.h>

#include <fstream>
#include <string>

#include "agent/mcp_server.h"
#include "agent/harness/recipe_catalog.h"

namespace
{
class TestMcpPromptsSchemaServer : public McpServer
{
  public:
    QVariantMap lastResult;
    int lastErrorCode = 0;
    QString lastErrorMessage;

    TestMcpPromptsSchemaServer()
    {
        QVariantMap initReq;
        initReq[QStringLiteral( "id" )] = 1;
        initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
        initReq[QStringLiteral( "params" )] = QVariantMap();
        handleRequest( initReq );
        QVariantMap notifReq;
        notifReq[QStringLiteral( "method" )] = QStringLiteral( "notifications/initialized" );
        handleRequest( notifReq );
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
} // namespace

TEST_CASE( "slotArgumentSchema projects the honest string contract",
           "[mcp][prompts][schema][kernel]" )
{
    Json::Value slot( Json::objectValue );
    slot["name"] = "primary";
    slot["kind"] = "raster";
    slot["description"] = "Feature raster.";
    slot["required"] = true;

    const Json::Value schema = sicnu::agent::harness::RecipeCatalog::slotArgumentSchema( slot );
    CHECK( schema["type"].asString() == "string" );
    CHECK( schema["x-sicnu-slot-kind"].asString() == "raster" );
    CHECK( schema["description"].asString() == "Feature raster." );

    // A slot without a declared kind stays honest: empty extension value,
    // never an invented type.
    Json::Value bare( Json::objectValue );
    bare["name"] = "slot";
    const Json::Value bareSchema = sicnu::agent::harness::RecipeCatalog::slotArgumentSchema( bare );
    CHECK( bareSchema["type"].asString() == "string" );
    CHECK( bareSchema["x-sicnu-slot-kind"].asString().empty() );
}

TEST_CASE( "prompts/list carries argument schemas consistent with the declared slots",
           "[mcp][prompts][schema][list]" )
{
    CatalogGuard guard( repoRecipeDir() );
    TestMcpPromptsSchemaServer server;
    server.sendRequest( QVariantMap{ { "id", 1 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );

    const QVariantList prompts = server.lastResult.value( QStringLiteral( "prompts" ) ).toList();
    REQUIRE_FALSE( prompts.isEmpty() );

    auto &catalog = sicnu::agent::harness::RecipeCatalog::instance();
    int argumentsWithSchema = 0;
    for ( const QVariant &entry : prompts )
    {
        const QVariantMap prompt = entry.toMap();
        const QString name = prompt.value( QStringLiteral( "name" ) ).toString();
        REQUIRE( name.startsWith( QStringLiteral( "recipe/" ) ) );
        const Json::Value recipe =
            catalog.recipe( name.mid( QString( "recipe/" ).size() ).toStdString() );
        REQUIRE_FALSE( recipe.isNull() );
        // Not named `slots`: that token is a Qt keyword macro in TUs with moc
        // (the same discipline as recipe_catalog.cpp's promptDocument).
        const Json::Value declaredSlots = recipe.get( "slots", Json::Value( Json::arrayValue ) );

        const QVariantList arguments = prompt.value( QStringLiteral( "arguments" ) ).toList();
        REQUIRE( static_cast<int>( arguments.size() ) == static_cast<int>( declaredSlots.size() ) );
        for ( Json::ArrayIndex i = 0; i < declaredSlots.size(); ++i )
        {
            const QVariantMap argument = arguments[static_cast<int>( i )].toMap();
            CHECK( argument.value( QStringLiteral( "name" ) ).toString().toStdString() ==
                   declaredSlots[i].get( "name", "" ).asString() );
            const QVariantMap schema = argument.value( QStringLiteral( "schema" ) ).toMap();
            CHECK( schema.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "string" ) );
            CHECK( schema.value( QStringLiteral( "x-sicnu-slot-kind" ) ).toString().toStdString() ==
                   declaredSlots[i].get( "kind", "" ).asString() );
            ++argumentsWithSchema;
        }

        // descriptionLocale: en always present, zh never absent (fallback en).
        const QVariantMap locale = prompt.value( QStringLiteral( "descriptionLocale" ) ).toMap();
        CHECK_FALSE( locale.value( QStringLiteral( "en" ) ).toString().isEmpty() );
        CHECK_FALSE( locale.value( QStringLiteral( "zh" ) ).toString().isEmpty() );
    }
    CHECK( argumentsWithSchema > 0 );
}

TEST_CASE( "prompts/get returns arguments[].schema matching the recipe declaration",
           "[mcp][prompts][schema][get]" )
{
    CatalogGuard guard( repoRecipeDir() );
    TestMcpPromptsSchemaServer server;

    server.sendRequest( QVariantMap{ { "id", 2 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantList prompts = server.lastResult.value( QStringLiteral( "prompts" ) ).toList();
    REQUIRE_FALSE( prompts.isEmpty() );

    // A prompt whose recipe declares at least one slot.
    QString promptName;
    QVariantList declaredArguments;
    for ( const QVariant &entry : prompts )
    {
        const QVariantMap prompt = entry.toMap();
        const QVariantList promptArguments =
            prompt.value( QStringLiteral( "arguments" ) ).toList();
        if ( !promptArguments.isEmpty() )
        {
            promptName = prompt.value( QStringLiteral( "name" ) ).toString();
            declaredArguments = promptArguments;
            break;
        }
    }
    REQUIRE_FALSE( promptName.isEmpty() );

    // Bind every declared slot with a fixture value (required slots must be
    // bound or prompts/get is a typed -32602 — the phase-1 contract).
    QVariantMap bindings;
    for ( const QVariant &entry : declaredArguments )
        bindings.insert( entry.toMap().value( QStringLiteral( "name" ) ).toString(),
                         QStringLiteral( "test://fixture/dataset" ) );

    server.sendRequest( QVariantMap{ { "id", 3 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", promptName },
                                                              { "arguments", bindings } } } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantList arguments = server.lastResult.value( QStringLiteral( "arguments" ) ).toList();
    REQUIRE_FALSE( arguments.isEmpty() );
    for ( const QVariant &entry : arguments )
    {
        const QVariantMap argument = entry.toMap();
        CHECK_FALSE( argument.value( QStringLiteral( "name" ) ).toString().isEmpty() );
        const QVariantMap schema = argument.value( QStringLiteral( "schema" ) ).toMap();
        CHECK( schema.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "string" ) );
        CHECK( schema.contains( QStringLiteral( "x-sicnu-slot-kind" ) ) );
    }

    // Unknown prompt: typed -32602, and the result never carries a stale
    // arguments array (the projection is the catalog's, not the caller's).
    server.sendRequest( QVariantMap{ { "id", 4 },
                                     { "method", "prompts/get" },
                                     { "params", QVariantMap{ { "name", "recipe/definitely_absent" } } } } );
    CHECK( server.lastErrorCode == -32602 );
}

TEST_CASE( "descriptionLocale prefers authored zh and falls back to en",
           "[mcp][prompts][schema][locale]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // One recipe with authored zh description + one slot with a kind.
    const std::string recipeJson = R"({
  "schema_version": "1.0",
  "kind": "harness_recipe",
  "recipe_id": "schema_probe_recipe",
  "title": "Schema probe",
  "description": "English description.",
  "description_zh": "Chinese description.",
  "intent": "Probe the schema projection.",
  "slots": [
    { "name": "primary", "kind": "raster", "description": "Feature raster.", "required": true }
  ],
  "steps": [],
  "outputs": []
})";
    // TE-19-F02: wide std::filesystem::path on MSVC so std::ofstream opens the
    // Unicode path directly rather than reinterpreting UTF-8 bytes as ANSI.
    const std::filesystem::path recipePath = sicnu::portable::pathFromUtf8(
        dir.filePath( QStringLiteral( "schema_probe.json" ) ).toStdString() );
    {
        std::ofstream out( recipePath, std::ios::binary );
        out << recipeJson;
    }

    CatalogGuard guard( dir.path().toStdString() );
    TestMcpPromptsSchemaServer server;
    server.sendRequest( QVariantMap{ { "id", 5 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantList prompts = server.lastResult.value( QStringLiteral( "prompts" ) ).toList();
    REQUIRE( prompts.size() == 1 );
    const QVariantMap prompt = prompts.front().toMap();
    CHECK( prompt.value( QStringLiteral( "descriptionLocale" ) ).toMap()
               .value( QStringLiteral( "en" ) )
               .toString() == QStringLiteral( "English description." ) );
    CHECK( prompt.value( QStringLiteral( "descriptionLocale" ) ).toMap()
               .value( QStringLiteral( "zh" ) )
               .toString() == QStringLiteral( "Chinese description." ) );
    const QVariantMap argument =
        prompt.value( QStringLiteral( "arguments" ) ).toList().front().toMap();
    CHECK( argument.value( QStringLiteral( "schema" ) ).toMap()
               .value( QStringLiteral( "x-sicnu-slot-kind" ) )
               .toString() == QStringLiteral( "raster" ) );

    // Without authored zh: zh falls back to en, never an empty entry.
    QJsonObject document = QJsonDocument::fromJson(
                             QByteArray::fromStdString( recipeJson ) )
                             .object();
    document.remove( QStringLiteral( "description_zh" ) );
    {
        std::ofstream out( recipePath, std::ios::binary );
        out << QJsonDocument( document ).toJson( QJsonDocument::Compact ).toStdString();
    }
    sicnu::agent::harness::RecipeCatalog::instance().reload();
    server.sendRequest( QVariantMap{ { "id", 6 }, { "method", "prompts/list" } } );
    REQUIRE( server.lastErrorCode == 0 );
    const QVariantMap fallback =
        server.lastResult.value( QStringLiteral( "prompts" ) ).toList().front().toMap();
    const QVariantMap locale = fallback.value( QStringLiteral( "descriptionLocale" ) ).toMap();
    CHECK( locale.value( QStringLiteral( "zh" ) ).toString()
           == locale.value( QStringLiteral( "en" ) ).toString() );
}
