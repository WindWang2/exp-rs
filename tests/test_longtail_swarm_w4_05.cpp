/***************************************************************************
  tests/test_longtail_swarm_w4_05.cpp — Cluster W4-05 regression case.

  The review-only F-OPS-1 case dereferences max_element only after proving
  the mapping is non-empty. That guard must be REQUIRE (fatal), not CHECK:
  Catch2 continues after a failed CHECK, which made an empty mapping reach
  the dereference.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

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
} // namespace

TEST_CASE( "F-OPS-1 review test: classMapping size is fatal before max_element [R1-_longtail-P3-50]",
           "[longtail][w4_05][review-tests]" )
{
  const QString text = readText( QStringLiteral( "review/tests/F-OPS-1.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  const int fatalGuard = text.indexOf( QStringLiteral( "REQUIRE( info->postprocess.classMapping.size() == 3 );" ) );
  const int maxElement = text.indexOf( QStringLiteral( "std::max_element( info->postprocess.classMapping.begin()" ) );
  CHECK( fatalGuard >= 0 );
  CHECK( maxElement > fatalGuard );
  CHECK_FALSE( text.contains( QStringLiteral( "CHECK( info->postprocess.classMapping.size() == 3 );" ) ) );
}
