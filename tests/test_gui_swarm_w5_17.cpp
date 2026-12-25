// tests/test_gui_swarm_w5_17.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-17. Most of
// these widgets require a fully populated application canvas or provider
// registry, so the assertions pin the exact production contracts repaired by
// this cluster instead of using placeholder runtime checks.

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

TEST_CASE( "W5-17 feature and field mapping widget contracts are corrected [R1-gui-P3-237][R1-gui-P3-227][R1-gui-P3-238][R1-gui-P3-249][R1-gui-P3-256]", "[gui][w5_17][source-contract]" )
{
  const QString featureCombo = readRepoText( QStringLiteral( "src/gui/qgsfeaturelistcombobox.h" ) );
  requireContains( featureCombo, QStringLiteral( "#ifndef QGSFEATURELISTCOMBOBOX_H" ) );
  requireContains( featureCombo, QStringLiteral( "#define QGSFEATURELISTCOMBOBOX_H" ) );
  requireNotContains( featureCombo, QStringLiteral( "QGSFIELDLISTCOMBOBOX_H" ) );

  const QString picker = readRepoText( QStringLiteral( "src/gui/qgsfeaturepickerwidget.cpp" ) );
  requireContains( picker, QStringLiteral( "QWidget::keyPressEvent( event );" ) );
  requireNotContains( picker, QStringLiteral( "QWidget::keyReleaseEvent( event );" ) );

  const QString selection = readRepoText( QStringLiteral( "src/gui/qgsfeatureselectiondlg.cpp" ) );
  requireContains( selection, QStringLiteral( "minSize.height() + margins.height()" ) );

  const QString domain = readRepoText( QStringLiteral( "src/gui/qgsfielddomainwidget.cpp" ) );
  requireContains( domain, QStringLiteral( "parent.isValid() || count <= 0 || row < 0 || row > mValues.count()" ) );
  requireContains( domain, QStringLiteral( "parent.isValid() || count <= 0 || row < 0 || row + count > mValues.count()" ) );

  const QString expression = readRepoText( QStringLiteral( "src/gui/qgsfieldexpressionwidget.cpp" ) );
  requireContains( expression, QStringLiteral( "if ( item && item->widget() )" ) );
  requireContains( expression, QStringLiteral( "delete item;" ) );
}

TEST_CASE( "W5-17 field mapping validation completion and file link contracts hold [R1-gui-P3-242][R1-gui-P3-243][R1-gui-P3-251][R1-gui-P3-246][R1-gui-P3-247][R1-gui-P3-257][R1-gui-P3-245]", "[gui][w5_17][source-contract]" )
{
  const QString mappingModel = readRepoText( QStringLiteral( "src/gui/qgsfieldmappingmodel.cpp" ) );
  requireContains( mappingModel, QStringLiteral( "if ( !index.isValid() || index.model() != this )" ) );
  requireContains( mappingModel, QStringLiteral( "if ( type.mType == field.type() )" ) );
  requireNotContains( mappingModel, QStringLiteral( "// no exact type name matches, try to match metatype as a fallback\n  for ( const QgsVectorDataProvider::NativeType &type : mNativeTypes )\n  {\n    if ( type.mType == field.type() && type.mSubType == field.subType() )" ) );

  const QString mappingWidget = readRepoText( QStringLiteral( "src/gui/qgsfieldmappingwidget.cpp" ) );
  requireContains( mappingWidget, QStringLiteral( "mModel = new QgsFieldMappingModel( sourceFields, QgsFields(), QMap<QString, QString>(), this );" ) );
  requireContains( mappingWidget, QStringLiteral( "mModel->setDestinationFields( destinationFields, expressions );" ) );

  const QString validator = readRepoText( QStringLiteral( "src/gui/qgsfieldvalidator.cpp" ) );
  requireContains( validator, QStringLiteral( "new QRegularExpressionValidator( QRegularExpression( re ), this )" ) );
  requireContains( validator, QStringLiteral( "new QIntValidator( this )" ) );
  requireContains( validator, QStringLiteral( "new QDoubleValidator( this )" ) );
  requireContains( validator, QStringLiteral( "new QgsLongLongValidator( this )" ) );
  requireNotContains( validator, QStringLiteral( "delete mValidator;" ) );

  const QString valuesLineEdit = readRepoText( QStringLiteral( "src/gui/qgsfieldvalueslineedit.cpp" ) );
  requireContains( valuesLineEdit, QStringLiteral( "qobject_cast<QStringListModel *>( completer()->model() )" ) );
  requireContains( valuesLineEdit, QStringLiteral( "model->setStringList( values );" ) );
  requireContains( valuesLineEdit, QStringLiteral( "new QStringListModel( values, completer() )" ) );

  const QString fileWidget = readRepoText( QStringLiteral( "src/gui/qgsfilewidget.cpp" ) );
  requireContains( fileWidget, QStringLiteral( "pathStr.toHtmlEscaped(), path.toHtmlEscaped()" ) );
  requireContains( fileWidget, QStringLiteral( "pathStr.toHtmlEscaped(), fileName.toHtmlEscaped()" ) );
  requireContains( fileWidget, QStringLiteral( "path.toHtmlEscaped()" ) );

  const QString filterLineEdit = readRepoText( QStringLiteral( "src/gui/qgsfilterlineedit.h" ) );
  requireContains( filterLineEdit, QStringLiteral( "int selectionStart = -1;" ) );
  requireContains( filterLineEdit, QStringLiteral( "int selectionLength = 0;" ) );
  requireContains( filterLineEdit, QStringLiteral( "int cursorPosition = 0;" ) );
}

TEST_CASE( "W5-17 floating font form geocoder and gradient contracts hold [R1-gui-P3-244][R1-gui-P3-248][R1-gui-P3-250][R1-gui-P3-252][R1-gui-P3-241]", "[gui][w5_17][source-contract]" )
{
  const QString floating = readRepoText( QStringLiteral( "src/gui/qgsfloatingwidget.cpp" ) );
  requireContains( floating, QStringLiteral( "std::clamp( anchorX, 0, std::max( 0, parentWidget()->width() - width() ) )" ) );

  const QString fontButton = readRepoText( QStringLiteral( "src/gui/qgsfontbutton.cpp" ) );
  requireContains( fontButton, QStringLiteral( "mNullFormatAction = nullptr;" ) );
  requireContains( fontButton, QStringLiteral( "new QAction( mNullFormatString, mMenu )" ) );
  requireContains( fontButton, QStringLiteral( "new QAction( tr( \"Configure Format…\" ), mMenu )" ) );
  requireContains( fontButton, QStringLiteral( "new QAction( tr( \"Copy Format\" ), mMenu )" ) );
  requireContains( fontButton, QStringLiteral( "new QAction( tr( \"Paste Format\" ), mMenu )" ) );

  const QString formAnnotation = readRepoText( QStringLiteral( "src/gui/qgsformannotation.cpp" ) );
  requireContains( formAnnotation, QStringLiteral( "additionalFieldValues.append( associatedFeature().attribute( additionalField ) );" ) );
  requireNotContains( formAnnotation, QStringLiteral( "additionalFieldValues.insert( index, attrs.at( index ) );" ) );

  const QString geocoder = readRepoText( QStringLiteral( "src/gui/qgsgeocoderlocatorfilter.cpp" ) );
  requireContains( geocoder, QStringLiteral( "mCanvas, const_cast<QgsGeocoderLocatorFilter *>( this )->boundingBox() )" ) );

  const QString gradient = readRepoText( QStringLiteral( "src/gui/qgsgradientcolorrampdialog.cpp" ) );
  requireContains( gradient, QStringLiteral( "mStopDirection->setCurrentIndex( mStopDirection->findData" ) );
}

TEST_CASE( "W5-17 graphics GUI highlight and header table contracts hold [R1-gui-P3-254][R1-gui-P3-255][R1-gui-P3-264][R1-gui-P3-258][R1-gui-P3-259][R1-gui-P3-267][R1-gui-P3-265][R1-gui-P3-269]", "[gui][w5_17][source-contract]" )
{
  const QString handles = readRepoText( QStringLiteral( "src/gui/qgsgraphicsviewmousehandles.cpp" ) );
  requireContains( handles, QStringLiteral( "if ( selectedItems.isEmpty() )\n    return false;" ) );
  requireContains( handles, QStringLiteral( "if ( selectedItems.isEmpty() )\n    return QRectF();" ) );
  requireContains( handles, QStringLiteral( "QApplication::startDragDistance()" ) );
  requireContains( handles, QStringLiteral( "event->buttonDownScreenPos( Qt::LeftButton )" ) );
  requireNotContains( handles, QStringLiteral( "std::numeric_limits<double>::min()" ) );

  const QString groupWms = readRepoText( QStringLiteral( "src/gui/qgsgroupwmsdatadialog.cpp" ) );
  requireContains( groupWms, QStringLiteral( "qgsgroupwmsdatadialog.cpp" ) );

  const QString gui = readRepoText( QStringLiteral( "src/gui/qgsgui.cpp" ) );
  requireContains( gui, QStringLiteral( "Failed to cast callout's metadata: %1" ) );
  requireContains( gui, QStringLiteral( "Failed to cast plot's metadata: %1" ) );
  requireContains( gui, QStringLiteral( "mHistoryProviderRegistry->addDefaultProviders();" ) );

  const QString highlight = readRepoText( QStringLiteral( "src/gui/qgshighlight.cpp" ) );
  requireNotContains( highlight, QStringLiteral( "lastVertex" ) );

  const QString highlightable = readRepoText( QStringLiteral( "src/gui/qgshighlightablecombobox.h" ) );
  requireNotContains( highlightable, QStringLiteral( "qgscoordinatereferencesystem.h" ) );

  const QString httpHeaders = readRepoText( QStringLiteral( "src/gui/qgshttpheaderwidget.cpp" ) );
  requireContains( httpHeaders, QStringLiteral( "const QTableWidgetItem *keyItem = tblwdgQueryPairs->item( i, 0 );" ) );
  requireContains( httpHeaders, QStringLiteral( "if ( !keyItem || keyItem->text().isEmpty() )" ) );
  requireContains( httpHeaders, QStringLiteral( "valueItem ? valueItem->text() : QString()" ) );
}

TEST_CASE( "W5-17 connections canvas tracer and layer properties contracts hold [R1-gui-P3-266][R1-gui-P3-263][R1-gui-P3-270][R1-gui-P3-271][R1-gui-P3-279][R1-gui-P3-282][R1-gui-P3-273]", "[gui][w5_17][source-contract]" )
{
  const QString limitedRamp = readRepoText( QStringLiteral( "src/gui/qgslimitedrandomcolorrampdialog.h" ) );
  requireContains( limitedRamp, QStringLiteral( "#ifndef QGSLIMITEDRANDOMCOLORRAMPDIALOG_H" ) );
  requireNotContains( limitedRamp, QStringLiteral( "QGsLIMITEDRANDOMCOLORRAMPDIALOG_H" ) );

  const QString connections = readRepoText( QStringLiteral( "src/gui/qgsmanageconnectionsdialog.cpp" ) );
  requireContains( connections, QStringLiteral( "const bool isMapServer = mConnectionType == ArcgisMapServer;" ) );
  requireContains( connections, QStringLiteral( "isMapServer ? u\"qgsARCGISMAPSERVERConnections\"_s" ) );
  requireContains( connections, QStringLiteral( "isMapServer ? u\"arcgismapserver\"_s" ) );

  const QString canvas = readRepoText( QStringLiteral( "src/gui/qgsmapcanvas.cpp" ) );
  requireContains( canvas, QStringLiteral( "zoomToPreviousExtent();\n    mCanvasProperties->mouseButtonDown = false;" ) );
  requireContains( canvas, QStringLiteral( "zoomToNextExtent();\n    mCanvasProperties->mouseButtonDown = false;" ) );
  requireContains( canvas, QStringLiteral( "secondaryColor.setAlpha( c.alpha() );" ) );

  const QString annotation = readRepoText( QStringLiteral( "src/gui/qgsmapcanvasannotationitem.cpp" ) );
  requireContains( annotation, QStringLiteral( "const double mmToPixelScale = mMapCanvas->logicalDpiX() / 25.4;" ) );
  requireNotContains( annotation, QStringLiteral( "physicalDpiX() / 25.4" ) );

  const QString tracer = readRepoText( QStringLiteral( "src/gui/qgsmapcanvastracer.cpp" ) );
  requireContains( tracer, QStringLiteral( "sTracers->remove( canvas );\n    mCanvas = nullptr;" ) );
  requireContains( tracer, QStringLiteral( "if ( mCanvas )\n    sTracers->remove( mCanvas );" ) );

  const QString loadStyle = readRepoText( QStringLiteral( "src/gui/qgsmaplayerloadstyledialog.cpp" ) );
  requireContains( loadStyle, QStringLiteral( "sectionLimit = static_cast<int>( std::clamp<qsizetype>( sectionLimit, -1, ids.count() ) );" ) );
}

TEST_CASE( "W5-17 layer widgets map tips masking and message lifetimes hold [R1-gui-P3-278][R1-gui-P3-275][R1-gui-P3-280][R1-gui-P3-272][R1-gui-P3-276][R1-gui-P3-274][R1-gui-P3-277][R1-gui-P3-283][R1-gui-P3-285][R1-gui-P3-284][R1-gui-P3-286]", "[gui][w5_17][source-contract]" )
{
  const QString refresh = readRepoText( QStringLiteral( "src/gui/qgsmaplayerrefreshsettingswidget.cpp" ) );
  requireContains( refresh, QStringLiteral( "if ( !mLayer )\n    return;" ) );

  const QString serverProperties = readRepoText( QStringLiteral( "src/gui/qgsmaplayerserverpropertieswidget.cpp" ) );
  requireContains( serverProperties, QStringLiteral( "previousMetaUrls" ) );
  requireContains( serverProperties, QStringLiteral( "if ( metaUrls != previousMetaUrls )" ) );
  requireContains( serverProperties, QStringLiteral( "if ( !mLayerShortNameLineEdit->validator() )" ) );

  const QString categories = readRepoText( QStringLiteral( "src/gui/qgsmaplayerstylecategoriesmodel.cpp" ) );
  requireContains( categories, QStringLiteral( "if ( option.widget )\n    label.setFixedWidth" ) );

  const QString styleManager = readRepoText( QStringLiteral( "src/gui/qgsmaplayerstylemanagerwidget.cpp" ) );
  requireContains( styleManager, QStringLiteral( "whileBlocking( mLayer->styleManager() )->renameStyle" ) );

  const QString overview = readRepoText( QStringLiteral( "src/gui/qgsmapoverviewcanvas.cpp" ) );
  requireNotContains( overview, QStringLiteral( "QgsSettings settings;\n  bool reverseZoom" ) );

  const QString mapTip = readRepoText( QStringLiteral( "src/gui/qgsmaptip.cpp" ) );
  requireContains( mapTip, QStringLiteral( "if ( tipText == mLastTipText )" ) );
  requireContains( mapTip, QStringLiteral( "mLastTipText = tipText;" ) );
  requireContains( mapTip, QStringLiteral( "mLastTipText.clear();" ) );
  requireNotContains( mapTip, QStringLiteral( "lastTipText" ) );
  const QString mapTipHeader = readRepoText( QStringLiteral( "src/gui/qgsmaptip.h" ) );
  requireContains( mapTipHeader, QStringLiteral( "QString mLastTipText;" ) );

  const QString maskSources = readRepoText( QStringLiteral( "src/gui/qgsmasksourceselectionwidget.cpp" ) );
  requireNotContains( maskSources, QStringLiteral( "printSymbolLayerRef" ) );

  const QString messageBar = readRepoText( QStringLiteral( "src/gui/qgsmessagebar.cpp" ) );
  requireContains( messageBar, QStringLiteral( "mCloseBtn->setObjectName( u\"mCloseBtn\"_s );" ) );
  requireContains( messageBar, QStringLiteral( "mv->setParent( showMoreButton );" ) );
  requireContains( messageBar, QStringLiteral( "mv->setAttribute( Qt::WA_DeleteOnClose );" ) );
  const QString messageBarHeader = readRepoText( QStringLiteral( "src/gui/qgsmessagebar.h" ) );
  requireNotContains( messageBarHeader, QStringLiteral( "mCurrentItem" ) );

  const QString logViewer = readRepoText( QStringLiteral( "src/gui/qgsmessagelogviewer.cpp" ) );
  requireContains( logViewer, QStringLiteral( "QWidget *page = tabWidget->widget( index );" ) );
  requireContains( logViewer, QStringLiteral( "delete page;" ) );
}
