/***************************************************************************
  tests/test_buildci_swarm_w2b_07.cpp — Cluster W2b-07 regression case.

  The verification environment is consumed by native Windows PROJ/GDAL
  libraries, so MSYS drive-letter paths must be converted before export.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "verification env converts MSYS data paths for native PROJ [F-O-tools-packaging-02-01]", "[buildci][w2b_07][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "tools/verification12/env.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "_exprs_native_path()" ) ) );
  CHECK( script.contains( QStringLiteral( "/[A-Za-z]/*)" ) ) );
  CHECK( script.contains( QStringLiteral( "${_exprs_rest//\\//\\\\}" ) ) );
  CHECK( script.contains( QStringLiteral( "export PROJ_DATA=\"$(_exprs_native_path" ) ) );
  CHECK( script.contains( QStringLiteral( "export GDAL_DATA=\"$(_exprs_native_path" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "export PROJ_DATA=\"$_EXPRS_VCPKG/share/proj\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "export GDAL_DATA=\"$_EXPRS_VCPKG/share/gdal\"" ) ) );
}
