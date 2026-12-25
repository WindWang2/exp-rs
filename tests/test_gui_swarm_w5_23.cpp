// tests/test_gui_swarm_w5_23.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-23: projection,
// provider source-select, raster renderer, settings, and STAC GUI widgets.

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
std::filesystem::path repoRoot()
{
#ifdef CMAKE_SOURCE_DIR
  return std::filesystem::path( CMAKE_SOURCE_DIR );
#else
  return std::filesystem::path( qEnvironmentVariable( "SICNU_SOURCE_DIR" ).toStdString() );
#endif
}

std::string source( const std::string &relativePath )
{
  std::ifstream input( repoRoot() / relativePath );
  REQUIRE( input.good() );
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

void contains( const std::string &text, const std::string &needle )
{
  INFO( needle );
  REQUIRE( text.find( needle ) != std::string::npos );
}

void notContains( const std::string &text, const std::string &needle )
{
  INFO( needle );
  REQUIRE( text.find( needle ) == std::string::npos );
}
} // namespace

TEST_CASE( "coordinate operation tooltip closes the unordered list [R1-gui-P3-169]", "[gui][w5-23][proj]" )
{
  contains( source( "src/gui/proj/qgscoordinateoperationwidget.cpp" ), "u\"<ul>%1</ul>\"_s.arg( gridMessages.join( QString() ) )" );
}

TEST_CASE( "default datum transform preserves allowFallback [R1-gui-P3-183]", "[gui][w5-23][proj]" )
{
  const std::string cpp = source( "src/gui/proj/qgsdatumtransformdialog.cpp" );
  contains( cpp, "preferred.proj = defaultOp.proj;\n  preferred.allowFallback = defaultOp.allowFallback;" );
}

TEST_CASE( "grid shift install checks destination creation and existing files [R1-gui-P3-184]", "[gui][w5-23][proj]" )
{
  const std::string cpp = source( "src/gui/proj/qgsinstallgridshiftdialog.cpp" );
  contains( cpp, "!QDir( destPath ).exists() && !QDir().mkpath( destPath )" );
  contains( cpp, "QFile::exists( destFilePath )" );
  contains( cpp, "The destination file %1 already exists." );
}

TEST_CASE( "invalid projection selection honors blocked signals [R1-gui-P3-182]", "[gui][w5-23][proj]" )
{
  contains( source( "src/gui/proj/qgsprojectionselectiontreewidget.cpp" ), "if ( !mBlockSignals )\n      emit hasValidSelectionChanged( false );" );
}

TEST_CASE( "GDAL credential model rejects the one-past-end row [R1-gui-P3-175]", "[gui][w5-23][gdal]" )
{
  contains( source( "src/gui/providers/gdal/qgsgdalcredentialoptionswidget.cpp" ), "index.row() >= mCredentialOptions.size()" );
}

TEST_CASE( "GDAL credential key editor preserves unknown keys [R1-gui-P3-181]", "[gui][w5-23][gdal]" )
{
  const std::string cpp = source( "src/gui/providers/gdal/qgsgdalcredentialoptionswidget.cpp" );
  contains( cpp, "if ( keyIndex < 0 && !key.isEmpty() )" );
  contains( cpp, "combo->addItem( key );" );
}

TEST_CASE( "GeoPackage rename has one project-layer removal path [R1-gui-P3-180]", "[gui][w5-23][ogr]" )
{
  const std::string cpp = source( "src/gui/providers/ogr/qgsgeopackageitemguiprovider.cpp" );
  size_t count = 0;
  const std::string needle = "The layer <b>%1</b> exists in the current project <b>%2</b>,";
  for ( size_t pos = 0; ( pos = cpp.find( needle, pos ) ) != std::string::npos; pos += needle.size() )
    ++count;
  CHECK( count == 1 );
}

TEST_CASE( "OGR database configure saves connections under the active driver [R1-gui-P3-176]", "[gui][w5-23][ogr]" )
{
  contains( source( "src/gui/providers/ogr/qgsogrdbsourceselect.cpp" ), "QgsOgrProviderUtils::saveConnection( filePath, ogrDriverName() )" );
}

TEST_CASE( "OGR connection fallback remembers whether a selection existed [R1-gui-P3-177]", "[gui][w5-23][ogr]" )
{
  const std::string cpp = source( "src/gui/providers/ogr/qgsogrdbsourceselect.cpp" );
  contains( cpp, "const bool hadSelectedConnection = !toSelect.isNull();" );
  contains( cpp, "if ( !hadSelectedConnection )" );
  notContains( cpp, "if ( toSelect.isNull() )" );
}

TEST_CASE( "OGR table model drops undefined helper declarations [R1-gui-P3-178]", "[gui][w5-23][ogr]" )
{
  const std::string header = source( "src/gui/providers/ogr/qgsogrdbtablemodel.h" );
  notContains( header, "setGeometryTypesForTable" );
  notContains( header, "iconForType" );
  notContains( header, "displayStringForType" );
  notContains( header, "qgisTypeFromDbType" );
}

TEST_CASE( "OGR connection deletion uses the stored config id key [R1-gui-P3-179]", "[gui][w5-23][ogr]" )
{
  const std::string cpp = source( "src/gui/providers/ogr/qgsogrsourceselect.cpp" );
  contains( cpp, "settings.remove( key + \"/configid\" );" );
  notContains( cpp, "autchcfg" );
}

TEST_CASE( "point cloud credentials are encoded without mutating the entered path [R1-gui-P3-186]", "[gui][w5-23][pointcloud]" )
{
  const std::string cpp = source( "src/gui/providers/qgspointcloudsourceselect.cpp" );
  contains( cpp, "QString path = mPath;" );
  contains( cpp, "url.setUserName( username );" );
  contains( cpp, "url.setPassword( password );" );
  contains( cpp, "path = url.toString( QUrl::FullyEncoded );" );
  notContains( cpp, "mPath.replace( \"://\"_L1" );
}

TEST_CASE( "SensorThings feedback exists before the worker starts [R1-gui-P3-187]", "[gui][w5-23][sensorthings]" )
{
  const std::string cpp = source( "src/gui/providers/sensorthings/qgssensorthingsconnectionpropertiestask.cpp" );
  contains( cpp, "{\n  mFeedback = std::make_unique<QgsFeedback>();\n}\n\nbool QgsSensorThingsConnectionPropertiesTask::run()" );
  notContains( cpp, "bool QgsSensorThingsConnectionPropertiesTask::run()\n{\n  mFeedback = std::make_unique<QgsFeedback>();" );
}

TEST_CASE( "SensorThings retrieval failure re-enables the retrieve button [R1-gui-P3-188]", "[gui][w5-23][sensorthings]" )
{
  const std::string cpp = source( "src/gui/providers/sensorthings/qgssensorthingssourcewidget.cpp" );
  contains( cpp, "connect( mPropertiesTask, &QgsTask::taskTerminated, this, &QgsSensorThingsSourceWidget::connectionPropertiesTaskTerminated );" );
  contains( cpp, "void QgsSensorThingsSourceWidget::connectionPropertiesTaskTerminated()" );
  const std::string header = source( "src/gui/providers/sensorthings/qgssensorthingssourcewidget.h" );
  contains( header, "void connectionPropertiesTaskTerminated();" );
}

TEST_CASE( "color ramp application avoids division by a zero range [R1-gui-P3-332]", "[gui][w5-23][raster]" )
{
  contains( source( "src/gui/raster/qgscolorrampshaderwidget.cpp" ), "const double position = max == min ? 0.0 : ( value - min ) / ( max - min );" );
}

TEST_CASE( "color ramp shader widget drops dead line edit declarations [R1-gui-P3-327]", "[gui][w5-23][raster]" )
{
  const std::string header = source( "src/gui/raster/qgscolorrampshaderwidget.h" );
  notContains( header, "setLineEditValue" );
  notContains( header, "lineEditValue" );
}

TEST_CASE( "hillshade header guard comment names its own guard [R1-gui-P3-339]", "[gui][w5-23][raster]" )
{
  contains( source( "src/gui/raster/qgshillshaderendererwidget.h" ), "#endif // QGSHILLSHADERENDERERWIDGET_H" );
}

TEST_CASE( "load raster attribute table dialog documentation names the correct class [R1-gui-P3-340]", "[gui][w5-23][raster]" )
{
  const std::string header = source( "src/gui/raster/qgsloadrasterattributetabledialog.h" );
  contains( header, "Creates a new QgsLoadRasterAttributeTableDialog." );
  notContains( header, "Creates a new QgsCreateRasterAttributeTableDialog." );
}

TEST_CASE( "multiband validators are owned by their target line edits [R1-gui-P3-342]", "[gui][w5-23][raster]" )
{
  const std::string cpp = source( "src/gui/raster/qgsmultibandcolorrendererwidget.cpp" );
  contains( cpp, "mRedMaxLineEdit->setValidator( new QgsDoubleValidator( mRedMaxLineEdit ) );" );
  contains( cpp, "mGreenMaxLineEdit->setValidator( new QgsDoubleValidator( mGreenMaxLineEdit ) );" );
  contains( cpp, "mBlueMaxLineEdit->setValidator( new QgsDoubleValidator( mBlueMaxLineEdit ) );" );
}

TEST_CASE( "paletted renderer band changes update the value delegate type [R1-gui-P3-343]", "[gui][w5-23][raster]" )
{
  const std::string cpp = source( "src/gui/raster/qgspalettedrendererwidget.cpp" );
  contains( cpp, "void QgsPalettedRendererWidget::bandChanged( int band )\n{" );
  contains( cpp, "mValueDelegate->setDataType( mRasterLayer->dataProvider()->dataType( band ) );" );
}

TEST_CASE( "paletted renderer class model and gatherer lifetime are hardened [R1-gui-P3-346]", "[gui][w5-23][raster]" )
{
  const std::string cpp = source( "src/gui/raster/qgspalettedrendererwidget.cpp" );
  contains( cpp, "double currentMaxValue = -std::numeric_limits<double>::max();" );
  contains( cpp, "if ( r < 0 || r >= mData.count() )\n      return false;" );
  contains( cpp, "if ( row < 0 || row > mData.count() )" );
  contains( cpp, "delete mGatherer;\n    mGatherer = nullptr;" );
  notContains( source( "src/gui/raster/qgspalettedrendererwidget.h" ), "mSubstring" );
}

TEST_CASE( "raster band combo emits when layer changes alter the band [R1-gui-P3-345]", "[gui][w5-23][raster]" )
{
  const std::string cpp = source( "src/gui/raster/qgsrasterbandcombobox.cpp" );
  contains( cpp, "if ( newBand != oldBand )\n    emit bandChanged( newBand );" );
  notContains( cpp, "//  emit bandChanged( newBand );" );
}

TEST_CASE( "temporal fixed-range model rejects the one-past-end band row [R1-gui-P3-347]", "[gui][w5-23][raster]" )
{
  contains( source( "src/gui/raster/qgsrasterlayertemporalpropertieswidget.cpp" ), "index.row() >= mBandCount" );
}

TEST_CASE( "transparency row removal and RGB value editors use valid inputs [R1-gui-P3-348]", "[gui][w5-23][raster]" )
{
  const std::string cpp = source( "src/gui/raster/qgsrastertransparencywidget.cpp" );
  contains( cpp, "tableTransparency->currentRow() >= 0 && tableTransparency->currentRow() < tableTransparency->rowCount()" );
  contains( cpp, "band = column + 1;" );
  contains( cpp, "forceDouble = true;" );
  notContains( cpp, "switch ( provider->sourceDataType( 1 ) )" );
}

TEST_CASE( "singleband pseudocolor widget drops its dead minmax member [R1-gui-P3-349]", "[gui][w5-23][raster]" )
{
  notContains( source( "src/gui/raster/qgssinglebandpseudocolorrendererwidget.h" ), "int mMinMaxOrigin" );
}

TEST_CASE( "integer settings wrapper uses an explicit integer fallback [R1-gui-P3-359]", "[gui][w5-23][settings]" )
{
  const std::string cpp = source( "src/gui/settings/qgssettingseditorwidgetwrapperimpl.cpp" );
  notContains( cpp, "std::numeric_limits<int>::quiet_NaN()" );
  contains( cpp, "QgsDebugError( QString( \"editor is not set, returning a non-existing value\" ) );\n  }\n  return 0;" );
}

TEST_CASE( "settings tree data rejects the one-past-end column [R1-gui-P3-360]", "[gui][w5-23][settings]" )
{
  contains( source( "src/gui/settings/qgssettingstreemodel.cpp" ), "index.column() >= columnCount( index )" );
}

TEST_CASE( "STAC details dialog receives authcfg before content [UI-20-F04]", "[gui][w5-23][stac]" )
{
  const std::string cpp = source( "src/gui/stac/qgsstacdataitemguiprovider.cpp" );
  const size_t authPos = cpp.find( "d.setAuthcfg( authcfg );" );
  const size_t contentPos = cpp.find( "d.setContentFromStacObject" );
  REQUIRE( authPos != std::string::npos );
  REQUIRE( contentPos != std::string::npos );
  // thumbnailHtmlContent reads mAuthcfg while building the <img> URI —
  // credentials attached after setContent* never reach authenticated thumbnails.
  CHECK( authPos < contentPos );
}

TEST_CASE( "STAC details link opening is connected once in the constructor [R1-gui-P3-361]", "[gui][w5-23][stac]" )
{
  // The connect moved into the constructor (exactly-once per instance); the
  // contract is that setContent* never re-connects the link handler.
  const std::string cpp = source( "src/gui/stac/qgsstacobjectdetailsdialog.cpp" );
  contains( cpp, "QgsStacObjectDetailsDialog::QgsStacObjectDetailsDialog( QWidget *parent )" );
  const size_t ctorEnd = cpp.find( "\n}\n", cpp.find( "QgsStacObjectDetailsDialog::QgsStacObjectDetailsDialog" ) );
  const size_t connectPos = cpp.find( "&QgsWebView::linkClicked" );
  REQUIRE( connectPos != std::string::npos );
  REQUIRE( ctorEnd != std::string::npos );
  CHECK( connectPos < ctorEnd );
  CHECK( cpp.find( "&QgsWebView::linkClicked", connectPos + 1 ) == std::string::npos );
}
