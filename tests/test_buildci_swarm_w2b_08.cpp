/***************************************************************************
  tests/test_buildci_swarm_w2b_08.cpp — Cluster W2b-08 regression cases.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "sanitizer workflow tells the truth about leak detection", "[buildci][w2b_08][ci]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( ".github/workflows/ci.yml" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  const int sanitizerPos = text.indexOf( QStringLiteral( "Execute Sanitizer CTest Suite" ) );
  REQUIRE( sanitizerPos >= 0 );
  const QString section = text.mid( sanitizerPos, 2600 );
  CHECK( section.contains( QStringLiteral( "LSAN_OPTIONS: \"detect_leaks=0\"" ) ) );
  CHECK( section.contains( QStringLiteral( "ASAN_OPTIONS: \"halt_on_error=1:detect_leaks=0:detect_odr_violation=0\"" ) ) );
  CHECK( section.contains( QStringLiteral( "Leak detection is deliberately OFF" ) ) );
  CHECK_FALSE( section.contains( QStringLiteral( "Leak detection stays enabled" ) ) );
}

TEST_CASE( "sanitizer lane prepares and uses the pinned managed Python runtime", "[buildci][w2b_08][ci]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( ".github/workflows/ci.yml" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  const int configurePos = text.indexOf( QStringLiteral( "Configure CMake with Sanitizers" ) );
  const int executePos = text.indexOf( QStringLiteral( "Execute Sanitizer CTest Suite" ) );
  REQUIRE( configurePos >= 0 );
  REQUIRE( executePos > configurePos );
  const QString configure = text.mid( configurePos, executePos - configurePos );
  const QString execute = text.mid( executePos, 2600 );
  CHECK( configure.contains( QStringLiteral( "-DPython_EXECUTABLE=/usr/bin/python3" ) ) );
  CHECK( text.contains( QStringLiteral( "Verify managed Python agent execution offline (sanitizers)" ) ) );
  CHECK( text.contains( QStringLiteral( "prepare_python_runtime.py --destination build-sanitizer/python-runtime" ) ) );
  CHECK( text.contains( QStringLiteral( "build-sanitizer/test_python_agent_mvp --reporter compact" ) ) );
  CHECK( text.contains( QStringLiteral( "SICNU_TEST_PYTHON_ENV_ROOT: ${{ runner.temp }}/sicnu-python-agent-environments" ) ) );
}
