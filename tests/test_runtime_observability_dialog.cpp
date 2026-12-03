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

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QTemporaryDir>

#include <cctype>
#include <fstream>
#include <iterator>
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
