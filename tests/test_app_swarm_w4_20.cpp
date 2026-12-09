// W4-20 regression: app map-tool/OBIA/panel/pipeline contracts hardened in the P3 sweep.
#include <catch2/catch_test_macros.hpp>

#include "app/maptools/qgsavoidintersectionsoperation.h"
#include "app/obia/rs_obia_operator_adapter.h"
#include "app/panels/data_manager_panel.h"
#include "app/pipeline/labspec_workflow_lift.h"
#include "app/pipeline/pipeline_canvas_widget.h"
#include "app/pipeline/pipeline_scene.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "app/widgets/lab_spec_loader.h"

#include <QApplication>
#include <QFile>
#include <QLineEdit>
#include <QSet>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>

#include <gdal_priv.h>

#include <qgsapplication.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgsproject.h>
#include <qgsvectorlayer.h>

namespace
{

void ensureQgisApplication()
{
  if ( !QApplication::instance() )
  {
    static int argc = 1;
    static char appName[] = "test_app_swarm_w4_20";
    static char *argv[] = { appName, nullptr };
    new QgsApplication( argc, argv, true );
  }
  QgsApplication::initQgis();
}

QString makeTinyRaster( const QString &path )
{
  GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDataset *ds = driver->Create( path.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr );
  REQUIRE( ds != nullptr );
  GDALClose( ds );
  return path;
}

sicnu::data::AssetId registerRaster( sicnu::data::DataManager &manager, const QString &path )
{
  sicnu::data::RegisterRequest request;
  request.source.providerKey = QStringLiteral( "gdal" );
  request.source.canonicalSource = path;
  const auto result = manager.registerSource( request );
  REQUIRE_FALSE( result.assetId.isNull() );
  return result.assetId;
}

QTreeWidget *dataTree( sicnu::DataManagerPanel &panel )
{
  auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "dataManagerTree" ) );
  REQUIRE( tree != nullptr );
  return tree;
}

QTreeWidgetItem *assetRow( QTreeWidget *tree, const sicnu::data::AssetId &id )
{
  QTreeWidgetItemIterator it( tree );
  while ( *it )
  {
    if ( ( *it )->data( 0, Qt::UserRole ).toString() == id.toString() )
      return *it;
    ++it;
  }
  return nullptr;
}

QTreeWidgetItem *collectionRow( QTreeWidget *tree, const sicnu::data::CollectionId &id )
{
  QTreeWidgetItemIterator it( tree );
  while ( *it )
  {
    if ( ( *it )->data( 0, Qt::UserRole + 1 ).toString() == id.toString() )
      return *it;
    ++it;
  }
  return nullptr;
}

void addPortPair( sicnu::workflow::NodeFact &node )
{
  sicnu::workflow::PortFact input;
  input.portName = QStringLiteral( "input" );
  input.dataType = QStringLiteral( "Raster" );
  node.inputPorts = { input };
  sicnu::workflow::PortFact output;
  output.portName = QStringLiteral( "output" );
  output.dataType = QStringLiteral( "Raster" );
  node.outputPorts = { output };
}

} // namespace

TEST_CASE( "avoid intersections: invalid base geometry does not claim topology points [F-S-app-maptools-01-02]",
           "[w4-20][maptools]" )
{
  ensureQgisApplication();
  QgsProject::instance()->clear();
  QgsProject::instance()->setAvoidIntersectionsMode( Qgis::AvoidIntersectionsMode::AvoidIntersectionsCurrentLayer );
  QgsProject::instance()->setTopologicalEditing( true );

  QgsVectorLayer layer( QStringLiteral( "Polygon?crs=EPSG:4326" ), QStringLiteral( "avoid" ), QStringLiteral( "memory" ) );
  REQUIRE( layer.isValid() );

  // Bow-tie polygon: invalid as an OGC polygon but accepted by the memory provider.
  QgsFeature invalid( layer.fields() );
  invalid.setGeometry( QgsGeometry::fromPolygonXY( { { QgsPointXY( 0, 0 ), QgsPointXY( 2, 2 ),
                                                     QgsPointXY( 0, 2 ), QgsPointXY( 2, 0 ),
                                                     QgsPointXY( 0, 0 ) } } ) );
  REQUIRE( layer.dataProvider()->addFeature( invalid ) );
  layer.updateExtents();

  QgsGeometry geom = QgsGeometry::fromPolygonXY( { { QgsPointXY( 1, 1 ), QgsPointXY( 3, 1 ),
                                                     QgsPointXY( 3, 3 ), QgsPointXY( 1, 3 ),
                                                     QgsPointXY( 1, 1 ) } } );
  QgsAvoidIntersectionsOperation operation;
  const QgsAvoidIntersectionsOperation::Result result = operation.apply( &layer, invalid.id(), geom );
  CHECK( result.operationResult == Qgis::GeometryOperationResult::InvalidBaseGeometry );
  CHECK_FALSE( result.geometryHasChanged );
  QgsProject::instance()->clear();
}

TEST_CASE( "obia adapter: malformed feature and uncertainty CSVs fail closed [F-S-app-obia-01-06]",
           "[w4-20][obia]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString featuresPath = dir.filePath( QStringLiteral( "features.csv" ) );
  QFile featuresFile( featuresPath );
  REQUIRE( featuresFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
  featuresFile.write( "segment_id,mean_b1\n1,2.5\n" );
  featuresFile.close();

  QMap<quint32, RsSegmentFeatures::SegmentStat> stats;
  QString error;
  CHECK_FALSE( RsObiaOperatorAdapter::parseFeaturesCsv( featuresPath, stats, &error ) );
  CHECK( error.contains( QStringLiteral( "missing required column" ) ) );

  const QString uncertaintyPath = dir.filePath( QStringLiteral( "uncertainty.csv" ) );
  QFile uncertaintyFile( uncertaintyPath );
  REQUIRE( uncertaintyFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
  uncertaintyFile.write( "segment_id,entropy,class_id\n1,not-a-number,2\n" );
  uncertaintyFile.close();
  QMap<quint32, double> uncertainties;
  QMap<quint32, int> predicted;
  error.clear();
  CHECK_FALSE( RsObiaOperatorAdapter::parseUncertaintyCsv( uncertaintyPath, uncertainties, predicted, &error ) );
  CHECK( error.contains( QStringLiteral( "non-numeric" ) ) );

  error.clear();
  CHECK_FALSE( RsObiaOperatorAdapter::parseUncertaintyCsv( dir.path(), uncertainties, predicted, &error ) );
  CHECK( error.contains( QStringLiteral( "not a file" ) ) );
}

TEST_CASE( "data manager panel: refresh restores multi-selection and collapsed collections [F-S-app-panels-01-03]",
           "[w4-20][panels]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  sicnu::data::DataManager manager;

  sicnu::data::CollectionCreateRequest collectionRequest{ QStringLiteral( "scene" ), sicnu::data::ProductMetadata() };
  const sicnu::data::CollectionId collectionId = manager.createCollection( collectionRequest ).collectionId;
  const sicnu::data::AssetId a = registerRaster( manager, makeTinyRaster( dir.filePath( QStringLiteral( "a.tif" ) ) ) );
  const sicnu::data::AssetId b = registerRaster( manager, makeTinyRaster( dir.filePath( QStringLiteral( "b.tif" ) ) ) );
  REQUIRE( manager.addChildToCollection( collectionId, a ) );
  REQUIRE( manager.addChildToCollection( collectionId, b ) );

  sicnu::DataManagerPanel panel( &manager );
  panel.refresh();
  QTreeWidget *tree = dataTree( panel );
  QTreeWidgetItem *rowA = assetRow( tree, a );
  QTreeWidgetItem *rowB = assetRow( tree, b );
  QTreeWidgetItem *collection = collectionRow( tree, collectionId );
  REQUIRE( rowA != nullptr );
  REQUIRE( rowB != nullptr );
  REQUIRE( collection != nullptr );

  tree->clearSelection();
  rowA->setSelected( true );
  rowB->setSelected( true );
  collection->setExpanded( false );
  panel.refresh();

  const QList<sicnu::data::AssetId> selected = panel.selectedAssetIds();
  CHECK( selected.size() == 2 );
  CHECK( selected.contains( a ) );
  CHECK( selected.contains( b ) );
  collection = collectionRow( tree, collectionId );
  REQUIRE( collection != nullptr );
  CHECK_FALSE( collection->isExpanded() );
}

TEST_CASE( "data manager panel: programmatic filter changes restart standalone paging [F-S-app-panels-01-04]",
           "[w4-20][panels]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  sicnu::data::DataManager manager;
  for ( int i = 0; i < 15; ++i )
    registerRaster( manager, makeTinyRaster( dir.filePath( QStringLiteral( "alpha_%1.tif" ).arg( i ) ) ) );
  registerRaster( manager, makeTinyRaster( dir.filePath( QStringLiteral( "beta.tif" ) ) ) );

  sicnu::DataManagerPanel panel( &manager );
  panel.setStandaloneRowCap( 5 );
  panel.setStandalonePage( 1 );
  REQUIRE( panel.standalonePage() == 1 );

  auto *filter = panel.findChild<QLineEdit *>( QStringLiteral( "dataManagerFilter" ) );
  REQUIRE( filter != nullptr );
  {
    const QSignalBlocker blocker( filter );
    filter->setText( QStringLiteral( "alpha" ) );
  }
  panel.refresh();
  CHECK( panel.standalonePage() == 0 );
}

TEST_CASE( "labspec lift: pre-operator guidance preserves lab step order [F-S-app-pipeline-01-02]",
           "[w4-20][pipeline]" )
{
  lab::LabSpec spec;
  spec.id = QStringLiteral( "ordered" );
  lab::LabStep manual1;
  manual1.title = QStringLiteral( "manual one" );
  manual1.descriptionZh = QStringLiteral( "body one" );
  lab::LabStep manual2 = manual1;
  manual2.title = QStringLiteral( "manual two" );
  manual2.descriptionZh = QStringLiteral( "body two" );
  lab::LabStep op;
  op.title = QStringLiteral( "operator step" );
  op.descriptionZh = QStringLiteral( "operator body" );
  op.operatorId = QStringLiteral( "rs:noop" );
  spec.steps = { manual1, manual2, op };

  const sicnu::workflow::WorkflowDocument lifted = sicnu::app::pipeline::liftLabSpecToWorkflow( spec );
  const QString guidance = lifted.metadata.value( QStringLiteral( "labSteps" ) ).toObject()
                             .value( QStringLiteral( "lab_step_1" ) ).toObject()
                             .value( QStringLiteral( "guidance" ) ).toString();
  const int manualOne = guidance.indexOf( QStringLiteral( "manual one" ) );
  const int manualTwo = guidance.indexOf( QStringLiteral( "manual two" ) );
  const int operatorStep = guidance.indexOf( QStringLiteral( "operator step" ) );
  REQUIRE( manualOne >= 0 );
  REQUIRE( manualTwo >= 0 );
  REQUIRE( operatorStep >= 0 );
  CHECK( manualOne < manualTwo );
  CHECK( manualTwo < operatorStep );
}

TEST_CASE( "pipeline canvas: exported scene edge ids never reuse document edge ids [R1-app-P3-73]",
           "[w4-20][pipeline]" )
{
  ensureQgisApplication();
  sicnu::workflow::WorkflowDocument def;
  def.workflowId = QStringLiteral( "edge-id-regression" );
  sicnu::workflow::NodeFact n1;
  n1.nodeId = QStringLiteral( "n1" );
  n1.operatorId = QStringLiteral( "rs:one" );
  addPortPair( n1 );
  sicnu::workflow::NodeFact n2;
  n2.nodeId = QStringLiteral( "n2" );
  n2.operatorId = QStringLiteral( "rs:two" );
  addPortPair( n2 );
  def.nodes = { n1, n2 };
  def.edges = { sicnu::workflow::EdgeFact{ QStringLiteral( "edge_canvas_1" ), QStringLiteral( "n1" ),
                                           QStringLiteral( "output" ), QStringLiteral( "n2" ),
                                           QStringLiteral( "input" ) } };

  sicnu::app::pipeline::PipelineCanvasWidget canvas;
  canvas.loadWorkflow( def );
  REQUIRE( canvas.scene()->addConnection( QStringLiteral( "n2" ), QStringLiteral( "output" ),
                                          QStringLiteral( "n1" ), QStringLiteral( "input" ) ) != nullptr );

  const sicnu::workflow::WorkflowDocument exported = canvas.exportWorkflow();
  REQUIRE( exported.edges.size() == 2 );
  QSet<QString> ids;
  for ( const sicnu::workflow::EdgeFact &edge : exported.edges )
    ids.insert( edge.edgeId );
  CHECK( ids.size() == exported.edges.size() );
  CHECK( ids.contains( QStringLiteral( "edge_canvas_1" ) ) );
}
