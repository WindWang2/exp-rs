// JSON I/O defense-in-depth (#2862): bounded-read byte caps added to the two
// help-module startup loaders (R1-F06; builders KEPT — failIfExtra and
// rejectDupKeys are stronger than parseBounded and not replicable). The
// committed corpora are the truth sources; the oversize cases pin the new
// typed bounds.
#include <catch2/catch_test_macros.hpp>

#include "help/help_content_store.h"
#include "help/terminology_provider.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{

void writeFile( const std::filesystem::path &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

std::string readCorpus( const char *rel )
{
  QFile file( QString( CMAKE_SOURCE_DIR ) + "/" + rel );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  return QString::fromUtf8( file.readAll() ).toStdString();
}

std::string oversizeButShallow( qint64 bytes )
{
  // 2 MiB of shallow JSON — every byte legal, the SIZE is the offense.
  return std::string( R"({"padding": ")" ) + std::string( bytes, 'x' ) + R"("})";
}

} // namespace

TEST_CASE( "HelpContentStore::loadJsonFile loads the committed help corpus and refuses oversize documents",
           "[help][jsonio_sites][help_content_store]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString good = QDir( dir.path() ).filePath( "good.json" );
  writeFile( good.toStdString(), readCorpus( "data/help/commands.json" ) );

  const QString huge = QDir( dir.path() ).filePath( "huge.json" );
  writeFile( huge.toStdString(), oversizeButShallow( 2 * 1024 * 1024 ) );

  // loadFromDirectory walks the temp dir: good.json loads, huge.json refuses.
  sicnu::help::HelpContentStore::LoadResult result =
      sicnu::help::HelpContentStore::loadFromDirectory( dir.path() );
  bool oversizeRefused = false;
  for ( const QString &error : result.errors )
    if ( error.contains( "1 MiB help content bound" ) )
      oversizeRefused = true;
  CHECK( oversizeRefused );
  // Mixed-directory contract: the bad file is excluded without taking the
  // valid corpus down with it.
  CHECK( result.descriptors > 0 );
  const sicnu::help::HelpDescriptor *goodDescriptor =
      result.registry.find( QStringLiteral( "command.project.new" ) );
  REQUIRE( goodDescriptor != nullptr );
  CHECK( goodDescriptor->id == QStringLiteral( "command.project.new" ) );
}

TEST_CASE( "TerminologyProvider loadFromJson accepts the committed glossary and the disk path refuses oversize files",
           "[help][jsonio_sites][terminology_provider]" )
{
  const std::string glossary = readCorpus( "data/terms/rs_glossary.json" );
  const sicnu::help::TerminologyProvider::LoadResult ok =
      sicnu::help::TerminologyProvider::loadFromJson(
          QByteArray::fromStdString( glossary ), QStringLiteral( "probe" ) );
  INFO( ok.errors.join( ";" ).toStdString() );
  CHECK( ok.errors.isEmpty() );
  REQUIRE_FALSE( ok.terms.isEmpty() );
  const auto calibration = std::find_if( ok.terms.begin(), ok.terms.end(), []( const sicnu::help::TermEntry &term ) {
    return term.en == QStringLiteral( "radiometric calibration" );
  } );
  REQUIRE( calibration != ok.terms.end() );
  CHECK( calibration->zh == QStringLiteral( "辐射定标" ) );
  CHECK_FALSE( calibration->definitionZh.isEmpty() );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString huge = QDir( dir.path() ).filePath( "huge-glossary.json" );
  writeFile( huge.toStdString(), oversizeButShallow( 2 * 1024 * 1024 ) );
  const sicnu::help::TerminologyProvider::LoadResult oversize =
      sicnu::help::TerminologyProvider::loadFromFile( huge );
  REQUIRE_FALSE( oversize.errors.isEmpty() );
  CHECK( oversize.errors.front().contains( "1 MiB glossary bound" ) );
}
