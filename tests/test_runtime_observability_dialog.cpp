/***************************************************************************
  tests/test_runtime_observability_dialog.cpp — observability panel offscreen
  suite (track 02 WP C).

  Seams under test (public surface only):
  * four read-only sections populate from the live kernels
  * poll timer runs only while visible (1000 ms cadence)
  * the fault section reflects armed probes without mutating the registry
  * pool statistics stay untouched by a refresh (read-only behavior)
  * source-scan gate: the dialog source carries no destructive calls
 ***************************************************************************/

#include "platform/portable.h"
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QTemporaryDir>

#include <json/json.h>

#include <cctype>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "app/dialogs/runtime_observability_dialog.h"
#include "operators/runtime/model_runtime.h"
#include "runtime/observability/fault_registry.h"
#include "runtime/observability/trace.h"

#include <qgsapplication.h>

namespace
{
void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_runtime_observability_dialog";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}
} // namespace

TEST_CASE( "RuntimeObservabilityDialog populates the four sections read-only", "[runtime_observability][dialog]" )
{
  ensureQgisApplication();
  sicnu::app::RuntimeObservabilityDialog dialog;

  const auto poolBefore = sicnu::operators::runtime::ModelRuntimeRegistry::instance().poolStats();
  dialog.refreshForTests();
  const auto poolAfter = sicnu::operators::runtime::ModelRuntimeRegistry::instance().poolStats();

  // Refreshing mutates nothing: the pool counters are identical.
  CHECK( poolBefore.cachedSessions == poolAfter.cachedSessions );
  CHECK( poolBefore.totalLoads == poolAfter.totalLoads );
  CHECK( poolBefore.evictions == poolAfter.evictions );

  // GPU section: either NVML devices or an honest unavailable reason.
  const QString gpuText = dialog.sectionText( 0 );
  CHECK( ( dialog.gpuRowCount() > 0 || gpuText.contains( QStringLiteral( "Unavailable" ) ) ) );

  // Session pool section always has its stats line.
  CHECK_FALSE( dialog.sectionText( 1 ).isEmpty() );

  // Metrics section: either events (trace sink on) or the honest disabled note.
  const QString metricsText = dialog.sectionText( 2 );
  CHECK( ( dialog.metricsRowCount() > 0 || metricsText.contains( QStringLiteral( "Unavailable" ) ) ) );

  // Fault section starts at zero armed probes (tests arm and disarm below).
  CHECK( dialog.faultRowCount() == 0 );
  CHECK_FALSE( dialog.sectionText( 3 ).isEmpty() );
}

TEST_CASE( "RuntimeObservabilityDialog reflects armed faults without arming itself", "[runtime_observability][dialog][fault]" )
{
  ensureQgisApplication();
  sicnu::app::RuntimeObservabilityDialog dialog;

  {
    // RAII arming: the registry is restored even if an assertion throws.
    sicnu::runtime::observability::fault::ArmedFault guard(
      { "observability_dialog_probe", sicnu::runtime::observability::fault::Mode::Always, 1,
        "payload-for-panel" } );
    dialog.refreshForTests();
    CHECK( dialog.faultRowCount() == 1 );
  }

  // RAII teardown: the panel sees the honest zero again.
  dialog.refreshForTests();
  CHECK( sicnu::runtime::observability::fault::armedFaultCount() == 0 );
  CHECK( dialog.faultRowCount() == 0 );
}

TEST_CASE( "RuntimeObservabilityDialog polls only while visible", "[runtime_observability][dialog][poll]" )
{
  ensureQgisApplication();
  sicnu::app::RuntimeObservabilityDialog dialog;

  CHECK_FALSE( dialog.pollingForTests() );
  dialog.show();
  CHECK( dialog.pollingForTests() );
  dialog.hide();
  CHECK_FALSE( dialog.pollingForTests() );
}

TEST_CASE( "RuntimeObservabilityDialog exports the most recent metrics records", "[runtime_observability][dialog][export]" )
{
  ensureQgisApplication();
  namespace trace = sicnu::runtime::observability::trace;

  // Install a bounded ring and emit a known set of agent.run.metrics events;
  // restore the disabled state afterwards (the process sink is a global).
  auto ring = std::make_shared<trace::RingTraceSink>();
  trace::Trace::install( ring );
  for ( int i = 0; i < 7; ++i )
  {
    trace::TraceEvent event;
    event.event = "agent.run.metrics";
    event.run = QStringLiteral( "run-%1" ).arg( i ).toStdString();
    event.status = i % 2 ? "error" : "ok";
    event.durationUs = 1000 + i;
    event.tsMs = 1765267200000ll + i;
    trace::emitEvent( event );
  }
  // A non-metrics event must not leak into the export.
  {
    trace::TraceEvent noise;
    noise.event = "submitted";
    noise.run = "noise-run";
    trace::emitEvent( noise );
  }

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  sicnu::app::RuntimeObservabilityDialog dialog;
  dialog.refreshForTests();

  const QString csvPath = dir.filePath( QStringLiteral( "metrics.csv" ) );
  const QString jsonPath = dir.filePath( QStringLiteral( "metrics.json" ) );
  REQUIRE( dialog.exportMetrics( csvPath, QStringLiteral( "csv" ), 5 ) );
  REQUIRE( dialog.exportMetrics( jsonPath, QStringLiteral( "json" ), 5 ) );

  {
    std::ifstream csvIn( sicnu::portable::pathFromUtf8( csvPath.toStdString() ), std::ios::binary ); // TE-16-F08
    REQUIRE( csvIn.good() );
    const std::string csv( ( std::istreambuf_iterator<char>( csvIn ) ),
                           std::istreambuf_iterator<char>() );
    CHECK( csv.starts_with( "run,status,duration_ms,ts_ms,detail\r\n" ) );
    CHECK( csv.find( "run-6" ) != std::string::npos );     // most recent kept
    CHECK( csv.find( "run-0" ) == std::string::npos );     // 7 emitted, limit 5:
    CHECK( csv.find( "run-1" ) == std::string::npos );     // the OLDEST two drop
    CHECK( csv.find( "run-2" ) != std::string::npos );     // run-2..run-6 survive
    CHECK( csv.find( "noise-run" ) == std::string::npos ); // filter holds
  }
  {
    std::ifstream jsonIn( sicnu::portable::pathFromUtf8( jsonPath.toStdString() ), std::ios::binary ); // TE-16-F08
    REQUIRE( jsonIn.good() );
    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errors;
    REQUIRE( Json::parseFromStream( builder, jsonIn, &doc, &errors ) );
    CHECK( doc["kind"].asString() == "observability-metrics/1" );
    CHECK( doc["count"].asInt() == 5 );
    CHECK( doc["records"][4]["run"].asString() == "run-6" ); // most recent last
  }

  // Honest refusals: nothing exported without a sink / with an empty path /
  // with an unknown format (closed format set, review S4).
  CHECK_FALSE( dialog.exportMetrics( dir.filePath( QStringLiteral( "x.yaml" ) ),
                                     QStringLiteral( "yaml" ), 5 ) );
  trace::Trace::install( nullptr );
  CHECK_FALSE( dialog.exportMetrics( dir.filePath( QStringLiteral( "none.csv" ) ),
                                     QStringLiteral( "csv" ), 5 ) );
  trace::Trace::install( ring );
  CHECK_FALSE( dialog.exportMetrics( QString(), QStringLiteral( "csv" ), 5 ) );
  trace::Trace::install( nullptr ); // leave the global state as we found it
}

TEST_CASE( "RuntimeObservabilityDialog threshold evaluation stays honest without a host window",
           "[runtime_observability][dialog][alerts]" )
{
  ensureQgisApplication();
  sicnu::app::RuntimeObservabilityDialog dialog;
  // A fresh panel against a healthy environment must not invent alerts.
  dialog.refreshForTests();
  CHECK( dialog.activeAlertsForTests().empty() );
}

TEST_CASE( "observability dialog source carries no destructive widget calls", "[runtime_observability][gate]" )
{
  const std::string path =
    std::string( CMAKE_SOURCE_DIR ) + "/src/app/dialogs/runtime_observability_dialog.cpp";
  std::ifstream in( path, std::ios::binary );
  REQUIRE( in.good() );
  const std::string source( ( std::istreambuf_iterator<char>( in ) ),
                            std::istreambuf_iterator<char>() );

  // Completion gate 3: zero matches for the no-write scan (case-insensitive).
  auto containsCaseInsensitive = [&source]( const std::string &needle ) {
    for ( std::size_t i = 0; i + needle.size() <= source.size(); ++i )
    {
      std::size_t j = 0;
      while ( j < needle.size() )
      {
        const char a = source[i + j];
        const char b = needle[j];
        const auto lowA = static_cast<char>( std::tolower( static_cast<unsigned char>( a ) ) );
        const auto lowB = static_cast<char>( std::tolower( static_cast<unsigned char>( b ) ) );
        if ( lowA != lowB )
          break;
        ++j;
      }
      if ( j == needle.size() )
        return true;
    }
    return false;
  };

  CHECK_FALSE( containsCaseInsensitive( "clear" ) );
  CHECK_FALSE( containsCaseInsensitive( "remove" ) );
  CHECK_FALSE( containsCaseInsensitive( "delete" ) );
  CHECK_FALSE( containsCaseInsensitive( "reset" ) );
}
