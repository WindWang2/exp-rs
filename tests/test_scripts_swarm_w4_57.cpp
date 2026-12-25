/***************************************************************************
  tests/test_scripts_swarm_w4_57.cpp — Cluster W4-57 regression case.

  capability_knowledge_tool gen-meta must REFUSE to regenerate when an
  existing sidecar is unparseable — a silent empty merge would destroy the
  authored enrichment the tool exists to preserve — and writeTextFile must
  propagate short/failed writes instead of reporting success.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <string>
#include <QJsonValue>

TEST_CASE( "capability knowledge tool: corrupt sidecar aborts gen-meta instead of silent regeneration [R1-scripts-P3-11]",
           "[scripts][w4_57][capability]" )
{
  int argc = 1;
  char appName[] = "test";
  char *argv[] = { appName, nullptr };
  QCoreApplication app( argc, argv );
  QString tool = QCoreApplication::applicationDirPath() + QStringLiteral( "/capability_knowledge_tool" );
#ifdef _WIN32
  tool += QStringLiteral( ".exe" );
#endif
  REQUIRE( QFileInfo::exists( tool ) );

  QTemporaryDir root;
  REQUIRE( root.isValid() );
  REQUIRE( QDir().mkpath( root.filePath( QStringLiteral( "data/agent/capabilities" ) ) ) );
  const QString capDir = root.filePath( QStringLiteral( "data/processing/algorithm_meta/capability" ) );
  REQUIRE( QDir().mkpath( capDir ) );
  const QByteArray corrupt = "{ not json";
  QFile sidecar( capDir + QStringLiteral( "/rs-align.json" ) );
  REQUIRE( sidecar.open( QIODevice::WriteOnly ) );
  REQUIRE( sidecar.write( corrupt ) == corrupt.size() );
  sidecar.close();

  QProcess process;
  process.start( tool, { QStringLiteral( "gen-meta" ), root.path() } );
  REQUIRE( process.waitForFinished( 240000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 1 );
  CHECK( stderrText.find( "rs-align.json" ) != std::string::npos );
  CHECK( stderrText.find( "refusing to regenerate" ) != std::string::npos );

  // The corrupt authored file must survive untouched — before the fix it was
  // silently overwritten with a regeneration stripped of authored content.
  REQUIRE( sidecar.open( QIODevice::ReadOnly ) );
  CHECK( sidecar.readAll() == corrupt );
  sidecar.close();

  QFile source( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/capability_knowledge_tool.cpp" ) ) );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( source.readAll() );
  CHECK( text.contains( QStringLiteral( "== static_cast<qint64>( content.size() )" ) ) );
}


TEST_CASE( "capability knowledge tool: dump preserves authored sidecar content [capability-dump-sidecar]",
           "[scripts][w4_57][capability]" )
{
  int argc = 1;
  char appName[] = "test";
  char *argv[] = { appName, nullptr };
  QCoreApplication app( argc, argv );
  QString tool = QCoreApplication::applicationDirPath() + QStringLiteral( "/capability_knowledge_tool" );
#ifdef _WIN32
  tool += QStringLiteral( ".exe" );
#endif
  REQUIRE( QFileInfo::exists( tool ) );

  QTemporaryDir root;
  REQUIRE( root.isValid() );
  const QString capDir = root.filePath( QStringLiteral( "data/processing/algorithm_meta/capability" ) );
  REQUIRE( QDir().mkpath( capDir ) );
  const QString sourcePath = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) )
                               .filePath( QStringLiteral( "data/processing/algorithm_meta/capability/rs-proximity.json" ) );
  REQUIRE( QFile::copy( sourcePath, capDir + QStringLiteral( "/rs-proximity.json" ) ) );

  QProcess process;
  process.start( tool, { QStringLiteral( "dump" ), root.path(), QStringLiteral( "rs:proximity" ) } );
  REQUIRE( process.waitForFinished( 240000 ) );
  INFO( process.readAllStandardError().toStdString() );
  REQUIRE( process.exitStatus() == QProcess::NormalExit );
  REQUIRE( process.exitCode() == 0 );

  const QJsonObject dumped = QJsonDocument::fromJson( process.readAllStandardOutput() ).object();
  const QJsonArray failureModes = dumped.value( QStringLiteral( "failure_modes" ) ).toArray();
  bool proximityMaskFailure = false;
  for ( const QJsonValue &value : failureModes )
  {
    const QJsonObject failure = value.toObject();
    proximityMaskFailure = proximityMaskFailure ||
                           failure.value( QStringLiteral( "when" ) ).toString().contains( QStringLiteral( "0/1" ) );
  }
  CHECK( proximityMaskFailure );
}
