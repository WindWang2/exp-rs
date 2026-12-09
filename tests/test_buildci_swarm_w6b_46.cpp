/***************************************************************************
  tests/test_buildci_swarm_w6b_46.cpp — Cluster W6b-46 regression case.

  Reusing vendored Boost headers is only valid when their normalized
  major.minor version matches the installed boost-libs package.  A stale or
  malformed extraction must be removed so the verified download path runs
  again instead of exiting successfully.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "boost header fetcher compares normalized versions before reuse [F-O-scripts-03-06]",
           "[buildci][w6b_46][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/fetch_boost_headers.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "boost_major_minor()" ) ) );
  CHECK( script.contains( QStringLiteral( "printf '%s\\n' \"$1\" | awk -F. 'NF >= 2 { print $1 \".\" $2 }'" ) ) );
  CHECK( script.contains( QStringLiteral( "INSTALLED_UPSTREAM=\"${FULL_VER#*:}\"" ) ) );
  CHECK( script.contains( QStringLiteral( "INSTALLED_UPSTREAM=\"${INSTALLED_UPSTREAM%%-*}\"" ) ) );
  CHECK( script.contains( QStringLiteral( "REQUIRED_MM=\"$(boost_major_minor \"${INSTALLED_UPSTREAM}\")\"" ) ) );
  CHECK( script.contains( QStringLiteral( "HDR_VER=$(sed -n 's/^#define BOOST_LIB_VERSION \"\\(.*\\)\"$/\\1/p' usr/include/boost/version.hpp | tr '_' '.')" ) ) );
  CHECK( script.contains( QStringLiteral( "HDR_MM=\"$(boost_major_minor \"${HDR_VER}\")\"" ) ) );
  CHECK( script.contains( QStringLiteral( "if [[ -n \"${HDR_MM}\" && \"${HDR_MM}\" == \"${REQUIRED_MM}\" ]]; then" ) ) );
  CHECK( script.contains( QStringLiteral( "Headers already present (Boost ${HDR_VER}, matches boost-libs ${FULL_VER})" ) ) );
  CHECK( script.contains( QStringLiteral( "Headers mismatch: found Boost ${HDR_VER:-unknown}, need ${REQUIRED_MM} from boost-libs ${FULL_VER}; refreshing" ) ) );
  CHECK( script.contains( QStringLiteral( "rm -rf usr .BUILDINFO .MTREE .PKGINFO" ) ) );

  const int existingCheckPos = script.indexOf( QStringLiteral( "if [[ -f usr/include/boost/version.hpp ]]; then" ) );
  const int mismatchPos = script.indexOf( QStringLiteral( "Headers mismatch:" ) );
  const int downloadPos = script.indexOf( QStringLiteral( "PKG_URL=" ) );
  REQUIRE( existingCheckPos >= 0 );
  CHECK( mismatchPos > existingCheckPos );
  CHECK( downloadPos > mismatchPos );
}
