// tests/app_swarm_main.cpp — shared Catch2 entry point for the app/agent
// swarm binaries.
//
// The per-case harnesses intentionally leak their QgsApplication so a case
// can run standalone. On Qt 6.8 that leaked application crashes in QGIS
// static teardown after the test reports success (CI run 47804250216), while
// running QgsApplication::exitQgis() after the cases can free QGIS objects a
// fixture still holds (local free(): invalid size). A test binary has no
// resource contract to honour after its cases finish: flush the reporters and
// terminate without running destructors. The OS reclaims the process image.

#include <catch2/catch_session.hpp>

#include <qgsapplication.h>
#include <qgsproject.h>

#include <cstdio>
#include <cstdlib>
#include <iostream>

int main( int argc, char *argv[] )
{
  // QgsApplication is deliberately leaked: no destructor, no static teardown.
  // File-scope static keeps it reachable (qApp) without an unused-variable
  // warning and without a destructor registration.
  static auto *application = new QgsApplication( argc, argv, true );
  static_cast<void>( application ); // silence unused-variable in all build types
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  const int rc = Catch::Session().run( argc, argv );
  std::cout.flush();
  std::cerr.flush();
  std::fflush( nullptr );
  std::_Exit( rc );
}
