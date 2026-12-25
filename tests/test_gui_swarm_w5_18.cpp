// tests/test_gui_swarm_w5_18.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-18. These
// widgets depend on provider registries, map canvases, database connections,
// and application-wide state, so the checks pin the production source contracts
// repaired by this cluster rather than constructing incomplete runtime objects.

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
} // namespace

TEST_CASE( "W5-18 metadata database table and options dialog contracts hold [R1-gui-P3-287][R1-gui-P3-288][R1-gui-P3-289][R1-gui-P3-290][R1-gui-P3-291][R1-gui-P3-294][R1-gui-P3-292][R1-gui-P3-293][R1-gui-P3-295]", "[gui][w5_18][source-contract]" )
{
  const QString metadata = readRepoText( QStringLiteral( "src/gui/qgsmetadatawidget.cpp" ) );
  requireContains( metadata, QStringLiteral( "secondFile.errorString()" ) );
  requireContains( metadata, QStringLiteral( "if ( items.size() < 2 )" ) );
  requireContains( metadata, QStringLiteral( "if ( items.size() < 3 )" ) );
  requireContains( metadata, QStringLiteral( "if ( !mProjectMetadataTabsRemoved )" ) );
  requireContains( metadata, QStringLiteral( "mProjectMetadataTabsRemoved = true;" ) );

  const QString metadataHeader = readRepoText( QStringLiteral( "src/gui/qgsmetadatawidget.h" ) );
  requireContains( metadataHeader, QStringLiteral( "bool mProjectMetadataTabsRemoved = false;" ) );

  const QString databaseName = readRepoText( QStringLiteral( "src/gui/qgsnewdatabasetablenamewidget.cpp" ) );
  requireContains( databaseName, QStringLiteral( "u\"^[A-Za-z]+:/\"_s" ) );
  requireNotContains( databaseName, QStringLiteral( "u\"^[A-z]+:/\"_s" ) );
  requireContains( databaseName, QStringLiteral( "dynamic_cast<QgsAbstractDatabaseProviderConnection *>( conn )" ) );
  requireNotContains( databaseName, QStringLiteral( "static_cast<QgsAbstractDatabaseProviderConnection *>( conn )" ) );

  const QString vectorTable = readRepoText( QStringLiteral( "src/gui/qgsnewvectortabledialog.cpp" ) );
  requireContains( vectorTable, QStringLiteral( "if ( mFieldModel->nativeTypes().isEmpty() )" ) );
  requireContains( vectorTable, QStringLiteral( "if ( mNativeTypes.isEmpty() )" ) );
  requireNotContains( vectorTable, QStringLiteral( "Q_ASSERT( !mFieldModel->nativeTypes().isEmpty() );" ) );

  const QString optionsBase = readRepoText( QStringLiteral( "src/gui/qgsoptionsdialogbase.cpp" ) );
  requireContains( optionsBase, QStringLiteral( "const QModelIndex sourceIndex = mTreeProxyModel->pageNumberToSourceIndex( index );" ) );
  requireContains( optionsBase, QStringLiteral( "mOptTreeModel->removeRow( sourceIndex.row(), sourceIndex.parent() );" ) );
  requireNotContains( optionsBase, QStringLiteral( "mOptTreeModel->removeRow( index );" ) );

  const QString optionsHighlight = readRepoText( QStringLiteral( "src/gui/qgsoptionsdialoghighlightwidget.cpp" ) );
  requireNotContains( optionsHighlight, QStringLiteral( "#if 1" ) );
  requireNotContains( optionsHighlight, QStringLiteral( "QTimer::singleShot( 500" ) );

  const QString owsSource = readRepoText( QStringLiteral( "src/gui/qgsowssourceselect.cpp" ) );
  requireContains( owsSource, QStringLiteral( "if ( !mySelector->exec() )\n  {\n    delete mySelector;\n    return;\n  }" ) );
}

TEST_CASE( "W5-18 panel provider property and query contracts hold [R1-gui-P3-312][R1-gui-P3-301][R1-gui-P3-305][R1-gui-P3-308][R1-gui-P3-298][R1-gui-P3-299][R1-gui-P3-300][R1-gui-P3-303][R1-gui-P3-304][R1-gui-P3-306][R1-gui-P3-307][R1-gui-P3-311][R1-gui-P3-310]", "[gui][w5_18][source-contract]" )
{
  const QString panelStack = readRepoText( QStringLiteral( "src/gui/qgspanelwidgetstack.cpp" ) );
  requireContains( panelStack, QStringLiteral( "if ( !mTitles.isEmpty() )\n    mTitles.pop();" ) );

  const QString pointcloudQuery = readRepoText( QStringLiteral( "src/gui/qgspointcloudquerybuilder.cpp" ) );
  requireContains( pointcloudQuery, QStringLiteral( "mOrigSubsetString = layer->subsetString();" ) );

  const QString storageRegistry = readRepoText( QStringLiteral( "src/gui/qgsprojectstorageguiregistry.cpp" ) );
  requireContains( storageRegistry, QStringLiteral( "mBackends.insert( provider->type(), provider );" ) );
  requireContains( storageRegistry, QStringLiteral( "if ( mBackends.contains( provider->type() ) )" ) );
  requireNotContains( storageRegistry, QStringLiteral( "mBackends[key] = provider;" ) );

  const QString assistant = readRepoText( QStringLiteral( "src/gui/qgspropertyassistantwidget.h" ) );
  requireContains( assistant, QStringLiteral( "if ( !mModel || !index.isValid() )" ) );
  requireContains( assistant, QStringLiteral( "if ( !item )" ) );
  requireContains( assistant, QStringLiteral( "QItemDelegate::sizeHint( option, index )" ) );

  const QString overrideButton = readRepoText( QStringLiteral( "src/gui/qgspropertyoverridebutton.cpp" ) );
  requireContains( overrideButton, QStringLiteral( "QToolButton::mouseReleaseEvent( event );" ) );
  requireContains( overrideButton, QStringLiteral( "std::unique_ptr<QDialog> dlg = std::make_unique<QDialog>( this );" ) );
  requireContains( overrideButton, QStringLiteral( "mFieldName != action->data().toString()" ) );
  requireNotContains( overrideButton, QStringLiteral( "mFieldName != action->text()" ) );

  const QString connectionCombo = readRepoText( QStringLiteral( "src/gui/qgsproviderconnectioncombobox.cpp" ) );
  requireContains( connectionCombo, QStringLiteral( "if ( !mSortModel )\n    return QString();" ) );

  const QString providerRegistry = readRepoText( QStringLiteral( "src/gui/qgsproviderguiregistry.cpp" ) );
  requireContains( providerRegistry, QStringLiteral( "if ( findMetadata_( mProviders, providerKey ) )\n      {\n        delete meta;\n        continue;\n      }" ) );

  const QString sublayers = readRepoText( QStringLiteral( "src/gui/qgsprovidersublayersdialog.cpp" ) );
  requireContains( sublayers, QStringLiteral( "index( rowCount( QModelIndex() ) - 1, columnCount( QModelIndex() ) - 1 )" ) );

  const QString queryBuilder = readRepoText( QStringLiteral( "src/gui/qgsquerybuilder.cpp" ) );
  requireContains( queryBuilder, QStringLiteral( "if ( mIgnoreLayerSubsetStringChangedSignal )" ) );
  requireNotContains( queryBuilder, QStringLiteral( "if ( prevSubsetString != mLayer->subsetString() )" ) );

  const QString queryResult = readRepoText( QStringLiteral( "src/gui/qgsqueryresultwidget.cpp" ) );
  requireContains( queryResult, QStringLiteral( "if ( !vlayer )" ) );
  requireContains( queryResult, QStringLiteral( "if ( toRow < fromRow || toColumn < fromColumn )" ) );
  requireContains( queryResult, QStringLiteral( "text.toHtmlEscaped()" ) );

  const QString queryResultHeader = readRepoText( QStringLiteral( "src/gui/qgsqueryresultwidget.h" ) );
  requireNotContains( queryResultHeader, QStringLiteral( "using namespace Qt::StringLiterals;" ) );
  requireContains( queryResultHeader, QStringLiteral( "QStringLiteral( \"sql-queries\" )" ) );
}

TEST_CASE( "W5-18 range raster relation rich-text rubber-band and scale contracts hold [R1-gui-P3-297][R1-gui-P3-309][R1-gui-P3-302][R1-gui-P3-318][R1-gui-P3-317][R1-gui-P3-313][R1-gui-P3-324][R1-gui-P3-320][R1-gui-P3-325][R1-gui-P3-319][R1-gui-P3-315]", "[gui][w5_18][source-contract]" )
{
  const QString rangeSlider = readRepoText( QStringLiteral( "src/gui/qgsrangeslider.cpp" ) );
  requireContains( rangeSlider, QStringLiteral( "mHoverControl == Upper || mActiveControl == Upper" ) );
  requireNotContains( rangeSlider, QStringLiteral( "mHoverControl == Upper || mActiveControl == Lower" ) );

  const QString rangeSliderHeader = readRepoText( QStringLiteral( "src/gui/qgsrangeslider.h" ) );
  requireNotContains( rangeSliderHeader, QStringLiteral( "drawFocusRect" ) );

  const QString saveAs = readRepoText( QStringLiteral( "src/gui/qgsrasterlayersaveasdialog.cpp" ) );
  requireContains( saveAs, QStringLiteral( "checked && mDataProvider && mDataProvider->bandCount() == 1" ) );
  requireContains( saveAs, QStringLiteral( "mDataProvider ? mDataProvider->sourceDataType( 1 ) : Qgis::DataType::UnknownDataType" ) );

  const QString pyramids = readRepoText( QStringLiteral( "src/gui/qgsrasterpyramidsoptionswidget.cpp" ) );
  requireNotContains( pyramids, QStringLiteral( "mOverviewCheckBoxes.clear();" ) );
  const QString pyramidsHeader = readRepoText( QStringLiteral( "src/gui/qgsrasterpyramidsoptionswidget.h" ) );
  requireContains( pyramidsHeader, QStringLiteral( "#endif // QGSRASTERPYRAMIDSOPTIONSWIDGET_H" ) );
  requireNotContains( pyramidsHeader, QStringLiteral( "QGSRASTERLAYERSAVEASDIALOG_H" ) );

  const QString relationEditor = readRepoText( QStringLiteral( "src/gui/qgsrelationeditorwidget.cpp" ) );
  requireContains( relationEditor, QStringLiteral( "disconnect( mMapToolDigitize, &QgsMapToolDigitizeFeature::digitizingCanceled" ) );

  const QString relationRegistry = readRepoText( QStringLiteral( "src/gui/qgsrelationwidgetregistry.cpp" ) );
  requireContains( relationRegistry, QStringLiteral( "delete mRelationWidgetFactories.take( widgetType );" ) );

  const QString richText = readRepoText( QStringLiteral( "src/gui/qgsrichtexteditor.cpp" ) );
  requireContains( richText, QStringLiteral( "if ( image.isNull() )\n    return;" ) );

  const QString rubberBand = readRepoText( QStringLiteral( "src/gui/qgsrubberband.cpp" ) );
  requireContains( rubberBand, QStringLiteral( "if ( poly.isEmpty() )\n      continue;" ) );

  const QString scaleCombo = readRepoText( QStringLiteral( "src/gui/qgsscalecombobox.cpp" ) );
  requireNotContains( scaleCombo, QStringLiteral( "scaleTxt = toString( scale );" ) );

  const QString scaleWidget = readRepoText( QStringLiteral( "src/gui/qgsscalewidget.h" ) );
  requireContains( scaleWidget, QStringLiteral( "Q_PROPERTY( double scale READ scale WRITE setScale NOTIFY scaleChanged )" ) );
  requireContains( scaleWidget, QStringLiteral( "Q_PROPERTY( double minScale READ minScale WRITE setMinScale )" ) );
  requireNotContains( scaleWidget, QStringLiteral( "Q_PROPERTY( bool scale READ scale" ) );
}

TEST_CASE( "W5-18 screen query source-select SQL style tab table task and temporal contracts hold [R1-gui-P3-314][R1-gui-P3-316][R1-gui-P3-321][R1-gui-P3-323][R1-gui-P3-322][R1-gui-P3-336][R1-gui-P3-337][R1-gui-P3-335][R1-gui-P3-328]", "[gui][w5_18][source-contract]" )
{
  const QString screenHelper = readRepoText( QStringLiteral( "src/gui/qgsscreenhelper.cpp" ) );
  requireContains( screenHelper, QStringLiteral( "disconnect( mScreenChangedConnection );" ) );
  requireContains( screenHelper, QStringLiteral( "mScreenChangedConnection = connect(" ) );
  const QString screenHelperHeader = readRepoText( QStringLiteral( "src/gui/qgsscreenhelper.h" ) );
  requireContains( screenHelperHeader, QStringLiteral( "QMetaObject::Connection mScreenChangedConnection;" ) );

  const QString searchBuilder = readRepoText( QStringLiteral( "src/gui/qgssearchquerybuilder.cpp" ) );
  requireContains( searchBuilder, QStringLiteral( "mFieldMap.value( fieldName, -1 )" ) );
  requireContains( searchBuilder, QStringLiteral( "if ( fieldIndex < 0 || fieldIndex >= mLayer->fields().count() )" ) );
  requireNotContains( searchBuilder, QStringLiteral( "const int fieldIndex = mFieldMap[fieldName];" ) );

  const QString sourceSelectRegistry = readRepoText( QStringLiteral( "src/gui/qgssourceselectproviderregistry.cpp" ) );
  requireContains( sourceSelectRegistry, QStringLiteral( "if ( !provider )\n    return;" ) );

  const QString sqlComposer = readRepoText( QStringLiteral( "src/gui/qgssqlcomposerdialog.cpp" ) );
  requireContains( sqlComposer, QStringLiteral( "QsciAPIs *apis = dynamic_cast<QsciAPIs *>( mQueryEdit->lexer()->apis() );" ) );
  requireContains( sqlComposer, QStringLiteral( "for ( const QString &str : list )" ) );
  requireContains( sqlComposer, QStringLiteral( "QTimer::singleShot( 0, apis" ) );
  requireContains( sqlComposer, QStringLiteral( "mApiPreparationScheduled = true;" ) );
  requireNotContains( sqlComposer, QStringLiteral( "delete mQueryEdit->lexer()->apis();\n  QsciAPIs *apis = new QsciAPIs" ) );

  const QString sqlComposerHeader = readRepoText( QStringLiteral( "src/gui/qgssqlcomposerdialog.h" ) );
  requireContains( sqlComposerHeader, QStringLiteral( "bool mApiPreparationScheduled = false;" ) );

  const QString styleItems = readRepoText( QStringLiteral( "src/gui/qgsstyleitemslistwidget.cpp" ) );
  requireContains( styleItems, QStringLiteral( "if ( !mModel )\n    return;" ) );

  const QString tabBar = readRepoText( QStringLiteral( "src/gui/qgstabbarproxystyle.cpp" ) );
  requireContains( tabBar, QStringLiteral( "if ( mTabBarStyle && mTabBarStyle->tabStyles().contains( index ) )" ) );

  const QString tableBase = readRepoText( QStringLiteral( "src/gui/qgstablewidgetbase.cpp" ) );
  requireContains( tableBase, QStringLiteral( "const QModelIndexList selectedRows = select->selectedRows();" ) );
  requireContains( tableBase, QStringLiteral( "if ( !selectedRows.isEmpty() )" ) );
  requireNotContains( tableBase, QStringLiteral( "selectedRows()[0]" ) );

  const QString taskManager = readRepoText( QStringLiteral( "src/gui/qgstaskmanagerwidget.cpp" ) );
  requireContains( taskManager, QStringLiteral( "const QList<QgsTask *> activeTasks = mManager->activeTasks();" ) );
  requireContains( taskManager, QStringLiteral( "if ( !activeTasks.isEmpty() )" ) );
  requireNotContains( taskManager, QStringLiteral( "activeTasks().at( 0 )" ) );

  const QString temporalController = readRepoText( QStringLiteral( "src/gui/qgstemporalcontrollerwidget.cpp" ) );
  requireContains( temporalController, QStringLiteral( "if ( !currentLayer || !currentLayer->temporalProperties()" ) );
}

TEST_CASE( "W5-18 tooltip units validity vector temporal and vertex marker contracts hold [R1-gui-P3-329][R1-gui-P3-333][R1-gui-P3-334][R1-gui-P3-330][R1-gui-P3-331]", "[gui][w5_18][source-contract]" )
{
  const QString toolTipCombo = readRepoText( QStringLiteral( "src/gui/qgstooltipcombobox.cpp" ) );
  requireContains( toolTipCombo, QStringLiteral( "qgstooltipcombobox.cpp" ) );
  requireContains( toolTipCombo, QStringLiteral( "QToolTip::showText( pos, description );\n      return true;" ) );
  requireNotContains( toolTipCombo, QStringLiteral( "qgscheckablecombobox.cpp" ) );

  const QString unitSelection = readRepoText( QStringLiteral( "src/gui/qgsunitselectionwidget.cpp" ) );
  requireContains( unitSelection, QStringLiteral( "void QgsUnitSelectionWidget::setUnits( const QStringList &units, int mapUnitIdx )\n{\n  blockSignals( true );\n  mUnitCombo->clear();" ) );

  const QString validity = readRepoText( QStringLiteral( "src/gui/qgsvaliditycheckresultswidget.cpp" ) );
  requireContains( validity, QStringLiteral( "if ( parent.isValid() || row < 0 || column < 0 || row >= mResults.count() || column >= 1 )" ) );
  requireContains( validity, QStringLiteral( "return parent.isValid() ? 0 : mResults.count();" ) );
  requireContains( validity, QStringLiteral( "return parent.isValid() ? 0 : 1;" ) );

  const QString vectorTemporal = readRepoText( QStringLiteral( "src/gui/qgsvectorlayertemporalpropertieswidget.cpp" ) );
  requireContains( vectorTemporal, QStringLiteral( "if ( !mLayer )\n  {\n    setEnabled( false );\n    return;\n  }" ) );
  requireContains( vectorTemporal, QStringLiteral( "if ( !properties )\n    return;" ) );

  const QString vertexMarker = readRepoText( QStringLiteral( "src/gui/qgsvertexmarker.cpp" ) );
  requireContains( vertexMarker, QStringLiteral( "prepareGeometryChange();" ) );
  requireContains( vertexMarker, QStringLiteral( "if ( mPenWidth == width )" ) );
}
