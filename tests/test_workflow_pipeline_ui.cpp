// tests/test_workflow_pipeline_ui.cpp
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <QGraphicsSceneMouseEvent>
#include <QUndoStack>
#include <algorithm>
#include <memory>
#include <vector>

#if defined( Q_OS_UNIX )
#include <unistd.h>
#endif

#include <gdal.h>

#include "app/workflow/pipeline_canvas_widget.h"
#include "app/workflow/pipeline_scene.h"
#include "app/workflow/pipeline_node_item.h"
#include "app/workflow/pipeline_port_item.h"
#include "app/workflow/pipeline_connection_item.h"
#include "shell/workflow_session_controller.h"
#include "shell/task_panel_host.h"
#include "workflow_definition.h"
#include "data/data_manager.h"
#include "processing/framework/task_center.h"
#include "app/workflow/preset_catalog_widget.h"
#include "app/workflow/pipeline_editor_dock.h"
#include "operators/framework/rs_operator_registry.h"

using namespace sicnu::workflow;
using namespace sicnu::workflow::gui;

static int fake_argc = 1;
static char fake_argv0[] = "test_workflow_pipeline_ui";
static char *fake_argv[] = { fake_argv0, nullptr };

static QApplication *ensureApp()
{
  if ( !qApp )
  {
    new QApplication( fake_argc, fake_argv );
  }
  return qApp;
}

namespace
{

struct TaskCenterGuard
{
  sicnu::TaskCenter &center = sicnu::TaskCenter::instance();
  TaskCenterGuard() { center.shutdownForTests(); }
  ~TaskCenterGuard()
  {
    center.shutdownForTests();
    center.resetResourceProfileLimits();
  }

  void holdDispatch()
  {
    center.setRssSampler( [] { return 2u; } );
    center.setMemoryLimitMb( 1 );
  }
};

struct PermissionRestoreGuard
{
  QString path;
  QFileDevice::Permissions permissions;
  ~PermissionRestoreGuard() { QFile::setPermissions( path, permissions ); }
};

/// Writes a minimal structurally valid GeoTIFF; output-commit validation
/// opens the dataset with GDAL, so a plain-text placeholder cannot drive it.
QString writeTinyRaster( const QString &path )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH dataset = GDALCreate( driver, path.toUtf8().constData(), 1, 1, 1,
                                     GDT_Float32, nullptr );
  REQUIRE( dataset != nullptr );
  float pixel = 1.0f;
  REQUIRE( GDALRasterIO( GDALGetRasterBand( dataset, 1 ), GF_Write, 0, 0, 1, 1,
                         &pixel, 1, 1, GDT_Float32, 0, 0 ) == CE_None );
  GDALClose( dataset );
  return path;
}

sicnu::data::AssetId registerDeletableTaskTemporary( sicnu::data::DataManager &manager,
                                                     const QString &path )
{
  sicnu::data::SourceDescriptor source;
  source.providerKey = QStringLiteral( "gdal" );
  source.canonicalSource = path;
  sicnu::data::RegisterRequest request;
  request.source = source;
  request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
  request.additionalCapabilities = sicnu::data::AssetCapability::DeletableSource;
  const sicnu::data::RegisterResult result = manager.registerSource( request );
  REQUIRE( !result.assetId.isNull() );
  return result.assetId;
}

} // namespace

TEST_CASE( "PipelineScene handles nodes and spatial positions", "[workflow][ui]" )
{
  ensureApp();

  PipelineScene scene;

  StepDef stepA;
  stepA.id = "node_a";
  stepA.title = "DEM Input";
  stepA.operatorId = "gdal:import";
  stepA.uiMeta.x = 120.0;
  stepA.uiMeta.y = 250.0;
  stepA.artifactOnSuccess = "dem_output";

  auto *nodeA = scene.addNode( stepA );
  REQUIRE( nodeA != nullptr );
  REQUIRE( nodeA->stepId() == "node_a" );
  REQUIRE( nodeA->pos().x() == 120.0 );
  REQUIRE( nodeA->pos().y() == 250.0 );

  // Move node position in scene
  nodeA->setPos( 350.0, 480.0 );
  REQUIRE( nodeA->pos().x() == 350.0 );
  REQUIRE( nodeA->pos().y() == 480.0 );

  // Export workflow definition and verify spatial (X, Y) roundtrip
  WorkflowDefinition baseDef;
  baseDef.id = "test_wf";
  WorkflowDefinition exportedDef = scene.exportWorkflowDefinition( baseDef );

  REQUIRE( exportedDef.steps.size() == 1 );
  REQUIRE( exportedDef.steps[0].id == "node_a" );
  REQUIRE( exportedDef.steps[0].uiMeta.x == 350.0 );
  REQUIRE( exportedDef.steps[0].uiMeta.y == 480.0 );
}

TEST_CASE( "PipelineScene handles port connections and validation", "[workflow][ui]" )
{
  ensureApp();

  PipelineScene scene;

  StepDef stepA;
  stepA.id = "step_a";
  stepA.title = "Raster Reader";
  stepA.artifactOnSuccess = "raster_out";
  stepA.uiMeta = { 100.0, 100.0 };

  StepDef stepB;
  stepB.id = "step_b";
  stepB.title = "Slope Calculator";
  stepB.artifactOnSuccess = "slope_out";
  stepB.uiMeta = { 400.0, 100.0 };
  StepConnection connIn;
  connIn.fromStepId = "step_a";
  connIn.fromPort = "raster_out";
  connIn.toPort = "input";
  stepB.inputs.push_back( connIn );

  auto *nodeA = scene.addNode( stepA );
  auto *nodeB = scene.addNode( stepB );

  REQUIRE( nodeA != nullptr );
  REQUIRE( nodeB != nullptr );

  auto *connItem = scene.addConnection( "step_a", "raster_out", "step_b", "input" );
  REQUIRE( connItem != nullptr );
  REQUIRE( connItem->sourcePort() != nullptr );
  REQUIRE( connItem->targetPort() != nullptr );
  REQUIRE( connItem->sourcePort()->nodeItem() == nodeA );
  REQUIRE( connItem->targetPort()->nodeItem() == nodeB );

  // Port type compatibility check
  REQUIRE( validatePortConnection( "Raster", "Raster" ) == true );
  REQUIRE( validatePortConnection( "Raster", "Vector" ) == false );
}

TEST_CASE( "PipelineNodeItem status badge updates", "[workflow][ui]" )
{
  ensureApp();

  StepDef step;
  step.id = "status_node";
  step.title = "Status Test";

  PipelineNodeItem nodeItem( step );
  REQUIRE( nodeItem.status() == NodeStatus::Idle );

  nodeItem.setStatusFromString( "running" );
  REQUIRE( nodeItem.status() == NodeStatus::Running );

  nodeItem.setStatusFromString( "success" );
  REQUIRE( nodeItem.status() == NodeStatus::Success );

  nodeItem.setStatusFromString( "failed" );
  REQUIRE( nodeItem.status() == NodeStatus::Failure );
}

TEST_CASE( "PipelinePortItem Add to Map toggle", "[workflow][ui]" )
{
  ensureApp();

  StepDef step;
  step.id = "port_node";
  step.title = "Port Test";

  PipelineNodeItem nodeItem( step );
  auto *outPort = nodeItem.addOutputPort( "result", "Raster" );
  REQUIRE( outPort != nullptr );
  REQUIRE( outPort->addToMap() == false );

  bool signalFired = false;
  QObject::connect( outPort, &PipelinePortItem::addToMapToggled, [&]( PipelinePortItem *, bool enabled ) {
    signalFired = enabled;
  } );

  outPort->setAddToMap( true );
  REQUIRE( outPort->addToMap() == true );
  REQUIRE( signalFired == true );
}

TEST_CASE( "PipelineCanvasWidget loads and exports workflow definitions", "[workflow][ui]" )
{
  ensureApp();

  PipelineCanvasWidget canvas;

  WorkflowDefinition wf;
  wf.id = "demo_pipeline";
  wf.title = "Demo Pipeline";

  StepDef s1;
  s1.id = "s1";
  s1.title = "Step 1";
  s1.uiMeta = { 50.0, 50.0 };
  s1.artifactOnSuccess = "out1";

  StepDef s2;
  s2.id = "s2";
  s2.title = "Step 2";
  s2.uiMeta = { 300.0, 50.0 };
  StepConnection inConn;
  inConn.fromStepId = "s1";
  inConn.fromPort = "out1";
  inConn.toPort = "input";
  s2.inputs.push_back( inConn );

  wf.steps.push_back( s1 );
  wf.steps.push_back( s2 );

  canvas.loadWorkflowDefinition( wf );

  auto *scene = canvas.pipelineScene();
  REQUIRE( scene->findNode( "s1" ) != nullptr );
  REQUIRE( scene->findNode( "s2" ) != nullptr );

  WorkflowDefinition exported = canvas.exportWorkflowDefinition( wf );
  REQUIRE( exported.steps.size() == 2 );
}

TEST_CASE( "WorkflowSessionController drives canvas step status updates", "[workflow][controller]" )
{
  ensureApp();

  WorkflowSessionController controller;
  PipelineCanvasWidget canvas;
  controller.bindCanvas( &canvas );

  WorkflowDefinition wf;
  wf.id = "status_pipeline";
  wf.title = "Status Test Pipeline";

  StepDef s1;
  s1.id = "step_1";
  s1.title = "Step 1";
  s1.uiMeta = { 10.0, 10.0 };

  wf.steps.push_back( s1 );
  canvas.loadWorkflowDefinition( wf );

  auto *nodeItem = canvas.pipelineScene()->findNode( "step_1" );
  REQUIRE( nodeItem != nullptr );
  REQUIRE( nodeItem->status() == NodeStatus::Idle );

  // Emit status change signal from controller
  emit controller.stepStatusChanged( "step_1", "running" );
  REQUIRE( nodeItem->status() == NodeStatus::Running );

  emit controller.stepStatusChanged( "step_1", "success" );
  REQUIRE( nodeItem->status() == NodeStatus::Success );
}

TEST_CASE( "PipelineScene preserves port addToMap toggle in WorkflowDefinition JSON", "[workflow][ui]" )
{
  ensureApp();

  WorkflowDefinition wf;
  wf.id = "add_to_map_pipeline";
  wf.title = "Add To Map Test";

  StepDef s1;
  s1.id = "step_1";
  s1.title = "Step 1";
  s1.uiMeta.x = 100.0;
  s1.uiMeta.y = 150.0;
  s1.uiMeta.portAddToMap["output"] = true;

  wf.steps.push_back( s1 );

  PipelineCanvasWidget canvas;
  canvas.loadWorkflowDefinition( wf );

  auto *scene = canvas.pipelineScene();
  auto *node = scene->findNode( "step_1" );
  REQUIRE( node != nullptr );

  auto *outPort = node->findOutputPort( "output" );
  REQUIRE( outPort != nullptr );
  REQUIRE( outPort->addToMap() == true );

  WorkflowDefinition exported = canvas.exportWorkflowDefinition( wf );
  REQUIRE( exported.steps.size() == 1 );
  REQUIRE( exported.steps[0].uiMeta.portAddToMap["output"] == true );

  // JSON roundtrip verification
  Json::Value json = workflowDefinitionToJson( exported );
  REQUIRE( json["steps"][0]["meta"]["ui"]["portAddToMap"]["output"].asBool() == true );

  WorkflowDefinition restoredDef;
  std::string error;
  REQUIRE( workflowDefinitionFromJson( json, restoredDef, error ) == true );
  REQUIRE( restoredDef.steps[0].uiMeta.portAddToMap["output"] == true );
}

TEST_CASE( "WorkflowSessionController integrates DataManager TaskTemporary assets and port display", "[workflow][catalog]" )
{
  ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  TaskCenterGuard taskGuard;
  taskGuard.holdDispatch();

  sicnu::data::DataManager dataManager;
  WorkflowSessionController controller;
  controller.setDataManager( &dataManager );
  REQUIRE( controller.dataManager() == &dataManager );

  // The controller must forward the real task-temporary sweep: one idle
  // asset is reaped while the leased one is explicitly skipped.
  const QString idlePath = writeTinyRaster( dir.filePath( QStringLiteral( "idle.tif" ) ) );
  const QString leasedPath = writeTinyRaster( dir.filePath( QStringLiteral( "leased.tif" ) ) );
  const auto idleId = registerDeletableTaskTemporary( dataManager, idlePath );
  const auto leasedId = registerDeletableTaskTemporary( dataManager, leasedPath );
  auto lease = dataManager
                 .acquire( sicnu::data::AssetRef{ leasedId, sicnu::data::AssetRevision::initial() },
                           sicnu::data::AssetUse{ sicnu::data::LeaseKind::Task, QStringLiteral( "downstream" ) } )
                 .take();
  REQUIRE( lease.isValid() );
  const auto reapResult = controller.reapTaskTemporaries();
  REQUIRE( reapResult.reapedCount == 1 );
  REQUIRE( reapResult.skippedLeased.size() == 1 );
  REQUIRE( reapResult.skippedLeased.first() == leasedId );
  REQUIRE_FALSE( dataManager.asset( idleId ).has_value() );
  REQUIRE( dataManager.asset( leasedId ).has_value() );

  PipelineCanvasWidget canvas;
  controller.bindCanvas( &canvas );

  WorkflowDefinition wf;
  wf.id = "catalog_test";
  wf.title = "Catalog Test";

  StepDef s1;
  s1.id = "step1";
  s1.title = "Step 1";
  s1.artifactOnSuccess = "output";
  s1.uiMeta.portAddToMap["output"] = true;
  wf.steps.push_back( s1 );

  canvas.loadWorkflowDefinition( wf );
  auto *node = canvas.pipelineScene()->findNode( QStringLiteral( "step1" ) );
  REQUIRE( node != nullptr );
  auto *outPort = node->findOutputPort( QStringLiteral( "output" ) );
  REQUIRE( outPort != nullptr );
  REQUIRE( outPort->addToMap() );

  bool loadRequested = false;
  QString loadedPath;
  QObject::connect( &controller, &WorkflowSessionController::requestLoadRaster, [&]( const QString &path ) {
    loadRequested = true;
    loadedPath = path;
  } );

  // Drive the controller's real TaskCenter completion path with dispatch
  // held: the terminal record is delivered through the same signal wiring as
  // production, but no worker races the deterministic completion.
  auto panel = std::make_unique<TaskPanelHost>();
  controller.bindPanel( panel.get() );
  REQUIRE_FALSE( controller.openBareOperator( QStringLiteral( "rs:radiometric_calibration" ) ).isEmpty() );
  controller.onRunClicked();
  REQUIRE( controller.isRunInFlight() );
  const long taskId = controller.pendingTaskId();
  REQUIRE( taskId >= 0 );

  const QString outputPath = writeTinyRaster( dir.filePath( QStringLiteral( "output.tif" ) ) );
  Json::Value result( Json::objectValue );
  result["output"] = outputPath.toStdString();
  sicnu::TaskCenter::instance().markTaskCompleted( taskId, {}, result );
  QApplication::processEvents();

  REQUIRE( loadRequested );
  REQUIRE( loadedPath == outputPath );
}

TEST_CASE( "PresetCatalogWidget provides built-in remote sensing workflow recipes", "[workflow][presets]" )
{
  ensureApp();

  auto presets = PresetCatalogWidget::builtinPresets();
  REQUIRE( !presets.empty() );
  REQUIRE( presets.size() >= 4 );

  bool foundLandsat = false;
  bool foundDEM = false;
  bool foundOBIA = false;
  bool foundNDWI = false;

  for ( const auto &p : presets )
  {
    if ( p.id == "preset_landsat_ndvi_change" )
    {
      foundLandsat = true;
      // 2eb3809a08 added t2 NDVI step s3b so s4's ndvi_t2_raster input has a
      // producer (5 steps now). (needs-contract-review)
      REQUIRE( p.definition.steps.size() == 5 );
    }
    else if ( p.id == "preset_dem_terrain_slope" )
    {
      foundDEM = true;
      REQUIRE( p.definition.steps.size() == 3 );
    }
    else if ( p.id == "preset_obia_seg_classify" )
    {
      foundOBIA = true;
      REQUIRE( p.definition.steps.size() == 3 );
    }
    else if ( p.id == "preset_ndwi_water_extraction" )
    {
      foundNDWI = true;
      REQUIRE( p.definition.steps.size() == 2 );
    }
  }

  REQUIRE( foundLandsat == true );
  REQUIRE( foundDEM == true );
  REQUIRE( foundOBIA == true );
  REQUIRE( foundNDWI == true );

  PresetCatalogWidget widget;
  bool signalEmitted = false;
  WorkflowDefinition selectedDef;

  QObject::connect( &widget, &PresetCatalogWidget::presetSelected, [&]( const WorkflowDefinition &def ) {
    signalEmitted = true;
    selectedDef = def;
  } );

  auto *list = widget.findChild<QListWidget *>();
  auto *loadButton = widget.findChild<QPushButton *>();
  REQUIRE( list != nullptr );
  REQUIRE( loadButton != nullptr );
  REQUIRE( list->count() > 0 );
  list->setCurrentRow( 0 );
  REQUIRE( loadButton->isEnabled() );
  loadButton->click();
  REQUIRE( signalEmitted == true );
  REQUIRE( selectedDef.id == presets[0].definition.id );
}

TEST_CASE( "PipelineEditorDock integrates canvas and preset sidebar", "[workflow][dock]" )
{
  ensureApp();

  PipelineEditorDock dock;
  REQUIRE( dock.pipelineCanvas() != nullptr );
  REQUIRE( dock.presetCatalog() != nullptr );

  auto presets = PresetCatalogWidget::builtinPresets();
  REQUIRE( !presets.empty() );

  dock.pipelineCanvas()->loadWorkflowDefinition( presets[0].definition );
  REQUIRE( dock.pipelineCanvas()->pipelineScene()->findNode( QString::fromStdString( presets[0].definition.steps[0].id ) ) != nullptr );
}

TEST_CASE( "PipelineEditorDock restores deleted nodes with undo and redo", "[workflow][dock][undo]" )
{
  ensureApp();
  PipelineEditorDock dock;
  auto presets = PresetCatalogWidget::builtinPresets();
  REQUIRE( !presets.empty() );
  dock.pipelineCanvas()->loadWorkflowDefinition( presets[0].definition );
  const WorkflowDefinition original = dock.pipelineCanvas()->exportWorkflowDefinition( presets[0].definition );
  const qsizetype originalCount = presets[0].definition.steps.size();
  REQUIRE( originalCount > 0 );
  REQUIRE( dock.undoStack() != nullptr );
  REQUIRE( dock.undoStack()->count() == 1 );
  const int loadedHistoryCount = dock.undoStack()->count();

  for ( QGraphicsItem *item : dock.pipelineCanvas()->pipelineScene()->items() )
    item->setSelected( true );
  dock.pipelineCanvas()->deleteSelected();
  REQUIRE( dock.pipelineCanvas()->pipelineScene()->nodes().empty() );
  CHECK( dock.undoStack()->count() == loadedHistoryCount + 1 );
  dock.undoStack()->undo();
  REQUIRE( dock.pipelineCanvas()->pipelineScene()->nodes().size() == originalCount );
  WorkflowDefinition restored = dock.pipelineCanvas()->exportWorkflowDefinition( presets[0].definition );
  WorkflowDefinition expected = original;
  const auto byStepId = []( const StepDef &a, const StepDef &b ) { return a.id < b.id; };
  std::sort( restored.steps.begin(), restored.steps.end(), byStepId );
  std::sort( expected.steps.begin(), expected.steps.end(), byStepId );
  CHECK( workflowDefinitionToJson( restored ) == workflowDefinitionToJson( expected ) );
  dock.undoStack()->redo();
  REQUIRE( dock.pipelineCanvas()->pipelineScene()->nodes().empty() );
}

TEST_CASE( "Classification postprocessing visual DAG recipe and operators", "[workflow][preset][postprocess]" )
{
  ensureApp();

  auto presets = PresetCatalogWidget::builtinPresets();
  bool foundPostprocessRecipe = false;
  WorkflowDefinition postprocessDef;

  for ( const auto &p : presets )
  {
    if ( p.id == "preset_classification_postprocess_merge" )
    {
      foundPostprocessRecipe = true;
      postprocessDef = p.definition;
      break;
    }
  }

  REQUIRE( foundPostprocessRecipe == true );
  REQUIRE( postprocessDef.steps.size() == 3 );
  REQUIRE( postprocessDef.steps[0].id == "classify_step" );
  REQUIRE( postprocessDef.steps[1].id == "majority_filter" );
  REQUIRE( postprocessDef.steps[1].operatorId == "rs:majority_filter" );
  REQUIRE( postprocessDef.steps[2].id == "recode_step" );
  REQUIRE( postprocessDef.steps[2].operatorId == "rs:recode" );
  REQUIRE( postprocessDef.steps[2].uiMeta.portAddToMap["final_class_map"] == true );

  // Verify topological order
  std::vector<std::string> orderedIds;
  std::string error;
  REQUIRE( topologicalSortSteps( postprocessDef, orderedIds, error ) == true );
  REQUIRE( orderedIds.size() == 3 );
  CHECK( orderedIds[0] == "classify_step" );
  CHECK( orderedIds[1] == "majority_filter" );
  CHECK( orderedIds[2] == "recode_step" );

  // Verify operators registered in RSOperatorRegistry
  auto &reg = sicnu::operators::RSOperatorRegistry::instance();
  REQUIRE( reg.hasOperator( "rs:majority_filter" ) );
  REQUIRE( reg.hasOperator( "rs:recode" ) );

  auto majOp = reg.create( "rs:majority_filter" );
  REQUIRE( majOp != nullptr );
  CHECK( majOp->name() == "rs:majority_filter" );

  auto recodeOp = reg.create( "rs:recode" );
  REQUIRE( recodeOp != nullptr );
  CHECK( recodeOp->name() == "rs:recode" );
}

TEST_CASE( "PipelineScene cancels the in-flight connection drag when the drag source node is deleted (#1049)", "[workflow][canvas][drag]" )
{
  ensureApp();

  PipelineScene scene;

  StepDef s1;
  s1.id = "n1";
  s1.artifactOnSuccess = "out";
  StepDef s2;
  s2.id = "n2";

  auto *node1 = scene.addNode( s1 );
  auto *node2 = scene.addNode( s2 );
  REQUIRE( node1 != nullptr );
  REQUIRE( node2 != nullptr );

  auto *outPort = node1->outputPorts().front();
  REQUIRE( outPort );

  // Start a connection drag from the output port: the scene creates a
  // temporary connection registered on the source port only.
  emit outPort->connectionDragStarted( outPort, QPointF( 10.0, 10.0 ) );
  REQUIRE( scene.hasTempConnection() );
  // 2 nodes + 4 ports + 1 temp wire
  REQUIRE( scene.items().size() == 7 );

  // Delete the drag source node (Delete key path): the temp wire must be
  // cancelled, not left pointing at the freed port.
  REQUIRE( scene.removeNode( QStringLiteral( "n1" ) ) );
  CHECK_FALSE( scene.hasTempConnection() );
  CHECK( scene.items().size() == 3 ); // surviving node + its two ports

  // The following mouse move is the reported use-after-free path: with the
  // temp state cleared it falls through to the base implementation.
  QGraphicsSceneMouseEvent move( QEvent::GraphicsSceneMouseMove );
  move.setScenePos( QPointF( 60.0, 60.0 ) );
  QApplication::sendEvent( &scene, &move );

  // clearWorkflow mid-drag cancels the temp state as well.
  auto *n2Out = node2->outputPorts().front();
  REQUIRE( n2Out != nullptr );
  emit n2Out->connectionDragStarted( n2Out, QPointF( 5.0, 5.0 ) );
  REQUIRE( scene.hasTempConnection() );
  scene.clearWorkflow();
  CHECK_FALSE( scene.hasTempConnection() );
  REQUIRE( scene.nodes().empty() );

  // loadWorkflowDefinition mid-drag (reload while a wire is being dragged).
  scene.addNode( s2 );
  auto *reloaded = scene.findNode( "n2" );
  REQUIRE( reloaded != nullptr );
  emit reloaded->outputPorts().front()->connectionDragStarted(
    reloaded->outputPorts().front(), QPointF( 3.0, 3.0 ) );
  REQUIRE( scene.hasTempConnection() );
  scene.loadWorkflowDefinition( WorkflowDefinition{} );
  CHECK_FALSE( scene.hasTempConnection() );
  REQUIRE( scene.nodes().empty() );
}

TEST_CASE( "PipelineScene prevents duplicate edges and self-loops", "[workflow][graph]" )
{
  ensureApp();

  PipelineScene scene;

  StepDef stepA;
  stepA.id = "step_1";
  stepA.title = "Source";
  stepA.artifactOnSuccess = "out";

  StepDef stepB;
  stepB.id = "step_2";
  stepB.title = "Target";

  scene.addNode( stepA );
  scene.addNode( stepB );

  // Self loop should return nullptr
  auto *selfConn = scene.addConnection( "step_1", "out", "step_1", "input" );
  REQUIRE( selfConn == nullptr );

  // First valid connection
  auto *conn1 = scene.addConnection( "step_1", "out", "step_2", "input" );
  REQUIRE( conn1 != nullptr );
  REQUIRE( scene.connections().size() == 1 );

  // Duplicate connection should return existing without creating second item
  auto *conn2 = scene.addConnection( "step_1", "out", "step_2", "input" );
  REQUIRE( conn2 == conn1 );
  REQUIRE( scene.connections().size() == 1 );
}

TEST_CASE( "PipelineScene batches signals during loadWorkflowDefinition", "[workflow][signals]" )
{
  ensureApp();

  PipelineScene scene;

  WorkflowDefinition wf;
  wf.id = "batch_test";
  wf.title = "Batch Signal Test";

  for ( int i = 1; i <= 5; ++i )
  {
    StepDef s;
    s.id = "step_" + std::to_string( i );
    s.title = "Step " + std::to_string( i );
    s.artifactOnSuccess = "out";
    if ( i > 1 )
    {
      StepConnection inConn;
      inConn.fromStepId = "step_" + std::to_string( i - 1 );
      inConn.fromPort = "out";
      inConn.toPort = "input";
      s.inputs.push_back( inConn );
    }
    wf.steps.push_back( s );
  }

  int workflowChangedCount = 0;
  QObject::connect( &scene, &PipelineScene::workflowChanged, [&]() {
    workflowChangedCount++;
  } );

  // Loading a 5-step DAG should emit exactly 1 workflowChanged signal (not 1 + 5 + 4 = 10)
  scene.loadWorkflowDefinition( wf );
  REQUIRE( workflowChangedCount == 1 );
  REQUIRE( scene.nodes().size() == 5 );
  REQUIRE( scene.connections().size() == 4 );

  // Export roundtrip check (O(V+E) traversal)
  WorkflowDefinition exported = scene.exportWorkflowDefinition( wf );
  REQUIRE( exported.steps.size() == 5 );
  auto it5 = std::find_if( exported.steps.begin(), exported.steps.end(), []( const StepDef &s ) {
    return s.id == "step_5";
  } );
  REQUIRE( it5 != exported.steps.end() );
  REQUIRE( it5->inputs.size() == 1 );
  REQUIRE( it5->inputs[0].fromStepId == "step_4" );
}

TEST_CASE( "PipelineCanvasWidget deleteSelected removes selected items", "[workflow][canvas][delete]" )
{
  ensureApp();

  PipelineCanvasWidget canvas;
  auto *scene = canvas.pipelineScene();

  StepDef s1;
  s1.id = "n1";
  s1.artifactOnSuccess = "out";
  StepDef s2;
  s2.id = "n2";

  scene->addNode( s1 );
  scene->addNode( s2 );
  auto *conn = scene->addConnection( "n1", "out", "n2", "input" );

  REQUIRE( scene->nodes().size() == 2 );
  REQUIRE( scene->connections().size() == 1 );

  // Select connection only and delete
  conn->setSelected( true );
  canvas.deleteSelected();
  REQUIRE( scene->connections().empty() );
  REQUIRE( scene->nodes().size() == 2 );

  // Re-add connection, select node n1 and delete
  scene->addConnection( "n1", "out", "n2", "input" );
  auto *node1 = scene->findNode( "n1" );
  REQUIRE( node1 != nullptr );
  node1->setSelected( true );
  canvas.deleteSelected();

  // Removing n1 should also clean up its incident connections in O(d)
  REQUIRE( scene->findNode( "n1" ) == nullptr );
  REQUIRE( scene->connections().empty() );
  REQUIRE( scene->nodes().size() == 1 );
}

TEST_CASE( "PresetCatalogWidget search filters presets by keyword", "[workflow][presets][filter]" )
{
  ensureApp();

  PresetCatalogWidget catalog;
  REQUIRE( catalog.visiblePresetCount() >= 4 );

  auto *search = catalog.findChild<QLineEdit *>();
  REQUIRE( search != nullptr );

  // Filter by "NDVI"
  search->setText( "NDVI" );
  REQUIRE( catalog.visiblePresetCount() == 1 );

  // Filter by non-existent query
  search->setText( "NonExistentPreset12345" );
  REQUIRE( catalog.visiblePresetCount() == 0 );

  // Clear query resets full list
  search->clear();
  REQUIRE( catalog.visiblePresetCount() >= 4 );
}

TEST_CASE( "PipelineNodeItem bounding rect padding and port shape precision", "[workflow][geometry]" )
{
  ensureApp();

  StepDef s;
  s.id = "geom_step";
  s.title = "Geometry Step";

  PipelineNodeItem node( s );
  auto *inPort = node.addInputPort( "in_raster", "Raster" );
  node.addOutputPort( "out_raster", "Raster" );

  // Verify node bounding rect contains margin for 2.0px stroke
  QRectF bRect = node.boundingRect();
  REQUIRE( bRect.left() <= -1.5 );
  REQUIRE( bRect.top() <= -1.5 );

  // Port item shape should be precise (circular pin region, not entire node width)
  QPainterPath inShape = inPort->shape();
  REQUIRE( !inShape.isEmpty() );
  REQUIRE( inShape.boundingRect().width() < 30.0 );
}

// R10-B P0-1: the save helper must be honest about write failures — the
// old onSaveClicked streamed through std::ofstream without checking the
// write and toasted "Succeeded" even when the bytes never landed.
TEST_CASE( "PipelineEditorDock write helper reports write failures honestly",
           "[workflow][dock][save]" )
{
  ensureApp();

  WorkflowDefinition def;
  def.id = "save_honesty";
  def.title = "Save Honesty";

  QTemporaryDir td;
  REQUIRE( td.isValid() );

  // Failure case 1: the target is a directory — open must fail and the
  // error must say so (no silent success, no crash).
  QString error;
  CHECK_FALSE( writePipelineDefinitionFile( td.path(), def, &error ) );
  CHECK( !error.isEmpty() );

  // Success case: full round-trip through the same serializer the dock
  // uses, so a regression in the bytes (empty file, truncation) fails here.
  const QString okPath = td.path() + QStringLiteral( "/pipeline_save_r10.json" );
  error.clear();
  REQUIRE( writePipelineDefinitionFile( okPath, def, &error ) );
  CHECK( error.isEmpty() );

  QFile f( okPath );
  REQUIRE( f.open( QIODevice::ReadOnly ) );
  const QByteArray raw = f.readAll();
  f.close();
  CHECK( !raw.isEmpty() );

  Json::Value root;
  Json::CharReaderBuilder reader;
  std::string parseErr;
  std::unique_ptr<Json::CharReader> charReader( reader.newCharReader() );
  REQUIRE( charReader->parse( raw.constData(), raw.constData() + raw.size(), &root, &parseErr ) );
  WorkflowDefinition restored;
  std::string defErr;
  REQUIRE( workflowDefinitionFromJson( root, restored, defErr ) );
  CHECK( restored.id == def.id );
}

TEST_CASE( "PipelineEditorDock: atomic pipeline save and read contracts", "[workflow][pipeline][save]" )
{
  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString validPath = tempDir.filePath( QStringLiteral( "test_pipeline.json" ) );

  Json::Value root;
  root["id"] = "test_pipe";
  root["title"] = "Test Pipeline";
  root["steps"] = Json::Value( Json::arrayValue );

  // 1. Successful save
  QString error;
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( validPath, root, &error ) );
  CHECK( error.isEmpty() );
  CHECK( QFile::exists( validPath ) );

  // 2. Successful read back
  Json::Value loaded;
  REQUIRE( PipelineEditorDock::readPipelineDefinitionFile( validPath, loaded, &error ) );
  CHECK( loaded["id"].asString() == "test_pipe" );
  CHECK( loaded["title"].asString() == "Test Pipeline" );

  // 3. Unwritable directory / invalid path fails cleanly with error message
  const QString badPath = tempDir.filePath( QStringLiteral( "non_existent_subdir/bad.json" ) );
  CHECK_FALSE( PipelineEditorDock::writePipelineDefinitionFile( badPath, root, &error ) );
  CHECK_FALSE( error.isEmpty() );

  // 4. Overwrite existing file succeeds atomically
  root["title"] = "Updated Pipeline";
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( validPath, root, &error ) );
  Json::Value reloaded;
  REQUIRE( PipelineEditorDock::readPipelineDefinitionFile( validPath, reloaded, &error ) );
  CHECK( reloaded["title"].asString() == "Updated Pipeline" );
}

TEST_CASE( "PipelineEditorDock: atomic write and fsync durability", "[workflow][pipeline][save][issue1487]" )
{
  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString filePath = tempDir.filePath( QStringLiteral( "durable_pipeline.json" ) );

  Json::Value root;
  root["id"] = "durable_pipe";
  root["title"] = "Durable Pipeline";
  root["steps"] = Json::Value( Json::arrayValue );

  QString error;
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( filePath, root, &error ) );
  CHECK( error.isEmpty() );
  CHECK( QFile::exists( filePath ) );

  QFile check( filePath );
  REQUIRE( check.open( QIODevice::ReadOnly ) );
  CHECK( check.size() > 0 );
  const QByteArray bytes = check.readAll();
  check.close();
  CHECK( bytes.contains( "durable_pipe" ) );

  // Overwrite replaces file atomically with fsync
  root["title"] = "Durable Pipeline v2";
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( filePath, root, &error ) );
  Json::Value reloaded;
  REQUIRE( PipelineEditorDock::readPipelineDefinitionFile( filePath, reloaded, &error ) );
  CHECK( reloaded["title"].asString() == "Durable Pipeline v2" );
}

TEST_CASE( "Challenger M2: PipelineEditorDock atomic write rapid overwrite stress test",
           "[workflow][pipeline][save][challenger][stress][issue1487]" )
{
  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  const QString filePath = tempDir.filePath( QStringLiteral( "rapid_durable.json" ) );

  // 100 consecutive rapid atomic writes with varying payload sizes and contents
  for ( int i = 0; i < 100; ++i )
  {
    Json::Value root;
    root["id"] = QStringLiteral( "rapid_pipe_%1" ).arg( i ).toStdString();
    root["iteration"] = i;
    root["payload"] = std::string( 100 * ( i % 10 ), 'X' );

    QString error;
    REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( filePath, root, &error ) );
    CHECK( error.isEmpty() );

    // Verify after each write: the file must be 100% valid JSON and match current iteration
    Json::Value readBack;
    REQUIRE( PipelineEditorDock::readPipelineDefinitionFile( filePath, readBack, &error ) );
    CHECK( readBack["iteration"].asInt() == i );
    CHECK( readBack["id"].asString() == QStringLiteral( "rapid_pipe_%1" ).arg( i ).toStdString() );
  }
}

TEST_CASE( "Challenger M2: PipelineEditorDock writePipelineDefinitionFile error paths and failure injection",
           "[workflow][pipeline][save][challenger][error_paths][issue1487]" )
{
  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  Json::Value root;
  root["id"] = "test_pipe";
  root["title"] = "Test";

  // Error Path 1: Non-existent directory
  {
    const QString nonExistent = tempDir.filePath( QStringLiteral( "nosuchdir_xyz/pipe.json" ) );
    QString error;
    CHECK_FALSE( PipelineEditorDock::writePipelineDefinitionFile( nonExistent, root, &error ) );
    CHECK( error.contains( QStringLiteral( "Directory does not exist" ) ) );
  }

  // Error Path 2: Target path is an existing directory
  {
    const QString dirPath = tempDir.filePath( QStringLiteral( "target_is_dir" ) );
    QDir().mkdir( dirPath );
    QString error;
    CHECK_FALSE( PipelineEditorDock::writePipelineDefinitionFile( dirPath, root, &error ) );
    CHECK( error.contains( QStringLiteral( "Target is a directory" ) ) );
  }

  // Error Path 3 lives in its own case below: the POSIX permission probe must
  // be skipped as a whole when root can write through the mode bits.

  // Error Path 4: Target collision with directory (pre-commit refusal)
  {
    const QString conflictBase = tempDir.filePath( QStringLiteral( "conflict_test" ) );
    QDir().mkdir( conflictBase );
    const QString subDirTarget = QDir( conflictBase ).filePath( QStringLiteral( "sub_target" ) );
    QDir().mkdir( subDirTarget );
    // Put a file inside sub_target so it's a non-empty directory
    QFile dummyFile( QDir( subDirTarget ).filePath( QStringLiteral( "dummy.txt" ) ) );
    dummyFile.open( QIODevice::WriteOnly );
    dummyFile.write( "hello" );
    dummyFile.close();

    // writePipelineDefinitionFile will see fileInfo(subDirTarget).isDir() is true
    QString error;
    CHECK_FALSE( PipelineEditorDock::writePipelineDefinitionFile( subDirTarget, root, &error ) );
    CHECK( error.contains( QStringLiteral( "Target is a directory" ) ) );

    // This is the pre-commit refusal path: staging never starts, so no temp
    // file may appear. A genuine publish-failure injection needs a production
    // commit hook; do not mislabel this directory precheck as that coverage.
    const QStringList leakedTemps = QDir( conflictBase ).entryList( QStringList() << QStringLiteral( "*.tmp" ), QDir::Files );
    CHECK( leakedTemps.isEmpty() );
  }
}

TEST_CASE( "PipelineEditorDock read-only parent failure restores permissions", "[workflow][pipeline][save][error_paths][issue1487]" )
{
#ifdef Q_OS_UNIX
  if ( ::geteuid() == 0 )
    SKIP( "running as root: directory permission bits are not enforced" );

  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  Json::Value root;
  root["id"] = "test_pipe";
  root["title"] = "Test";

  const QString roDirPath = tempDir.filePath( QStringLiteral( "ro_dir" ) );
  REQUIRE( QDir().mkdir( roDirPath ) );
  const QFileDevice::Permissions originalPermissions = QFileInfo( roDirPath ).permissions();
  REQUIRE( QFile::setPermissions( roDirPath, QFileDevice::ReadOwner | QFileDevice::ExeOwner ) );
  PermissionRestoreGuard restore{ roDirPath, originalPermissions };

  const QString roTarget = QDir( roDirPath ).filePath( QStringLiteral( "blocked.json" ) );
  QString error;
  CHECK_FALSE( PipelineEditorDock::writePipelineDefinitionFile( roTarget, root, &error ) );
  CHECK_FALSE( error.isEmpty() );
  CHECK( error.contains( QStringLiteral( "Cannot create temporary file" ) ) );
#else
  SKIP( "POSIX directory permission bits are the semantic under test" );
#endif
}

TEST_CASE( "PipelineEditorDock preserves symlink target and file permissions", "[workflow][ui][durability][issue1487]" )
{
  ensureApp();
  QTemporaryDir tempDir;
  REQUIRE( tempDir.isValid() );

  Json::Value root;
  root["id"] = "symlink_test_pipe";
  root["title"] = "Symlink Preservation Test";

  const QString realFile = tempDir.filePath( QStringLiteral( "real_pipeline.json" ) );
  const QString symlinkFile = tempDir.filePath( QStringLiteral( "link_pipeline.json" ) );

  // 1. Initial write to realFile with custom permissions
  QString error;
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( realFile, root, &error ) );
  REQUIRE( QFile::exists( realFile ) );

  // Set explicit permissions (e.g. read/write owner, read group)
  const QFile::Permissions customPerms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup;
  QFile::setPermissions( realFile, customPerms );

  // Create symlink. Windows may refuse without a developer-mode/token
  // privilege, and some filesystems expose no symlink primitive at all; the
  // symlink-preservation contract is untestable there rather than failed.
  if ( !QFile::link( realFile, symlinkFile ) )
    SKIP( "symlinks unavailable on this filesystem or process token" );
  QFileInfo linkInfo( symlinkFile );
  if ( !linkInfo.isSymLink() )
    SKIP( "link creation did not produce a real symlink on this filesystem" );

  // 2. Overwrite via symlink: must update realFile and leave symlink intact
  root["title"] = "Updated Title Through Symlink";
  REQUIRE( PipelineEditorDock::writePipelineDefinitionFile( symlinkFile, root, &error ) );

  // Symlink must still be a symlink
  QFileInfo postLinkInfo( symlinkFile );
  CHECK( postLinkInfo.isSymLink() );
  CHECK( postLinkInfo.symLinkTarget() == realFile );

  // Real file must have updated content
  Json::Value readBack;
  REQUIRE( PipelineEditorDock::readPipelineDefinitionFile( realFile, readBack, &error ) );
  CHECK( readBack["title"].asString() == "Updated Title Through Symlink" );

  // Permissions of real file must be preserved
  QFileInfo realPostInfo( realFile );
  CHECK( ( realPostInfo.permissions() & ( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup ) ) == customPerms );
}
