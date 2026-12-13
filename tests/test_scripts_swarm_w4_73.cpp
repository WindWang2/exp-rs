/***************************************************************************
  tests/test_scripts_swarm_w4_73.cpp — Cluster W4-73 regression case.

  gen_model_library.manifest must not carry a leftover conditional whose only
  body is pass: either an output-contract check must enforce something or the
  dead branch must not masquerade as one.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "model library generator: output assembly has no no-op pass branch [R1-scripts-P3-24]",
           "[scripts][w4_73]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
                QStringLiteral( "scripts/gen_model_library.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  CHECK_FALSE( text.contains( QStringLiteral( "if not m[\"output\"].get(\"classes\") and not tensor_names and not uncertainty:" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "\n        pass\n" ) ) );
  CHECK( text.contains( QStringLiteral( "if uncertainty:\n        m[\"output\"][\"uncertainty\"] = uncertainty\n    return m" ) ) );
}
