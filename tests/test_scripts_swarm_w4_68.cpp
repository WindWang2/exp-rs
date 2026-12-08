/***************************************************************************
  tests/test_scripts_swarm_w4_68.cpp — Cluster W4-68 regression case.

  test_narrow_targets.py must define every unittest class before the
  __main__ unittest.main() block; a main block placed before LinkGraphTest
  exits during direct execution before that class is even defined.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "narrow targets test: main follows LinkGraphTest [R1-scripts-P3-16]",
           "[scripts][w4_68]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
                QStringLiteral( "scripts/dev/tests/test_narrow_targets.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  const qsizetype linkGraphPos = text.indexOf( QStringLiteral( "class LinkGraphTest(unittest.TestCase):" ) );
  const qsizetype mainPos = text.indexOf( QStringLiteral( "if __name__ == \"__main__\":" ) );
  REQUIRE( linkGraphPos >= 0 );
  REQUIRE( mainPos >= 0 );
  CHECK( mainPos > linkGraphPos );
}
