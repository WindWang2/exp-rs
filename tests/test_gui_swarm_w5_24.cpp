// tests/test_gui_swarm_w5_24.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-24: symbology
// and vector-layer GUI widgets (renderer widgets, style manager, svg selector,
// symbol layer widgets, attributes form, diagram properties, field calculator,
// vector layer properties, WMS dimension dialog).

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readRepoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    // X-TE-01-F01: fail closed — an unreadable repo file used to yield an
    // empty string, which passes every negative-assertion pin
    // (REQUIRE(!contains)) and fails every positive one in confusing ways.
    FAIL( "readRepoText cannot open repo file: " + relativePath.toStdString() );
    return {};
  }
  return QString::fromUtf8( file.readAll() );
}

void requireContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( text.contains( needle ) );
}

void requireNotContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( !text.contains( needle ) );
}

void requireCount( const QString &text, const QString &needle, int expected )
{
  INFO( needle.toStdString() );
  int count = 0;
  int pos = 0;
  while ( ( pos = text.indexOf( needle, pos ) ) != -1 )
  {
    ++count;
    pos += needle.length();
  }
  REQUIRE( count == expected );
}
} // namespace

TEST_CASE( "25d renderer widget nulls ui pointers before early returns [R1-gui-P3-362]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgs25drendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "mHeightWidget = nullptr;" ) );
  requireContains( source, QStringLiteral( "mAngleWidget = nullptr;" ) );
  // the nulling must happen before the early-return paths, i.e. before the
  // first "if ( !layer )" of the constructor
  const int nullingPos = source.indexOf( QStringLiteral( "mHeightWidget = nullptr;" ) );
  const int earlyReturnPos = source.indexOf( QStringLiteral( "if ( !layer )" ) );
  REQUIRE( nullingPos != -1 );
  REQUIRE( earlyReturnPos != -1 );
  REQUIRE( nullingPos < earlyReturnPos );
}

TEST_CASE( "categorized renderer selection clamps category rows [R1-gui-P3-365]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgscategorizedsymbolrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "const int categoryCount = mRenderer ? mRenderer->categories().size() : 0;" ) );
  requireContains( source, QStringLiteral( "r.row() < categoryCount" ) );
}

TEST_CASE( "cpt-city copying info guards missing wrap space [R1-gui-P3-352]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgscptcitycolorrampdialog.cpp" ) );
  requireContains( source, QStringLiteral( "const int authorBreakPos = authorStr.indexOf( ' ', 80 );" ) );
  requireContains( source, QStringLiteral( "if ( authorBreakPos != -1 )" ) );
  requireContains( source, QStringLiteral( "const int licenseBreakPos = licenseStr.indexOf( ' ', 80 );" ) );
  requireContains( source, QStringLiteral( "if ( licenseBreakPos != -1 )" ) );
}

TEST_CASE( "cpt-city updateRamp blocks reentrant selection signals [R1-gui-P3-353]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgscptcitycolorrampdialog.cpp" ) );
  requireContains( source, QStringLiteral( "const QSignalBlocker listWidgetBlocker( mListWidget );" ) );
}

TEST_CASE( "cpt-city help message box is not leaked [R1-gui-P3-354]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgscptcitycolorrampdialog.cpp" ) );
  requireContains( source, QStringLiteral( "QMessageBox msg( this );" ) );
  requireNotContains( source, QStringLiteral( "QMessageBox *msg = new QMessageBox( this );" ) );
}

TEST_CASE( "dash pattern removal deletes the detached item [R1-gui-P3-355]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsdashspacedialog.cpp" ) );
  requireContains( source, QStringLiteral( "delete mDashSpaceTreeWidget->takeTopLevelItem(" ) );
}

TEST_CASE( "ellipse shape selection guards null current item [R1-gui-P3-356]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsellipsesymbollayerwidget.cpp" ) );
  requireContains( source, QStringLiteral( "QListWidgetItem *currentItem = mShapeListWidget->currentItem();" ) );
  requireContains( source, QStringLiteral( "if ( !currentItem )" ) );
  requireNotContains( source, QStringLiteral( "mShapeListWidget->currentItem()->data( Qt::UserRole )" ) );
}

TEST_CASE( "extent buffer dialog doxygen matches the documented members [R1-gui-P3-358]", "[gui][w5_24][symbology]" )
{
  const QString header = readRepoText( QStringLiteral( "src/gui/symbology/qgsextentbufferdialog.h" ) );
  requireContains( header, QStringLiteral( "Returns the data defined property currently set in the widget." ) );
  requireContains( header, QStringLiteral( "Returns the extent buffer widget embedded in the dialog." ) );
  // the dataDefinedProperty() documentation must not be a copy of extentBuffer()
  const QString dataDefinedBlock = QStringLiteral( "Returns the extent buffer value currently set in the widget.\n     *\n     * \\note returns 0 if widget does not exist" );
  requireNotContains( header, dataDefinedBlock );
}

TEST_CASE( "graduated renderer range indexes are bounds-checked [R1-gui-P3-364]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsgraduatedsymbolrendererwidget.cpp" ) );
  requireCount( source, QStringLiteral( "rangeIdx < 0 || rangeIdx >= mRenderer->ranges().size()" ), 3 );
}

TEST_CASE( "graduated histogram validates the dragged break index span [R1-gui-P3-357]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsgraduatedhistogramwidget.cpp" ) );
  requireContains( source, QStringLiteral( "closestRangeIndex + 1 >= mRenderer->ranges().size()" ) );
  // the explicit span validation must come before the first at( closestRangeIndex + 1 ) use
  const int guardPos = source.indexOf( QStringLiteral( "closestRangeIndex + 1 >= mRenderer->ranges().size()" ) );
  const int usePos = source.indexOf( QStringLiteral( "mRenderer->ranges().at( closestRangeIndex + 1 )" ) );
  REQUIRE( guardPos != -1 );
  REQUIRE( usePos != -1 );
  REQUIRE( guardPos < usePos );
}

TEST_CASE( "inverted polygon widget deletes the detached layout item [R1-gui-P3-366]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsinvertedpolygonrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "delete layout()->takeAt( 2 );" ) );
}

TEST_CASE( "point cluster widget guards a null embedded renderer [R1-gui-P3-376]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgspointclusterrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "mRenderer->embeddedRenderer() ? mRenderer->embeddedRenderer()->clone() : nullptr" ) );
}

TEST_CASE( "data defined value dialog seeds from the first symbol [R1-gui-P3-369]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "use the first non-null symbol" ) );
  requireContains( source, QStringLiteral( "initialSymbol = symbol;\n      break;" ) );
}

TEST_CASE( "rule based model skips dataChanged for empty rules [R1-gui-P3-371]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsrulebasedrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "if ( rowCount( idx ) > 0 )" ) );
}

TEST_CASE( "single symbol widget falls back when no default symbol [R1-gui-P3-377]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssinglesymbolrendererwidget.cpp" ) );
  requireContains( source, QStringLiteral( "symbol = new QgsMarkerSymbol();" ) );
  requireContains( source, QStringLiteral( "mRenderer = std::make_unique<QgsSingleSymbolRenderer>( symbol );" ) );
}

TEST_CASE( "smart group removal hides button only on survivors [R1-gui-P3-378]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssmartgroupeditordialog.cpp" ) );
  requireContains( source, QStringLiteral( "hide the remove button of the last remaining condition" ) );
  // the take()+delete must happen before the hideRemoveButton loop inside
  // removeCondition() (the same count check also exists in addCondition(),
  // so search for the loop after the take)
  const int takePos = source.indexOf( QStringLiteral( "QgsSmartGroupCondition *cond = mConditionMap.take( id );" ) );
  REQUIRE( takePos != -1 );
  const int hideLoopPos = source.indexOf( QStringLiteral( "if ( mConditionMap.count() == 1 )" ), takePos );
  REQUIRE( hideLoopPos != -1 );
  REQUIRE( takePos < hideLoopPos );
}

TEST_CASE( "style group selection tags header marker is consistent [R1-gui-P3-368]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsstylegroupselectiondialog.cpp" ) );
  requireNotContains( source, QStringLiteral( "tagssheader" ) );
  requireCount( source, QStringLiteral( "\"tagsheader\"_L1" ), 2 );
  requireContains( source, QStringLiteral( "tags->setData( \"tagsheader\", Qt::UserRole + 2 );" ) );
}

TEST_CASE( "style manager guards null color ramp [R1-gui-P3-370]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsstylemanagerdialog.cpp" ) );
  requireContains( source, QStringLiteral( "std::unique_ptr<QgsColorRamp> ramp( mStyle->colorRamp( name ) );\n  if ( !ramp )" ) );
}

TEST_CASE( "style manager import action insertion is bounds-safe [R1-gui-P3-372]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsstylemanagerdialog.cpp" ) );
  requireContains( source, QStringLiteral( "const int exportActionIndex = shareActions.indexOf( mExportAction );" ) );
  requireContains( source, QStringLiteral( "if ( exportActionIndex >= 0 && exportActionIndex + 1 < shareActions.size() )" ) );
  requireContains( source, QStringLiteral( "mShareMenu->insertAction( insertBefore, mImportAction );" ) );
  requireNotContains( source, QStringLiteral( "mShareMenu->actions().at( mShareMenu->actions().indexOf( mExportAction ) + 1 )" ) );
}

TEST_CASE( "style manager rejects unknown ramp types in release builds [R1-gui-P3-375]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsstylemanagerdialog.cpp" ) );
  requireContains( source, QStringLiteral( "QgsDebugError( u\"invalid ramp type: %1\"_s.arg( ramp->type() ) );" ) );
  requireNotContains( source, QStringLiteral( "Q_ASSERT( false && \"invalid ramp type\" );" ) );
}

TEST_CASE( "svg selector model data validates the index [R1-gui-P3-373]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssvgselectorwidget.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !index.isValid() || index.row() < 0 || index.row() >= mSvgFiles.count() )" ) );
}

TEST_CASE( "svg selector loaders wait instead of busy spinning [R1-gui-P3-374]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssvgselectorwidget.cpp" ) );
  requireNotContains( source, QStringLiteral( "while ( isRunning() )" ) );
  requireCount( source, QStringLiteral( "\n  wait();\n" ), 2 );
}

TEST_CASE( "raster image previews share one implementation with static checkerboard data [R1-gui-P3-379][R1-gui-P3-386]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssymbollayerwidget.cpp" ) );
  requireContains( source, QStringLiteral( "static void updateRasterImagePreviewLabel( QLabel *label, const QImage &image, double opacity )" ) );
  // exactly one shared implementation plus the three widget call sites
  requireCount( source, QStringLiteral( "updateRasterImagePreviewLabel" ), 4 );
  // the checkerboard pixel data must have static storage duration and be aligned
  requireContains( source, QStringLiteral( "alignas( 4 ) static const uchar pixDataRGB[]" ) );
  requireNotContains( source, QStringLiteral( "  uchar pixDataRGB[]" ) );
}

TEST_CASE( "dash corner tweak setting survives align dash toggles [R1-gui-P3-380]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssymbollayerwidget.cpp" ) );
  requireNotContains( source, QStringLiteral( "mCheckDashCorners->setChecked( false );" ) );
  requireContains( source, QStringLiteral( "whileBlocking( mCheckDashCorners )->setChecked( mLayer->tweakDashPatternOnCorners() );" ) );
  requireNotContains( source, QStringLiteral( "setChecked( mLayer->tweakDashPatternOnCorners() && mLayer->alignDashPattern() )" ) );
}

TEST_CASE( "shapeburst whole shape toggle disables the distance spinbox [R1-gui-P3-381]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssymbollayerwidget.cpp" ) );
  requireContains( source, QStringLiteral( "mSpinMaxDistance->setEnabled( !value );" ) );
}

TEST_CASE( "geometry generator widget checks the layer type [R1-gui-P3-384]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssymbollayerwidget.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !l || l->layerType() != \"GeometryGenerator\"_L1 )" ) );
}

TEST_CASE( "symbol levels apply sets each legend symbol once [R1-gui-P3-383]", "[gui][w5_24][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgssymbollevelsdialog.cpp" ) );
  requireContains( source, QStringLiteral( "the cloned symbol does not depend on the symbol layer index" ) );
  requireContains( source, QStringLiteral( "mRenderer->setLegendSymbolItem( legendSymbol.ruleKey(), sym->clone() );" ) );
}

TEST_CASE( "attributes form spacer widget hides its label [R1-gui-P3-387]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformmodel.cpp" ) );
  requireContains( source, QStringLiteral( "itemSpacerData.setShowLabel( false );" ) );
  requireContains( source, QStringLiteral( "QgsAttributesFormData::SpacerWidget, itemSpacerData," ) );
  requireNotContains( source, QStringLiteral( "itemTextData.setShowLabel( false );" ) );
}

TEST_CASE( "attributes form properties use the project singleton directly [R1-gui-P3-389]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformproperties.cpp" ) );
  requireNotContains( source, QStringLiteral( "QgsProject().instance()" ) );
  requireContains( source, QStringLiteral( "mAvailableWidgetsModel = new QgsAttributesAvailableWidgetsModel( mLayer, QgsProject::instance(), this );" ) );
  requireContains( source, QStringLiteral( "mFormLayoutModel = new QgsAttributesFormLayoutModel( mLayer, QgsProject::instance(), this );" ) );
}

TEST_CASE( "legacy relation widget config is written for every relation [R1-gui-P3-390]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformproperties.cpp" ) );
  requireContains( source, QStringLiteral( "every relation placed in the form layout needs its" ) );
  // the early break after the first written relation config must be gone
  requireNotContains( source, QStringLiteral( "editFormConfig.setWidgetConfig( indexId, config );\n      break;" ) );
}

TEST_CASE( "attributes form context menu ignores invalid indexes [R1-gui-P3-396]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformproperties.cpp" ) );
  requireContains( source, QStringLiteral( "misleadingly evaluate to the first enum value" ) );
  requireContains( source, QStringLiteral( "const QModelIndex index = mAvailableWidgetsView->indexAt( point );\n  // right-clicking empty space yields an invalid index" ) );
}

TEST_CASE( "expression button is added to its layout only once per dialog [R1-gui-P3-388]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformview.cpp" ) );
  // three dialogs (QML/HTML/Text) each add the button exactly once; the
  // duplicated consecutive add in the QML dialog must be gone
  requireCount( source, QStringLiteral( "expressionWidgetBox->layout()->addWidget( editExpressionButton );" ), 3 );
  requireNotContains( source, QStringLiteral( "addWidget( editExpressionButton );\n      expressionWidgetBox->layout()->addWidget( editExpressionButton );" ) );
}

TEST_CASE( "form view indicators drop entries for destroyed items [R1-gui-P3-394]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsattributesformview.cpp" ) );
  requireContains( source, QStringLiteral( "connect( item, &QObject::destroyed, this, [this, item] {" ) );
  requireContains( source, QStringLiteral( "mIndicators.remove( item );" ) );
}

TEST_CASE( "diagram properties guard a null map canvas [R1-gui-P3-391]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsdiagramproperties.cpp" ) );
  requireContains( source, QStringLiteral( "if ( mMapCanvas )\n      context << QgsExpressionContextUtils::mapSettingsScope( mMapCanvas->mapSettings() );" ) );
}

TEST_CASE( "field calculator destroys the edit command on prepare errors [R1-gui-P3-393]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsfieldcalculator.cpp" ) );
  requireContains( source, QStringLiteral( "must not be left dangling on this error path" ) );
  // all four error paths after beginEditCommand() must destroy the edit command
  requireCount( source, QStringLiteral( "mVectorLayer->destroyEditCommand();" ), 4 );
}

TEST_CASE( "source fields use the attribute column enum [R1-gui-P3-392]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgssourcefieldsproperties.cpp" ) );
  requireContains( source, QStringLiteral( "if ( i == AttrCommentCol )" ) );
  requireNotContains( source, QStringLiteral( "if ( i == 7 )" ) );
}

TEST_CASE( "source fields cell pressed connection is unique [R1-gui-P3-395]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgssourcefieldsproperties.cpp" ) );
  requireContains( source, QStringLiteral( "connect( mFieldsList, &QTableWidget::cellPressed, this, &QgsSourceFieldsProperties::attributesListCellPressed, Qt::UniqueConnection );" ) );
}

TEST_CASE( "stacked diagram sync guards empty settings and bounded row removal [R1-gui-P3-397][R1-gui-P3-398]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsstackeddiagramproperties.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !settingList.isEmpty() )" ) );
  requireContains( source, QStringLiteral( "if ( count < 1 || row < 0 || row + count > mRenderers.size() )" ) );
}

TEST_CASE( "stacked diagram edit writes back to the original sub diagram [R1-gui-P3-399]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsstackeddiagramproperties.cpp" ) );
  requireContains( source, QStringLiteral( "the sub diagram to update is the one this dialog was opened for" ) );
  requireNotContains( source, QStringLiteral( "const QModelIndex index = mSubDiagramsView->selectionModel()->currentIndex();\n    if ( dlg.isAllowedToEditDiagramLayerSettings() )" ) );
}

TEST_CASE( "vector layer statistics page computes the feature count lazily [R1-gui-P3-400]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  const QString header = readRepoText( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.h" ) );
  requireContains( header, QStringLiteral( "QLabel *mFeatureCountLabel = nullptr;" ) );
  requireContains( source, QStringLiteral( "mFeatureCountLabel = new QLabel( tr( \"Not computed yet\" ), generalGroup );" ) );
  requireContains( source, QStringLiteral( "mFeatureCountLabel->setText( QString::number( mLayer->featureCount() ) );" ) );
  // the constructor must no longer compute the count eagerly
  requireNotContains( source, QStringLiteral( "new QLabel( QString::number( mLayer->featureCount() ), generalGroup )" ) );
}

TEST_CASE( "vector layer geometry statistics restrict the feature request [R1-gui-P3-401]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  requireContains( source, QStringLiteral( "mLayer->getFeatures( QgsFeatureRequest().setNoAttributes() )" ) );
  requireNotContains( source, QStringLiteral( "mLayer->getFeatures()\n" ) );
}

TEST_CASE( "vector layer properties apply uses a checked cast [R1-gui-P3-402]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  requireContains( source, QStringLiteral( "qobject_cast<QgsRendererPropertiesDialog *>( widgetStackRenderers->currentWidget() )" ) );
  requireNotContains( source, QStringLiteral( "static_cast<QgsRendererPropertiesDialog *>( widgetStackRenderers->currentWidget() )" ) );
}

TEST_CASE( "wms dimension default display compares the enum value [R1-gui-P3-403]", "[gui][w5_24][vector]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/vector/qgswmsdimensiondialog.cpp" ) );
  requireContains( source, QStringLiteral( "mDefaultDisplayComboBox->itemData( index ).toInt() == QgsMapLayerServerProperties::WmsDimensionInfo::ReferenceValue" ) );
  requireNotContains( source, QStringLiteral( "if ( index == 3 )" ) );
}
