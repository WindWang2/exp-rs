/***************************************************************************
  tests/test_buildci_swarm_w2b_16.cpp — Cluster W2b-16 regression case.

  Pins the i18n audit classifier contract: a single-word user-visible literal
  such as "Export" is untranslated UI copy, while lower-case identifier and
  resource-key shapes stay exempt.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
} // namespace

TEST_CASE( "audit_i18n_strings: single-word UI literals are hard_en [F-O-scripts-01-03]", "[buildci][w2b_16][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/audit_i18n_strings.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "RESOURCE_KEY_RE = re.compile(r\"[a-z0-9_./:-]+\")" ) ) );
  CHECK( script.contains( QStringLiteral( "return RESOURCE_KEY_RE.fullmatch(inner) is None" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "if \" \" not in inner and not HAN_RE.search(inner):" ) ) );
  CHECK( script.contains( QStringLiteral( "label->setText( \"Export\" );" ) ) );
  CHECK( script.contains( QStringLiteral( "SELFTEST FAIL single_word" ) ) );
}
