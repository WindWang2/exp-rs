/***************************************************************************
  tests/test_buildci_swarm_w2b_26.cpp — Cluster W2b-26 regression case.

  The plugin scaffold's native entrypoint is a platform library name; pinning
  the generator text is the CI contract for this developer-tool script.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "exprs_new_plugin: native entrypoint suffix follows the scaffold platform [F-O-scripts-03-03]",
           "[buildci][w2b_26][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/exprs_new_plugin.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def native_library_name(target: str) -> str:" ) ) );
  CHECK( script.contains( QStringLiteral( "sys.platform.startswith((\"win\", \"cygwin\", \"msys\"))" ) ) );
  CHECK( script.contains( QStringLiteral( "suffix = \".dll\"" ) ) );
  CHECK( script.contains( QStringLiteral( "elif sys.platform == \"darwin\"" ) ) );
  CHECK( script.contains( QStringLiteral( "suffix = \".dylib\"" ) ) );
  CHECK( script.contains( QStringLiteral( "suffix = \".so\"" ) ) );
  CHECK( script.contains( QStringLiteral( "entrypoint = native_library_name(parts[\"target\"])" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "entrypoint = f\"lib{parts['target']}.so\"" ) ) );
}
