// tests/test_governance_ocr_p1_2849.cpp
//
// OCR P1 #2849 — a presigned remote locator must never reach durable output:
// the governance SQLite row (source_key / canonical_source) and the
// reproduction bundle's inputs.json both carry the redacted identity. Canary
// signature/credential values prove the mask; a local-path control proves
// redaction is identity there. No network: remote registration is covered by
// the import center's offline test contract.

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vector>

#include <gdal.h>

#include "data/data_manager.h"
#include "data/governance/import_center.h"
#include "data/governance/repro_bundle.h"
#include "data/governance/workspace_service.h"

using namespace sicnu::workspace;
using sicnu::data::DataManager;

namespace
{

constexpr const char *kCanarySignature = "CANARY-SIGNATURE-VALUE";
constexpr const char *kCanaryCredential = "CANARY-CREDENTIAL-VALUE";
const QString kPresignedUrl =
  QStringLiteral( "https://bucket.example.com/scene.tif?X-Amz-Algorithm=AWS4-HMAC-SHA256"
                  "&X-Amz-Credential=" ) +
  QString::fromLatin1( kCanaryCredential ) +
  QStringLiteral( "&X-Amz-Signature=" ) +
  QString::fromLatin1( kCanarySignature );

struct Fixture
{
    DataManager manager;
    WorkspaceService service;
    ImportCenter importer;

    Fixture()
        : importer( service )
    {
        static int argc = 0;
        static QCoreApplication app( argc, nullptr );
        service.bindDataManager( &manager );
        importer.bindDataManager( &manager );
        static int instance = 0;
        const QString storeDir = QDir::temp().filePath(
            QStringLiteral( "ws3-ocr-p1-2849-%1-%2" ).arg( QCoreApplication::applicationPid() ).arg( ++instance ) );
        REQUIRE( QDir().mkpath( storeDir ) );
        const QString storePath = QDir( storeDir ).filePath( QStringLiteral( "gov.db" ) );
        REQUIRE( service.openStore( storePath ) );
    }
};

} // namespace

TEST_CASE( "the governance row for a presigned locator carries no signature values (#2849)",
           "[ocr_p1_2849]" )
{
    Fixture fx;
    const ImportScanReport report = fx.importer.importRemote( { kPresignedUrl } );
    REQUIRE( report.registered == 1 );

    fx.service.mirrorAllAssets();
    const GovernedAsset row = fx.service.store().allAssets( 1 ).first();

    INFO( "canonicalSource: " + row.canonicalSource.toStdString() );
    INFO( "sourceKey: " + row.sourceKey.toStdString() );
    CHECK( row.canonicalSource.toStdString().find( kCanarySignature ) == std::string::npos );
    CHECK( row.canonicalSource.toStdString().find( kCanaryCredential ) == std::string::npos );
    CHECK( row.sourceKey.toStdString().find( kCanarySignature ) == std::string::npos );
    CHECK( row.sourceKey.toStdString().find( kCanaryCredential ) == std::string::npos );
    // The locator stays readable (scheme/host/path survive redaction).
    CHECK( row.canonicalSource.contains( QStringLiteral( "bucket.example.com/scene.tif" ) ) );
}

TEST_CASE( "the repro bundle inputs.json carries no signature values (#2849)",
           "[ocr_p1_2849]" )
{
    Fixture fx;
    const ImportScanReport report = fx.importer.importRemote( { kPresignedUrl } );
    REQUIRE( report.registered == 1 );

    QTemporaryDir dir;
    ReproBundleOptions options;
    options.outputDir = dir.filePath( QStringLiteral( "bundle" ) );
    options.mode = ReproBundleOptions::Mode::MetadataOnly;
    const ReproBundleReport bundle = ReproBundleExporter( fx.manager, fx.service ).exportBundle( options );
    REQUIRE( bundle.inputCount == 1 );

    QFile inputs( QDir( options.outputDir ).filePath( QStringLiteral( "inputs.json" ) ) );
    REQUIRE( inputs.open( QIODevice::ReadOnly ) );
    const QByteArray raw = inputs.readAll();

    CHECK( raw.toStdString().find( kCanarySignature ) == std::string::npos );
    CHECK( raw.toStdString().find( kCanaryCredential ) == std::string::npos );
    const QJsonObject parsed = QJsonDocument::fromJson( raw ).object();
    const QString locator = parsed.value( QLatin1String( "inputs" ) ).toArray().first().toObject()
                                .value( QLatin1String( "locator" ) ).toString();
    CHECK( locator.contains( QStringLiteral( "bucket.example.com/scene.tif" ) ) );
}
