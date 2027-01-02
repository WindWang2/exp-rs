/***************************************************************************
  tests/test_buildci_swarm_w6b_55.cpp — Cluster W6b-55 regression cases.

  tests/CMakeLists.txt is executable build infrastructure.  These source
  contracts pin the registration semantics that otherwise disappear only in
  target-scoped builds, parallel ctest lanes, or no-OpenCV configures.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <string>

namespace {

QString readRepoFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

QString readTestsCMake()
{
  return readRepoFile( QStringLiteral( "tests/CMakeLists.txt" ) );
}

int countOccurrences( const QString &text, const QString &needle )
{
  int count = 0;
  int pos = 0;
  while ( ( pos = text.indexOf( needle, pos ) ) >= 0 )
  {
    ++count;
    pos += needle.size();
  }
  return count;
}

bool hasDependency( const QString &cmake, const QString &owner, const QString &dependency )
{
  const QRegularExpression re(
    QStringLiteral( "add_dependencies\\s*\\(\\s*%1\\s+([^\\)]*)\\)" )
      .arg( QRegularExpression::escape( owner ) ),
    QRegularExpression::DotMatchesEverythingOption );
  QRegularExpressionMatchIterator it = re.globalMatch( cmake );
  while ( it.hasNext() )
  {
    const QRegularExpressionMatch match = it.next();
    const QStringList dependencies = match.captured( 1 ).split(
      QRegularExpression( QStringLiteral( "\\s+" ) ), Qt::SkipEmptyParts );
    if ( dependencies.contains( dependency ) )
      return true;
  }
  return false;
}

QString propertiesBlock( const QString &cmake, const QString &testName )
{
  const QString needle = QStringLiteral( "set_tests_properties(%1 PROPERTIES" ).arg( testName );
  const int start = cmake.indexOf( needle );
  if ( start < 0 )
    return QString();
  const int end = cmake.indexOf( QLatin1Char( ')' ), start );
  if ( end < 0 )
    return QString();
  return cmake.mid( start, end - start + 1 );
}

} // namespace

TEST_CASE( "project lifecycle stress registration is serial and bounded [F-O-build-tests-registration-01-03/F-O-build-tests-registration-02-03]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( countOccurrences( cmake, QStringLiteral( "sicnu_discover_tests(test_project_lifecycle_stress" ) ) == 1 );
  // landing-verify-uncompiled-merges-202701 (needle updated): the 184-label
  // correction appended LABELS SLOW to every explicit TIMEOUT >= 300
  // registration — this line's own w6b_55 rule. Serial + bounded unchanged.
  CHECK( cmake.contains( QStringLiteral( "sicnu_discover_tests(test_project_lifecycle_stress RUN_SERIAL TRUE TIMEOUT 600 LABELS SLOW)" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "sicnu_discover_tests(test_project_lifecycle_stress)" ) ) );
}

TEST_CASE( "layout tools registers outside the OpenCV classification gate [F-O-build-tests-registration-01-04/F-O-build-tests-registration-02-01]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const int sectionPos = cmake.indexOf( QStringLiteral( "# Phase 10A Task 10.2" ) );
  const int ifPos = cmake.indexOf( QStringLiteral( "if(TARGET qgis_app_classify)" ), sectionPos );
  const int endifPos = cmake.indexOf( QStringLiteral( "endif()" ), ifPos );
  const int layoutPos = cmake.indexOf( QStringLiteral( "sicnu_add_test(test_layout_tools)" ), sectionPos );
  const int nextSectionPos = cmake.indexOf( QStringLiteral( "# Classification & Object Intelligence 11.0" ), endifPos );
  const int skipMessagePos = cmake.indexOf( QStringLiteral( "message(STATUS \"OpenCV-dependent classification tests skipped: qgis_app_classify unavailable\")" ), ifPos );

  REQUIRE( sectionPos >= 0 );
  REQUIRE( ifPos > sectionPos );
  REQUIRE( endifPos > ifPos );
  REQUIRE( layoutPos >= 0 );
  REQUIRE( nextSectionPos > endifPos );
  CHECK( countOccurrences( cmake, QStringLiteral( "sicnu_add_test(test_layout_tools)" ) ) == 1 );
  CHECK( layoutPos > endifPos );
  CHECK( layoutPos < nextSectionPos );
  CHECK( skipMessagePos > ifPos );
  CHECK( skipMessagePos < endifPos );
}

TEST_CASE( "target-file subprocess definitions carry target build dependencies [F-O-build-tests-registration-01-05/F-O-build-tests-registration-04-03]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const QRegularExpression blockRe(
    QStringLiteral( "target_compile_definitions\\s*\\(\\s*([^\\s\\)]+)(.*?)\\)" ),
    QRegularExpression::DotMatchesEverythingOption );
  const QRegularExpression targetFileRe( QStringLiteral( "\\$<TARGET_FILE:([^>]+)>" ) );

  int pairCount = 0;
  QStringList missing;
  QRegularExpressionMatchIterator blockIt = blockRe.globalMatch( cmake );
  while ( blockIt.hasNext() )
  {
    const QRegularExpressionMatch block = blockIt.next();
    const QString owner = block.captured( 1 );
    const QString body = block.captured( 2 );
    QRegularExpressionMatchIterator depIt = targetFileRe.globalMatch( body );
    while ( depIt.hasNext() )
    {
      const QString dependency = depIt.next().captured( 1 );
      ++pairCount;
      if ( !hasDependency( cmake, owner, dependency ) )
        missing << QStringLiteral( "%1 -> %2" ).arg( owner, dependency );
    }
  }

  REQUIRE( pairCount >= 26 );
  INFO( missing.join( ", " ).toStdString() );
  CHECK( missing.isEmpty() );
  CHECK( hasDependency( cmake, QStringLiteral( "test_r27_t02_worker_lease" ), QStringLiteral( "sicnu_worker" ) ) );
  CHECK( hasDependency( cmake, QStringLiteral( "test_swarm_fix_workflow_cli" ), QStringLiteral( "sicnu_geo_rs_cli" ) ) );
  CHECK( hasDependency( cmake, QStringLiteral( "test_surface_parity" ), QStringLiteral( "sicnu_geo_rs_cli" ) ) );
  CHECK( hasDependency( cmake, QStringLiteral( "test_worker_host" ), QStringLiteral( "sicnu_worker" ) ) );
}

TEST_CASE( "obsolete r4 agent loop whole archive patch stays retired [F-O-build-tests-registration-01-06]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK_FALSE( cmake.contains( QStringLiteral( "foreach( r4_agent_link_target IN ITEMS" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "target_link_libraries( ${r4_agent_link_target}" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "DELETE this block once #1335 lands" ) ) );
  CHECK( cmake.contains( QStringLiteral( "#1335 has landed" ) ) );
  CHECK( cmake.contains( QStringLiteral( "sicnu_agent's public edge now carries sicnu_agent_loop with WHOLE_ARCHIVE" ) ) );

  const QString agentCmake = readRepoFile( QStringLiteral( "src/agent/CMakeLists.txt" ) );
  REQUIRE_FALSE( agentCmake.isEmpty() );
  CHECK( agentCmake.contains( QStringLiteral( "target_link_libraries(sicnu_agent PUBLIC" ) ) );
  CHECK( agentCmake.contains( QStringLiteral( "$<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>" ) ) );
  CHECK( agentCmake.contains( QStringLiteral( "sicnu_agent_ops" ) ) );
}

TEST_CASE( "run serial is registered as a test property not a target property [F-O-build-tests-registration-02-02]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "sicnu_discover_tests(test_workflow_resume_provenance RUN_SERIAL TRUE)" ) ) );
  const QRegularExpression targetRunSerial(
    QStringLiteral( "set_target_properties\\s*\\([^\\)]*RUN_SERIAL\\s+TRUE" ),
    QRegularExpression::DotMatchesEverythingOption );
  CHECK_FALSE( cmake.contains( targetRunSerial ) );
}

TEST_CASE( "embedded python registrations serialize every worker pool [F-O-build-tests-registration-02-04]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const QStringList pythonTests = {
    QStringLiteral( "test_python_engine" ),
    QStringLiteral( "test_python_plugin_manager" ),
    QStringLiteral( "test_plugin_host" ),
    QStringLiteral( "test_python_plugin_host" ),
    QStringLiteral( "test_python_processing_provider" ),
    QStringLiteral( "test_python_script_editor" )
  };
  for ( const QString &name : pythonTests )
  {
    const QString registration = QStringLiteral( "sicnu_discover_tests(%1 RUN_SERIAL TRUE)" ).arg( name );
    CHECK( cmake.contains( registration ) );
  }
  CHECK( cmake.contains( QStringLiteral( "so no two Python worker pools run at once" ) ) );
}

TEST_CASE( "workflow crash helper uses target file genex and build dependency [F-O-build-tests-registration-02-05]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  CHECK( cmake.contains( QStringLiteral( "SICNU_TEST_CRASH_HELPER=\"$<TARGET_FILE:workflow_crash_helper>\"" ) ) );
  CHECK( hasDependency( cmake, QStringLiteral( "test_workflow_crash_recovery_r4" ), QStringLiteral( "workflow_crash_helper" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "workflow_crash_helper.exe" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "SICNU_TEST_CRASH_HELPER=\"${CMAKE_BINARY_DIR}/workflow_crash_helper" ) ) );
}

TEST_CASE( "cli commands posix gate carries no dead windows link branch [F-O-build-tests-registration-03-04]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const int start = cmake.indexOf( QStringLiteral( "sicnu_add_test(test_cli_commands_json)" ) );
  const int end = cmake.indexOf( QStringLiteral( "add_dependencies(test_cli_commands_json sicnu_geo_rs_cli)" ), start );
  REQUIRE( start >= 0 );
  REQUIRE( end > start );
  const QString block = cmake.mid( start, end - start );

  CHECK( block.contains( QStringLiteral( "support/http_range_server.cpp" ) ) );
  CHECK_FALSE( block.contains( QStringLiteral( "if(WIN32)" ) ) );
  CHECK_FALSE( block.contains( QStringLiteral( "ws2_32" ) ) );
  CHECK( cmake.contains( QStringLiteral( "popen()/WEXITSTATUS CLI-spawn fixture is POSIX-only" ) ) );
}

TEST_CASE( "challenger stress harnesses use target names timeouts and slow labels [F-O-build-tests-registration-03-05]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const QStringList harnesses = {
    QStringLiteral( "test_challenger_m1_2_harness" ),
    QStringLiteral( "test_challenger_m2_1_harness" ),
    QStringLiteral( "test_challenger_m2_2_harness" ),
    QStringLiteral( "test_challenger_m3_1_harness" ),
    QStringLiteral( "test_challenger_m3_2_harness" )
  };
  for ( const QString &name : harnesses )
  {
    CHECK( cmake.contains( QStringLiteral( "add_test(NAME " ) + name + QStringLiteral( " COMMAND " ) + name + QStringLiteral( ")" ) ) );
    const QString props = propertiesBlock( cmake, name );
    REQUIRE_FALSE( props.isEmpty() );
    CHECK( props.contains( QStringLiteral( "TIMEOUT 300" ) ) );
    CHECK( props.contains( QStringLiteral( "LABELS SLOW" ) ) );
  }
  CHECK_FALSE( cmake.contains( QStringLiteral( "M2-Challenger: Empirical stress harness" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "M2-Challenger-2: Empirical stress harness" ) ) );
  CHECK_FALSE( cmake.contains( QStringLiteral( "M3-Challenger: Empirical stress harness" ) ) );
}

TEST_CASE( "minute-scale direct add_test gates carry explicit slow tier labels [F-O-build-tests-registration-04-04]",
           "[buildci][w6b_55][cmake]" )
{
  const QString cmake = readTestsCMake();
  REQUIRE_FALSE( cmake.isEmpty() );

  const QRegularExpression propertiesRe(
    QStringLiteral( "set_tests_properties\\s*\\((.*?)\\)" ),
    QRegularExpression::DotMatchesEverythingOption );
  const QRegularExpression timeoutRe( QStringLiteral( "\\bTIMEOUT\\s+(\\d+)" ) );
  const QRegularExpression whitespaceRe( QStringLiteral( "\\s+" ) );

  int minuteCount = 0;
  QStringList missingLabels;
  QStringList nonSlowLabels;
  QRegularExpressionMatchIterator it = propertiesRe.globalMatch( cmake );
  while ( it.hasNext() )
  {
    const QString body = it.next().captured( 1 );
    const QRegularExpressionMatch timeoutMatch = timeoutRe.match( body );
    if ( !timeoutMatch.hasMatch() )
      continue;
    const int timeout = timeoutMatch.captured( 1 ).toInt();
    if ( timeout < 300 || timeout > 900 )
      continue;

    ++minuteCount;
    const QString name = body.split( whitespaceRe, Qt::SkipEmptyParts ).value( 0 );
    if ( !body.contains( QStringLiteral( "LABELS" ) ) )
      missingLabels << name;
    else if ( !body.contains( QStringLiteral( "LABELS SLOW" ) )
              && !body.contains( QStringLiteral( "LABELS LONG_RUN" ) )
              && !name.startsWith( QStringLiteral( "platform_tier_" ) ) )
      nonSlowLabels << name;
  }

  REQUIRE( minuteCount >= 38 );
  INFO( ( missingLabels + nonSlowLabels ).join( ", " ).toStdString() );
  CHECK( missingLabels.isEmpty() );
  CHECK( nonSlowLabels.isEmpty() );

  const QStringList citedR16Gates = {
    QStringLiteral( "test_r16_E_help_data_integrity" ),
    QStringLiteral( "test_r16_E_help_parsing_robustness" ),
    QStringLiteral( "test_r16_E_help_search_perf" ),
    QStringLiteral( "test_r16_E_i18n_translation_freshness" )
  };
  for ( const QString &name : citedR16Gates )
  {
    const QString props = propertiesBlock( cmake, name );
    REQUIRE_FALSE( props.isEmpty() );
    CHECK( props.contains( QStringLiteral( "TIMEOUT" ) ) );
    CHECK( props.contains( QStringLiteral( "LABELS SLOW" ) ) );
  }
  CHECK( propertiesBlock( cmake, QStringLiteral( "test_r16_E_i18n_translation_freshness" ) ).contains( QStringLiteral( "TIMEOUT 900" ) ) );
}
