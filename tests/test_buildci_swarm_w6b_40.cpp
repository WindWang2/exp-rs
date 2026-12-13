/***************************************************************************
  tests/test_buildci_swarm_w6b_40.cpp — Cluster W6b-40 regression case.

  A generated PR draft may contain TODO placeholders, but JSON evidence must
  not call those placeholder sections complete merely because headings exist.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "review pack reports placeholder sections separately from completeness [F-O-scripts-02-08]",
           "[buildci][w6b_40][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/review_pack.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def _section_body(body: str, section: str)" ) ) );
  CHECK( script.contains( QStringLiteral( "re.sub(r\"<!--.*?-->\"" ) ) );
  CHECK( script.contains( QStringLiteral( "placeholders.append(section)" ) ) );
  CHECK( script.contains( QStringLiteral( "payload[\"required_section_headings_present\"] = not check[\"missing\"]" ) ) );
  CHECK( script.contains( QStringLiteral( "payload[\"placeholder_sections\"] = check[\"placeholders\"]" ) ) );
  CHECK( script.contains( QStringLiteral( "payload[\"required_sections_present\"] = not check[\"placeholders\"]" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "payload[\"required_sections_present\"] = True" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "missing = [s for s in REQUIRED_SECTIONS if f\"## {s}\" not in body]" ) ) );
}
