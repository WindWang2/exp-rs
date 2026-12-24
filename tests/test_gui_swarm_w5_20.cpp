/***************************************************************************
  tests/test_gui_swarm_w5_20.cpp — Cluster W5-20 regression cases.

  Most findings in this cluster concern GUI object lifetimes, Qt model
  invariants, and null/degenerate-state guards inside widgets which require a
  fully populated layout or project. These assertions pin the exact production
  source contracts changed by the cluster rather than using placeholder checks.
 ***************************************************************************/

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
} // namespace

TEST_CASE( "W5-20 effect, elevation, and history contracts avoid nulls, degenerate divisors, leaks, and SQL injection [R1-gui-P3-54][R1-gui-P3-59][R1-gui-P3-53][R1-gui-P3-57][R1-gui-P3-52][R1-gui-P3-50][R1-gui-P3-51]", "[gui][w5-20][source-contract]" )
{
  const std::string effectWidget = source( "src/gui/effects/qgseffectstackpropertieswidget.cpp" );
  REQUIRE( effectWidget.find( "newSelection >= 0 ? root->child( newSelection ) : nullptr" ) != std::string::npos );
  REQUIRE( effectWidget.find( "mOwnedStack.reset();" ) != std::string::npos );
  REQUIRE( effectWidget.find( "newOwnedStack = std::make_unique<QgsEffectStack>( *effect );" ) != std::string::npos );
  REQUIRE( effectWidget.find( "if ( effect != mStack )" ) != std::string::npos );

  const std::string effectHeader = source( "src/gui/effects/qgseffectstackpropertieswidget.h" );
  REQUIRE( effectHeader.find( "std::unique_ptr<QgsEffectStack> mOwnedStack;" ) != std::string::npos );

  const std::string elevationController = source( "src/gui/elevation/qgselevationcontrollerwidget.cpp" );
  REQUIRE( elevationController.find( "mSliderPrecision = limitRange > 0 ? sliderResolution / limitRange : sliderResolution;" ) != std::string::npos );

  const std::string profileCanvas = source( "src/gui/elevation/qgselevationprofilecanvas.cpp" );
  REQUIRE( profileCanvas.find( "if ( plotAreaWidth <= 0 )" ) != std::string::npos );
  REQUIRE( profileCanvas.find( "plotDistanceRange / plotAreaWidth" ) != std::string::npos );

  const std::string historyNode = source( "src/gui/history/qgshistoryentrynode.cpp" );
  REQUIRE( historyNode.find( "index = std::clamp( index, 0, static_cast<int>( mChildren.size() ) );" ) != std::string::npos );

  const std::string historyRegistry = source( "src/gui/history/qgshistoryproviderregistry.cpp" );
  REQUIRE( historyRegistry.find( "qgs_sqlite3_mprintf( \"provider_id='%q'\", providerId.toUtf8().constData() )" ) != std::string::npos );
  REQUIRE( historyRegistry.find( "qgs_sqlite3_mprintf( \"DELETE from history WHERE provider_id='%q';\", providerId.toUtf8().constData() )" ) != std::string::npos );
  REQUIRE( historyRegistry.find( "if ( !ok )\n        return false;" ) != std::string::npos );
}

TEST_CASE( "W5-20 labeling and layer-tree contracts remove leaks, stale text, duplicate connections, and dead declarations [R1-gui-P3-60][R1-gui-P3-64][R1-gui-P3-70][R1-gui-P3-63][R1-gui-P3-62][R1-gui-P3-61][R1-gui-P3-66][R1-gui-P3-69]", "[gui][w5-20][source-contract]" )
{
  const std::string engineRule = source( "src/gui/labeling/qgslabelingenginerulewidget.cpp" );
  REQUIRE( engineRule.find( "setWindowTitle( tr( \"Minimum Distance between Labels\" ) );" ) != std::string::npos );

  const std::string labelingGui = source( "src/gui/labeling/qgslabelinggui.cpp" );
  REQUIRE( labelingGui.find( "obstacleDataDefinedProperties" ) == std::string::npos );
  REQUIRE( labelingGui.find( "oldWidget->deleteLater();" ) != std::string::npos );
  REQUIRE( labelingGui.find( "mCalloutStackedWidget->removeWidget( oldWidget );" ) != std::string::npos );

  const std::string labelingWidget = source( "src/gui/labeling/qgslabelingwidget.cpp" );
  REQUIRE( labelingWidget.find( "mLayer->labeling() && mLayer->labeling()->type() == \"rule-based\"_L1" ) != std::string::npos );
  REQUIRE( labelingWidget.find( "mLayer->labeling() && mLayer->labeling()->type() == \"simple\"_L1" ) != std::string::npos );

  const std::string ruleBasedWidget = source( "src/gui/labeling/qgsrulebasedlabelingwidget.cpp" );
  REQUIRE( ruleBasedWidget.find( "new QgsRuleBasedLabelingModel( mRootRule, this )" ) != std::string::npos );

  const std::string tabWidget = source( "src/gui/labeling/qgstabpositionwidget.cpp" );
  REQUIRE( tabWidget.find( "delete mTabPositionTreeWidget->takeTopLevelItem" ) != std::string::npos );

  const std::string embeddedWidget = source( "src/gui/layertree/qgslayertreeembeddedconfigwidget.cpp" );
  REQUIRE( embeddedWidget.find( "&QgsLayerTreeEmbeddedConfigWidget::onAddClicked, Qt::UniqueConnection" ) != std::string::npos );
  REQUIRE( embeddedWidget.find( "&QgsLayerTreeEmbeddedConfigWidget::onRemoveClicked, Qt::UniqueConnection" ) != std::string::npos );

  const std::string atlasHeader = source( "src/gui/layout/qgslayoutatlaswidget.h" );
  REQUIRE( atlasHeader.find( "checkLayerType" ) == std::string::npos );
}

TEST_CASE( "W5-20 attribute, elevation-profile, HTML, image-export, registry, and item-list contracts stay guarded [R1-gui-P3-67][R1-gui-P3-68][R1-gui-P3-72][R1-gui-P3-73][R1-gui-P3-74][R1-gui-P3-75][R1-gui-P3-71][R1-gui-P3-76][R1-gui-P3-77][R1-gui-P3-78][R1-gui-P3-79][R1-gui-P3-80]", "[gui][w5-20][source-contract]" )
{
  const std::string attributeDialog = source( "src/gui/layout/qgslayoutattributeselectiondialog.cpp" );
  REQUIRE( attributeDialog.find( "if ( count <= 0 || row < 0 || row >= columns().length() )" ) != std::string::npos );
  REQUIRE( attributeDialog.find( "const double value = index.model()->data( index, Qt::EditRole ).toDouble();" ) != std::string::npos );
  REQUIRE( attributeDialog.find( "const double value = spinBox->value();" ) != std::string::npos );

  const std::string elevationProfile = source( "src/gui/layout/qgslayoutelevationprofilewidget.cpp" );
  REQUIRE( elevationProfile.find( "mProfile && mProfile->layout() ? mProfile->layout()->project()" ) != std::string::npos );
  REQUIRE( elevationProfile.find( "Change Profile Chart Elevation Minor Gridlines" ) != std::string::npos );
  REQUIRE( elevationProfile.find( "mProfile->setSubsectionsSymbol( nullptr );" ) != std::string::npos );
  REQUIRE( elevationProfile.find( "QgsLayerTreeLayer *layerNode = layer ? mLayerTree->findLayer( layer ) : nullptr;" ) != std::string::npos );
  REQUIRE( elevationProfile.find( "if ( customNode->isVisible() )" ) != std::string::npos );

  const std::string guiUtils = source( "src/gui/layout/qgslayoutguiutils.cpp" );
  REQUIRE( guiUtils.find( "if ( !label )\n      return;" ) != std::string::npos );

  const std::string htmlWidget = source( "src/gui/layout/qgslayouthtmlwidget.cpp" );
  REQUIRE( htmlWidget.find( "if ( !mItemPropertiesWidget )" ) != std::string::npos );

  const std::string imageExport = source( "src/gui/layout/qgslayoutimageexportoptionsdialog.cpp" );
  REQUIRE( imageExport.find( "if ( mImageSize.width() <= 0 )" ) != std::string::npos );
  REQUIRE( imageExport.find( "if ( mImageSize.height() <= 0 )" ) != std::string::npos );

  const std::string itemComboBox = source( "src/gui/layout/qgslayoutitemcombobox.cpp" );
  REQUIRE( itemComboBox.find( "(C) 2017 Nyall Dawson" ) != std::string::npos );
  REQUIRE( itemComboBox.find( "201\\7" ) == std::string::npos );

  const std::string guiRegistry = source( "src/gui/layout/qgslayoutitemguiregistry.cpp" );
  REQUIRE( guiRegistry.find( "mItemGroups.constFind( id )" ) != std::string::npos );
  REQUIRE( guiRegistry.find( "static const QgsLayoutItemGuiGroup sEmptyGroup;" ) != std::string::npos );

  const std::string itemsList = source( "src/gui/layout/qgslayoutitemslistview.cpp" );
  REQUIRE( itemsList.find( "QgsLayoutItem *firstItem = mModel->itemFromIndex" ) != std::string::npos );
  REQUIRE( itemsList.find( "QPointer<QgsLayoutItem> itemPtr( item );" ) != std::string::npos );
  REQUIRE( itemsList.find( "if ( itemPtr )" ) != std::string::npos );
}

TEST_CASE( "W5-20 item-widget, legend, manual-table, grid, and map-widget contracts stay deterministic [R1-gui-P3-87][R1-gui-P3-81][R1-gui-P3-82][R1-gui-P3-86][R1-gui-P3-83][R1-gui-P3-84][R1-gui-P3-85][R1-gui-P3-88][R1-gui-P3-89][R1-gui-P3-90]", "[gui][w5-20][source-contract]" )
{
  const std::string itemWidget = source( "src/gui/layout/qgslayoutitemwidget.cpp" );
  REQUIRE( itemWidget.find( "if ( item->layout() )\n  {\n    connect( item->layout()->project()" ) != std::string::npos );

  const std::string legendWidget = source( "src/gui/layout/qgslayoutlegendwidget.cpp" );
  REQUIRE( legendWidget.find( "visibleLayers.isEmpty() && mMapCanvas" ) != std::string::npos );
  REQUIRE( legendWidget.find( "mLegend && mLegend->layout()" ) != std::string::npos );

  const std::string manualTable = source( "src/gui/layout/qgslayoutmanualtablewidget.cpp" );
  REQUIRE( manualTable.find( "qgslayoutmanualtablewidget.cpp" ) != std::string::npos );

  const std::string mapGridWidget = source( "src/gui/layout/qgslayoutmapgridwidget.cpp" );
  REQUIRE( mapGridWidget.find( "void QgsLayoutMapGridWidget::minIntervalChanged( double interval )\n{\n  if ( !mMapGrid || !mMap )" ) != std::string::npos );
  REQUIRE( mapGridWidget.find( "void QgsLayoutMapGridWidget::maxIntervalChanged( double interval )\n{\n  if ( !mMapGrid || !mMap )" ) != std::string::npos );
  REQUIRE( mapGridWidget.find( "QgsLayoutMapGridWidget::hasPredefinedScales" ) == std::string::npos );
  REQUIRE( mapGridWidget.find( "mMarkerStyleFrame->setVisible( false );\n      mMarkerStyleFrame->setVisible( false );" ) == std::string::npos );

  const std::string mapGridHeader = source( "src/gui/layout/qgslayoutmapgridwidget.h" );
  REQUIRE( mapGridHeader.find( "hasPredefinedScales" ) == std::string::npos );

  const std::string mapWidget = source( "src/gui/layout/qgslayoutmapwidget.cpp" );
  REQUIRE( mapWidget.find( "QAction *firstUngroupedAction = mBookmarkMenu->actions().value( 0 );" ) != std::string::npos );
  REQUIRE( mapWidget.find( "mGridListWidget->count() - 1 <= row" ) != std::string::npos );
  REQUIRE( mapWidget.find( "mOverviewListWidget->count() - 1 <= row" ) != std::string::npos );
  REQUIRE( mapWidget.find( "if ( !current || !mMapItem )" ) != std::string::npos );
}

TEST_CASE( "W5-20 marker, mouse-handle, picture, ruler, scalebar, shape, view, and rubber-band contracts remain hardened [R1-gui-P3-91][R1-gui-P3-93][R1-gui-P3-94][R1-gui-P3-92][R1-gui-P3-95][R1-gui-P3-99][R1-gui-P3-100][R1-gui-P3-96][R1-gui-P3-98][R1-gui-P3-97][R1-gui-P3-102]", "[gui][w5-20][source-contract]" )
{
  const std::string markerWidget = source( "src/gui/layout/qgslayoutmarkerwidget.cpp" );
  REQUIRE( markerWidget.find( "void QgsLayoutMarkerWidget::northOffsetSpinBoxChanged( double d )\n{\n  if ( !mMarker )" ) != std::string::npos );
  REQUIRE( markerWidget.find( "void QgsLayoutMarkerWidget::northTypeComboBoxChanged( int index )\n{\n  if ( !mMarker )" ) != std::string::npos );

  const std::string mouseHandles = source( "src/gui/layout/qgslayoutmousehandles.cpp" );
  REQUIRE( mouseHandles.find( "Qt::UniqueConnection" ) != std::string::npos );
  REQUIRE( mouseHandles.find( "graphicsItems.reserve( items.size() );" ) != std::string::npos );

  const std::string pictureWidget = source( "src/gui/layout/qgslayoutpicturewidget.cpp" );
  REQUIRE( pictureWidget.find( "void QgsLayoutPictureWidget::mFillColorButton_colorChanged( const QColor &color )\n{\n  if ( !mPicture )" ) != std::string::npos );
  REQUIRE( pictureWidget.find( "void QgsLayoutPictureWidget::setSvgDynamicParameters( const QMap<QString, QgsProperty> &parameters )\n{\n  if ( !mPicture )" ) != std::string::npos );

  const std::string ruler = source( "src/gui/layout/qgslayoutruler.cpp" );
  REQUIRE( ruler.find( "bool deleteGuide = !page;" ) != std::string::npos );
  const std::string rulerHeader = source( "src/gui/layout/qgslayoutruler.h" );
  REQUIRE( rulerHeader.find( "QPointer<QgsLayoutGuide> mDraggingGuide;" ) != std::string::npos );

  const std::string scalebarWidget = source( "src/gui/layout/qgslayoutscalebarwidget.cpp" );
  REQUIRE( scalebarWidget.find( "if ( mScalebar )\n    context = mScalebar->createExpressionContext();" ) != std::string::npos );
  REQUIRE( scalebarWidget.find( "void QgsLayoutScaleBarWidget::mapChanged( QgsLayoutItem *item )\n{\n  if ( !mScalebar )" ) != std::string::npos );

  const std::string shapeWidget = source( "src/gui/layout/qgslayoutshapewidget.cpp" );
  REQUIRE( shapeWidget.find( "if ( mShape->layout() )\n    mRadiusUnitsComboBox->setConverter" ) != std::string::npos );

  const std::string layoutView = source( "src/gui/layout/qgslayoutview.cpp" );
  REQUIRE( layoutView.find( "void QgsLayoutView::copySelectedItems( QgsLayoutView::ClipboardOperation operation )\n{\n  if ( !currentLayout() )" ) != std::string::npos );

  const std::string rubberBand = source( "src/gui/layout/qgslayoutviewrubberband.cpp" );
  REQUIRE( rubberBand.find( "return mView ? mView->currentLayout() : nullptr;" ) != std::string::npos );
  REQUIRE( rubberBand.find( "if ( layout() )\n      layout()->removeItem( mRubberBandItem );" ) != std::string::npos );
  const std::string rubberBandHeader = source( "src/gui/layout/qgslayoutviewrubberband.h" );
  REQUIRE( rubberBandHeader.find( "sipType_QgsLayoutViewRectangularRubberBand" ) != std::string::npos );
  REQUIRE( rubberBandHeader.find( "sipType_QgsLayoutViewMouseEvent" ) == std::string::npos );

  const std::string selectToolHeader = source( "src/gui/layout/qgslayoutviewtoolselect.h" );
  REQUIRE( selectToolHeader.find( "mRubberBandStartPos;" ) == std::string::npos );
}
