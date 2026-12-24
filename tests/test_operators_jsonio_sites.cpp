// JSON I/O defense-in-depth (#2862): source contract for the operators-module
// python_script_statistics reader. The parse function is file-local (anonymous
// namespace inside sicnu::operators::python) and its input is written by an
// external Python process — untrusted content. Its builder configures
// rejectDupKeys/failIfExtra/allowComments=false, which parseBounded cannot
// replicate, so the site keeps its own reader but must pin the recursion
// depth and catch jsoncpp's throw (R1-F02: neither was true before this
// track). The scanner keeps the pin countable; this contract keeps it
// structural: any regression re-adds an unbounded, throw-escaping parse at
// the operator boundary and fails here.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

#include <algorithm>
#include <string>

namespace
{

std::string readProductionSource()
{
  const QString path = QString( CMAKE_SOURCE_DIR ) + "/src/operators/runtime/python_script_operator.cpp";
  QFile file( path );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  return QString::fromUtf8( file.readAll() ).toStdString();
}

std::size_t readStatisticsBody( const std::string &source )
{
  const std::size_t site = source.find( "Json::Value readStatistics( const QString &path )" );
  REQUIRE( site != std::string::npos );
  return site;
}

} // namespace

TEST_CASE( "readStatistics pins the jsoncpp recursion depth",
           "[operators][jsonio_sites][python_script_operator]" )
{
  const std::string source = readProductionSource();
  const std::size_t body = readStatisticsBody( source );
  const std::size_t windowEnd = std::min( source.size(), body + 2048 );
  const std::string window = source.substr( body, windowEnd - body );
  // Pinned, not inherited: jsoncpp's default stackLimit is version-dependent
  // (1000 on 1.9.5/1.9.6, 256 on 1.9.8).
  REQUIRE( window.find( "builder[\"stackLimit\"] = 128;" ) != std::string::npos );
}

TEST_CASE( "readStatistics converts jsoncpp throws into the typed operator error",
           "[operators][jsonio_sites][python_script_operator]" )
{
  const std::string source = readProductionSource();
  const std::size_t body = readStatisticsBody( source );
  const std::size_t windowEnd = std::min( source.size(), body + 2048 );
  const std::string window = source.substr( body, windowEnd - body );
  REQUIRE( window.find( "try" ) != std::string::npos );
  REQUIRE( window.find( "reader->parse" ) != std::string::npos );
  REQUIRE( window.find( "catch ( const std::exception & )" ) != std::string::npos );
  // The catch must sit BEFORE the function's return, i.e. the parse call is
  // actually inside the guarded block (order, not mere presence).
  REQUIRE( window.find( "try" ) < window.find( "reader->parse" ) );
  REQUIRE( window.find( "catch ( const std::exception & )" ) < window.find( "return result;" ) );
}
