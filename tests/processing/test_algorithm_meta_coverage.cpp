/***************************************************************************
  tests/processing/test_algorithm_meta_coverage.cpp — toolbox sidecar
  coverage gate (track 02 WP E).

  The Python gates (scripts/algorithm_meta/coverage.py / validate.py) are
  the primary gates; this suite pins the same facts from inside the build so
  a C++-only environment still catches drift:
  * every toolbox_manifest id has a sidecar (id field or canonical filename
    across top-level / capability / toolbox)
  * toolbox sidecars parse per the AlgorithmMetaStore field rules and carry
    the marker discipline (authoring only "handcrafted", coverage only
    "partial")
  * every handcrafted_required id carries "authoring": "handcrafted"
  * the descriptor-generated top-level set keeps its size (the drift test
    remains the byte-level authority there — this is a tripwire, not a
    second implementation of it)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
std::string repoRoot()
{
  return std::string( CMAKE_SOURCE_DIR );
}

std::string idToFileName( const std::string &id )
{
  std::string name = id;
  for ( char &c : name )
    if ( c == ':' || c == '_' )
      c = '-';
  return name + ".json";
}

std::map<std::string, QJsonObject> loadSidecars()
{
  std::map<std::string, QJsonObject> byPath;
  const QString base = QString::fromStdString( repoRoot() + "/data/processing/algorithm_meta" );
  for ( const QString &sub : { QString(), QStringLiteral( "capability" ), QStringLiteral( "toolbox" ) } )
  {
    const QDir dir( sub.isEmpty() ? base : base + QLatin1Char( '/' ) + sub );
    if ( !dir.exists() )
      continue;
    for ( const QString &entry : dir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name ) )
    {
      QFile file( dir.filePath( entry ) );
      REQUIRE( file.open( QIODevice::ReadOnly ) );
      const QJsonDocument document = QJsonDocument::fromJson( file.readAll() );
      REQUIRE( document.isObject() );
      byPath[dir.filePath( entry ).toStdString()] = document.object();
    }
  }
  return byPath;
}
} // namespace

TEST_CASE( "every toolbox_manifest algorithm id has a sidecar", "[processing][coverage][meta]" )
{
  QFile manifestFile( QString::fromStdString( repoRoot() + "/data/processing/toolbox_manifest.json" ) );
  REQUIRE( manifestFile.open( QIODevice::ReadOnly ) );
  const QJsonObject manifest = QJsonDocument::fromJson( manifestFile.readAll() ).object();
  const QJsonObject categories = manifest.value( QStringLiteral( "categories" ) ).toObject();
  const QJsonArray handcrafted = manifest.value( QStringLiteral( "handcrafted_required" ) ).toArray();

  std::set<std::string> ids;
  for ( auto it = categories.begin(); it != categories.end(); ++it )
    for ( const QJsonValue &value : it.value().toObject().value( QStringLiteral( "required" ) ).toArray() )
      ids.insert( value.toString().toStdString() );
  for ( const QJsonValue &value : handcrafted )
    ids.insert( value.toString().toStdString() );
  REQUIRE( ids.size() == 50 );

  const std::set<std::string> sidecarIds = [ &ids ] {
    std::set<std::string> present;
    const std::map<std::string, QJsonObject> sidecars = loadSidecars();
    std::set<std::string> filenames;
    for ( const auto &entry : sidecars )
    {
      const QJsonObject document = entry.second;
      const std::string id = document.value( QStringLiteral( "id" ) ).toString().toStdString();
      if ( !id.empty() )
        present.insert( id );
      filenames.insert( fs::path( entry.first ).filename().string() );
    }
    for ( const std::string &id : ids )
      if ( filenames.count( idToFileName( id ) ) )
        present.insert( id );
    return present;
  }();

  std::vector<std::string> missing;
  for ( const std::string &id : ids )
    if ( !sidecarIds.count( id ) )
      missing.push_back( id );
  CHECK( missing.empty() );
}

TEST_CASE( "toolbox sidecars follow the store rules and the marker discipline", "[processing][coverage][meta]" )
{
  const QString toolboxDir = QString::fromStdString( repoRoot() + "/data/processing/algorithm_meta/toolbox" );
  const QDir dir( toolboxDir );
  REQUIRE( dir.exists() );
  const QJsonArray files = [ &dir ] {
    QJsonArray array;
    for ( const QString &entry : dir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name ) )
      array.append( entry );
    return array;
  }();
  CHECK( files.size() == 50 );

  for ( const QJsonValue &value : files )
  {
    const QString name = value.toString();
    QFile file( dir.filePath( name ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QJsonObject document = QJsonDocument::fromJson( file.readAll() ).object();
    INFO( name.toStdString() );

    const QString id = document.value( QStringLiteral( "id" ) ).toString();
    CHECK_FALSE( id.isEmpty() );
    // Canonical filename discipline (AlgorithmMetaStore::idToFileName).
    CHECK( name.toStdString() == idToFileName( id.toStdString() ) );

    for ( const char *field : { "task", "input", "output", "notes" } )
      if ( document.contains( QLatin1String( field ) ) )
        CHECK( document.value( QLatin1String( field ) ).isString() );
    if ( document.contains( QStringLiteral( "gpu" ) ) )
      CHECK( document.value( QStringLiteral( "gpu" ) ).isBool() );
    if ( document.contains( QStringLiteral( "accuracy" ) ) )
    {
      const double accuracy = document.value( QStringLiteral( "accuracy" ) ).toDouble( -1.0 );
      CHECK( accuracy >= 0.0 );
      CHECK( accuracy <= 1.0 );
    }
    if ( document.contains( QStringLiteral( "tags" ) ) )
    {
      const QJsonArray tags = document.value( QStringLiteral( "tags" ) ).toArray();
      CHECK( ( tags.isEmpty() || tags.at( 0 ).isString() ) );
    }

    // Marker discipline.
    if ( document.contains( QStringLiteral( "authoring" ) ) )
      CHECK( document.value( QStringLiteral( "authoring" ) ).toString() ==
             QStringLiteral( "handcrafted" ) );
    if ( document.contains( QStringLiteral( "coverage" ) ) )
      CHECK( document.value( QStringLiteral( "coverage" ) ).toString() ==
             QStringLiteral( "partial" ) );
  }
}

TEST_CASE( "handcrafted_required ids carry authoring handcrafted", "[processing][coverage][meta]" )
{
  QFile manifestFile( QString::fromStdString( repoRoot() + "/data/processing/toolbox_manifest.json" ) );
  REQUIRE( manifestFile.open( QIODevice::ReadOnly ) );
  const QJsonObject manifest = QJsonDocument::fromJson( manifestFile.readAll() ).object();

  // id -> authoring, across all three layers (id field authoritative).
  std::map<std::string, std::string> authoring;
  for ( const auto &entry : loadSidecars() )
  {
    const QJsonObject document = entry.second;
    const std::string id = document.value( QStringLiteral( "id" ) ).toString().toStdString();
    if ( !id.empty() && document.contains( QStringLiteral( "authoring" ) ) )
      authoring[id] = document.value( QStringLiteral( "authoring" ) ).toString().toStdString();
  }

  for ( const QJsonValue &value : manifest.value( QStringLiteral( "handcrafted_required" ) ).toArray() )
  {
    const std::string id = value.toString().toStdString();
    INFO( id );
    CHECK( authoring.count( id ) == 1 );
    CHECK( authoring[id] == "handcrafted" );
  }
}

TEST_CASE( "the descriptor-generated top-level set keeps its size (tripwire)", "[processing][coverage][tripwire]" )
{
  const QDir dir( QString::fromStdString( repoRoot() + "/data/processing/algorithm_meta" ) );
  const int topLevelJson = dir.entryList( { QStringLiteral( "*.json" ) }, QDir::Files, QDir::Name ).size();
  // The drift test pins this exact set against the descriptor catalog (59
  // today). This track must not grow or shrink it — the toolbox sidecars
  // live in the toolbox/ subdirectory for exactly that reason.
  CHECK( topLevelJson == 59 );
}
