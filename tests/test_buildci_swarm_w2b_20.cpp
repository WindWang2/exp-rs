/***************************************************************************
  tests/test_buildci_swarm_w2b_20.cpp — Cluster W2b-20 regression case.

  The OTB superbuild runs on the shared host, so its default parallelism is
  the repository-wide -j2 ceiling rather than nproc, with explicit caps for
  any intentional exception.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "OTB build defaults to the shared-host parallel cap [F-O-scripts-01-02]", "[buildci][w2b_20][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/build_with_otb.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "SICNU_JOBS=2" ) ) );
  CHECK( script.contains( QStringLiteral( "SICNU_BUILD_JOBS_CAP" ) ) );
  CHECK( script.contains( QStringLiteral( "refusing -j${SICNU_JOBS} above the shared-host cap" ) ) );
  CHECK( script.contains( QStringLiteral( "cmake --build . --parallel \"${SICNU_JOBS}\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "SICNU_JOBS=\"$(nproc)\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "make -j\"${SICNU_JOBS}\"" ) ) );
}
