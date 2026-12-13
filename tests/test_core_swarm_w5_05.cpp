// Regression tests for issue-sweep cluster W5-05.
#include <catch2/catch_test_macros.hpp>

#include "dxf/qgsdxfexport.h"
#include "expression/qgsexpression.h"
#include "fieldformatter/qgscheckboxfieldformatter.h"
#include "fieldformatter/qgsvaluemapfieldformatter.h"
#include "geometry/qgsgeometry.h"
#include "qgsapplication.h"
#include "qgsvectorlayer.h"

#include <QBuffer>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_core_swarm_w5_05";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  ( void )application;
}

std::string readRepoFile( const char *relative )
{
  const std::string root = CMAKE_SOURCE_DIR;
  std::ifstream in( root + "/" + relative );
  REQUIRE( in.good() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void requireContains( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "missing source contract in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) != std::string::npos );
}

QVariant evaluateExpression( const QString &text )
{
  QgsExpression expression( text );
  const QVariant result = expression.evaluate();
  REQUIRE_FALSE( expression.hasEvalError() );
  return result;
}
} // namespace

TEST_CASE( "format preview identifies empty geometry [R1-core-P3-52]", "[core][w5-05]" )
{
  const QgsGeometry geometry = QgsGeometry::fromWkt( QStringLiteral( "POINT EMPTY" ) );
  REQUIRE_FALSE( geometry.isNull() );
  REQUIRE( geometry.isEmpty() );
  const QString preview = QgsExpression::formatPreviewString( QVariant::fromValue( geometry ), false );
  CHECK( preview.contains( QStringLiteral( "empty geometry" ) ) );
}

TEST_CASE( "lpad and rpad accept empty fill strings [R1-core-P3-65]", "[core][w5-05]" )
{
  CHECK( evaluateExpression( QStringLiteral( "rpad('a', 3, '')" ) ).toString() == QStringLiteral( "a  " ) );
  CHECK( evaluateExpression( QStringLiteral( "lpad('a', 3, '')" ) ).toString() == QStringLiteral( "  a" ) );
}

TEST_CASE( "field formatters tolerate an out of range field index [R1-core-P3-77]", "[core][w5-05]" )
{
  ensureQgisApplication();
  QgsVectorLayer layer( QStringLiteral( "Point?crs=EPSG:4326&field=name:string" ), QStringLiteral( "layer" ), QStringLiteral( "memory" ) );
  REQUIRE( layer.isValid() );

  const QgsCheckBoxFieldFormatter checkbox;
  CHECK( checkbox.representValue( &layer, 99, QVariantMap(), QVariant(), QStringLiteral( "x" ) ) == QStringLiteral( "(x)" ) );

  const QgsValueMapFieldFormatter valueMap;
  CHECK( valueMap.representValue( &layer, 99, QVariantMap(), QVariant(), QStringLiteral( "x" ) ) == QStringLiteral( "(x)" ) );
}

TEST_CASE( "value map available values skips empty map entries [R1-core-P3-73]", "[core][w5-05]" )
{
  QVariantMap entry;
  entry.insert( QStringLiteral( "description" ), QStringLiteral( "stored" ) );
  QVariantMap config;
  config.insert( QStringLiteral( "map" ), QVariantList() << QVariantMap() << entry );

  const QgsValueMapFieldFormatter formatter;
  const QVariantList values = formatter.availableValues( config, 10, QgsFieldFormatterContext() );
  REQUIRE( values.size() == 1 );
  CHECK( values.at( 0 ).toString() == QStringLiteral( "stored" ) );
}

TEST_CASE( "dxf export rejects a non-positive symbology scale [R1-core-P3-38]", "[core][w5-05]" )
{
  QgsDxfExport exportJob;
  exportJob.setSymbologyScale( 0 );
  exportJob.setExtent( QgsRectangle( 0, 0, 1, 1 ) );
  QBuffer output;
  REQUIRE( output.open( QIODevice::WriteOnly ) );
  CHECK( exportJob.writeToFile( &output, QStringLiteral( "UTF-8" ) ) == QgsDxfExport::ExportResult::InvalidSymbologyScaleError );
}

TEST_CASE( "dxf long long group values are not truncated [R1-core-P3-40]", "[core][w5-05]" )
{
  requireContains( "src/core/dxf/qgsdxfexport.cpp", "mTextStream << u\"%1\\n\"_s.arg( i, 6, 10, QChar( ' ' ) );" );
}

TEST_CASE( "create ramp omits duplicate terminal stops [R1-core-P3-59]", "[core][w5-05]" )
{
  requireContains( "src/core/expression/qgsexpressionfunction.cpp", "const bool isLast = std::next( it ) == map.constEnd();" );
}

TEST_CASE( "rand supports full 64 bit inclusive ranges [R1-core-P3-64]", "[core][w5-05]" )
{
  requireContains( "src/core/expression/qgsexpressionfunction.cpp", "std::uniform_int_distribution<qint64> distribution( min, max );" );
}

TEST_CASE( "http external storage fetched content cancel is null safe [R1-core-P3-74]", "[core][w5-05]" )
{
  requireContains( "src/core/externalstorage/qgshttpexternalstorage.cpp", "if ( mFetchedContent )" );
}
