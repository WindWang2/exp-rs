/***************************************************************************
  tests/test_gui_swarm_w5_21.cpp — Cluster W5-21 regression cases.

  The directly constructible ownership/model regressions are exercised at
  runtime. The remaining GUI seams depend on provider-specific point cloud or
  OGR data sources, so their assertions pin the exact production-source
  contracts changed by this cluster rather than using placeholder checks.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsgdalguiutils.h"
#include "qgsnumericformatguiregistry.h"
#include "qgspointcloudclassifiedrendererwidget.h"

#include <QAbstractItemModel>
#include <QColor>
#include <QObject>
#include <QString>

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

class TestNumericFormatFactory : public QgsNumericFormatConfigurationWidgetFactory
{
  public:
    explicit TestNumericFormatFactory( int *destructionCount )
      : mDestructionCount( destructionCount )
    {}

    ~TestNumericFormatFactory() override { ++( *mDestructionCount ); }

    QgsNumericFormatWidget *create( const QgsNumericFormat * ) const override { return nullptr; }

  private:
    int *mDestructionCount = nullptr;
};
} // namespace

TEST_CASE( "W5-21 factory replacement, PostgreSQL quoting, and empty model removal are behavioral [R1-gui-P3-110][R1-gui-P3-111][R1-gui-P3-130]", "[gui][w5-21][behavior]" )
{
  int destructionCount = 0;
  {
    QgsNumericFormatGuiRegistry registry;
    registry.addFormatConfigurationWidgetFactory( QStringLiteral( "w5-21-test" ), new TestNumericFormatFactory( &destructionCount ) );
    registry.addFormatConfigurationWidgetFactory( QStringLiteral( "w5-21-test" ), new TestNumericFormatFactory( &destructionCount ) );
    CHECK( destructionCount == 1 );
  }
  CHECK( destructionCount == 2 );

  const QString uri = QgsGdalGuiUtils::createDatabaseURI(
    QStringLiteral( "PostgreSQL" ), QString(), QStringLiteral( "db'name" ), QString(), QString(), QStringLiteral( "user" ), QStringLiteral( "pa'ss" )
  );
  CHECK( uri == QStringLiteral( "PG:dbname='db\\'name' user='user' password='pa\\'ss' " ) );

  const QString backslashUri = QgsGdalGuiUtils::createDatabaseURI(
    QStringLiteral( "PostgreSQL" ), QString(), QStringLiteral( "db\\name" ), QString(), QString(), QString(), QString()
  );
  CHECK( backslashUri.contains( QStringLiteral( "db\\\\name" ) ) );

  QgsPointCloudClassifiedRendererModel model;
  int removalNotifications = 0;
  QObject::connect( &model, &QAbstractItemModel::rowsAboutToBeRemoved, &model, [&removalNotifications]( const QModelIndex &, int, int ) {
    ++removalNotifications;
  } );

  model.removeAllRows();
  CHECK( removalNotifications == 0 );
  CHECK( model.rowCount() == 0 );

  model.addCategory( QgsPointCloudCategory( 2, QColor( Qt::red ), QStringLiteral( "ground" ) ) );
  model.removeAllRows();
  CHECK( removalNotifications == 1 );
  CHECK( model.rowCount() == 0 );
}

TEST_CASE( "W5-21 map tool and mesh GUI contracts stay guarded [R1-gui-P3-103][R1-gui-P3-101][R1-gui-P3-105][R1-gui-P3-109][R1-gui-P3-113][R1-gui-P3-112]", "[gui][w5-21][source-contract]" )
{
  const std::string rubberband = source( "src/gui/maptools/qgsmaptoolcapturerubberband.cpp" );
  REQUIRE( rubberband.find( "index >= 0 && mPoints.size() > index" ) != std::string::npos );
  REQUIRE( rubberband.find( "posFromEnd >= 0 && posFromEnd < mPoints.size()" ) != std::string::npos );

  const std::string blankSegments = source( "src/gui/maptools/qgsmaptooleditblanksegments.h" );
  REQUIRE( blankSegments.find( "startEndDistance" ) == std::string::npos );

  const std::string treeView = source( "src/gui/mesh/qgsmeshdatasetgrouptreeview.cpp" );
  REQUIRE( treeView.find( "if ( mRootItem->childCount() > 0 )\n    dataChanged( index( 0, 0 ), index( mRootItem->childCount() - 1, 0 ) );" ) != std::string::npos );
  REQUIRE( treeView.find( "if ( layer )\n  {\n    mActiveScalarGroupIndex = layer->rendererSettings().activeScalarDatasetGroup();" ) != std::string::npos );
  REQUIRE( treeView.find( "mActiveScalarGroupIndex = -1;" ) != std::string::npos );
  REQUIRE( treeView.find( "mActiveVectorGroupIndex = -1;" ) != std::string::npos );

  const std::string treeWidget = source( "src/gui/mesh/qgsmeshdatasetgrouptreewidget.cpp" );
  REQUIRE( treeWidget.find( "QMessageBox::information( this, tr( \"Remove mesh datasets\" ), tr( \"Dataset Group removed from mesh.\" ) );" ) != std::string::npos );

  const std::string meshProperties = source( "src/gui/mesh/qgsmeshlayerproperties.h" );
  REQUIRE( meshProperties.find( "mMesh3DWidget" ) == std::string::npos );
  REQUIRE( meshProperties.find( "QgsMeshLayer3DRendererWidget" ) == std::string::npos );
}

TEST_CASE( "W5-21 OGR dialog and plot widget contracts remain hardened [R1-gui-P3-111][R1-gui-P3-108][R1-gui-P3-114][R1-gui-P3-115][R1-gui-P3-107]", "[gui][w5-21][source-contract]" )
{
  const std::string gdalUtils = source( "src/gui/ogr/qgsgdalguiutils.cpp" );
  REQUIRE( gdalUtils.find( "QString escapeConnectionInfoValue( const QString &value )" ) != std::string::npos );
  REQUIRE( gdalUtils.find( "escaped.replace( '\\'', \"\\\\'\"_L1 );" ) != std::string::npos );
  REQUIRE( gdalUtils.find( "escapeConnectionInfoValue( database )" ) != std::string::npos );
  REQUIRE( gdalUtils.find( "escapeConnectionInfoValue( username )" ) != std::string::npos );
  REQUIRE( gdalUtils.find( "escapeConnectionInfoValue( password )" ) != std::string::npos );

  const std::string newConnection = source( "src/gui/ogr/qgsnewogrconnection.cpp" );
  REQUIRE( newConnection.find( "tr( \"Connection was successful.\" )" ) != std::string::npos );
  REQUIRE( newConnection.find( "tr( \"Connection to %1 was successful.\" ).arg( uri )" ) == std::string::npos );

  const std::string vectorDialog = source( "src/gui/ogr/qgsvectorlayersaveasdialog.cpp" );
  REQUIRE( vectorDialog.find( "if ( mLayer && format() == \"OpenFileGDB\"_L1 )" ) != std::string::npos );
  REQUIRE( vectorDialog.find( "else if ( mLayer && format() == \"FileGDB\"_L1 )" ) != std::string::npos );
  REQUIRE( vectorDialog.find( "if ( mLayer && mActionOnExistingFile == QgsVectorFileWriter::AppendToLayerNoNewFields )" ) != std::string::npos );
  REQUIRE( vectorDialog.find( "mFieldsState.value( fieldName ).second" ) != std::string::npos );
  REQUIRE( vectorDialog.find( "mFieldsState.value( fieldName ).first" ) != std::string::npos );

  const std::string plotWidget = source( "src/gui/plot/qgsplotwidget.cpp" );
  REQUIRE( plotWidget.find( "mXAxisNumericFormat.reset( QgsPlotDefaultSettings::axisLabelNumericFormat() );" ) != std::string::npos );
  REQUIRE( plotWidget.find( "mYAxisNumericFormat.reset( QgsPlotDefaultSettings::axisLabelNumericFormat() );" ) != std::string::npos );
  REQUIRE( plotWidget.find( "mNumericFormat.reset( QgsPlotDefaultSettings::pieChartNumericFormat() );" ) != std::string::npos );
}

TEST_CASE( "W5-21 point cloud renderer/property contracts avoid NaNs, duplicate connections, and unreachable branches [R1-gui-P3-132][R1-gui-P3-116][R1-gui-P3-117][R1-gui-P3-118][R1-gui-P3-119][R1-gui-P3-120][R1-gui-P3-121]", "[gui][w5-21][source-contract]" )
{
  const std::string classifiedWidget = source( "src/gui/pointcloud/qgspointcloudclassifiedrendererwidget.cpp" );
  REQUIRE( classifiedWidget.find( "if ( mCategories.isEmpty() )\n    return;" ) != std::string::npos );
  REQUIRE( classifiedWidget.find( "pointCount > 0 && ( classes.contains( category.value() ) || statsExact )" ) != std::string::npos );

  const std::string properties = source( "src/gui/pointcloud/qgspointcloudlayerproperties.cpp" );
  REQUIRE( properties.find( "&QgsPointCloudLayerProperties::openUrl, Qt::UniqueConnection" ) != std::string::npos );
  REQUIRE( properties.find( "return pointCount > 0 ?" ) != std::string::npos );
  REQUIRE( properties.find( "static_cast<Qt::Alignment::Int>( Qt::AlignLeft | Qt::AlignVCenter )" ) != std::string::npos );
  REQUIRE( properties.find( "static_cast<Qt::Alignment::Int>( Qt::AlignRight | Qt::AlignVCenter )" ) != std::string::npos );
  REQUIRE( properties.find( "return QVariant( Qt::AlignLeft | Qt::AlignVCenter );" ) == std::string::npos );
  REQUIRE( properties.find( "return QVariant( Qt::AlignRight | Qt::AlignVCenter );" ) == std::string::npos );

  const std::string saveAs = source( "src/gui/pointcloud/qgspointcloudlayersaveasdialog.cpp" );
  REQUIRE( saveAs.find( "if ( mActionOnExistingFile == QgsVectorFileWriter::CreateOrOverwriteFile && QFile::exists( filename() ) )" ) != std::string::npos );
  REQUIRE( saveAs.find( "else if ( mActionOnExistingFile == QgsVectorFileWriter::CreateOrOverwriteFile && QFile::exists( filename() ) )" ) == std::string::npos );
  REQUIRE( saveAs.find( "mMapCanvas = canvas" ) == std::string::npos );

  const std::string saveAsHeader = source( "src/gui/pointcloud/qgspointcloudlayersaveasdialog.h" );
  REQUIRE( saveAsHeader.find( "mLayerCrs" ) == std::string::npos );
  REQUIRE( saveAsHeader.find( "mMapCanvas" ) == std::string::npos );
}

TEST_CASE( "W5-21 point cloud renderer properties and RGB validator ownership contracts stay explicit [R1-gui-P3-122][R1-gui-P3-123][R1-gui-P3-124]", "[gui][w5-21][source-contract]" )
{
  const std::string rendererProperties = source( "src/gui/pointcloud/qgspointcloudrendererpropertieswidget.cpp" );
  REQUIRE( rendererProperties.find( "if ( mLayer && mLayer->dataProvider() && !mLayer->dataProvider()->subIndexes().isEmpty() )" ) != std::string::npos );
  REQUIRE( rendererProperties.find( "if ( !mLayer )\n  {\n    mBlockChangedSignal = false;\n    return;\n  }" ) != std::string::npos );
  REQUIRE( rendererProperties.find( "if ( mLayer->dataProvider() && !mLayer->dataProvider()->subIndexes().isEmpty() )" ) != std::string::npos );
  REQUIRE( rendererProperties.find( "if ( mOverviewSwitchingScale->currentIndex() >= 0 )\n    mLayer->renderer()->setOverviewSwitchingScale( overviewSwitchingScale() );" ) != std::string::npos );

  const std::string rgbWidget = source( "src/gui/pointcloud/qgspointcloudrgbrendererwidget.cpp" );
  REQUIRE( rgbWidget.find( "mRedMaxLineEdit->setValidator( new QgsDoubleValidator( mRedMaxLineEdit ) );" ) != std::string::npos );
  REQUIRE( rgbWidget.find( "mGreenMaxLineEdit->setValidator( new QgsDoubleValidator( mGreenMaxLineEdit ) );" ) != std::string::npos );
  REQUIRE( rgbWidget.find( "mBlueMaxLineEdit->setValidator( new QgsDoubleValidator( mBlueMaxLineEdit ) );" ) != std::string::npos );
  REQUIRE( rgbWidget.find( "mRedMaxLineEdit->setValidator( new QgsDoubleValidator( mRedMinLineEdit ) );" ) == std::string::npos );
  REQUIRE( rgbWidget.find( "mGreenMaxLineEdit->setValidator( new QgsDoubleValidator( mGreenMinLineEdit ) );" ) == std::string::npos );
  REQUIRE( rgbWidget.find( "mBlueMaxLineEdit->setValidator( new QgsDoubleValidator( mBlueMinLineEdit ) );" ) == std::string::npos );
}
