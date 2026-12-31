// test_contract_rulings_w1_data.cpp — ADR 0224 behavior contracts for the
// data-layer rulings: EN-29-F09 (workspace save refusal on a store that
// cannot be snapshotted) and X-EN-06-F15 (SourceKey splits by auth binding).
//
// Each TEST_CASE pins ONE reading of the ledger entry: an implementation
// switched to the OTHER reading fails the case (mutation check recorded in
// .planning/product-contract-rulings-202612/EVIDENCE.md).
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QVector>

#include <string>

#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/data_result.h"
#include "data/governance/workspace_service.h"
#include "data/source_descriptor.h"

#include "vector_test_fixtures.h"

using sicnu::data::DataManager;
using sicnu::data::RegisterRequest;
using sicnu::data::RegisterResult;
using sicnu::data::SourceDescriptor;
using sicnu::workspace::WorkspaceService;

namespace
{

SourceDescriptor ogrDescriptor( const QString &path )
{
  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "ogr" );
  descriptor.canonicalSource = path;
  return descriptor;
}

} // namespace

TEST_CASE( "EN-29-F09: a failed live snapshot refuses the save typed and "
           "closes the store",
           "[contract_rulings][EN-29-F09]" )
{
  // Reading (a) / ADR 0224: when the live snapshot cannot complete, the save
  // fails with a typed error carrying the rebuild-index recovery hint and the
  // store is CLOSED — no further writes against a possibly-corrupt store.
  // Reading (b) ("write anyway, mark the payload degraded") would keep the
  // store open and return success, failing every assertion below.
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString dbPath = dir.filePath( QStringLiteral( "project.governance.db" ) );

  WorkspaceService service;
  REQUIRE( service.openStore( dbPath ) );
  // Prime the 2 s positive probe cache exactly like a real save cycle: the
  // probe PASSES now, so the snapshot below proceeds with live==true and has
  // to discover the failure on its own (the ledger's in-window scenario).
  REQUIRE( service.storeIntegrityOk() );

  // An existing DIRECTORY cannot host the snapshot DB — sqlite3_open_v2
  // fails deterministically, driving the mid-copy refusal branch.
  const QString directoryTarget = dir.filePath( QStringLiteral( "not-a-db-dir" ) );
  REQUIRE( QDir().mkpath( directoryTarget ) );

  INFO( "lastSaveFailure before the attempt: "
        << service.lastSaveFailure().toStdString() );
  REQUIRE( service.lastSaveFailure().isEmpty() );

  const bool saved = service.saveStoreAs( directoryTarget );
  CHECK_FALSE( saved );
  CHECK( service.lastSaveFailure().contains(
    QLatin1String( "workspace store save refused" ) ) );
  CHECK( service.lastSaveFailure().contains(
    QLatin1String( "rebuild the governance index" ) ) );
  // The refusal closes the store: no further writes against it.
  CHECK_FALSE( service.isStoreOpen() );
  CHECK_FALSE( service.storeIntegrityOk() );
}

TEST_CASE( "EN-29-F09: a complete serialization stays typed-complete and a "
           "healthy Save As reports no failure",
           "[contract_rulings][EN-29-F09]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString dbPath = dir.filePath( QStringLiteral( "project.governance.db" ) );

  WorkspaceService service;
  REQUIRE( service.openStore( dbPath ) );

  const QJsonObject document = service.toProjectJson();
  CHECK( document.contains( QLatin1String( "datasets" ) ) );
  CHECK( service.lastSerializationComplete() );
  CHECK( service.hasCachedProjectJson() );

  QTemporaryDir targetDir;
  REQUIRE( targetDir.isValid() );
  const QString target = targetDir.filePath( QStringLiteral( "copy.governance.db" ) );
  REQUIRE( service.saveStoreAs( target ) );
  CHECK( service.lastSaveFailure().isEmpty() );
  CHECK( service.isStoreOpen() );
}

TEST_CASE( "X-EN-06-F15: auth-less descriptors keep the legacy URL-level "
           "identity, auth-bearing ones split by credential",
           "[contract_rulings][X-EN-06-F15]" )
{
  // Reading (a) / ADR 0224, conditional form: only a NON-EMPTY authConfigId
  // joins the identity. Reading (b) (URL-level dedup regardless of auth)
  // would dedup the auth-bearing registrations below, failing the checks.
  const QString geoJson = vector_test_fixtures::syntheticGeoJsonPath();

  DataManager manager;
  RegisterRequest first;
  first.source = ogrDescriptor( geoJson );
  const RegisterResult firstResult = manager.registerSource( first );
  REQUIRE_FALSE( firstResult.assetId.isNull() );

  // Same URL, no auth: legacy identity — deduplicates (old projects keep
  // their dedup continuity; nothing to migrate).
  RegisterRequest authlessRepeat;
  authlessRepeat.source = ogrDescriptor( geoJson );
  const RegisterResult authlessResult = manager.registerSource( authlessRepeat );
  REQUIRE_FALSE( authlessResult.assetId.isNull() );
  CHECK( authlessResult.assetId == firstResult.assetId );
  CHECK( authlessResult.reusedExisting );

  // Same URL, auth A: a NEW identity — split from the auth-less asset.
  RegisterRequest withAuthA;
  withAuthA.source = ogrDescriptor( geoJson );
  withAuthA.source.authConfigId = QStringLiteral( "auth-config-a" );
  const RegisterResult authAResult = manager.registerSource( withAuthA );
  REQUIRE_FALSE( authAResult.assetId.isNull() );
  CHECK_FALSE( authAResult.reusedExisting );
  CHECK_FALSE( authAResult.assetId == firstResult.assetId );

  // Same URL, auth B: yet another credential identity.
  RegisterRequest withAuthB;
  withAuthB.source = ogrDescriptor( geoJson );
  withAuthB.source.authConfigId = QStringLiteral( "auth-config-b" );
  const RegisterResult authBResult = manager.registerSource( withAuthB );
  REQUIRE_FALSE( authBResult.assetId.isNull() );
  CHECK_FALSE( authBResult.reusedExisting );
  CHECK_FALSE( authBResult.assetId == authAResult.assetId );

  // Same URL, auth A again: dedups within the credential identity.
  RegisterRequest withAuthARepeat;
  withAuthARepeat.source = ogrDescriptor( geoJson );
  withAuthARepeat.source.authConfigId = QStringLiteral( "auth-config-a" );
  const RegisterResult authARepeatResult = manager.registerSource( withAuthARepeat );
  REQUIRE_FALSE( authARepeatResult.assetId.isNull() );
  CHECK( authARepeatResult.assetId == authAResult.assetId );
  CHECK( authARepeatResult.reusedExisting );
}

TEST_CASE( "X-EN-06-F15: SourceKey equality keeps the legacy identity for "
           "empty auth bindings",
           "[contract_rulings][X-EN-06-F15]" )
{
  SourceDescriptor authless;
  authless.providerKey = QStringLiteral( "gdal" );
  authless.canonicalSource = QStringLiteral( "/data/scene.tif" );
  authless.subdataset = QStringLiteral( "sub=0" );

  SourceDescriptor sameAuthless = authless;
  CHECK( sameAuthless.sourceKey() == authless.sourceKey() );

  // An empty-vs-nonempty auth binding is a DIFFERENT identity (the empty
  // side keeps the legacy identity string).
  SourceDescriptor withAuth = authless;
  withAuth.authConfigId = QStringLiteral( "auth-x" );
  CHECK_FALSE( withAuth.sourceKey() == authless.sourceKey() );

  SourceDescriptor sameAuth = withAuth;
  sameAuth.dataOptions.insert( QStringLiteral( "option" ), QStringLiteral( "same" ) );
  withAuth.dataOptions.insert( QStringLiteral( "option" ), QStringLiteral( "same" ) );
  CHECK( sameAuth.sourceKey() == withAuth.sourceKey() );
}
