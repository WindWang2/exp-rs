/***************************************************************************
  tests/test_vendored_swarm_w6b_11.cpp — Cluster W6b-11 regression case.

  Marker discipline: local modifications to upstream-derived vendored files
  must carry ANTIGRAVITY markers so the next upstream sync cannot silently
  clobber them or conflict without explanation.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "vendored Bundle.cmake carries an ANTIGRAVITY marker for its wholesale local replacement [F-VD-build-ui-01-02]",
           "[vendored][w6b_11][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
      QStringLiteral( "cmake/Bundle.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString source = QString::fromUtf8( file.readAll() );

  // Pre-fix the file replaced upstream QGIS cmake/Bundle.cmake wholesale
  // (dropping the bundle target, NSIS options and InstallRequiredSystemLibraries)
  // without any marker, so an upstream sync would silently clobber the fork's
  // packaging policy.
  CHECK( source.contains( QStringLiteral( "# ANTIGRAVITY:" ) ) );
  CHECK( source.contains( QStringLiteral( "wholesale local replacement" ) ) );
  // The fork behavior itself is unchanged: plain archive configuration.
  CHECK( source.contains( QStringLiteral( "include(CPack)" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "CREATE_NSIS" ) ) );
}
