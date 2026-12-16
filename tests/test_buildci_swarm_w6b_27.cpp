/***************************************************************************
  tests/test_buildci_swarm_w6b_27.cpp — Cluster W6b-27 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "ADR 0151 cites the actual glossary Qt resource alias [F-O-data-terms-01-03]",
           "[buildci][w6b_27][docs]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "docs/adr/0151-unified-rs-terminology-contract.md" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( ":/terms/rs_glossary.json" ) ) );
  CHECK( text.contains( QStringLiteral( "not beneath the `:/help` knowledge-page namespace" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( ":/help/terms/rs_glossary.json" ) ) );
}

TEST_CASE( "i18n guide cites the actual glossary Qt resource alias [F-O-data-terms-01-03]",
           "[buildci][w6b_27][docs]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "docs/i18n.md" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( ":/terms/rs_glossary.json" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( ":/help/terms/rs_glossary.json" ) ) );
}
