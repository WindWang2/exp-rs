/***************************************************************************
  tests/test_mixed_swarm_w6b_09.cpp — Cluster W6b-09 regression case.

  Root CMake configure contracts must fail closed, report dependency state
  truthfully, and avoid silent target omission.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QString>

namespace
{
QString rootCMake()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "CMakeLists.txt" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
}

TEST_CASE( "root CMake release versions and compiler launcher chain are explicit [w6b-09-root-release]",
           "[buildci][w6b_09][cmake]" )
{
  const QString cmake = rootCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "option(ENABLE_LOCAL_BUILD_SHORTCUTS \"Skip git version detection for faster local builds\" OFF)" ) ) );
  CHECK( cmake.contains( QStringLiteral( "if(SICNU_ENABLE_PACKAGING AND ENABLE_LOCAL_BUILD_SHORTCUTS)" ) ) );
  CHECK( cmake.contains( QStringLiteral( "set(ENABLE_LOCAL_BUILD_SHORTCUTS OFF CACHE BOOL \"Skip git version detection for faster local builds\" FORCE)" ) ) );

  CHECK( cmake.contains( QStringLiteral( "set(CMAKE_CXX_COMPILER_LAUNCHER \"${CMAKE_SOURCE_DIR}/cmake/raise-compiler-stack.sh;${CMAKE_CXX_COMPILER_LAUNCHER}\")" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "AND NOT CMAKE_CXX_COMPILER_LAUNCHER" ) ) );
}

TEST_CASE( "root CMake dependency discovery fails closed and reports absence truthfully [w6b-09-root-deps]",
           "[buildci][w6b_09][cmake]" )
{
  const QString cmake = rootCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "if(WITH_AUTH AND NOT QCA_FOUND)" ) ) );
  CHECK( cmake.contains( QStringLiteral( "WITH_AUTH requires QCA" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "include_directories(SYSTEM /usr/include/qt6/Qca-qt6/QtCrypto)" ) ) );

  const int keychainPos = cmake.indexOf( QStringLiteral( "find_package(Qt6Keychain QUIET)" ) );
  const int keychainAbsentPos = cmake.indexOf( QStringLiteral( "sicnu_dep_note(Qt6Keychain MODE \"absent\" PATH \"\")" ), keychainPos );
  REQUIRE( keychainPos >= 0 );
  CHECK( keychainAbsentPos > keychainPos );

  CHECK( cmake.contains( QStringLiteral( "if(NOT TARGET jsoncpp AND NOT JSONCPP_LIBRARIES)" ) ) );
  CHECK( cmake.contains( QStringLiteral( "jsoncpp not found: install libjsoncpp-dev or set jsoncpp_DIR" ) ) );
  CHECK( cmake.contains( QStringLiteral( "sicnu_dep_note(jsoncpp MODE \"absent\" PATH \"\")" ) ) );
}

TEST_CASE( "root CMake WITH_GUI gates both config macro and GUI subdirectories [w6b-09-root-gui]",
           "[buildci][w6b_09][cmake]" )
{
  const QString cmake = rootCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const int optionPos = cmake.indexOf( QStringLiteral( "option(WITH_GUI \"Build the Qt GUI library and desktop application\" ON)" ) );
  const int haveGuiPos = cmake.indexOf( QStringLiteral( "set(HAVE_GUI TRUE)" ), optionPos );
  const int guiSubdirPos = cmake.indexOf( QStringLiteral( "add_subdirectory(src/gui)" ), haveGuiPos );
  const int appSubdirPos = cmake.indexOf( QStringLiteral( "add_subdirectory(src/app)" ), guiSubdirPos );
  REQUIRE( optionPos >= 0 );
  CHECK( haveGuiPos > optionPos );
  CHECK( guiSubdirPos > haveGuiPos );
  CHECK( appSubdirPos > guiSubdirPos );
  CHECK( cmake.contains( QStringLiteral( "if(WITH_GUI)\n  add_subdirectory(src/gui)\nendif()" ) ) );
  CHECK( cmake.contains( QStringLiteral( "if(WITH_GUI)\n  add_subdirectory(src/app)\nendif()" ) ) );
}

TEST_CASE( "root CMake keeps top-level Qt discovery singular and documents options [w6b-09-root-hygiene]",
           "[buildci][w6b_09][cmake]" )
{
  const QString cmake = rootCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "Core5Compat Test LinguistTools)" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "find_package(Qt6 REQUIRED COMPONENTS LinguistTools)" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "set(ENV{LSAN_OPTIONS}" ) ) );
  CHECK( cmake.contains( QStringLiteral( "SicnuTestEnv" ) ) );
  CHECK( cmake.contains( QStringLiteral( "OpenCV 4/5 use different component names" ) ) );

  const QRegularExpression emptyOption( QStringLiteral( "option\\([^\\s)]+\\s+\"\"\\s+(?:ON|OFF)\\)" ) );
  CHECK_FALSE( emptyOption.match( cmake ).hasMatch() );
}

TEST_CASE( "root CMake does not silently omit cli or agent ops subdirectories [w6b-09-root-subdirs]",
           "[buildci][w6b_09][cmake]" )
{
  const QString cmake = rootCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "add_subdirectory(src/cli)" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "if(TARGET sicnu_operators)\n  add_subdirectory(src/cli)\nendif()" ) ) );
  CHECK( cmake.contains( QStringLiteral( "if(WITH_GUI)\n  add_subdirectory(src/app/agent_ops)\nendif()" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "if(TARGET sicnu_experiment AND TARGET Qt6::Widgets)" ) ) );
}
