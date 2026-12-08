/***************************************************************************
  tests/test_buildci_swarm_w2b_05.cpp — Cluster W2b-05 regression cases.

  Pins the pi E2E repair: the restart-durable E2E probes both build-dev
  and build for surface_mcp_host. The checkpoint protocol suites must also
  exist for their CI registration (cross-file).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_buildci_swarm_w2b_05";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "restart E2E probes both build layouts", "[buildci][w2b_05][pi]" )
{
  const QString test = readText( QStringLiteral( "pi/test/r30_t05_e2e_restart_durable.test.mjs" ) );
  REQUIRE_FALSE( test.isEmpty() );
  CHECK( test.contains( QStringLiteral( "join(repoRoot, \"build-dev\", \"tests\", \"surface_mcp_host\")" ) ) );
  CHECK( test.contains( QStringLiteral( "join(repoRoot, \"build\", \"tests\", \"surface_mcp_host\")" ) ) );
}

TEST_CASE( "checkpoint suites exist for CI registration", "[buildci][w2b_05][pi]" )
{
  ensureQgisApplication();
  for ( const QString &name : { QStringLiteral( "checkpoint-protocol.test.mjs" ),
                                QStringLiteral( "checkpoint-migrate.test.mjs" ),
                                QStringLiteral( "checkpoint-redaction.test.mjs" ) } )
  {
    const QFileInfo info( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "pi/product-runtime/test/" ) + name ) );
    CHECK( info.exists() );
    CHECK( info.size() > 0 );
  }
}
