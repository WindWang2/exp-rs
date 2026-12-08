/***************************************************************************
  tests/test_scripts_swarm_w4_72.cpp — Cluster W4-72 regression case.

  gen_lab_packs.committed() either exits for a broken checkout or returns a
  non-empty entry, so the spectral-library and mapspec call sites must not
  imply that a falsy optional entry can flow through dead defensive branches.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "lab packs: committed entries are unconditional after fail-loud lookup [R1-scripts-P3-30]",
           "[scripts][w4_72]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
                QStringLiteral( "scripts/gen_lab_packs.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  CHECK( text.contains( QStringLiteral( "sys.exit(1)" ) ) );
  CHECK( text.contains( QStringLiteral( "return {\n        \"path\": rel.replace" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "if lib:" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "if mspec:" ) ) );
  CHECK( text.contains( QStringLiteral( "\n    lib[\"role\"] = \"aux\"" ) ) );
  CHECK( text.contains( QStringLiteral( "\n    mspec = dict(mspec)" ) ) );
}
