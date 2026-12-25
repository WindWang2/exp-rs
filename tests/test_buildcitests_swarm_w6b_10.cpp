/***************************************************************************
  tests/test_buildcitests_swarm_w6b_10.cpp — Cluster W6b-10 regression case.

  CMakePresets.json contract: the release-package preset advertises "with
  LTO", so the IPO enable must be pinned per-config in the preset itself —
  the CMakeLists ENABLE_LTO path keys off CMAKE_BUILD_TYPE, which is empty
  for multi-config MSVC generators — and every test-enabled configure preset
  must have a matching testPreset.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>

TEST_CASE( "release-package preset pins per-config IPO and testPresets cover test-enabled presets [R1-build-ci-tests-P3-19]",
           "[buildcitests][w6b_10][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
      QStringLiteral( "CMakePresets.json" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
  REQUIRE( doc.isObject() );

  const QJsonArray configurePresets = doc.object().value( QStringLiteral( "configurePresets" ) ).toArray();
  const QJsonArray testPresets = doc.object().value( QStringLiteral( "testPresets" ) ).toArray();
  REQUIRE_FALSE( configurePresets.isEmpty() );

  bool sawReleasePackage = false;
  QJsonObject releaseCache;
  QStringList testEnabledPresets;
  for ( const QJsonValue &v : configurePresets )
  {
    const QJsonObject preset = v.toObject();
    if ( preset.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "release-package" ) )
    {
      sawReleasePackage = true;
      releaseCache = preset.value( QStringLiteral( "cacheVariables" ) ).toObject();
    }
    if ( preset.value( QStringLiteral( "cacheVariables" ) ).toObject()
             .value( QStringLiteral( "ENABLE_TESTS" ) ).toString() == QStringLiteral( "ON" ) )
    {
      testEnabledPresets << preset.value( QStringLiteral( "name" ) ).toString();
    }
  }
  REQUIRE( sawReleasePackage );

  // Pre-fix the preset relied solely on ENABLE_LTO, which CMakeLists honors
  // only inside `if(CMAKE_BUILD_TYPE STREQUAL "Release")` — empty for the
  // multi-config Visual Studio generators Windows developers default to, so
  // MSVC release archives silently carried no LTO.
  CHECK( releaseCache.value( QStringLiteral( "ENABLE_LTO" ) ).toString() == QStringLiteral( "ON" ) );
  CHECK( releaseCache.value( QStringLiteral( "CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE" ) ).toString()
         == QStringLiteral( "ON" ) );

  // The "missing testPresets" half of the finding must stay fixed: every
  // configure preset that enables the test suite has a ctest preset.
  QStringList testPresetNames;
  for ( const QJsonValue &v : testPresets )
    testPresetNames << v.toObject().value( QStringLiteral( "configurePreset" ) ).toString();
  CHECK_FALSE( testPresetNames.isEmpty() );
  for ( const QString &name : testEnabledPresets )
    CHECK( testPresetNames.contains( name ) );
}
