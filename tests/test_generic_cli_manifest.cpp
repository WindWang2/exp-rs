// test_generic_cli_manifest.cpp — Processing Toolbox Phase 1 Task 7
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include <qgsapplication.h>
#include <processing/qgsprocessingregistry.h>
#include <processing/providers/generic_cli/provider.h>

#include "app/app_paths.h"

static void ensureCustomToolsProvider()
{
    if ( !QCoreApplication::instance() ) {
        static int argc = 1;
        static char name[] = "generic-cli-contracts";
        static char *argv[] = { name, nullptr };
        static auto *application = new QgsApplication( argc, argv, false );
        Q_UNUSED( application );
    }
    auto *registry = QgsApplication::processingRegistry();
    if ( !registry->providerById( "custom_tools" ) )
        registry->addProvider( new GenericCliProvider() );
}

TEST_CASE( "Generic CLI shipped tools load", "[processing][generic_cli]" )
{
    ensureCustomToolsProvider();

    auto *registry = QgsApplication::processingRegistry();
    REQUIRE( registry->providerById( "custom_tools" ) != nullptr );

    const QStringList expectedIds = {
        "custom_tools:gdal2tiles",
        "custom_tools:otb_gaussian_filter",
        "custom_tools:otb_mean_filter",
        "custom_tools:otb_block_matching",
        "custom_tools:otb_disparity_to_dem",
    };

    for ( const QString &id : expectedIds )
    {
        INFO( "Missing generic CLI tool: " << id.toStdString() );
        const QgsProcessingAlgorithm *algo = registry->algorithmById( id );
        REQUIRE( algo != nullptr );
        CHECK_FALSE( algo->displayName().isEmpty() );
    }
}

TEST_CASE( "Generic CLI shipped tools directory exists", "[processing][generic_cli]" )
{
    const QString shipped = AppPaths::resolveDataPath( "data/tools/custom" );
    INFO( "Shipped tools path: " << shipped.toStdString() );
    CHECK( QDir( shipped ).exists() );
    CHECK( QDir( shipped ).entryList( QStringList{ "*.json" }, QDir::Files ).size() >= 5 );
    CHECK( QFileInfo::exists( shipped + QStringLiteral( "/otb_gaussian_filter.json" ) ) );
    CHECK( QFileInfo::exists( shipped + QStringLiteral( "/otb_mean_filter.json" ) ) );
    CHECK_FALSE( QFileInfo::exists( shipped + QStringLiteral( "/otb_bilateral_filter.json" ) ) );
    CHECK_FALSE( QFileInfo::exists( shipped + QStringLiteral( "/otb_median_filter.json" ) ) );
}
TEST_CASE( "Generic CLI duplicates preserve the first definition across refreshes", "[processing][generic_cli][duplicates]" )
{
    ensureCustomToolsProvider();
    QTemporaryDir directory;
    REQUIRE( directory.isValid() );
    const auto writeTool = [&]( const QString &fileName, const QString &title ) {
        QJsonObject tool;
        // This id also exists in the shipped directory scanned afterwards.
        tool["id"] = "gdal2tiles";
        tool["name"] = title;
        tool["command"] = "unused_probe_command";
        tool["args"] = QJsonArray{ "--help" };
        QFile file( directory.filePath( fileName ) );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        REQUIRE( file.write( QJsonDocument( tool ).toJson() ) > 0 );
    };
    writeTool( QStringLiteral( "a.json" ), QStringLiteral( "First definition" ) );
    writeTool( QStringLiteral( "b.json" ), QStringLiteral( "Later duplicate" ) );
    GenericCliProvider provider( directory.path() );
    REQUIRE( provider.load() );
    const auto count = provider.algorithms().size();
    for ( int refresh = 0; refresh < 3; ++refresh ) {
        CAPTURE( refresh );
        const auto *algorithm = provider.algorithm( QStringLiteral( "gdal2tiles" ) );
        REQUIRE( algorithm != nullptr );
        CHECK( algorithm->displayName() == QStringLiteral( "First definition" ) );
        int matching = 0;
        for ( const auto *entry : provider.algorithms() )
            if ( entry->name() == QStringLiteral( "gdal2tiles" ) ) ++matching;
        CHECK( matching == 1 );
        CHECK( provider.algorithms().size() == count );
        provider.refreshAlgorithms();
    }
}

TEST_CASE( "Generic CLI tool with unknown parameter type is skipped, not fatal", "[processing][generic_cli][p0-2746]" )
{
    // Regression for #2746: an unknown parameter `type` in a user tool JSON made
    // initAlgorithm() throw through addAlgorithm() with no catch anywhere in the
    // startup chain, terminating the GUI/CLI. The provider load boundary must
    // log and skip the broken tool instead.
    QTemporaryDir directory;
    REQUIRE( directory.isValid() );

    QJsonObject badParam;
    badParam["name"] = "input";
    badParam["type"] = "rasteer";  // typo: not a known type
    badParam["description"] = "mistyped parameter type";
    QJsonObject tool;
    tool["id"] = "broken_unknown_type_tool";
    tool["name"] = "Broken Tool";
    tool["command"] = "unused_probe_command";
    tool["args"] = QJsonArray{ "--help" };
    tool["parameters"] = QJsonArray{ badParam };

    QFile file( directory.filePath( "broken_unknown_type_tool.json" ) );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( QJsonDocument( tool ).toJson() );
    file.close();

    GenericCliProvider provider( directory.path() );
    REQUIRE_NOTHROW( provider.load() );
    // The broken tool must not be registered; valid shipped tools still load.
    CHECK( provider.algorithm( "broken_unknown_type_tool" ) == nullptr );
    CHECK( provider.algorithm( "gdal2tiles" ) != nullptr );
}
