// test_secret_locator_store.cpp — #2849 persistence-time secret separation:
// redaction purity/determinism, secure-store round trip, read-path
// resolution, and the governance-store write funnel never persisting a
// credential verbatim.
#include "core/sicnu_url_redaction.h"
#include <catch2/catch_test_macros.hpp>

#include "data/governance/governance_store.h"
#include "data/governance/governance_types.h"
#include "data/governance/secret_locator_store.h"

#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <optional>

using namespace sicnu::workspace;
using sicnu::data::secretlocator::locatorHasEmbeddedSecret;
using sicnu::data::secretlocator::redactLocator;
using sicnu::data::secretlocator::resolveLocator;
using sicnu::data::secretlocator::storeSecret;

namespace
{

struct TestModeGuard
{
    TestModeGuard() { QStandardPaths::setTestModeEnabled( true ); }
    ~TestModeGuard() { QStandardPaths::setTestModeEnabled( false ); }
};

} // namespace

TEST_CASE( "embedded-secret detection covers the presigning vocabulary", "[governance][secretlocator]" )
{
    REQUIRE( locatorHasEmbeddedSecret(
        QStringLiteral( "https://bucket.s3.amazonaws.com/a.tif?X-Amz-Signature=deadbeef&X-Amz-Expires=3600" ) ) );
    REQUIRE( locatorHasEmbeddedSecret(
        QStringLiteral( "https://acc.blob.core.windows.net/c/a.tif?sig=abc123&se=2027-01-01" ) ) );
    REQUIRE( locatorHasEmbeddedSecret( QStringLiteral( "https://user:pass@host.example/a.tif" ) ) );
    REQUIRE( locatorHasEmbeddedSecret( QStringLiteral( "https://h.example/a.tif?token=tok" ) ) );
    REQUIRE_FALSE( locatorHasEmbeddedSecret( QStringLiteral( "https://h.example/a.tif?x=1&y=2" ) ) );
    REQUIRE_FALSE( locatorHasEmbeddedSecret( QStringLiteral( "https://h.example/a.tif" ) ) );
    REQUIRE_FALSE( locatorHasEmbeddedSecret( QStringLiteral( "/data/local.tif" ) ) );
}

TEST_CASE( "redaction preserves identity, strips secrets and round-trips through the store",
           "[governance][secretlocator]" )
{
    TestModeGuard testMode;
    const QString real = QStringLiteral(
        "https://bucket.s3.amazonaws.com/cog/a.tif?X-Amz-Signature=deadbeefcafe&X-Amz-Expires=3600&plain=keep" );

    QString key;
    const QString redacted = redactLocator( real, &key );
    REQUIRE( !key.isEmpty() );
    // Identity survives: scheme/host/path and non-secret params.
    REQUIRE( redacted.contains( QStringLiteral( "bucket.s3.amazonaws.com" ) ) );
    REQUIRE( redacted.contains( QStringLiteral( "plain=keep" ) ) );
    // Secrets do not.
    REQUIRE( !redacted.contains( QStringLiteral( "deadbeefcafe" ) ) );
    REQUIRE( redacted.contains( QStringLiteral( "sicnu-ref=" ) ) );
    // Deterministic — dedup depends on it.
    REQUIRE( redactLocator( real ) == redacted );

    // Store + resolve round trip.
    REQUIRE( storeSecret( key, real ) );
    REQUIRE( resolveLocator( redacted ) == real );
    // Unknown keys and plain locators pass through untouched.
    REQUIRE( resolveLocator( QStringLiteral( "https://h.example/a.tif" ) ) ==
             QStringLiteral( "https://h.example/a.tif" ) );
}

TEST_CASE( "the governance store never persists credential material verbatim",
           "[governance][secretlocator][store]" )
{
    TestModeGuard testMode;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString dbPath = dir.filePath( QStringLiteral( "gov.db" ) );

    const QString secret = QStringLiteral( "deadbeefcafe-secret-signature" );
    const QString real = QStringLiteral(
        "https://bucket.s3.amazonaws.com/cog/a.tif?X-Amz-Signature=%1&plain=keep" ).arg( secret );

    GovernedAsset asset;
    asset.assetId = QStringLiteral( "asset-secret" );
    asset.sourceKey = QStringLiteral( "http-cog|" ) + real;
    asset.canonicalSource = real;
    asset.kind = QStringLiteral( "raster" );
    asset.state = QStringLiteral( "Ready" );
    asset.persistence = QStringLiteral( "project" );
    asset.displayName = QStringLiteral( "presigned" );
    asset.revision = 1;

    {
        GovernanceStore store;
        QString error;
        REQUIRE( store.open( dbPath, &error ) );
        REQUIRE( store.upsertAsset( asset ).operator bool() );
    }

    // The SQLite file itself must not contain the secret bytes anywhere.
    QFile db( dbPath );
    REQUIRE( db.open( QIODevice::ReadOnly ) );
    const QByteArray raw = db.readAll();
    db.close();
    REQUIRE( !raw.contains( secret.toUtf8() ) );

    // Reading back resolves to the real locator in memory.
    {
        GovernanceStore store;
        QString error;
        REQUIRE( store.open( dbPath, &error ) );
        const std::optional<GovernedAsset> row = store.assetById( asset.assetId );
        REQUIRE( row.has_value() );
        REQUIRE( row->canonicalSource == real );
        REQUIRE( row->sourceKey == QStringLiteral( "http-cog|" ) + real );
    }
}

TEST_CASE( "display redaction strips credentials from embedded URLs in free text",
           "[governance][secretlocator]" )
{
    using sicnu::urlredaction::redactLocatorForDisplay;
    const QString cmd = QStringLiteral(
        "gdal_translate /vsicurl/https://user:passw0rd@bucket.s3.amazonaws.com/a.tif?X-Amz-Signature=deadbeef&plain=keep out.tif" );
    const QString redacted = redactLocatorForDisplay( cmd );
    REQUIRE( !redacted.contains( QStringLiteral( "deadbeef" ) ) );
    REQUIRE( !redacted.contains( QStringLiteral( "passw0rd" ) ) );
    REQUIRE( redacted.contains( QStringLiteral( "plain=keep" ) ) );
    REQUIRE( redacted.contains( QStringLiteral( "out.tif" ) ) );
    REQUIRE( redacted.contains( QStringLiteral( "gdal_translate" ) ) );
    // non-URL text passes through untouched
    REQUIRE( redactLocatorForDisplay( QStringLiteral( "plain command with no urls" ) ) ==
             QStringLiteral( "plain command with no urls" ) );
}
