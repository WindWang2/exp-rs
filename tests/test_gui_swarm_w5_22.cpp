// tests/test_gui_swarm_w5_22.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-22. The
// model-designer and processing widget seams require a fully populated QGIS
// application, so these assertions pin the exact production contracts repaired
// by this cluster rather than using placeholder runtime checks.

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

QString sourceSection( const QString &text, const QString &beginMarker, const QString &endMarker )
{
  const int begin = text.indexOf( beginMarker );
  REQUIRE( begin >= 0 );
  const int end = text.indexOf( endMarker, begin + beginMarker.size() );
  REQUIRE( end > begin );
  return text.mid( begin, end - begin );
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
  REQUIRE( text.count( needle ) == expected );
}
} // namespace

TEST_CASE( "W5-22 model graphics item contracts hold [R1-gui-P3-125][R1-gui-P3-126][R1-gui-P3-127][R1-gui-P3-128][R1-gui-P3-134][R1-gui-P3-135][R1-gui-P3-136][R1-gui-P3-137][R1-gui-P3-138]", "[gui][w5_22][source-contract]" )
{
  const QString arrow = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelarrowitem.cpp" ) );
  requireContains( arrow, QStringLiteral( "painter->setBrush( Qt::NoBrush );" ) );
  requireNotContains( arrow, QStringLiteral( "painter->setBrush( color );\n  painter->setRenderHint( QPainter::Antialiasing );\n  painter->setBrush( Qt::NoBrush );" ) );

  const QString component = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelcomponentgraphicitem.cpp" ) );
  requireContains( component, QStringLiteral( "QgsProcessingParameterDefinitions visibleInputParameterDefinitions( const QgsProcessingAlgorithm *algorithm )" ) );
  const QString linkColor = sourceSection( component, QStringLiteral( "QColor QgsModelComponentGraphicItem::linkColor" ), QStringLiteral( "QString QgsModelChildAlgorithmGraphicItem::linkPointText" ) );
  requireContains( linkColor, QStringLiteral( "visibleInputParameterDefinitions( child->algorithm() )" ) );
  requireNotContains( linkColor, QStringLiteral( "parameterDefinitions();\n\n        if ( index" ) );
  requireContains( component, QStringLiteral( "Activate them before trying to activate it." ) );
  requireNotContains( component, QStringLiteral( "them them" ) );
  requireContains( component, QStringLiteral( "if ( QGraphicsScene *itemScene = this->scene() )" ) );
  requireContains( component, QStringLiteral( "if ( !views.isEmpty() )" ) );
  requireNotContains( component, QStringLiteral( "scene()->views().at( 0 )" ) );

  const QString graphicItem = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelgraphicitem.cpp" ) );
  requireContains( graphicItem, QStringLiteral( "if ( !scene() || scene()->views().isEmpty() )" ) );
  requireContains( graphicItem, QStringLiteral( "QgsModelGraphicsView *modelView = view();" ) );
  const QString defaultValue = sourceSection( graphicItem, QStringLiteral( "bool QgsModelDesignerSocketGraphicItem::isDefaultParameterValue" ), QStringLiteral( "QgsModelDesignerFeatureCountGraphicItem::QgsModelDesignerFeatureCountGraphicItem" ) );
  requireContains( defaultValue, QStringLiteral( "std::remove_if" ) );
  requireContains( defaultValue, QStringLiteral( "Qgis::ProcessingParameterFlag::Hidden || param->isDestination()" ) );

  const QString scene = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelgraphicsscene.cpp" ) );
  requireContains( scene, QStringLiteral( "QgsModelChildAlgorithmGraphicItem *childItem = mChildAlgorithmItems.value( it.value().childId() );" ) );
  requireContains( scene, QStringLiteral( "if ( !childItem )\n      continue;" ) );
  requireNotContains( scene, QStringLiteral( "mChildAlgorithmItems[it.value().childId()]" ) );
  requireNotContains( scene, QStringLiteral( "const_cast<QString &>" ) );

  const QString sceneHeader = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelgraphicsscene.h" ) );
  requireContains( sceneHeader, QStringLiteral( "#endif // QGSMODELGRAPHICSSCENE_H" ) );
}

TEST_CASE( "W5-22 model designer view contracts hold [R1-gui-P3-129][R1-gui-P3-131][R1-gui-P3-133][R1-gui-P3-139][R1-gui-P3-140][R1-gui-P3-141][R1-gui-P3-142][R1-gui-P3-143][R1-gui-P3-144][R1-gui-P3-150][R1-gui-P3-157][R1-gui-P3-149]", "[gui][w5_22][source-contract]" )
{
  const QString designer = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodeldesignerdialog.cpp" ) );
  requireContains( designer, QStringLiteral( "if ( !mProcessingContextGenerator )\n    return;" ) );
  requireContains( designer, QStringLiteral( "if ( !context )\n    return;" ) );
  requireContains( designer, QStringLiteral( "Could not export model as Python script to %1: %2" ) );

  const QString designerHeader = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodeldesignerdialog.h" ) );
  requireNotContains( designerHeader, QStringLiteral( "QString mTitle;" ) );

  const QString view = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelgraphicsview.cpp" ) );
  requireContains( view, QStringLiteral( "me->snapPoint();\n\n      //draw snapping point indicator" ) );
  requireContains( view, QStringLiteral( "if ( !def )\n        continue;" ) );
  requireContains( view, QStringLiteral( "if ( !newOutput.comment()->description().isEmpty() )" ) );

  const QString reorder = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelinputreorderwidget.cpp" ) );
  requireContains( reorder, QStringLiteral( "if ( !mModel )" ) );
  requireContains( reorder, QStringLiteral( "definition ? definition->description() : param.description()" ) );
  const QString reorderHeader = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelinputreorderwidget.h" ) );
  requireContains( reorderHeader, QStringLiteral( "QgsProcessingModelAlgorithm *mModel = nullptr;" ) );

  const QString mouseHandles = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelviewmousehandles.cpp" ) );
  requireContains( mouseHandles, QStringLiteral( "selectedItemSizeChanged, Qt::UniqueConnection" ) );

  const QString viewTool = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelviewtool.cpp" ) );
  requireContains( viewTool, QStringLiteral( "if ( mView )\n    mView->viewport()->setCursor( mCursor );" ) );

  const QString linkTool = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelviewtoollink.cpp" ) );
  REQUIRE( !linkTool.endsWith( QStringLiteral( "\n};\n" ) ) );

  const QString zoomTool = readRepoText( QStringLiteral( "src/gui/processing/models/qgsmodelviewtoolzoom.cpp" ) );
  requireContains( zoomTool, QStringLiteral( "QgsModelViewTool( view, tr( \"Zoom\" ) )" ) );
}

TEST_CASE( "W5-22 processing dialog and configuration contracts hold [R1-gui-P3-145][R1-gui-P3-146][R1-gui-P3-148][R1-gui-P3-155][R1-gui-P3-152]", "[gui][w5_22][source-contract]" )
{
  const QString aggregate = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingaggregatewidgets.cpp" ) );
  requireContains( aggregate, QStringLiteral( "if ( !index.isValid() || index.model() != this )" ) );
  const QString aggregates = sourceSection( aggregate, QStringLiteral( "const QStringList QgsAggregateMappingDelegate::aggregates()" ), QStringLiteral( "/// @endcond" ) );
  requireContains( aggregates, QStringLiteral( "    std::sort( sAggregates.begin(), sAggregates.end() );\n  } );" ) );
  requireNotContains( aggregates, QStringLiteral( "      std::sort( sAggregates.begin(), sAggregates.end() );" ) );

  const QString dialogBase = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingalgorithmdialogbase.cpp" ) );
  requireContains( dialogBase, QStringLiteral( "u\"<code>%1</code>\"_s" ) );
  requireContains( dialogBase, QStringLiteral( "u\"<span>%1</span>\"_s" ) );
  requireNotContains( dialogBase, QStringLiteral( "u\"<code>%1<code>\"_s" ) );
  requireNotContains( dialogBase, QStringLiteral( "u\"<span>%1</span\"_s" ) );

  const QString configuration = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingconfigurationwidgets.cpp" ) );
  requireCount( configuration, QStringLiteral( "const QTableWidgetItem *nameItem" ), 2 );
  requireCount( configuration, QStringLiteral( "expressionEdit ? expressionEdit->expression() : QString()" ), 2 );
  requireContains( configuration, QStringLiteral( "isModelOutput && isModelOutput->isChecked()" ) );

  const QString history = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessinghistorywidget.cpp" ) );
  requireContains( history, QStringLiteral( "qobject_cast<QgsProcessingHistoryProvider *>" ) );
  requireNotContains( history, QStringLiteral( "down_cast<QgsProcessingHistoryProvider *>" ) );
}

TEST_CASE( "W5-22 mesh modeler and multiple input contracts hold [R1-gui-P3-153][R1-gui-P3-154][R1-gui-P3-147][R1-gui-P3-156][R1-gui-P3-167][R1-gui-P3-166]", "[gui][w5_22][source-contract]" )
{
  const QString mesh = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingmeshdatasetwidget.cpp" ) );
  requireContains( mesh, QStringLiteral( "mWidget->setDatasetGroupIndexes( QList<int>() );\n    return;" ) );
  requireContains( mesh, QStringLiteral( "else if ( !datasetTimeDef->datasetGroupParameterName().isEmpty() )" ) );

  const QString meshHeader = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingmeshdatasetwidget.h" ) );
  requireCount( meshHeader, QStringLiteral( "QPointer<QgsMeshLayer> mMeshLayer;" ), 2 );
  requireNotContains( meshHeader, QStringLiteral( "QStringList datasetGroupsNames();" ) );
  requireNotContains( meshHeader, QStringLiteral( "mTemporarytMeshLayer" ) );

  const QString modeler = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingmodelerparameterwidget.cpp" ) );
  requireContains( modeler, QStringLiteral( "if ( const QgsProcessingParameterDefinition *definition = mModel->parameterDefinition( source.parameterName() ) )" ) );
  requireContains( modeler, QStringLiteral( "if ( const QgsProcessingOutputDefinition *outputDefinition = alg.algorithm()->outputDefinition( source.outputName() ) )" ) );

  const QString multipleInput = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingmultipleselectiondialog.cpp" ) );
  requireContains( multipleInput, QStringLiteral( "QObject::disconnect( mLayerRemovedConnection );" ) );
  requireContains( multipleInput, QStringLiteral( "mLayerRemovedConnection = connect( project, &QgsProject::layerRemoved" ) );
  const QString multipleInputHeader = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingmultipleselectiondialog.h" ) );
  requireContains( multipleInputHeader, QStringLiteral( "QMetaObject::Connection mLayerRemovedConnection;" ) );
}

TEST_CASE( "W5-22 destination raster TIN and toolbox contracts hold [R1-gui-P3-158][R1-gui-P3-161][R1-gui-P3-160][R1-gui-P3-162][R1-gui-P3-159][R1-gui-P3-165][R1-gui-P3-163][R1-gui-P3-164]", "[gui][w5_22][source-contract]" )
{
  const QString outputDestination = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingoutputdestinationwidget.cpp" ) );
  requireContains( outputDestination, QStringLiteral( "qgsprocessingoutputdestinationwidget.cpp" ) );
  requireContains( outputDestination, QStringLiteral( "QgsProcessingParameterVectorTileDestination::typeName()" ) );
  requireNotContains( outputDestination, QStringLiteral( "RasterDestination::typeName() || mParameter->type() == QgsProcessingParameterVectorDestination::typeName() || mParameter->type() == QgsProcessingParameterFileDestination" ) );

  const QString rasterCalculator = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingrastercalculatorexpressionlineedit.cpp" ) );
  requireContains( rasterCalculator, QStringLiteral( "new QListWidgetItem( layer.toString(), mLayersList );" ) );
  requireNotContains( rasterCalculator, QStringLiteral( "mLayersList->addItem( item );" ) );
  const QString rasterCalculatorHeader = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingrastercalculatorexpressionlineedit.h" ) );
  requireContains( rasterCalculatorHeader, QStringLiteral( "A dialog for editing raster calculator expressions." ) );

  const QString tin = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingtininputlayerswidget.cpp" ) );
  requireContains( tin, QStringLiteral( "void QgsProcessingTinInputLayersWidget::onLayersRemove()" ) );
  requireNotContains( tin, QStringLiteral( "QgsProcessingTinInputLayersWidget::QgsProcessingTinInputLayersWidget::onLayersRemove" ) );
  requireContains( tin, QStringLiteral( "mProject ? mProject->mapLayer<QgsVectorLayer *>" ) );
  requireNotContains( tin, QStringLiteral( "QgsProject::instance()->mapLayer<QgsVectorLayer *>" ) );

  const QString toolbox = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingtoolboxmodel.cpp" ) );
  requireContains( toolbox, QStringLiteral( "return index >= 0 ? mChildren.takeAt( index ) : nullptr;" ) );
  requireContains( toolbox, QStringLiteral( "QList<QgsProcessingParameterType *> available = mRegistry->parameterTypes();" ) );
  requireNotContains( toolbox, QStringLiteral( "QgsApplication::processingRegistry()->parameterTypes()" ) );
}

TEST_CASE( "W5-22 widget wrapper contracts hold [R1-gui-P3-168][R1-gui-P3-170][R1-gui-P3-171][R1-gui-P3-173][R1-gui-P3-174][R1-gui-P3-172]", "[gui][w5_22][source-contract]" )
{
  const QString wrappers = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingwidgetwrapperimpl.cpp" ) );
  const QString vectorTileFactory = sourceSection( wrappers, QStringLiteral( "QgsProcessingVectorTileDestinationWidgetWrapper::createWidgetWrapper" ), QStringLiteral( "QString QgsProcessingVectorTileDestinationWidgetWrapper::modelerExpressionFormatString" ) );
  requireContains( vectorTileFactory, QStringLiteral( "return new QgsProcessingVectorTileDestinationWidgetWrapper( parameter, type );" ) );
  requireNotContains( vectorTileFactory, QStringLiteral( "PointCloudDestinationWidgetWrapper" ) );

  requireCount( wrappers, QStringLiteral( "connect( mDataTypeComboBox, qOverload<int>( &QComboBox::currentIndexChanged ), this, &QgsProcessingAbstractParameterDefinitionWidget::changed );" ), 1 );
  requireContains( wrappers, QStringLiteral( "if ( mParam->usesStaticStrings() )" ) );
  requireContains( wrappers, QStringLiteral( "return options.contains( i ) ? i : QString();" ) );
  requireContains( wrappers, QStringLiteral( "return i >= 0 && i < options.size() ? options.at( i ) : QString();" ) );
  requireNotContains( wrappers, QStringLiteral( "std::numeric_limits<double>::lowest() + 1" ) );
  requireContains( wrappers, QStringLiteral( "QObject::disconnect( mLayerRemovedConnection );" ) );
  requireContains( wrappers, QStringLiteral( "mLayerRemovedConnection = connect( mProject, &QgsProject::layerRemoved" ) );

  const QString wrappersHeader = readRepoText( QStringLiteral( "src/gui/processing/qgsprocessingwidgetwrapperimpl.h" ) );
  requireContains( wrappersHeader, QStringLiteral( "QMetaObject::Connection mLayerRemovedConnection;" ) );
  requireNotContains( wrappersHeader, QStringLiteral( "QgsProcessingContext mContext;" ) );
}
