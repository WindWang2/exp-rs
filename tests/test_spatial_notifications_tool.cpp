/***************************************************************************
 * tests/test_spatial_notifications_tool.cpp — GOAL 02 WP-C: the read-only
 * spatial:notifications surface.
 *
 * Seams under test (public surface only):
 *   * execute() lists history newest-first with the sicnu.notification/1
 *     records embedded, plus store kind and counts
 *   * sources/severities/unacknowledgedOnly/limit filters narrow the listing
 *   * out-of-range limit → HarnessError-style failure (INVALID_PARAMETER)
 *   * the tool is read-only: executing mutates nothing
 *   * the headless store resolution follows SICNU_MCP_WORKSPACE
 ***************************************************************************/

#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <QTemporaryDir>

#include <cstdlib>
#include <filesystem>

#include "support/sicnu_test_portability.h"
#include "agent/spatial_tools/notifications_tool.h"
#include "app/notification_store.h"

namespace
{
// (no helpers — each test constructs the tool directly; execute() is
// non-const by the SpatialTool interface)
} // namespace

TEST_CASE( "spatial:notifications lists history read-only",
           "[notifications][tool]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath =
        dir.filePath( QStringLiteral( "history.db" ) ).toStdString();
    REQUIRE( sicnu::app::NotificationStore::instance().open( dbPath ) );
    const long long idA = sicnu::app::NotificationStore::instance().append(
        "observability", "warning", "pool high", "92%", 1000 );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "error", "task failed", "exit 3", 2000 );

    sicnu::agent::spatial_tools::NotificationsTool tool;
    const auto result = tool.execute( Json::Value( Json::objectValue ) );
    REQUIRE( result.success );
    REQUIRE( result.output["schema"].asString() == "sicnu.notification-list/1" );
    REQUIRE( result.output["store"].asString() == "governance-db" );
    REQUIRE( result.output["counts"]["total"].asInt64() == 2 );
    const Json::Value &rows = result.output["notifications"];
    REQUIRE( rows.isArray() );
    REQUIRE( rows.size() == 2 );
    REQUIRE( rows[0]["source"].asString() == "task-center" ); // newest first
    REQUIRE( rows[1]["id"].asInt64() == idA );

    // read-only: executing changed nothing
    REQUIRE( sicnu::app::NotificationStore::instance().counts().total == 2 );
    REQUIRE( sicnu::app::NotificationStore::instance().counts().unacknowledged == 2 );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "spatial:notifications filters narrow the listing",
           "[notifications][tool]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    REQUIRE( sicnu::app::NotificationStore::instance().open(
        dir.filePath( QStringLiteral( "history.db" ) ).toStdString() ) );
    sicnu::app::NotificationStore::instance().append(
        "observability", "warning", "a", "d", 1000 );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "error", "b", "d", 2000 );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "info", "c", "d", 3000 );
    sicnu::agent::spatial_tools::NotificationsTool tool;

    Json::Value input( Json::objectValue );
    input["sources"] = Json::Value( Json::arrayValue );
    input["sources"].append( "task-center" );
    input["severities"] = Json::Value( Json::arrayValue );
    input["severities"].append( "error" );
    const auto result = tool.execute( input );
    REQUIRE( result.success );
    REQUIRE( result.output["notifications"].size() == 1 );
    REQUIRE( result.output["notifications"][0]["title"].asString() == "b" );

    Json::Value unackInput( Json::objectValue );
    unackInput["unacknowledgedOnly"] = true;
    unackInput["limit"] = 1;
    const auto limited = tool.execute( unackInput );
    REQUIRE( limited.success );
    REQUIRE( limited.output["notifications"].size() == 1 );
    REQUIRE( limited.output["notifications"][0]["title"].asString() == "c" );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "spatial:notifications rejects an out-of-range limit",
           "[notifications][tool]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    REQUIRE( sicnu::app::NotificationStore::instance().open(
        dir.filePath( QStringLiteral( "history.db" ) ).toStdString() ) );
    sicnu::agent::spatial_tools::NotificationsTool tool;

    Json::Value low( Json::objectValue );
    low["limit"] = 0;
    const auto lowResult = tool.execute( low );
    REQUIRE_FALSE( lowResult.success );
    REQUIRE( lowResult.errorCode == "INVALID_PARAMETER" );

    Json::Value high( Json::objectValue );
    high["limit"] = 1001;
    const auto highResult = tool.execute( high );
    REQUIRE_FALSE( highResult.success );
    REQUIRE( highResult.errorCode == "INVALID_PARAMETER" );

    // non-integral / non-numeric limits fail closed (review R2-19)
    Json::Value fractional( Json::objectValue );
    fractional["limit"] = 5.5;
    const auto fractionalResult = tool.execute( fractional );
    REQUIRE_FALSE( fractionalResult.success );
    REQUIRE( fractionalResult.errorCode == "INVALID_PARAMETER" );

    Json::Value textual( Json::objectValue );
    textual["limit"] = "5";
    const auto textualResult = tool.execute( textual );
    REQUIRE_FALSE( textualResult.success );
    REQUIRE( textualResult.errorCode == "INVALID_PARAMETER" );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "spatial:notifications resolves the MCP workspace store",
           "[notifications][tool]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    sicnu::app::NotificationStore::instance().close();
    // TE-17-F08: ScopedEnv restores a pre-existing SICNU_MCP_WORKSPACE (or
    // unsets it) even when the REQUIREs below fail; store closed on exit too.
    const sicnu_test::ScopedEnv workspaceEnv( "SICNU_MCP_WORKSPACE", dir.path().toUtf8().constData() );
    struct StoreCloseGuard
    {
        ~StoreCloseGuard() { sicnu::app::NotificationStore::instance().close(); }
    } storeGuard;

    sicnu::agent::spatial_tools::NotificationsTool tool;
    const auto result = tool.execute( Json::Value( Json::objectValue ) );
    REQUIRE( result.success );
    // open() created the governance DB under the workspace
    REQUIRE( std::filesystem::exists(
        std::filesystem::path( dir.path().toStdString() )
        / ".exp-rs-governance" / "mcp.governance.db" ) );

    // env and store restored by RAII guards above
}
