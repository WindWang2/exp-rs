// tests/test_gui_swarm_w5_16.cpp
//
// Regression coverage for issue-sweep cluster W5-16 (gui misc widgets).
// Most findings are widget-internal seams that cannot be executed without a
// full application session, so they are pinned as exact production-source
// contracts. The locale-independent double parsing fix is exercised
// behaviorally because QgsDoubleValidator needs no QApplication.

#include <catch2/catch_test_macros.hpp>

#include "qgsdoublevalidator.h"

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

TEST_CASE( "W5-16 double validator accepts a null ok out-parameter [R1-gui-P3-239]", "[gui][w5_16][behavior]" )
{
  // must not dereference the null ok pointer in any fallback branch
  CHECK( QgsDoubleValidator::toDouble( QStringLiteral( "1.5" ), nullptr ) == 1.5 );
  CHECK( QgsDoubleValidator::toDouble( QStringLiteral( "not a number" ), nullptr ) == 0.0 );
  bool ok = false;
  CHECK( QgsDoubleValidator::toDouble( QStringLiteral( "2.5" ), &ok ) == 2.5 );
  CHECK( ok );

  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdoublevalidator.cpp" ) );
  requireContains( source, QStringLiteral( "bool *okPtr = ok ? ok : &localOk;" ) );
}

TEST_CASE( "W5-16 code editor stubs forward events and validate expressions for real [R1-gui-P3-08]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/antigravity_codeeditor_stubs.cpp" ) );
  requireContains( source, QStringLiteral( "return QsciScintilla::event( e );" ) );
  requireNotContains( source, QStringLiteral( "bool QgsCodeEditor::event( QEvent * )\n{\n  return false;\n}" ) );
  requireContains( source, QStringLiteral( "return QgsExpression::checkExpression( expression(), &context, expressionError ? *expressionError : temp );" ) );
  requireNotContains( source, QStringLiteral( "Expression validation is unavailable in this trimmed build" ) );
  requireContains( source, QStringLiteral( "expression.prepare( &context );" ) );
}

TEST_CASE( "W5-16 3d symbol dialog and relation editor guard null inputs [R1-gui-P3-198][R1-gui-P3-199]", "[gui][w5_16][contract]" )
{
  const QString symbol = readRepoText( QStringLiteral( "src/gui/qgs3dsymbolwidget.cpp" ) );
  requireContains( symbol, QStringLiteral( "if ( symbol )" ) );

  const QString relation = readRepoText( QStringLiteral( "src/gui/qgsabstractrelationeditorwidget.cpp" ) );
  requireContains( relation, QStringLiteral( "QgsVectorLayer *referencedLayer = mRelation.referencedLayer();" ) );
  requireContains( relation, QStringLiteral( "if ( !referencedLayer )\n    return;" ) );
  requireNotContains( relation, QStringLiteral( "mRelation.referencedLayer()->getFeatures( QgsFeatureRequest().setFilterFids( fids ) )" ) );
}

TEST_CASE( "W5-16 add attribute dialog validates the trimmed name and drops the dead constructor [R1-gui-P3-195][R1-gui-P3-192]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsaddattrdialog.cpp" ) );
  requireContains( source, QStringLiteral( "if ( newName.isEmpty() )" ) );

  const QString header = readRepoText( QStringLiteral( "src/gui/qgsaddattrdialog.h" ) );
  requireNotContains( header, QStringLiteral( "std::list<QString>" ) );
}

TEST_CASE( "W5-16 advanced digitizing canvas item uses std::isnan guards [R1-gui-P3-191]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsadvanceddigitizingcanvasitem.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !std::isnan( coordinateExtension ) )" ) );
  requireNotContains( source, QStringLiteral( "coordinateExtension != std::numeric_limits<double>::quiet_NaN()" ) );
}

TEST_CASE( "W5-16 construction guides deferral returns early and project clear recreates the layer [R1-gui-P3-190][R1-gui-P3-196]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsadvanceddigitizingdockwidget.cpp" ) );
  requireContains( source, QStringLiteral( "mDeferredUpdateConstructionGuidesCrs = true;\n    return;" ) );
  requireContains( source, QStringLiteral( "mConstructionGuideLine.clear();\n    resetConstructionGuides();" ) );
  requireNotContains( source, QStringLiteral( "mConstructionGuidesLayer.reset(); }" ) );
}

TEST_CASE( "W5-16 bearing conversion has no dead branch and constraint widgets are parented [R1-gui-P3-193][R1-gui-P3-197]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsadvanceddigitizingdockwidget.cpp" ) );
  requireContains( source, QStringLiteral( "bearing = bearing <= 90.0 ? 90.0 - bearing : 450.0 - bearing;" ) );
  requireNotContains( source, QStringLiteral( "270.0 - bearing" ) );
  requireContains( source, QStringLiteral( "std::make_unique<CadConstraint>( new QLineEdit( this ), new QToolButton( this ) )" ) );
  requireNotContains( source, QStringLiteral( "new QLineEdit(), new QToolButton()" ) );
}

TEST_CASE( "W5-16 circle 2 distance tooltip and aggregate list repopulation [R1-gui-P3-189][R1-gui-P3-194]", "[gui][w5_16][contract]" )
{
  const QString tools = readRepoText( QStringLiteral( "src/gui/qgsadvanceddigitizingtools.cpp" ) );
  requireContains( tools, QStringLiteral( "mCircle2Distance = new QgsDoubleSpinBox( toolWidget );\n  mCircle2Distance->setToolTip( tr( \"Distance\" ) );" ) );

  const QString aggregate = readRepoText( QStringLiteral( "src/gui/qgsaggregatetoolbutton.cpp" ) );
  requireContains( aggregate, QStringLiteral( "mAvailableAggregates.clear();" ) );
}

TEST_CASE( "W5-16 attribute form connections are unique and debug arg nesting is fixed [R1-gui-P3-204][R1-gui-P3-208]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsattributeform.cpp" ) );
  requireContains( source, QStringLiteral( "connect( mLayer, &QgsVectorLayer::beforeModifiedCheck, this, &QgsAttributeForm::save, Qt::UniqueConnection );" ) );
  requireContains( source, QStringLiteral( "connect( mLayer, &QgsVectorLayer::editingStarted, this, &QgsAttributeForm::synchronizeState, Qt::UniqueConnection );" ) );
  requireContains( source, QStringLiteral( "connect( mLayer, &QgsVectorLayer::editingStopped, this, &QgsAttributeForm::resetValues, Qt::UniqueConnection );" ) );
  requireContains( source, QStringLiteral( ".arg( newValue.toString() ).arg( idx )" ) );
  requireNotContains( source, QStringLiteral( ".arg( ( newValue.toString() ).arg( idx ) )" ) );
}

TEST_CASE( "W5-16 attribute form dead attribute slots are removed [R1-gui-P3-209]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsattributeform.cpp" ) );
  requireNotContains( source, QStringLiteral( "QgsAttributeForm::onAttributeAdded" ) );
  requireNotContains( source, QStringLiteral( "QgsAttributeForm::onAttributeDeleted" ) );

  const QString header = readRepoText( QStringLiteral( "src/gui/qgsattributeform.h" ) );
  requireNotContains( header, QStringLiteral( "onAttributeAdded" ) );
  requireNotContains( header, QStringLiteral( "onAttributeDeleted" ) );
}

TEST_CASE( "W5-16 preview clears row zero and browser properties guard a null widget [R1-gui-P3-202][R1-gui-P3-201]", "[gui][w5_16][contract]" )
{
  const QString preview = readRepoText( QStringLiteral( "src/gui/qgsattributetypeloaddialog.cpp" ) );
  requireContains( preview, QStringLiteral( "for ( int i = previewTableWidget->rowCount() - 1; i >= 0; i-- )" ) );

  const QString props = readRepoText( QStringLiteral( "src/gui/qgsbrowserdockwidget_p.cpp" ) );
  requireContains( props, QStringLiteral( "if ( mPropertiesWidget )\n    mLayout->addWidget( mPropertiesWidget );" ) );
}

TEST_CASE( "W5-16 browser tree view guards a null browser model [R1-gui-P3-203]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsbrowsertreeview.cpp" ) );
  requireContains( source, QStringLiteral( "if ( expandIndex.isValid() && browserModel() )" ) );
  requireContains( source, QStringLiteral( "if ( browserModel() && ( mExpandPaths.contains( childPath )" ) );
}

TEST_CASE( "W5-16 browser context menus are deleted on close [R1-gui-P3-200]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsbrowserwidget.cpp" ) );
  requireContains( source, QStringLiteral( "menu->setAttribute( Qt::WA_DeleteOnClose );" ) );
}

TEST_CASE( "W5-16 character selector always reports the outcome flag [R1-gui-P3-206]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscharacterselectordialog.cpp" ) );
  requireContains( source, QStringLiteral( "*gotChar = ( res == QDialog::Accepted ) && !mChar.isNull();" ) );
}

TEST_CASE( "W5-16 checkable combo box tolerates foreign models [R1-gui-P3-207]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscheckablecombobox.cpp" ) );
  requireContains( source, QStringLiteral( "QStandardItem *item = myModel ? myModel->itemFromIndex( index ) : nullptr;" ) );
  requireContains( source, QStringLiteral( "if ( item )" ) );
}

TEST_CASE( "W5-16 color dialog is always deleted after use [R1-gui-P3-205]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolordialog.cpp" ) );
  requireContains( source, QStringLiteral( "    delete dialog;\n    return result;" ) );
  requireNotContains( source, QStringLiteral( "if ( !parent )\n    {\n      delete dialog;\n    }" ) );
}

TEST_CASE( "W5-16 color ramp legend widget has no redundant return [R1-gui-P3-224]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorramplegendnodewidget.cpp" ) );
  requireNotContains( source, QStringLiteral( "openPanel( widget );\n  return;" ) );
}

TEST_CASE( "W5-16 color scheme model validates row ranges [R1-gui-P3-226]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorschemelist.cpp" ) );
  requireContains( source, QStringLiteral( "if ( row < 0 || count < 1 || row + count > mColors.count() )" ) );
  requireContains( source, QStringLiteral( "if ( row < 0 || count < 1 || row > mColors.count() )" ) );
}

TEST_CASE( "W5-16 color swatch grid guards focus box bounds and null schemes [R1-gui-P3-210][R1-gui-P3-211]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorswatchgrid.cpp" ) );
  requireContains( source, QStringLiteral( "if ( mCurrentFocusBox >= 0 && mCurrentFocusBox < mColors.length() )" ) );
  requireContains( source, QStringLiteral( "mColors = mScheme ? mScheme->fetchColors( mContext, mBaseColor ) : QgsNamedColorList();" ) );
  requireContains( source, QStringLiteral( "mScheme ? mScheme->schemeName() : QString()" ) );
}

TEST_CASE( "W5-16 color widgets normalize by width and forward release events correctly [R1-gui-P3-212][R1-gui-P3-213]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorwidgets.cpp" ) );
  requireContains( source, QStringLiteral( "colorComponentValue = static_cast<float>( x ) / static_cast<float>( maxValueX );" ) );
  requireNotContains( source, QStringLiteral( "colorComponentValue = static_cast<float>( x ) / static_cast<float>( maxValueY );" ) );

  const int releasePos = source.indexOf( QStringLiteral( "void QgsColorRampWidget::mouseReleaseEvent" ) );
  REQUIRE( releasePos >= 0 );
  const QString releaseBody = source.mid( releasePos, 500 );
  requireContains( releaseBody, QStringLiteral( "QgsColorWidget::mouseReleaseEvent( event );" ) );
  requireNotContains( releaseBody, QStringLiteral( "QgsColorWidget::mousePressEvent( event );" ) );
}

TEST_CASE( "W5-16 color slider maximum uses the normalized range and clamp is bounded [R1-gui-P3-214][R1-gui-P3-215]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorwidgets.cpp" ) );
  requireContains( source, QStringLiteral( "mSpinBox->setMaximum( convertRealToDisplay( 1.f ) );" ) );
  requireNotContains( source, QStringLiteral( "convertRealToDisplay( static_cast<float>( componentRange() ) )" ) );
  requireContains( source, QStringLiteral( "if ( range <= 0 )" ) );
  requireNotContains( source, QStringLiteral( "std::clamp( newValue, 0, componentRange( component ) )" ) );
}

TEST_CASE( "W5-16 color wheel resize guards a null parent widget [R1-gui-P3-216]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscolorwidgets.cpp" ) );
  requireContains( source, QStringLiteral( "if ( QWidget *parent = parentWidget() )" ) );
  requireNotContains( source, QStringLiteral( "parentWidget()->size().width()" ) );
}

TEST_CASE( "W5-16 shortcuts dialog has no leftover french debug comment [R1-gui-P3-222]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsconfigureshortcutsdialog.cpp" ) );
  requireNotContains( source, QStringLiteral( "Vérifier nommage des boutons" ) );
}

TEST_CASE( "W5-16 curve editor waits for the gatherer thread and guards empty histograms [R1-gui-P3-217][R1-gui-P3-225]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgscurveeditorwidget.cpp" ) );
  requireContains( source, QStringLiteral( "mGatherer->stop();\n      mGatherer->wait();" ) );
  requireNotContains( source, QStringLiteral( "while ( mGatherer->isRunning() )" ) );
  requireNotContains( source, QStringLiteral( "QCoreApplication::processEvents();" ) );
  requireContains( source, QStringLiteral( "if ( counts.isEmpty() )\n    return;" ) );
  requireContains( source, QStringLiteral( "const double binValue = max > 0 ? counts.at( bin ) / max : 0.0;" ) );
}

TEST_CASE( "W5-16 data item export handlers share one null-safe implementation [R1-gui-P3-218][R1-gui-P3-223]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdataitemguiproviderutils.cpp" ) );
  requireContains( source, QStringLiteral( "void startVectorLayerExportTask(" ) );
  // both public entry points delegate to the shared helper
  REQUIRE( source.count( QStringLiteral( "startVectorLayerExportTask( dialog, std::move( exportTask )" ) ) == 2 );
  // the pushError lambda bails out when there is no message bar
  requireContains( source, QStringLiteral( "if ( !messageBar )\n      return;" ) );
  // success is reported through the bar only when one exists
  requireContains( source, QStringLiteral( "if ( context.messageBar() )\n        context.messageBar()->pushSuccess" ) );
  // no unguarded message bar dereference remains
  requireNotContains( source, QStringLiteral( "context.messageBar()->pushWidget" ) );
}

TEST_CASE( "W5-16 db import dialog drops dead connection and logs exporter failures [R1-gui-P3-219][R1-gui-P3-220]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdbimportvectorlayerdialog.cpp" ) );
  requireNotContains( source, QStringLiteral( "schemeComboConn" ) );
  requireContains( source, QStringLiteral( "QgsDebugError( u\"Could not create vector layer exporter destination URI: %1\"_s.arg( e.what() ) );" ) );
}

TEST_CASE( "W5-16 db query history stores the new entry before rebuilding nodes [R1-gui-P3-221]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdbqueryhistoryprovider.cpp" ) );
  requireContains( source, QStringLiteral( "mEntry = entry;" ) );
}

TEST_CASE( "W5-16 decorated scroll bar guards a zero line height [R1-gui-P3-230]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdecoratedscrollbar.cpp" ) );
  requireContains( source, QStringLiteral( "if ( lineHeight <= 0 )\n    return;" ) );
}

TEST_CASE( "W5-16 detailed item data and widget drop dead members [R1-gui-P3-231][R1-gui-P3-232]", "[gui][w5_16][contract]" )
{
  const QString dataHeader = readRepoText( QStringLiteral( "src/gui/qgsdetaileditemdata.h" ) );
  requireNotContains( dataHeader, QStringLiteral( "mLibraryName" ) );

  const QString widgetHeader = readRepoText( QStringLiteral( "src/gui/qgsdetaileditemwidget.h" ) );
  requireNotContains( widgetHeader, QStringLiteral( "QgsDetailedItemData mData" ) );
}

TEST_CASE( "W5-16 detailed item delegate drops no-op font sizing and dead code [R1-gui-P3-240]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsdetaileditemdelegate.cpp" ) );
  requireNotContains( source, QStringLiteral( "setPointSize( myTitleFont.pointSize() )" ) );
  requireNotContains( source, QStringLiteral( "#if 0" ) );
}

TEST_CASE( "W5-16 expression builder import aborts when the file cannot be opened [R1-gui-P3-235]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsexpressionbuilderwidget.cpp" ) );
  requireNotContains( source, QStringLiteral( "QTextStream jsonStream" ) );
  const QString marker = QStringLiteral( "if ( !jsonFile.open( QFile::ReadOnly ) )" );
  const int pos = source.indexOf( marker );
  REQUIRE( pos >= 0 );
  requireContains( source.mid( pos, 400 ), QStringLiteral( "return;" ) );
}

TEST_CASE( "W5-16 expression highlighter escapes field names in regex patterns [R1-gui-P3-233]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsexpressionhighlighter.cpp" ) );
  requireContains( source, QStringLiteral( "QRegularExpression( \"\\\\b\" + QRegularExpression::escape( field ) + \"\\\\b\" )" ) );
  requireNotContains( source, QStringLiteral( "QRegularExpression( \"\\\\b\" + field + \"\\\\b\" )" ) );
}

TEST_CASE( "W5-16 expression preview guards an unassigned custom generator [R1-gui-P3-234]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsexpressionpreviewwidget.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !mCustomPreviewGeneratorFunction )\n    return;" ) );
}

TEST_CASE( "W5-16 extent widget layout submenus are parented and cleaned up and no duplicate visibility call remains [R1-gui-P3-228][R1-gui-P3-236]", "[gui][w5_16][contract]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/qgsextentwidget.cpp" ) );
  requireContains( source, QStringLiteral( "new QMenu( layout->name(), mLayoutMenu )" ) );
  requireNotContains( source, QStringLiteral( "new QMenu( layout->name(), mMenu )" ) );
  requireContains( source, QStringLiteral( "qDeleteAll( orphanedSubMenus );" ) );
  requireContains( source, QStringLiteral( "new QAction( tr( \"%1\" ).arg( map->displayName() ), layoutMenu )" ) );
  // the duplicated consecutive statement is gone (the constructor's own
  // initial setVisible( false ) is a separate, legitimate use)
  requireNotContains( source, QStringLiteral( "mUseCanvasExtentAction->setVisible( false );\n    mUseCanvasExtentAction->setVisible( false );" ) );
}
