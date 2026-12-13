/***************************************************************************
  tests/test_buildci_swarm_w6b_16.cpp — Cluster W6b-16 regression case.

  Runtime verification is a release gate. It must use Python's isolated,
  bytecode-free mode at configure time and again in the generated install
  script, matching the Pi runtime gate.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "Python runtime verification uses isolated interpreter mode [F-O-build-cmake-01-01]",
           "[buildci][w6b_16][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/PythonRuntime.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "COMMAND \"${Python_EXECUTABLE}\" -I -B \"${_sicnu_python_prepare}\"" ) ) );
  CHECK( text.contains( QStringLiteral( "COMMAND [==[@Python_EXECUTABLE@]==] -I -B [==[@_sicnu_python_prepare@]==]" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "COMMAND \"${Python_EXECUTABLE}\" \"${_sicnu_python_prepare}\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "COMMAND [==[@Python_EXECUTABLE@]==] [==[@_sicnu_python_prepare@]==]" ) ) );
}
