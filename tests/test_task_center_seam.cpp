// test_task_center_seam.cpp — task_resource_budget2 self-containment pin.
//
// The module-includes gate reports a processing → task_center upward edge
// whenever task_resource_budget2.h includes task_resource_budget.h (the
// latter's TU compiles into sicnu_task_center, so the include attributes the
// edge across the module boundary). task_resource_budget2.h is deliberately
// self-contained: its mirroring of TaskResourceBudget is convention, not
// code. This suite pins both halves of that property: the file carries no
// include of its sibling, and the contracts it declares behave as specified
// when compiled standalone ( Catch2, Qt-free ).

#include <catch2/catch_test_macros.hpp>

#include "processing/framework/task_resource_budget2.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <chrono>

namespace
{

std::string readRepoFile( const std::string &rel )
{
  const char *root = CMAKE_SOURCE_DIR;
  std::ifstream in( std::filesystem::path( root ) / rel );
  REQUIRE( in.is_open() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

using sicnu::LatencyClass;
using sicnu::ResourceRequest;
using sicnu::ResourceUsage;
using sicnu::SchedulerLimits;
using sicnu::TaskResourceBudget2;

ResourceRequest requestOf( LatencyClass cls, unsigned int weight )
{
  ResourceRequest r;
  r.latencyClass = cls;
  r.diskReadWeight = weight;
  return r;
}

} // namespace

TEST_CASE( "task_resource_budget2 carries no include of task_resource_budget", "[task_center_seam][source-contract]" )
{
  const std::string text = readRepoFile( "src/processing/framework/task_resource_budget2.h" );
  INFO( "task_resource_budget2.h must stay self-contained (module-includes gate: "
        "its sibling's TU compiles into sicnu_task_center)" );
  // Strongest honest form: the header is std-only — it carries no local
  // #include at all, so no future include can reintroduce the module edge.
  size_t pos = 0;
  while ( ( pos = text.find( "#include \"", pos ) ) != std::string::npos )
  {
    FAIL( "task_resource_budget2.h grew a local include at byte offset "
          << pos << " — it must stay std-only" );
  }
  CHECK( text.find( "task_resource_budget.h" ) == std::string::npos );
}

TEST_CASE( "TaskResourceBudget2 admits against per-dimension caps", "[task_center_seam]" )
{
  SchedulerLimits limits;
  limits.cpuThreads = 4;
  limits.ramMb = 1000;
  limits.diskReadWeight = 100;
  TaskResourceBudget2 budget( limits );

  const auto now = std::chrono::steady_clock::now();
  // A request stamped "now" is fresh: not aged, so a Batch candidate faces
  // the interactive reserve. (A default-constructed submitStamp is epoch,
  // which agedPriority() reads as infinitely old — i.e. protected.)
  const auto fresh = [&now]( LatencyClass cls, unsigned int weight ) {
    ResourceRequest r = requestOf( cls, weight );
    r.submitStamp = now;
    return r;
  };

  SECTION( "interactive reserve bounds only fresh non-interactive candidates" )
  {
    ResourceUsage running;
    running.diskReadWeight = 80; // 80% of the disk-read lane in use
    // Reserve defaults to 25%: non-protected candidates face cap-25 = 75,
    // so 80 + 10 does not fit; Interactive admits against the full cap.
    CHECK( !budget.canLaunch( running, fresh( LatencyClass::Batch, 10 ), now ) );
    CHECK( budget.canLaunch( running, fresh( LatencyClass::Interactive, 10 ), now ) );
  }

  SECTION( "absolute dimensions gate on the cap, zero-cap dimension is unlimited" )
  {
    ResourceUsage running;
    running.cpuThreads = 3;
    ResourceRequest r = fresh( LatencyClass::Batch, 0 );
    r.cpuThreads = 2; // 3 + 2 > cap 4
    CHECK( !budget.canLaunch( running, r, now ) );
    r.cpuThreads = 1; // 3 + 1 == cap 4
    CHECK( budget.canLaunch( running, r, now ) );
    running.ramMb = 999;
    ResourceRequest bigRam = fresh( LatencyClass::Batch, 0 );
    bigRam.ramMb = 2; // ram cap reached
    CHECK( !budget.canLaunch( running, bigRam, now ) );
  }

  SECTION( "aging promotes a batch candidate into the protected lane" )
  {
    ResourceUsage running;
    running.diskReadWeight = 80;
    ResourceRequest stale = requestOf( LatencyClass::Batch, 10 );
    stale.submitStamp = now - std::chrono::milliseconds( 3 * 5000 ); // 3 promotions
    stale.priority = 2; // aged to <= 0 → protected lane
    CHECK( budget.canLaunch( running, stale, now ) );
  }

  SECTION( "nothing running: the reserve still bounds fresh batch work (never-starve is the caller's)" )
  {
    ResourceUsage running;
    CHECK( budget.canLaunch( running, fresh( LatencyClass::Batch, 50 ), now ) );
    // 100 > cap-25: TaskResourceBudget2 itself does NOT admit this — the
    // never-starve rule ("always admit when nothing is running") lives at
    // the caller (see the fitsWeight note in the header).
    CHECK( !budget.canLaunch( running, fresh( LatencyClass::Batch, 100 ), now ) );
    CHECK( budget.canLaunch( running, fresh( LatencyClass::Interactive, 100 ), now ) );
  }
}
