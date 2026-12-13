/***************************************************************************
  tests/test_buildci_swarm_w6b_53.cpp — Cluster W6b-53 regression cases.

  The Windows wrapper must validate its numeric cap before using numeric IF
  comparisons, and hermetic selftest/maintenance modes must not require the
  MSVC toolchain they are designed to run without.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{

QString readBuildCmd()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/windows/build.cmd" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

} // namespace

TEST_CASE( "windows build wrapper validates numeric jobs cap before comparisons [F-O-scripts-05-04]",
           "[buildci][w6b_53][scripts]" )
{
  const QString script = readBuildCmd();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "echo %SICNU_BUILD_CAP%| findstr /r \"^[0-9][0-9]*$\" >nul || (" ) ) );
  CHECK( script.contains( QStringLiteral( "echo build.cmd: invalid SICNU_BUILD_JOBS_CAP=%SICNU_BUILD_CAP% - using 2 1>&2" ) ) );
  CHECK( script.contains( QStringLiteral( "if \"%SICNU_BUILD_CAP%\"==\"0\" (" ) ) );
  CHECK( script.contains( QStringLiteral( "echo build.cmd: invalid SICNU_BUILD_JOBS_CAP=0 - using 2 1>&2" ) ) );
  CHECK( script.contains( QStringLiteral( "set \"SICNU_BUILD_CAP=2\"" ) ) );
  CHECK( script.contains( QStringLiteral( "if %REQ% GTR %SICNU_BUILD_CAP% (" ) ) );

  const int validatePos = script.indexOf( QStringLiteral( "echo %SICNU_BUILD_CAP%| findstr" ) );
  const int zeroPos = script.indexOf( QStringLiteral( "if \"%SICNU_BUILD_CAP%\"==\"0\" (" ), validatePos );
  const int mainGotoPos = script.indexOf( QStringLiteral( "goto :main" ) );
  const int comparePos = script.indexOf( QStringLiteral( "if %REQ% GTR %SICNU_BUILD_CAP% (" ) );
  REQUIRE( validatePos >= 0 );
  CHECK( zeroPos > validatePos );
  CHECK( mainGotoPos > zeroPos );
  CHECK( comparePos > mainGotoPos );
}

TEST_CASE( "windows build selftest dispatches before vcvars for hermetic operation [F-O-scripts-05-06]",
           "[buildci][w6b_53][scripts]" )
{
  const QString script = readBuildCmd();
  REQUIRE_FALSE( script.isEmpty() );

  const QString printDispatch = QStringLiteral( "if \"%~1\"==\"--print-jobs\" goto :mode_print_jobs" );
  const QString echoDispatch = QStringLiteral( "if \"%~1\"==\"--echo-args\" goto :mode_echo_args" );
  const QString selftestDispatch = QStringLiteral( "if \"%~1\"==\"selftest\" goto :cmd_selftest" );
  CHECK( script.contains( printDispatch ) );
  CHECK( script.contains( echoDispatch ) );
  CHECK( script.contains( selftestDispatch ) );
  CHECK( script.count( printDispatch ) == 1 );
  CHECK( script.count( echoDispatch ) == 1 );
  CHECK( script.count( selftestDispatch ) == 1 );

  const int mainPos = script.indexOf( QStringLiteral( "\n:main" ) );
  const int printPos = script.indexOf( printDispatch, mainPos );
  const int echoPos = script.indexOf( echoDispatch, printPos );
  const int selftestPos = script.indexOf( selftestDispatch, echoPos );
  const int envPos = script.indexOf( QStringLiteral( "call \"%~dp0_env.cmd\"" ), selftestPos );
  const int vcvarsPos = script.indexOf( QStringLiteral( "if defined SICNU_VCVARS if not defined SICNU_VCVARS_LOADED" ), envPos );
  const int doctorPos = script.indexOf( QStringLiteral( "if \"%~1\"==\"doctor\" goto :cmd_doctor" ), vcvarsPos );
  REQUIRE( mainPos >= 0 );
  CHECK( printPos > mainPos );
  CHECK( echoPos > printPos );
  CHECK( selftestPos > echoPos );
  CHECK( envPos > selftestPos );
  CHECK( vcvarsPos > envPos );
  CHECK( doctorPos > vcvarsPos );
}
