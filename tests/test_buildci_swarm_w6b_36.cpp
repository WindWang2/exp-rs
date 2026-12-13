/***************************************************************************
  tests/test_buildci_swarm_w6b_36.cpp — Cluster W6b-36 regression case.

  Qt translation catalogs may repeat the same context/source with different
  comments (and id-based catalogs may repeat both).  The freshness gate must
  compare message multisets, not overwrite duplicates in a two-field dict.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "translation freshness compares duplicate-safe message multisets [F-O-scripts-03-05]",
           "[buildci][w6b_36][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/check_translation_freshness.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "from collections import Counter, defaultdict" ) ) );
  CHECK( script.contains( QStringLiteral( "comment = (message.findtext(\"comment\") or \"\")" ) ) );
  CHECK( script.contains( QStringLiteral( "message_id = message.get(\"id\") or \"\"" ) ) );
  CHECK( script.contains( QStringLiteral( "key = (name, source, comment, message_id)" ) ) );
  CHECK( script.contains( QStringLiteral( "entries.append({" ) ) );
  CHECK( script.contains( QStringLiteral( "Counter(entry[\"key\"] for entry in entries)" ) ) );
  CHECK( script.contains( QStringLiteral( "regen_counts - tracked_counts" ) ) );
  CHECK( script.contains( QStringLiteral( "tracked_counts - regen_counts" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "out[(name, source)] = entry" ) ) );
}
