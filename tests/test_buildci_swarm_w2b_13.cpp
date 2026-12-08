/***************************************************************************
  tests/test_buildci_swarm_w2b_13.cpp — Cluster W2b-13 regression case.

  The determinism census feeds the public schema stamp. Its grade vocabulary
  is frozen: schema literals are empty/bit-exact/tolerance, while runtime and
  sidecar literals are empty/bit_exact/tolerance. Anything else must fail here
  before it reaches RSOperator::schema().
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "contracts/determinism_census.h"

#include <set>
#include <string>

TEST_CASE( "determinism census grades stay inside the frozen vocabulary", "[buildci][w2b_13][contracts]" )
{
  const sicnu::contracts::DeterminismCensus census = sicnu::contracts::buildDeterminismCensus( CMAKE_SOURCE_DIR );
  REQUIRE_FALSE( census.entries.empty() );

  const std::set<std::string> schemaGrades { std::string(), std::string( "bit-exact" ), std::string( "tolerance" ) };
  const std::set<std::string> runtimeGrades { std::string(), std::string( "bit_exact" ), std::string( "tolerance" ) };
  for ( const sicnu::contracts::DeterminismCensusEntry &entry : census.entries )
  {
    INFO( "operator: " << entry.operatorId );
    CHECK( schemaGrades.count( entry.schemaGrade ) == 1 );
    CHECK( runtimeGrades.count( entry.runtimeGrade ) == 1 );
    CHECK( runtimeGrades.count( entry.sidecarGrade ) == 1 );
    if ( !entry.source.gradeLiteral.empty() )
      CHECK( schemaGrades.count( entry.source.gradeLiteral ) == 1 );
  }
}
