// test_teardown_retirement_gate_r4.cpp — WP-G: retirement drift gate.
//
// Contract: every test file whose `_Exit` workaround RETIREMENT.md declares
// as 退役 (retired) must be free of std::_Exit / _exit( calls. If a retired
// workaround is ever reintroduced (or the doc claims a retirement the code
// does not have), this gate goes red. Reads the planning doc from the
// source tree — the same text-drift pattern as test_build_wiring_drift and
// the WP-E shutdown-pair check; no production hooks.
//
// Doc contract (RETIREMENT.md table): columns
//   # | file:line | family | root cause (A-n) | verdict | condition | commit
// A row counts as "retired" iff the verdict cell contains 退役 but NOT
// 语义保留 and NOT 保留 (so 语义保留/保留 never gate; they are documented
// verdicts, not retirements).
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <cstdio>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

#ifndef SICNU_SOURCE_DIR
#define SICNU_SOURCE_DIR "."
#endif

namespace
{
  int fake_argc = 1;
  char fake_argv0[] = "test_teardown_retirement_gate_r4";
  char *fake_argv[] = { fake_argv0, nullptr };

  std::string slurp( const std::string &path, bool *ok )
  {
    FILE *f = std::fopen( path.c_str(), "rb" );
    if ( !f )
    {
      *ok = false;
      return {};
    }
    std::string text;
    char buf[4096];
    size_t n = 0;
    while ( ( n = std::fread( buf, 1, sizeof( buf ), f ) ) > 0 )
      text.append( buf, n );
    std::fclose( f );
    *ok = true;
    return text;
  }

  bool rowIsRetiredVerdict( const std::string &verdictCell )
  {
    return verdictCell.find( "退役" ) != std::string::npos &&
           verdictCell.find( "语义保留" ) == std::string::npos &&
           verdictCell.find( "保留" ) == std::string::npos;
  }


  std::string trimmed( const std::string &value )
  {
    const size_t first = value.find_first_not_of( " \t" );
    if ( first == std::string::npos ) return {};
    const size_t last = value.find_last_not_of( " \t" );
    return value.substr( first, last - first + 1 );
  }

  std::vector<std::string> markdownCells( const std::string &line )
  {
    std::vector<std::string> cells;
    std::string cur;
    for ( char c : line )
    {
      if ( c == '|' ) { cells.push_back( cur ); cur.clear(); }
      else cur.push_back( c );
    }
    cells.push_back( cur );
    return cells;
  }

  std::string stripCppCommentsAndStrings( const std::string &src )
  {
    std::string out( src.size(), ' ' );
    bool lineComment = false, blockComment = false, inString = false, inChar = false, rawString = false;
    for ( size_t i = 0; i < src.size(); ++i )
    {
      const char c = src[i], next = i + 1 < src.size() ? src[i + 1] : '\0';
      if ( lineComment ) { if ( c == '\n' ) { lineComment = false; out[i] = c; } continue; }
      if ( blockComment ) { if ( c == '*' && next == '/' ) { blockComment = false; ++i; } continue; }
      if ( inString ) { if ( c == '\\' ) { ++i; continue; } if ( c == '"' ) inString = false; continue; }
      if ( inChar ) { if ( c == '\\' ) { ++i; continue; } if ( c == '\'' ) inChar = false; continue; }
      if ( rawString ) { if ( c == ')' && next == '"' ) { rawString = false; ++i; } continue; }
      if ( c == '/' && next == '/' ) { lineComment = true; ++i; continue; }
      if ( c == '/' && next == '*' ) { blockComment = true; ++i; continue; }
      if ( c == 'R' && next == '"' ) { rawString = true; ++i; continue; }
      if ( c == '"' ) { inString = true; continue; }
      if ( c == '\'' ) { inChar = true; continue; }
      out[i] = c;
    }
    return out;
  }
} // namespace

TEST_CASE( "Retirement gate: RETIREMENT.md 退役 rows are _Exit-free", "[teardown][r4]" )
{
  bool ok = false;
  const std::string doc = slurp(
    SICNU_SOURCE_DIR "/.planning/qt-teardown-lifecycle-r4/RETIREMENT.md", &ok );
  REQUIRE( ok ); // planning artifact ships with the branch

  std::map<std::string, int> retiredSites;   // file -> count of retired rows
  std::map<std::string, int> fileExitHits;   // file -> _Exit call sites present

  std::istringstream stream( doc );
  std::string line;
  while ( std::getline( stream, line ) )
  {
    const auto cells = markdownCells( line );
    if ( cells.size() < 7 || cells[1].find_first_not_of( " \t0123456789" ) != std::string::npos )
      continue;
    const std::string site = trimmed( cells[2] );
    const std::string verdict = trimmed( cells[5] );
    const auto colon = site.find( ':' );
    if ( colon == std::string::npos )
      continue;
    const std::string file = site.substr( 0, colon );
    if ( rowIsRetiredVerdict( verdict ) )
      retiredSites[file]++;
  }
  REQUIRE( retiredSites.size() >= 8 ); // brief floor: ≥8 retirements

  bool drift = false;
  for ( const auto &entry : retiredSites )
  {
    const std::string path = SICNU_SOURCE_DIR "/tests/" + entry.first;
    const std::string src = slurp( path, &ok );
    if ( !ok )
    {
      FAIL( "retired file missing: " << entry.first );
      continue;
    }
    // Count real call sites after removing comments and string/character
    // literals; prose may name _Exit without being an exit call.
    const std::string codeOnly = stripCppCommentsAndStrings( src );
    static const std::regex exitCallRe( "(^|[^A-Za-z0-9_:])(?:std::)?_[Ee]xit\\s*\\(" );
    const int hits = static_cast<int>( std::distance(
      std::sregex_iterator( codeOnly.begin(), codeOnly.end(), exitCallRe ), std::sregex_iterator() ) );
    if ( hits > 0 )
    {
      drift = true;
      FAIL( "retirement drift in " << entry.first << ": " << hits << " _Exit/_exit call(s) reintroduced" );
    }
  }
  REQUIRE_FALSE( drift );
}
