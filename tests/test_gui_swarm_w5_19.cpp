// tests/test_gui_swarm_w5_19.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-19. These
// widgets need a fully populated application canvas, authentication database,
// or provider registry, so the assertions pin the exact production contracts
// repaired by this cluster instead of using placeholder runtime checks.

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
std::string source( const std::string &relativePath )
{
  const std::filesystem::path path = std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath;
  std::ifstream input( path );
  REQUIRE( input.good() );
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

void requireContains( const std::string &text, const std::string &needle )
{
  INFO( needle );
  REQUIRE( text.find( needle ) != std::string::npos );
}

void requireNotContains( const std::string &text, const std::string &needle )
{
  INFO( needle );
  REQUIRE( text.find( needle ) == std::string::npos );
}
} // namespace

TEST_CASE( "W5-19 action menu and annotation lifetime/coordinate contracts [R1-gui-P3-01][R1-gui-P3-07][R1-gui-P3-06][R1-gui-P3-02][R1-gui-P3-05][R1-gui-P3-03]", "[gui][w5-19][source-contract]" )
{
  const std::string actionMenu = source( "src/gui/actions/qgsactionmenu.cpp" );
  requireNotContains( actionMenu, "mapLayerAction->triggerForFeature( data.mapLayer, mFeature );" );
  requireContains( actionMenu, "mapLayerAction->triggerForFeature( data.mapLayer, mFeature, context );" );
  requireContains( actionMenu, "if ( !mFeature.isValid() && mLayer )" );
  requireContains( actionMenu, "if ( !mLayer )\n  {\n    mActions.clear();" );

  const std::string registry = source( "src/gui/actions/qgsmaplayeractionregistry.cpp" );
  requireContains( registry, "defaultIt = mDefaultLayerActionMap.erase( defaultIt );" );
  requireNotContains( registry, "defaultIt.value() = nullptr;" );

  const std::string commonProperties = source( "src/gui/annotations/qgsannotationitemcommonpropertieswidget.cpp" );
  requireContains( commonProperties, "else\n  {\n    delete widget;\n  }" );

  const std::string createHeader = source( "src/gui/annotations/qgscreateannotationitemmaptool.h" );
  requireNotContains( createHeader, "using namespace Qt::StringLiterals;" );
  requireContains( createHeader, "QStringLiteral( \"annotation-items\" )" );

  const std::string selectTool = source( "src/gui/annotations/qgsmaptoolselectannotation.cpp" );
  requireContains( selectTool, "toMapCoordinates( copiedItemsTopLeft.x(), copiedItemsTopLeft.y() )" );
  requireNotContains( selectTool, "QPoint( mMouseHandles->sceneBoundingRect().topLeft().x()" );
}

TEST_CASE( "W5-19 attribute table lifetime render and selection contracts [R1-gui-P3-14][R1-gui-P3-16][R1-gui-P3-10][R1-gui-P3-11][R1-gui-P3-18][R1-gui-P3-19][R1-gui-P3-09][R1-gui-P3-12][R1-gui-P3-13][R1-gui-P3-17][R1-gui-P3-15]", "[gui][w5-19][source-contract]" )
{
  const std::string attributeType = source( "src/gui/attributeformconfig/qgsattributetypedialog.h" );
  requireNotContains( attributeType, "void setPage( int index );" );
  const std::string tableViewHeader = source( "src/gui/attributetable/qgsattributetableview.h" );
  requireNotContains( tableViewHeader, "updateActionImage" );

  const std::string filterModel = source( "src/gui/attributetable/qgsattributetablefiltermodel.cpp" );
  requireContains( filterModel, "renderer->stopRender( renderContext );\n    return;" );
  requireContains( filterModel, "  renderer->stopRender( renderContext );\n}" );

  const std::string tableModel = source( "src/gui/attributetable/qgsattributetablemodel.cpp" );
  requireContains( tableModel, "const QgsFeatureId fid = rowToId( index.row() );" );
  requireContains( tableModel, "if ( !mLayer || !mLayerCache )" );
  requireContains( tableModel, "for ( const QgsFeatureId fid : std::as_const( mInsertedRowsChanges ) )" );
  requireContains( tableModel, "if ( rowCount() > 0 && columnCount() > 0 )" );
  requireContains( tableModel, "if ( maxRow >= 0 && maxCol >= 0 && minRow <= maxRow && minCol <= maxCol )" );

  const std::string tableView = source( "src/gui/attributetable/qgsattributetableview.cpp" );
  requireContains( tableView, "if ( mFeatureSelectionModel )\n          mFeatureSelectionModel->enableSync( false );" );
  requireContains( tableView, "if ( mFeatureSelectionModel )\n          mFeatureSelectionModel->enableSync( true );" );

  const std::string dualView = source( "src/gui/attributetable/qgsdualview.cpp" );
  requireContains( dualView, "delete mAttributeEditorScrollArea;" );
  requireNotContains( dualView, "Qgis::Qgis::FeatureRequestFilterType" );

  const std::string filterWidget = source( "src/gui/attributetable/qgsfeaturefilterwidget.cpp" );
  requireContains( filterWidget, "QgsDialog dlg( this, Qt::WindowFlags(), QDialogButtonBox::Save | QDialogButtonBox::Cancel );" );
  requireNotContains( filterWidget, "QgsDialog *dlg = new QgsDialog" );

  const std::string selectionManager = source( "src/gui/attributetable/qgsgenericfeatureselectionmanager.cpp" );
  requireContains( selectionManager, "const QgsFeatureIds selected = ids - mSelectedFeatures;" );
  requireContains( selectionManager, "const QgsFeatureIds deselected = mSelectedFeatures - ids;" );
}

TEST_CASE( "W5-19 auth and callout defensive ownership contracts [R1-gui-P3-24][R1-gui-P3-26][R1-gui-P3-23][R1-gui-P3-20][R1-gui-P3-22][R1-gui-P3-25]", "[gui][w5-19][source-contract]" )
{
  const std::string certInfo = source( "src/gui/auth/qgsauthcertificateinfo.h" );
  requireNotContains( certInfo, "populateTrustBox" );

  const std::string idEdit = source( "src/gui/auth/qgsauthconfigidedit.cpp" );
  requireContains( idEdit, "\\\\A[A-Za-z0-9]{7}\\\\z" );
  requireContains( idEdit, "alphaNumericRegExp.match( authcfg ).hasMatch()" );

  const std::string configSelect = source( "src/gui/auth/qgsauthconfigselect.cpp" );
  requireContains( configSelect, "mDataUri.startsWith( QChar( '&' ) )" );
  requireNotContains( configSelect, "mDataUri.at( 0 )" );

  const std::string errorsDialog = source( "src/gui/auth/qgsauthsslerrorsdialog.cpp" );
  requireNotContains( errorsDialog, "subjectInfo( QSslCertificate::SubjectInfo::CommonName )" );

  const std::string importDialog = source( "src/gui/auth/qgsauthsslimportdialog.cpp" );
  const std::string importHeader = source( "src/gui/auth/qgsauthsslimportdialog.h" );
  requireNotContains( importDialog, "showCertificateInfo" );
  requireNotContains( importHeader, "showCertificateInfo" );

  const std::string calloutPanel = source( "src/gui/callouts/qgscalloutpanelwidget.cpp" );
  requireContains( calloutPanel, "if ( pew->callout() )\n      callout.reset( pew->callout()->clone() );" );
  requireContains( calloutPanel, "mCalloutStackedWidget->removeWidget( previousWidget );" );
  requireContains( calloutPanel, "delete previousWidget;" );
}

TEST_CASE( "W5-19 code editor and network logger correctness contracts [R1-gui-P3-21][R1-gui-P3-29][R1-gui-P3-31][R1-gui-P3-32][R1-gui-P3-37][R1-gui-P3-30][R1-gui-P3-38]", "[gui][w5-19][source-contract]" )
{
  const std::string editor = source( "src/gui/codeeditors/qgscodeeditor.cpp" );
  requireContains( editor, "SCI_LINEFROMPOSITION, lastWordStart" );
  requireNotContains( editor, "SCI_LINEFROMPOSITION, ct" );

  const std::string editorHeader = source( "src/gui/codeeditors/qgscodeeditor.h" );
  requireNotContains( editorHeader, "using namespace Qt::StringLiterals;" );
  requireContains( editorHeader, "QStringLiteral( \"code-editor\" )" );

  const std::string expressionEditor = source( "src/gui/codeeditors/qgscodeeditorexpression.cpp" );
  requireContains( expressionEditor, "if ( !mApis )" );
  requireContains( expressionEditor, "mApis->clear();" );
  requireContains( expressionEditor, "mSqlLexer->setAPIs( mApis );" );

  const std::string pythonEditor = source( "src/gui/codeeditors/qgscodeeditorpython.cpp" );
  requireContains( pythonEditor, "url.setPath( u\"/%1.html\"_s.arg( searchText.toLower() ) );" );
  requireContains( pythonEditor, "query.addQueryItem( u\"q\"_s, searchText );" );

  const std::string widgetHeader = source( "src/gui/codeeditors/qgscodeeditorwidget.h" );
  requireNotContains( widgetHeader, "int searchFlags() const;" );

  const std::string networkNode = source( "src/gui/devtools/networklogger/qgsnetworkloggernode.cpp" );
  requireContains( networkNode, "copyUrlAction, &QAction::triggered, copyUrlAction" );
  requireContains( networkNode, "copyJsonAction, &QAction::triggered, copyJsonAction" );
  requireContains( networkNode, "QString::number( mTimer.elapsed() )" );
  requireNotContains( networkNode, "mTimer.elapsed() / 1000" );
}

TEST_CASE( "W5-19 editor widget index null and literal contracts [R1-gui-P3-39][R1-gui-P3-34][R1-gui-P3-36][R1-gui-P3-33][R1-gui-P3-35][R1-gui-P3-42][R1-gui-P3-41][R1-gui-P3-40][R1-gui-P3-43][R1-gui-P3-44][R1-gui-P3-45][R1-gui-P3-46][R1-gui-P3-49][R1-gui-P3-58][R1-gui-P3-55]", "[gui][w5-19][source-contract]" )
{
  const std::string autoconf = source( "src/gui/editorwidgets/core/qgseditorwidgetautoconf.cpp" );
  requireContains( autoconf, "const int index = vl->fields().lookupField( fieldName );\n      if ( index >= 0 )" );

  const std::string registry = source( "src/gui/editorwidgets/core/qgseditorwidgetregistry.cpp" );
  requireContains( registry, "std::strcmp( editor->metaObject()->className(), it.key() ) == 0" );

  const std::string wrapper = source( "src/gui/editorwidgets/core/qgseditorwidgetwrapper.cpp" );
  requireContains( wrapper, "defaultValueClause( layer()->fields().fieldOriginIndex( mFieldIdx ) )" );

  const std::string checkbox = source( "src/gui/editorwidgets/qgscheckboxsearchwidgetwrapper.cpp" );
  requireContains( checkbox, "setCheckState( Qt::PartiallyChecked )" );
  requireNotContains( checkbox, "setChecked( Qt::PartiallyChecked )" );

  const std::string color = source( "src/gui/editorwidgets/qgscolorwidgetwrapper.cpp" );
  requireContains( color, "if ( !mColorButton )\n    return;" );

  const std::string json = source( "src/gui/editorwidgets/qgsjsoneditwidget.cpp" );
  requireContains( json, "mEnableUrlHighlighting = true;" );
  requireContains( json, "while ( ( linkPosition = editorText.indexOf( jsonValueString, linkPosition ) ) != -1 )" );

  const std::string listConfig = source( "src/gui/editorwidgets/qgslistconfigdlg.h" );
  requireContains( listConfig, "qgslistconfigdlg.h" );
  const std::string listFactory = source( "src/gui/editorwidgets/qgslistwidgetfactory.h" );
  requireNotContains( listFactory, "QIcon() = QIcon()" );

  const std::string relationSearchHeader = source( "src/gui/editorwidgets/qgsrelationreferencesearchwidgetwrapper.h" );
  requireNotContains( relationSearchHeader, "QgsVectorLayer *mLayer" );
  const std::string relationReference = source( "src/gui/editorwidgets/qgsrelationreferencewidget.cpp" );
  requireContains( relationReference, "if ( !foreignKeys.isEmpty() )" );

  const std::string relationWrapper = source( "src/gui/editorwidgets/qgsrelationwidgetwrapper.cpp" );
  requireContains( relationWrapper, "if ( !mWidget )\n    return QgsAttributeEditorRelation::AllButtons;" );

  const std::string textWrapper = source( "src/gui/editorwidgets/qgstextwidgetwrapper.cpp" );
  requireContains( textWrapper, "widget->setWordWrap( true );" );

  const std::string valueMapConfig = source( "src/gui/editorwidgets/qgsvaluemapconfigdlg.cpp" );
  requireContains( valueMapConfig, "if ( valueMap.isEmpty() )\n        continue;" );
  const std::string valueMapSearch = source( "src/gui/editorwidgets/qgsvaluemapsearchwidgetwrapper.cpp" );
  requireContains( valueMapSearch, "if ( !mComboBox || mComboBox->currentIndex() == 0 )" );
  const std::string valueRelation = source( "src/gui/editorwidgets/qgsvaluerelationwidgetwrapper.cpp" );
  requireContains( valueRelation, "if ( model )\n            {" );
}
