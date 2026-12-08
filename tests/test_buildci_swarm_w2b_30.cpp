/***************************************************************************
  tests/test_buildci_swarm_w2b_30.cpp — Cluster W2b-30 regression cases.

  Pins the verification ladder's resume identity contract and its shared-host
  default build parallelism.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "verification ladder resume validates every item identity [F-O-scripts-06-01]", "[buildci][w2b_30][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/verification_ladder.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def target_identity(" ) ) );
  CHECK( script.contains( QStringLiteral( "def ctest_registration_identity(" ) ) );
  CHECK( script.contains( QStringLiteral( "filename.endswith(\"_include.cmake\")" ) ) );
  CHECK( script.contains( QStringLiteral( "def item_identity(" ) ) );
  CHECK( script.contains( QStringLiteral( "prior_stale = (current_sha == \"unknown\" or identity is None" ) ) );
  CHECK( script.contains( QStringLiteral( "or prior.get(\"identity\") != identity)" ) ) );
  CHECK( script.contains( QStringLiteral( "entry[\"identity\"] = identity" ) ) );
  CHECK( script.contains( QStringLiteral( "results[\"resumed_items\"] = resumed" ) ) );
  CHECK( script.contains( QStringLiteral( "if _item.get(\"note\") == \"resumed from state file\":" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "hashlib.sha1" ) ) );
}

TEST_CASE( "verification ladder defaults build jobs to the shared cap [F-O-scripts-06-02]", "[buildci][w2b_30][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/verification_ladder.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "return min(2, os.cpu_count() or 1)" ) ) );
  CHECK( script.contains( QStringLiteral( "default without a pin: min(2, cpus)" ) ) );
  CHECK( script.contains( QStringLiteral( "values are an explicit opt-in for larger hosts" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "return min(8, os.cpu_count() or 2)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "default without a pin: min(8, cpus)" ) ) );
}
