// Regression/source-contract tests for issue-sweep cluster W5-02.
// Intentionally NOT registered in tests/CMakeLists.txt for the sweep handoff.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string readRepoFile( const char *relative )
{
  const char *rootEnv = std::getenv( "SICNU_SOURCE_DIR" );
  const std::string root = rootEnv && *rootEnv ? rootEnv : CMAKE_SOURCE_DIR;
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

void requireOmits( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "obsolete source pattern in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) == std::string::npos );
}

std::size_t occurrenceCount( const std::string &source, const std::string &needle )
{
  std::size_t count = 0;
  std::size_t pos = 0;
  while ( ( pos = source.find( needle, pos ) ) != std::string::npos )
  {
    ++count;
    pos += needle.size();
  }
  return count;
}

void requireOrdered( const char *relative, const std::string &first, const std::string &second )
{
  const std::string source = readRepoFile( relative );
  const std::size_t firstPos = source.find( first );
  REQUIRE( firstPos != std::string::npos );
  const std::size_t secondPos = source.find( second, firstPos + first.size() );
  INFO( "missing ordered source contract in " << relative );
  REQUIRE( secondPos != std::string::npos );
}

} // namespace

TEST_CASE( "W5-02 field formatter removal emits after unlocking", "[core][w5-02]" )
{
  requireContains( "src/core/qgsfieldformatterregistry.cpp", "formatter = mFieldFormatters.take( id );" );
  requireOrdered( "src/core/qgsfieldformatterregistry.cpp", "formatter = mFieldFormatters.take( id );", "emit fieldFormatterRemoved( formatter );" );
}

TEST_CASE( "W5-02 field model has no dead fetchFeature declaration", "[core][w5-02]" )
{
  requireOmits( "src/core/qgsfieldmodel.h", "void fetchFeature();" );
}

TEST_CASE( "W5-02 fields lookup by missing name returns a null field", "[core][w5-02]" )
{
  requireContains( "src/core/qgsfields.cpp", "const int fieldIdx = indexFromName( name );" );
  requireContains( "src/core/qgsfields.cpp", "return fieldIdx >= 0 ? d->fields[fieldIdx].field : QgsField();" );
}

TEST_CASE( "W5-02 VSI handler cloud branch has no duplicate streaming condition", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgdalutils.cpp", "vsiPrefix == \"vsis3\"_L1\n            || vsiPrefix == \"vsigs\"_L1" );
}

TEST_CASE( "W5-02 synchronous geometry validation deletes its validator", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgeometryvalidator.cpp", "delete gv;" );
}

TEST_CASE( "W5-02 GML nested attributes skip unmapped field names", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgml.cpp", "if ( att_it == mThematicAttributes.constEnd() )" );
}

TEST_CASE( "W5-02 GML attribute close resets attribute depth not document depth", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgml.cpp", "mAttributeDepth = -1;" );
}

TEST_CASE( "W5-02 GML schema diagnostic supplies the referenced element", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgmlschema.cpp", ".arg( typeName, fieldName, ref )" );
}

TEST_CASE( "W5-02 GML schema has no dead findMainWindow declaration", "[core][w5-02]" )
{
  requireOmits( "src/core/qgsgmlschema.h", "findMainWindow" );
}

TEST_CASE( "W5-02 grouped feature filter drops unused request object", "[core][w5-02]" )
{
  requireOmits( "src/core/qgsgroupedfeaturefilterprovider.cpp", "const QgsFeatureRequest temp;" );
}

TEST_CASE( "W5-02 group layer provider reports the group provider name", "[core][w5-02]" )
{
  requireContains( "src/core/qgsgrouplayer.cpp", "return u\"group\"_s;" );
}

TEST_CASE( "W5-02 identify context header guard comment names its own guard", "[core][w5-02]" )
{
  requireContains( "src/core/qgsidentifycontext.h", "#endif // QGSIDENTIFYCONTEXT_H" );
}

TEST_CASE( "W5-02 image animation cache lookups use the normalized path", "[core][w5-02]" )
{
  requireContains( "src/core/qgsimagecache.cpp", "mTotalFrameCounts.find( file )" );
  requireContains( "src/core/qgsimagecache.cpp", "mImageDelays.find( file )" );
  requireContains( "src/core/qgsimagecache.cpp", "mTotalFrameCounts.insert( file, frameNumber );" );
}

TEST_CASE( "W5-02 JSON display names require a live vector layer", "[core][w5-02]" )
{
  requireContains( "src/core/qgsjsonutils.cpp", "if ( mAttributeDisplayName && mLayer )" );
}

TEST_CASE( "W5-02 QLR loading restores the process current directory", "[core][w5-02]" )
{
  requireContains( "src/core/qgslayerdefinition.cpp", "const QString previousCurrentPath = QDir::currentPath();" );
  requireContains( "src/core/qgslayerdefinition.cpp", "QDir::setCurrent( previousCurrentPath );" );
}

TEST_CASE( "W5-02 legend renderer tolerates a null proxy reset", "[core][w5-02]" )
{
  requireContains( "src/core/qgslegendrenderer.cpp", "if ( mProxyModel )" );
}

TEST_CASE( "W5-02 C locale guard supports nested RAII instances", "[core][w5-02]" )
{
  requireContains( "src/core/qgslocalec.h", "static QRecursiveMutex sLocaleLock;" );
  requireContains( "src/core/qgslocalec.cpp", "QRecursiveMutex QgsLocaleNumC::sLocaleLock;" );
}

TEST_CASE( "W5-02 logger file filter applies to real file names", "[core][w5-02]" )
{
  requireContains( "src/core/qgslogger.cpp", "if ( file && !sFileFilter()->isEmpty() && !sFileFilter()->endsWith( file ) )" );
}

TEST_CASE( "W5-02 painter clipping tolerates a null intersection geometry", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmapclippingutils.cpp", "if ( !shouldClip || result.isNull() )" );
}

TEST_CASE( "W5-02 map hit test feedback lifetime is stable across cancel", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaphittest.cpp", ", mFeedback( std::make_unique< QgsFeedback >() )" );
  requireOmits( "src/core/qgsmaphittest.cpp", "mFeedback.reset();" );
}

TEST_CASE( "W5-02 compressed style key checks tar gz before gz", "[core][w5-02]" )
{
  requireOrdered( "src/core/qgsmaplayer.cpp", "myURI.endsWith( \".tar.gz\"_L1", "myURI.endsWith( \".gz\"_L1" );
}

TEST_CASE( "W5-02 map layer XML writes the layer name once in document order", "[core][w5-02]" )
{
  const std::string source = readRepoFile( "src/core/qgsmaplayer.cpp" );
  REQUIRE( occurrenceCount( source, "layerElement.appendChild( layerName );" ) == 1 );
}

TEST_CASE( "W5-02 disabling auto refresh emits one interval change", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayer.cpp", "const bool modeWillChange" );
  requireContains( "src/core/qgsmaplayer.cpp", "if ( !modeWillChange )" );
}

TEST_CASE( "W5-02 custom legend order validates the layer legend exists", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerlegend.cpp", "if ( !nodeLayer->layer() || !nodeLayer->layer()->legend() )" );
}

TEST_CASE( "W5-02 legend node order indexes are validated against actual nodes", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerlegend.cpp", "idx < 0 || idx >= nodes.count()" );
}

TEST_CASE( "W5-02 raster mesh and point cloud legends handle null layers", "[core][w5-02]" )
{
  const std::string source = readRepoFile( "src/core/qgsmaplayerlegend.cpp" );
  REQUIRE( occurrenceCount( source, "if ( !mLayer )" ) >= 3 );
}

TEST_CASE( "W5-02 map theme lookup rejects a null layer", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmapthemecollection.cpp", "if ( !layer )" );
}

TEST_CASE( "W5-02 map layer proxy resolves exceptions in its configured project", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerproxymodel.h", "QPointer<QgsProject> mProject;" );
  requireContains( "src/core/qgsmaplayerproxymodel.cpp", "QgsProject *project = mProject ? mProject.data() : QgsProject::instance();" );
}

TEST_CASE( "W5-02 WMS dimension name returns a QString", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerserverproperties.cpp", "return name;" );
}

TEST_CASE( "W5-02 map layer model rejects unresolved and null layer rows", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayermodel.cpp", "if ( !layer )\n          return false;" );
  requireContains( "src/core/qgsmaplayermodel.cpp", "QgsMapLayer *layer = mProject ? mProject->mapLayer( value.toString() ) : nullptr;" );
}

TEST_CASE( "W5-02 map layer proxy parents its source model correctly", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerproxymodel.cpp", "mModel( new QgsMapLayerModel( this ) )" );
}

TEST_CASE( "W5-02 map theme layer removal erases every matching record", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmapthemecollection.cpp", "for ( int i = mLayerRecords.length() - 1; i >= 0; --i )" );
}

TEST_CASE( "W5-02 copying styles preserves the current-style storage invariant", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerstylemanager.cpp", "const QgsMapLayerStyle style = other->style( styleName );" );
  requireContains( "src/core/qgsmaplayerstylemanager.cpp", "mStyles.insert( styleName, QgsMapLayerStyle() );" );
}

TEST_CASE( "W5-02 unknown style override reports failure", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaplayerstylemanager.cpp", "bool styleApplied = false;" );
  requireContains( "src/core/qgsmaplayerstylemanager.cpp", "return styleApplied;" );
}

TEST_CASE( "W5-02 map theme collection tolerates a null project", "[core][w5-02]" )
{
  const std::string source = readRepoFile( "src/core/qgsmapthemecollection.cpp" );
  REQUIRE( occurrenceCount( source, "if ( !mProject )" ) >= 2 );
}

TEST_CASE( "W5-02 vectorized map transforms bound mismatched coordinates", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaptopixel.h", "const auto size = std::min( x.size(), y.size() );" );
}

TEST_CASE( "W5-02 snap-to-grid comparison avoids out-of-range integer conversion", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmaptopixelgeometrysimplifier.cpp", "const double grid_x1" );
  requireContains( "src/core/qgsmaptopixelgeometrysimplifier.cpp", "const double grid_y1" );
}

TEST_CASE( "W5-02 rational conversion bounds nonfinite and huge values", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmathutils.cpp", "if ( std::isnan( value ) )" );
  requireContains( "src/core/qgsmathutils.cpp", "integerPart >= maxLongLongPlusOne" );
}

TEST_CASE( "W5-02 MBTiles open errors come from the opened database", "[core][w5-02]" )
{
  const std::string source = readRepoFile( "src/core/qgsmbtiles.cpp" );
  REQUIRE( occurrenceCount( source, "mDatabase.errorMessage()" ) >= 2 );
}

TEST_CASE( "W5-02 MBTiles metadata lookup quotes SQL string values", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmbtiles.cpp", "QgsSqliteUtils::quotedValue( key )" );
}

TEST_CASE( "W5-02 measure utilities drop unused settings objects", "[core][w5-02]" )
{
  requireOmits( "src/core/qgsmeasureutils.cpp", "QgsSettings settings;" );
}

TEST_CASE( "W5-02 message-log notification blocking is atomic", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmessagelog.h", "std::atomic<int> mAdviseBlockCount = 0;" );
}

TEST_CASE( "W5-02 message-log console labels all message levels", "[core][w5-02]" )
{
  requireContains( "src/core/qgsmessagelog.cpp", "case Qgis::MessageLevel::Success:" );
  requireContains( "src/core/qgsmessagelog.cpp", "case Qgis::MessageLevel::NoLevel:" );
}

TEST_CASE( "W5-02 custom property XML removal visits every direct node", "[core][w5-02]" )
{
  requireContains( "src/core/qgsobjectcustomproperties.cpp", "for ( int i = propertyList.size() - 1; i >= 0; --i )" );
}

TEST_CASE( "W5-02 offline GPKG setup frees creation options on early return", "[core][w5-02]" )
{
  requireOrdered( "src/core/qgsofflineediting.cpp", "if ( counter == 10000 )", "CSLDestroy( options );" );
}

TEST_CASE( "W5-02 offline synchronization skips unmapped attributes and frees sqlite errors", "[core][w5-02]" )
{
  requireContains( "src/core/qgsofflineediting.cpp", "attrLookup.value( values.at( i ).attr, -1 )" );
  requireContains( "src/core/qgsofflineediting.cpp", "sqlite3_free( errmsg );" );
}

TEST_CASE( "W5-02 OGC line WKB allocation uses the correct size formula", "[core][w5-02]" )
{
  requireContains( "src/core/qgsogcutils.cpp", "+ static_cast<int>( lineCoordinates.size() ) * ( hasZ ? 3 : 2 ) * static_cast<int>( sizeof( double ) );" );
}

TEST_CASE( "W5-02 OGC binary filters require a right operand", "[core][w5-02]" )
{
  requireContains( "src/core/qgsogcutils.cpp", "bool hasRightOperand = false;" );
  requireContains( "src/core/qgsogcutils.cpp", "if ( !hasRightOperand )" );
  requireOmits( "src/core/qgsogcutils.cpp", "expr == leftOp" );
}

TEST_CASE( "W5-02 OGC field conversion requires a valid property-name element", "[core][w5-02]" )
{
  requireContains( "src/core/qgsogcutils.cpp", "if ( !propertyNameElement.isNull() && propertyNameElement.tagName() == mPropertyName )" );
}
