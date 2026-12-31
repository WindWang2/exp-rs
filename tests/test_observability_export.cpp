/***************************************************************************
  tests/test_observability_export.cpp — phase-2 WP C: the Qt-free metrics
  export + threshold evaluation seam (the panel stays a projection; its
  no-write contract is enforced by test_runtime_observability_dialog).

  Seams under test (public surface only):
  * sicnu::runtime::observability::recentExportRecords — most-N with the
    10,000 hard cap
  * exportMetricsCsv / exportMetricsJson — RFC 4180 quoting, document shape
  * evaluateObservabilityThresholds — GOAL defaults, trigger/no-trigger
    boundaries, disabled checks
 ***************************************************************************/

#include "runtime/observability/observability_export.h"

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

namespace obs = sicnu::runtime::observability;

namespace
{
obs::ObservabilityExportRecord record( const std::string &run, const std::string &status,
                                       std::int64_t durationMs, std::int64_t tsMs = 0,
                                       const std::string &detail = {} )
{
  obs::ObservabilityExportRecord entry;
  entry.run = run;
  entry.status = status;
  entry.durationMs = durationMs;
  entry.tsMs = tsMs;
  entry.detail = detail;
  return entry;
}
} // namespace

TEST_CASE( "recentExportRecords keeps the most recent N in input order",
           "[observability][export]" )
{
  std::vector<obs::ObservabilityExportRecord> records;
  for ( int i = 0; i < 10; ++i )
    records.push_back( record( "run-" + std::to_string( i ), "ok", i ) );

  const std::vector<obs::ObservabilityExportRecord> recent =
    obs::recentExportRecords( records, 3 );
  REQUIRE( recent.size() == 3 );
  CHECK( recent[0].run == "run-7" );
  CHECK( recent[1].run == "run-8" );
  CHECK( recent[2].run == "run-9" );

  CHECK( obs::recentExportRecords( records, 0 ).size() == 10 );  // 0 = everything
  CHECK( obs::recentExportRecords( records, -1 ).size() == 10 ); // negative = everything
  CHECK( obs::recentExportRecords( {}, 5 ).empty() );
}

TEST_CASE( "recentExportRecords enforces the 10,000-record export budget",
           "[observability][export][budget]" )
{
  std::vector<obs::ObservabilityExportRecord> records;
  records.reserve( obs::kMaxExportRecords + 5 );
  for ( int i = 0; i < obs::kMaxExportRecords + 5; ++i )
    records.push_back( record( "r" + std::to_string( i ), "ok", 1 ) );

  const std::vector<obs::ObservabilityExportRecord> capped =
    obs::recentExportRecords( records, 0 ); // "everything" still caps
  REQUIRE( capped.size() == static_cast<std::size_t>( obs::kMaxExportRecords ) );
  CHECK( capped.front().run == "r5" );  // oldest surviving record
  CHECK( capped.back().run == "r" + std::to_string( obs::kMaxExportRecords + 4 ) );
}

TEST_CASE( "exportMetricsCsv emits RFC 4180 output with quoting only when needed",
           "[observability][export][csv]" )
{
  std::vector<obs::ObservabilityExportRecord> records;
  records.push_back( record( "run-1", "ok", 42, 1765267200000 ) );
  records.push_back( record( "run,\"2\"", "error", 7, 1, "failed: \"disk\" full\nsecond line" ) );

  const std::string csv = obs::exportMetricsCsv( records );

  REQUIRE( csv.starts_with( "run,status,duration_ms,ts_ms,detail\r\n" ) );
  REQUIRE( csv.find( "run-1,ok,42,1765267200000,\r\n" ) != std::string::npos );
  // The hostile row is quoted, embedded quotes doubled, CRLF preserved inside.
  REQUIRE( csv.find( "\"run,\"\"2\"\"\",error,7,1,\"failed: \"\"disk\"\" full\nsecond line\"\r\n" ) !=
           std::string::npos );
}

TEST_CASE( "exportMetricsJson emits the observability-metrics/1 document",
           "[observability][export][json]" )
{
  std::vector<obs::ObservabilityExportRecord> records;
  records.push_back( record( "run-1", "ok", 42, 1765267200000, "warm cache" ) );
  records.push_back( record( "run-2", "cancelled", 0, 1765267200001 ) );

  const Json::Value doc = obs::exportMetricsJson( records );
  CHECK( doc["kind"].asString() == "observability-metrics/1" );
  CHECK( doc["count"].asInt() == 2 );
  REQUIRE( doc["records"].size() == 2 );
  CHECK( doc["records"][0]["run"].asString() == "run-1" );
  CHECK( doc["records"][0]["duration_ms"].asInt64() == 42 );
  CHECK( doc["records"][0]["ts_ms"].asInt64() == 1765267200000 );
  CHECK( doc["records"][0]["detail"].asString() == "warm cache" );
  CHECK_FALSE( doc["records"][1].isMember( "detail" ) ); // absent, not empty
  CHECK( doc["records"][1]["status"].asString() == "cancelled" );
}

// ── threshold evaluation (GOAL defaults: pool ≥ 90%, faults ≥ 5 / 60 s) ────

TEST_CASE( "pool usage threshold triggers at and above the configured percent",
           "[observability][thresholds]" )
{
  obs::ObservabilityThresholds thresholds; // 90%

  // 89%: no alert. 90%: alert (>= boundary). 100% (pool exhausted): alert.
  const auto below = obs::evaluateObservabilityThresholds( 89, 100, 0, thresholds );
  CHECK( below.empty() );
  const auto at = obs::evaluateObservabilityThresholds( 90, 100, 0, thresholds );
  REQUIRE( at.size() == 1 );
  CHECK( at[0].code == "pool_usage" );
  CHECK( at[0].message.find( "90%" ) != std::string::npos );
  const auto exhausted = obs::evaluateObservabilityThresholds( 8, 8, 0, thresholds );
  REQUIRE( exhausted.size() == 1 );
  CHECK( exhausted[0].code == "pool_usage" );
}

TEST_CASE( "fault rate threshold triggers at the configured count within the window",
           "[observability][thresholds]" )
{
  obs::ObservabilityThresholds thresholds; // 5 within 60 s

  const auto quiet = obs::evaluateObservabilityThresholds( 1, 10, 4, thresholds );
  CHECK( quiet.empty() );
  const auto firing = obs::evaluateObservabilityThresholds( 1, 10, 5, thresholds );
  REQUIRE( firing.size() == 1 );
  CHECK( firing[0].code == "fault_rate" );
  CHECK( firing[0].message.find( "60 s" ) != std::string::npos );
  const auto storm = obs::evaluateObservabilityThresholds( 1, 10, 12, thresholds );
  REQUIRE( storm.size() == 1 );
  CHECK( storm[0].code == "fault_rate" );
}

TEST_CASE( "both thresholds can fire together and disablement sentinels are honoured",
           "[observability][thresholds][boundary]" )
{
  obs::ObservabilityThresholds thresholds;
  const auto both = obs::evaluateObservabilityThresholds( 10, 10, 6, thresholds );
  REQUIRE( both.size() == 2 );
  CHECK( both[0].code == "pool_usage" );
  CHECK( both[1].code == "fault_rate" );

  // maxSessions <= 0: the pool surface is absent — no pool alert, ever.
  CHECK( obs::evaluateObservabilityThresholds( 10, 0, 0, thresholds ).empty() );
  CHECK( obs::evaluateObservabilityThresholds( 5, -1, 0, thresholds ).empty() );

  // Disabled checks (non-positive config) are honest silence, not alerting.
  obs::ObservabilityThresholds noPool;
  noPool.poolUsagePercent = 0;
  CHECK( obs::evaluateObservabilityThresholds( 10, 10, 0, noPool ).empty() );
  obs::ObservabilityThresholds noFaults;
  noFaults.faultWindowSeconds = 0;
  noFaults.faultMinNewCount = 5;
  CHECK( obs::evaluateObservabilityThresholds( 1, 10, 99, noFaults ).empty() );

  // poolUsagePercent > 100 is meaningless — treated as disabled, not as
  // "never triggers" masquerading as a working check.
  obs::ObservabilityThresholds impossible;
  impossible.poolUsagePercent = 150;
  CHECK( obs::evaluateObservabilityThresholds( 10, 10, 0, impossible ).empty() );
}

TEST_CASE( "EN-21-F24: CSV export guards formula-leading fields",
           "[observability][export][csv][EN-21-F24]" )
{
  std::vector<obs::ObservabilityExportRecord> records;
  records.push_back( record( "=cmd|' /C calc!", "ok", 1 ) );
  records.push_back( record( "@SUM(1)", "ok", 2 ) );
  records.push_back( record( "plain-run", "ok", 3 ) );

  const std::string csv = obs::exportMetricsCsv( records );
  // Dangerous prefixes are quoted AND prefixed with a literal-quote guard so
  // a spreadsheet cannot evaluate them as formulas.
  REQUIRE( csv.find( "\"'=cmd|' /C calc!\"" ) != std::string::npos );
  REQUIRE( csv.find( "\"'@SUM(1)\"" ) != std::string::npos );
  // Ordinary fields stay untouched.
  REQUIRE( csv.find( "plain-run,ok,3," ) != std::string::npos );
}
