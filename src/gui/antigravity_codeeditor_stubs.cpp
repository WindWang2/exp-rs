// ANTIGRAVITY: Minimal stub implementations for removed codeeditor classes.
// These exist only to satisfy qgsgui.cpp's use of QgsCodeEditorColorSchemeRegistry
// and to provide MOC key-function stubs + vtable/typeinfo for QgsCodeEditor subclasses.
// Without these stubs, ASAN builds fail with:
//   symbol lookup error: undefined symbol: _ZTI13QgsCodeEditor
//   symbol lookup error: undefined symbol: _ZN13QgsCodeEditor5eventEP6QEvent
#include "codeeditors/qgscodeeditorcolorscheme.h"
#include "codeeditors/qgscodeeditorcolorschemeregistry.h"
#include "codeeditors/qgscodeeditor.h"
#include "codeeditors/qgscodeeditorsql.h"
#include "codeeditors/qgscodeeditorexpression.h"
#include "codeeditors/qgscodeeditorhtml.h"
#include "codeeditors/qgscodeeditorjson.h"
#include "codeeditors/qgscodeeditorpython.h"
// ANTIGRAVITY: the settings entries defined below mirror the real entries of the
// removed upstream TUs (see codeeditors/qgscodeeditorpython.cpp, qgshistogramwidget.cpp,
// qgsgradientcolorrampdialog.cpp, qgsqueryresultwidget.cpp) — they must be real
// QgsSettingsEntry instances, not nullptr, so the keys stay registered in
// QgsSettingsTree and any dereference cannot segfault.
#include "qgssettingstree.h"
#include "qgssettingsentryimpl.h"
#include "qgssettingsentryenumflag.h"

using namespace Qt::StringLiterals;

QgsCodeEditorColorScheme::QgsCodeEditorColorScheme(const QString &id, const QString &name)
    : mId(id), mThemeName(name) {}

QColor QgsCodeEditorColorScheme::color(ColorRole) const { return QColor(); }
void QgsCodeEditorColorScheme::setColor(ColorRole, const QColor &) {}
void QgsCodeEditorColorScheme::setColors(const QMap<ColorRole, QColor> &) {}

QgsCodeEditorColorSchemeRegistry::QgsCodeEditorColorSchemeRegistry() = default;
bool QgsCodeEditorColorSchemeRegistry::addColorScheme(const QgsCodeEditorColorScheme &) { return false; }
bool QgsCodeEditorColorSchemeRegistry::removeColorScheme(const QString &) { return false; }
QStringList QgsCodeEditorColorSchemeRegistry::schemes() const { return {}; }
QgsCodeEditorColorScheme QgsCodeEditorColorSchemeRegistry::scheme(const QString &) const { return {}; }

// Constructors: must properly initialize QObject chain so that setupUi() can call
// setObjectName() on code editor widgets without crashing. The base class chain is:
// QgsCodeEditorSQL -> QgsCodeEditor -> QsciScintilla -> QsciScintillaBase -> QAbstractScrollArea
QgsCodeEditor::QgsCodeEditor( QWidget *parent, const QString &title, bool folding, bool margin, QgsCodeEditor::Flags flags, QgsCodeEditor::Mode mode )
  : QsciScintilla( parent )
  , mWidgetTitle( title )
  , mMargin( margin )
  , mFlags( flags )
  , mMode( mode )
{
  Q_UNUSED( folding )
}

QFont QgsCodeEditor::getMonospaceFont()
{
  QFont font( QStringLiteral( "monospace" ) );
  font.setStyleHint( QFont::Monospace );
  return font;
}

QgsCodeEditorSQL::QgsCodeEditorSQL( QWidget *parent )
  : QgsCodeEditor( parent )
{
}

QgsCodeEditorExpression::QgsCodeEditorExpression( QWidget *parent )
  : QgsCodeEditor( parent )
{
}

QgsCodeEditorHTML::QgsCodeEditorHTML( QWidget *parent )
  : QgsCodeEditor( parent )
{
}

// MOC key-function stubs: QgsCodeEditor has Q_OBJECT but its headers are removed
// from the target to prevent AUTOMOC. Forward to QsciScintilla which has full real MOC.
const QMetaObject QgsCodeEditor::staticMetaObject = QsciScintilla::staticMetaObject;
const QMetaObject QgsCodeEditorExpression::staticMetaObject = QsciScintilla::staticMetaObject;
const QMetaObject QgsCodeEditorHTML::staticMetaObject = QsciScintilla::staticMetaObject;
const QMetaObject QgsCodeEditorJson::staticMetaObject = QsciScintilla::staticMetaObject;
const QMetaObject QgsCodeEditorPython::staticMetaObject = QsciScintilla::staticMetaObject;
const QMetaObject QgsCodeEditorSQL::staticMetaObject = QsciScintilla::staticMetaObject;

// ANTIGRAVITY: real entries mirroring upstream codeeditors/qgscodeeditorpython.cpp
// (nullptr statics would segfault on dereference and drop the keys from QgsSettingsTree)
const QgsSettingsEntryString *QgsCodeEditorPython::settingCodeFormatter = new QgsSettingsEntryString( u"formatter"_s, sTreePythonCodeEditor, u"autopep8"_s, u"Python code autoformatter"_s );
const QgsSettingsEntryInteger *QgsCodeEditorPython::settingMaxLineLength = new QgsSettingsEntryInteger( u"max-line-length"_s, sTreePythonCodeEditor, 80, u"Maximum line length"_s );
const QgsSettingsEntryBool *QgsCodeEditorPython::settingSortImports = new QgsSettingsEntryBool( u"sort-imports"_s, sTreePythonCodeEditor, true, u"Whether imports should be sorted when auto-formatting code"_s );
const QgsSettingsEntryInteger *QgsCodeEditorPython::settingAutopep8Level = new QgsSettingsEntryInteger( u"autopep8-level"_s, sTreePythonCodeEditor, 1, u"Autopep8 aggressive level"_s );
const QgsSettingsEntryBool *QgsCodeEditorPython::settingBlackNormalizeQuotes = new QgsSettingsEntryBool( u"black-normalize-quotes"_s, sTreePythonCodeEditor, true, u"Whether quotes should be normalized when auto-formatting code using black"_s );
const QgsSettingsEntryString *QgsCodeEditorPython::settingExternalPythonEditorCommand = new QgsSettingsEntryString( u"external-editor"_s, sTreePythonCodeEditor, QString(), u"Command to launch an external Python code editor. Use the token <file> to insert the filename, <line> to insert line number, and <col> to insert the column number."_s );
const QgsSettingsEntryEnumFlag<Qgis::DocumentationBrowser> *QgsCodeEditorPython::settingContextHelpBrowser = new QgsSettingsEntryEnumFlag<Qgis::DocumentationBrowser>( u"context-help-browser"_s, sTreePythonCodeEditor, Qgis::DocumentationBrowser::DeveloperToolsPanel, u"Web browser used to display the api documentation"_s );

QgsCodeInterpreter::~QgsCodeInterpreter() = default;

// MOC key-function stubs:
const QMetaObject *QgsCodeEditor::metaObject() const
{
  return &QsciScintilla::staticMetaObject;
}
void *QgsCodeEditor::qt_metacast( const char *c )
{
  return QsciScintilla::qt_metacast( c );
}
int QgsCodeEditor::qt_metacall( QMetaObject::Call c, int id, void **a )
{
  return QsciScintilla::qt_metacall( c, id, a );
}
bool QgsCodeEditor::event( QEvent *e )
{
  // ANTIGRAVITY: forward to the real base implementation — swallowing every
  // event here (the previous stub returned false unconditionally) meant input
  // method, shortcut-override and focus events never reached the editor.
  return QsciScintilla::event( e );
}
Qgis::ScriptLanguage QgsCodeEditor::language() const
{
  return Qgis::ScriptLanguage::Unknown;
}
Qgis::ScriptLanguageCapabilities QgsCodeEditor::languageCapabilities() const
{
  return Qgis::ScriptLanguageCapabilities();
}
void QgsCodeEditor::initializeLexer() {}
void QgsCodeEditor::populateContextMenu( QMenu * ) {}
QString QgsCodeEditor::reformatCodeString( const QString &s ) { return s; }
void QgsCodeEditor::showMessage( const QString &, const QString &, Qgis::MessageLevel ) {}
void QgsCodeEditor::moveCursorToStart() {}
void QgsCodeEditor::moveCursorToEnd() {}
bool QgsCodeEditor::checkSyntax() { return false; }
void QgsCodeEditor::toggleComment() {}
bool QgsCodeEditor::eventFilter( QObject *, QEvent * ) { return false; }
void QgsCodeEditor::focusOutEvent( QFocusEvent * ) {}
void QgsCodeEditor::keyPressEvent( QKeyEvent * ) {}
void QgsCodeEditor::contextMenuEvent( QContextMenuEvent * ) {}
void QgsCodeEditor::callTip() {}
void QgsCodeEditor::setText( const QString &text ) { QsciScintilla::setText( text ); }
void QgsCodeEditor::insertText( const QString & ) {}
void QgsCodeEditor::setLineNumbersVisible( bool ) {}
void QgsCodeEditor::setLinearSelection( int, int ) {}
int QgsCodeEditor::selectionStart() const { return 0; }
int QgsCodeEditor::selectionEnd() const { return 0; }

// QgsCodeEditorSQL MOC key-function stubs
const QMetaObject *QgsCodeEditorSQL::metaObject() const
{
  return &QsciScintilla::staticMetaObject;
}
void *QgsCodeEditorSQL::qt_metacast( const char *c )
{
  return QsciScintilla::qt_metacast( c );
}
int QgsCodeEditorSQL::qt_metacall( QMetaObject::Call c, int id, void **a )
{
  return QsciScintilla::qt_metacall( c, id, a );
}
Qgis::ScriptLanguage QgsCodeEditorSQL::language() const
{
  return Qgis::ScriptLanguage::Sql;
}
void QgsCodeEditorSQL::initializeLexer() {}
QgsCodeEditorSQL::~QgsCodeEditorSQL() {}
void QgsCodeEditorSQL::setFields( const QgsFields & ) {}

// QgsCodeEditorExpression MOC key-function stubs
const QMetaObject *QgsCodeEditorExpression::metaObject() const
{
  return &QsciScintilla::staticMetaObject;
}
void *QgsCodeEditorExpression::qt_metacast( const char *c )
{
  return QsciScintilla::qt_metacast( c );
}
int QgsCodeEditorExpression::qt_metacall( QMetaObject::Call c, int id, void **a )
{
  return QsciScintilla::qt_metacall( c, id, a );
}
Qgis::ScriptLanguage QgsCodeEditorExpression::language() const
{
  return Qgis::ScriptLanguage::QgisExpression;
}
void QgsCodeEditorExpression::initializeLexer() {}
void QgsCodeEditorExpression::toggleComment() {}
Qgis::ScriptLanguageCapabilities QgsCodeEditorExpression::languageCapabilities() const
{
  return Qgis::ScriptLanguageCapabilities();
}

// QgsCodeEditorHTML MOC key-function stubs
const QMetaObject *QgsCodeEditorHTML::metaObject() const
{
  return &QsciScintilla::staticMetaObject;
}
void *QgsCodeEditorHTML::qt_metacast( const char *c )
{
  return QsciScintilla::qt_metacast( c );
}
int QgsCodeEditorHTML::qt_metacall( QMetaObject::Call c, int id, void **a )
{
  return QsciScintilla::qt_metacall( c, id, a );
}
Qgis::ScriptLanguage QgsCodeEditorHTML::language() const
{
  return Qgis::ScriptLanguage::Html;
}
void QgsCodeEditorHTML::initializeLexer() {}
Qgis::ScriptLanguageCapabilities QgsCodeEditorHTML::languageCapabilities() const
{
  return Qgis::ScriptLanguageCapabilities();
}
QString QgsCodeEditorHTML::reformatCodeString( const QString &s ) { return s; }
void QgsCodeEditorHTML::toggleComment() {}

// QgsCodeEditorJson stubs
const QMetaObject *QgsCodeEditorJson::metaObject() const { return &QsciScintilla::staticMetaObject; }
void *QgsCodeEditorJson::qt_metacast( const char *c ) { return QsciScintilla::qt_metacast( c ); }
int QgsCodeEditorJson::qt_metacall( QMetaObject::Call c, int id, void **a ) { return QsciScintilla::qt_metacall( c, id, a ); }
QgsCodeEditorJson::QgsCodeEditorJson( QWidget *parent ) : QgsCodeEditor( parent ) {}
Qgis::ScriptLanguage QgsCodeEditorJson::language() const { return Qgis::ScriptLanguage::Json; }
void QgsCodeEditorJson::initializeLexer() {}

// QgsCodeEditorPython stubs
const QMetaObject *QgsCodeEditorPython::metaObject() const { return &QsciScintilla::staticMetaObject; }
void *QgsCodeEditorPython::qt_metacast( const char *c ) { return QsciScintilla::qt_metacast( c ); }
int QgsCodeEditorPython::qt_metacall( QMetaObject::Call c, int id, void **a ) { return QsciScintilla::qt_metacall( c, id, a ); }
QgsCodeEditorPython::QgsCodeEditorPython( QWidget *parent, const QList<QString> &, QgsCodeEditor::Mode mode, QgsCodeEditor::Flags flags )
  : QgsCodeEditor( parent, QString(), false, false, flags, mode ) {}
Qgis::ScriptLanguage QgsCodeEditorPython::language() const { return Qgis::ScriptLanguage::Python; }
Qgis::ScriptLanguageCapabilities QgsCodeEditorPython::languageCapabilities() const { return Qgis::ScriptLanguageCapabilities(); }
void QgsCodeEditorPython::loadAPIs( const QList<QString> & ) {}
bool QgsCodeEditorPython::loadScript( const QString & ) { return false; }
bool QgsCodeEditorPython::checkSyntax() { return false; }
void QgsCodeEditorPython::showApiDocumentation( const QString & ) {}
void QgsCodeEditorPython::toggleComment() {}
void QgsCodeEditorPython::initializeLexer() {}
void QgsCodeEditorPython::keyPressEvent( QKeyEvent * ) {}
QString QgsCodeEditorPython::reformatCodeString( const QString &s ) { return s; }
void QgsCodeEditorPython::populateContextMenu( QMenu * ) {}

// ============================================================================
// ANTIGRAVITY: QgsAttributesFormProperties stubs
// This .cpp is REMOVED from the build because it includes qgscodeeditor.h.
// The real constructor calls setupUi(this) which creates QgsCodeEditor widgets.
// We provide a minimal constructor that initializes QWidget and creates an empty
// layout so that layout()->setContentsMargins() doesn't crash.
// ============================================================================
#include "vector/qgsattributesformproperties.h"
#include "vector/qgsattributesformview.h"
#include <QVBoxLayout>

QgsAttributesFormProperties::QgsAttributesFormProperties( QgsVectorLayer *layer, QWidget *parent, QgsSourceFieldsProperties *sourceFieldsProperties )
  : QWidget( parent )
  , mLayer( layer )
  , mSourceFieldsProperties( sourceFieldsProperties )
{
  setLayout( new QVBoxLayout( this ) );
}

void QgsAttributesFormProperties::init() {}
void QgsAttributesFormProperties::apply() {}
void QgsAttributesFormProperties::store() {}
void QgsAttributesFormProperties::loadRelations() {}
void QgsAttributesFormProperties::initAvailableWidgetsView() {}
void QgsAttributesFormProperties::initFormLayoutView() {}
void QgsAttributesFormProperties::initLayoutConfig() {}
void QgsAttributesFormProperties::initInitPython() {}
void QgsAttributesFormProperties::initSuppressCombo() {}
void QgsAttributesFormProperties::initAvailableWidgetsActions( const QList<QgsAction> ) {}
QgsExpressionContext QgsAttributesFormProperties::createExpressionContext() const { return QgsExpressionContext(); }
void QgsAttributesFormProperties::updateButtons() {}
void QgsAttributesFormProperties::addContainer() {}
void QgsAttributesFormProperties::loadAttributeSpecificEditor( QgsAttributesFormBaseView *, QgsAttributesFormBaseView *, QModelIndex & ) {}
void QgsAttributesFormProperties::mEditorLayoutComboBox_currentIndexChanged( int ) {}
void QgsAttributesFormProperties::mTbInitCode_clicked() {}
void QgsAttributesFormProperties::onAttributeSelectionChanged( const QItemSelection &, const QItemSelection & ) {}
void QgsAttributesFormProperties::onContextMenuRequested( QPoint ) {}
void QgsAttributesFormProperties::onFormLayoutSelectionChanged( const QItemSelection &, const QItemSelection & ) {}
void QgsAttributesFormProperties::onInvertSelectionButtonClicked( bool ) {}
void QgsAttributesFormProperties::pbnSelectEditForm_clicked() {}
void QgsAttributesFormProperties::previewForm() {}
void QgsAttributesFormProperties::removeTabOrGroupButton() {}
void QgsAttributesFormProperties::toggleShowAliases( bool ) {}
void QgsAttributesFormProperties::updateFilteredItems( const QString & ) {}
void QgsAttributesFormProperties::updatedFields() {}

// NOTE: No MOC stubs needed — headers remain in QGIS_GUI_HDRS so AUTOMOC
// generates metaObject/qt_metacast/qt_metacall.  Only the .cpp bodies are
// removed from the build, hence the stubs above.

// QgsAttributesFormBaseView stubs
QgsAttributesFormBaseView::QgsAttributesFormBaseView( QgsVectorLayer *layer, QWidget *parent )
  : QTreeView( parent )
  , mLayer( layer )
{
}

QModelIndex QgsAttributesFormBaseView::firstSelectedIndex() const { return QModelIndex(); }
QgsExpressionContext QgsAttributesFormBaseView::createExpressionContext() const { return QgsExpressionContext(); }
const QList<QgsAttributesFormTreeViewIndicator *> QgsAttributesFormBaseView::indicators( const QModelIndex & ) const { return {}; }
const QList<QgsAttributesFormTreeViewIndicator *> QgsAttributesFormBaseView::indicators( QgsAttributesFormItem * ) const { return {}; }
void QgsAttributesFormBaseView::addIndicator( QgsAttributesFormItem *, QgsAttributesFormTreeViewIndicator * ) {}
void QgsAttributesFormBaseView::removeIndicator( QgsAttributesFormItem *, QgsAttributesFormTreeViewIndicator * ) {}
void QgsAttributesFormBaseView::removeAllIndicators() {}
QgsAttributesFormModel *QgsAttributesFormBaseView::sourceModel() const { return nullptr; }
void QgsAttributesFormBaseView::selectFirstMatchingItem( const QgsAttributesFormData::AttributesFormItemType &, const QString & ) {}
void QgsAttributesFormBaseView::setFilterText( const QString & ) {}

// QgsAttributesAvailableWidgetsView stubs
QgsAttributesAvailableWidgetsView::QgsAttributesAvailableWidgetsView( QgsVectorLayer *layer, QWidget *parent )
  : QgsAttributesFormBaseView( layer, parent )
{
}

void QgsAttributesAvailableWidgetsView::setModel( QAbstractItemModel * ) {}
QgsAttributesAvailableWidgetsModel *QgsAttributesAvailableWidgetsView::availableWidgetsModel() const { return nullptr; }

// QgsAttributesFormLayoutView stubs
QgsAttributesFormLayoutView::QgsAttributesFormLayoutView( QgsVectorLayer *layer, QWidget *parent )
  : QgsAttributesFormBaseView( layer, parent )
{
}

void QgsAttributesFormLayoutView::setModel( QAbstractItemModel * ) {}
void QgsAttributesFormLayoutView::dragEnterEvent( QDragEnterEvent * ) {}
void QgsAttributesFormLayoutView::dragMoveEvent( QDragMoveEvent * ) {}
void QgsAttributesFormLayoutView::dropEvent( QDropEvent * ) {}
void QgsAttributesFormLayoutView::onItemDoubleClicked( const QModelIndex & ) {}
void QgsAttributesFormLayoutView::handleExternalDroppedItem( QModelIndex & ) {}
void QgsAttributesFormLayoutView::handleInternalDroppedItem( QModelIndex & ) {}

// ============================================================================
// Safe C++ stubs for reachable trimmed widgets (Issue #290)
// ============================================================================

// --- QgsExpressionLineEdit ---
#include "qgsexpressionlineedit.h"
#include "qgsexpression.h"
#include <QHBoxLayout>

QgsExpressionLineEdit::QgsExpressionLineEdit( QWidget *parent )
  : QWidget( parent )
{
  auto *l = new QHBoxLayout( this );
  l->setContentsMargins( 0, 0, 0, 0 );
}

QgsExpressionLineEdit::~QgsExpressionLineEdit() = default;

void QgsExpressionLineEdit::setExpressionDialogTitle( const QString &title ) { mExpressionDialogTitle = title; }
void QgsExpressionLineEdit::setMultiLine( bool ) {}
QString QgsExpressionLineEdit::expectedOutputFormat() const { return mExpectedOutputFormat; }
void QgsExpressionLineEdit::setExpectedOutputFormat( const QString &expected ) { mExpectedOutputFormat = expected; }
void QgsExpressionLineEdit::setGeomCalculator( const QgsDistanceArea & ) {}
void QgsExpressionLineEdit::setLayer( QgsVectorLayer *layer ) { mLayer = layer; }
QString QgsExpressionLineEdit::expression() const { return property( "_qgs_expression" ).toString(); }
bool QgsExpressionLineEdit::isValidExpression( QString *expressionError ) const
{
  // ANTIGRAVITY: the expression engine lives in qgis_core and is fully
  // available in the trimmed build, so validate for real instead of
  // returning a constant result (which forced every expression editor
  // into a permanent error state).
  QString temp;
  const QgsExpressionContext context = mExpressionContextGenerator ? mExpressionContextGenerator->createExpressionContext() : mExpressionContext;
  return QgsExpression::checkExpression( expression(), &context, expressionError ? *expressionError : temp );
}
void QgsExpressionLineEdit::registerExpressionContextGenerator( const QgsExpressionContextGenerator *g ) { mExpressionContextGenerator = g; }
void QgsExpressionLineEdit::setExpression( const QString &expression )
{
  setProperty( "_qgs_expression", expression );
  emit expressionChanged( expression );
}
void QgsExpressionLineEdit::changeEvent( QEvent *event ) { QWidget::changeEvent( event ); }
void QgsExpressionLineEdit::expressionEdited( const QString &expression ) { setExpression( expression ); }
void QgsExpressionLineEdit::expressionEdited() {}
void QgsExpressionLineEdit::editExpression() {}
void QgsExpressionLineEdit::updateLineEditStyle( const QString & ) {}
bool QgsExpressionLineEdit::isExpressionValid( const QString &expressionStr )
{
  // ANTIGRAVITY: real parser-level validation, mirroring upstream — the
  // expression engine is part of qgis_core, which the trimmed build keeps.
  QgsExpression expression( expressionStr );
  const QgsExpressionContext context = mExpressionContextGenerator ? mExpressionContextGenerator->createExpressionContext() : mExpressionContext;
  expression.prepare( &context );
  return !expression.hasParserError();
}

// --- QgsExpressionBuilderWidget ---
#include "qgsexpressionbuilderwidget.h"

QgsExpressionBuilderWidget::QgsExpressionBuilderWidget( QWidget *parent )
  : QWidget( parent )
{
  auto *l = new QVBoxLayout( this );
  l->setContentsMargins( 0, 0, 0, 0 );
}

QgsExpressionBuilderWidget::~QgsExpressionBuilderWidget() = default;

void QgsExpressionBuilderWidget::init( const QgsExpressionContext &, const QString &, QgsExpressionBuilderWidget::Flags ) {}
void QgsExpressionBuilderWidget::initWithLayer( QgsVectorLayer *layer, const QgsExpressionContext &, const QString &, QgsExpressionBuilderWidget::Flags ) { setLayer( layer ); }
void QgsExpressionBuilderWidget::initWithFields( const QgsFields &, const QgsExpressionContext &, const QString &, QgsExpressionBuilderWidget::Flags ) {}
void QgsExpressionBuilderWidget::setLayer( QgsVectorLayer *layer ) { mLayer = layer; }
QgsVectorLayer *QgsExpressionBuilderWidget::layer() const { return mLayer; }
void QgsExpressionBuilderWidget::loadFieldsAndValues( const QMap<QString, QStringList> & ) {}
void QgsExpressionBuilderWidget::setGeomCalculator( const QgsDistanceArea & ) {}
QString QgsExpressionBuilderWidget::expressionText() { return property( "_qgs_expression" ).toString(); }
void QgsExpressionBuilderWidget::setExpressionText( const QString &expression )
{
  setProperty( "_qgs_expression", expression );
  emit expressionParsed( true );
}
QString QgsExpressionBuilderWidget::expectedOutputFormat() { return property( "_qgs_expected_format" ).toString(); }
void QgsExpressionBuilderWidget::setExpectedOutputFormat( const QString &expected ) { setProperty( "_qgs_expected_format", expected ); }
void QgsExpressionBuilderWidget::setExpressionContext( const QgsExpressionContext &context ) { mExpressionContext = context; }
bool QgsExpressionBuilderWidget::isExpressionValid()
{
  // #2826: a constant false disabled OK/Apply for EVERY expression and made
  // the Field Calculator unusable; a constant true would wave malformed
  // input through. Validate for real against the stored expression context —
  // empty text stays invalid (nothing to compute).
  const QString text = expressionText().trimmed();
  if ( text.isEmpty() )
    return false;
  QString errorMessage;
  return QgsExpression::checkExpression( text, &mExpressionContext, errorMessage );
}
void QgsExpressionBuilderWidget::setCustomPreviewGenerator( const QString &, const QList<QPair<QString, QVariant>> &, const std::function<QgsExpressionContext( const QVariant & )> & ) {}
QgsExpressionTreeView *QgsExpressionBuilderWidget::expressionTree() const { return nullptr; }

// --- QgsHistogramWidget ---
#include "qgshistogramwidget.h"

// ANTIGRAVITY: real entries mirroring upstream qgshistogramwidget.cpp
// (nullptr statics would segfault on dereference and drop the keys from QgsSettingsTree)
const QgsSettingsEntryBool *QgsHistogramWidget::settingsHistogramShowMean = new QgsSettingsEntryBool( u"histogram-show-mean"_s, QgsSettingsTree::sTreeHistogram, false );
const QgsSettingsEntryBool *QgsHistogramWidget::settingsHistogramShowStdev = new QgsSettingsEntryBool( u"histogram-show-stdev"_s, QgsSettingsTree::sTreeHistogram, false );

QgsHistogramWidget::QgsHistogramWidget( QWidget *parent, QgsVectorLayer *layer, const QString &fieldOrExp )
  : QWidget( parent )
  , mVectorLayer( layer )
  , mSourceFieldExp( fieldOrExp )
{
  setLayout( new QVBoxLayout( this ) );
}

QgsHistogramWidget::~QgsHistogramWidget() = default;

void QgsHistogramWidget::setLayer( QgsVectorLayer *layer ) { mVectorLayer = layer; }
void QgsHistogramWidget::setSourceFieldExp( const QString &fieldOrExp ) { mSourceFieldExp = fieldOrExp; }
void QgsHistogramWidget::setGraduatedRanges( const QgsRangeList &ranges ) { mRanges = ranges; }
void QgsHistogramWidget::refreshValues() {}
void QgsHistogramWidget::refresh() {}
void QgsHistogramWidget::drawHistogram() {}
void QgsHistogramWidget::clearHistogram() {}
QwtPlotHistogram *QgsHistogramWidget::createPlotHistogram( const QString &, const QBrush &, const QPen & ) const { return nullptr; }

// --- QgsGraduatedHistogramWidget ---
#include "symbology/qgsgraduatedhistogramwidget.h"

QgsGraduatedHistogramWidget::QgsGraduatedHistogramWidget( QWidget *parent )
  : QgsHistogramWidget( parent )
{
}

void QgsGraduatedHistogramWidget::setRenderer( QgsGraduatedSymbolRenderer *renderer ) { mRenderer = renderer; }
void QgsGraduatedHistogramWidget::drawHistogram() {}
void QgsGraduatedHistogramWidget::mousePress( double ) {}
void QgsGraduatedHistogramWidget::mouseRelease( double ) {}
void QgsGraduatedHistogramWidget::findClosestRange( double, int &, int & ) const {}
QwtPlotHistogram *QgsGraduatedHistogramWidget::createPlotHistogram( const QString &, const QColor & ) const { return nullptr; }

QgsGraduatedHistogramEventFilter::QgsGraduatedHistogramEventFilter( QwtPlot *plot )
  : QObject( plot )
{
}

bool QgsGraduatedHistogramEventFilter::eventFilter( QObject *, QEvent * ) { return false; }

// --- QgsCurveEditorWidget ---
#include "qgscurveeditorwidget.h"

QgsCurveEditorWidget::QgsCurveEditorWidget( QWidget *parent, const QgsCurveTransform &curve )
  : QWidget( parent )
  , mCurve( curve )
{
  setLayout( new QVBoxLayout( this ) );
}

QgsCurveEditorWidget::~QgsCurveEditorWidget() = default;

void QgsCurveEditorWidget::setCurve( const QgsCurveTransform &curve ) { mCurve = curve; emit changed(); }
void QgsCurveEditorWidget::setHistogramSource( const QgsVectorLayer *, const QString & ) {}
void QgsCurveEditorWidget::setMinHistogramValueRange( double min ) { mMinValueRange = min; }
void QgsCurveEditorWidget::setMaxHistogramValueRange( double max ) { mMaxValueRange = max; }
void QgsCurveEditorWidget::keyPressEvent( QKeyEvent *e ) { QWidget::keyPressEvent( e ); }
void QgsCurveEditorWidget::plotMousePress( QPointF ) {}
void QgsCurveEditorWidget::plotMouseRelease( QPointF ) {}
void QgsCurveEditorWidget::plotMouseMove( QPointF ) {}
void QgsCurveEditorWidget::updatePlot() {}
void QgsCurveEditorWidget::addPlotMarker( double, double, bool ) {}
void QgsCurveEditorWidget::updateHistogram() {}
int QgsCurveEditorWidget::findNearestControlPoint( QPointF ) const { return -1; }
QwtPlotHistogram *QgsCurveEditorWidget::createPlotHistogram( const QBrush &, const QPen & ) const { return nullptr; }

QgsCurveEditorPlotEventFilter::QgsCurveEditorPlotEventFilter( QwtPlot *plot )
  : QObject( plot )
  , mPlot( plot )
{
}

bool QgsCurveEditorPlotEventFilter::eventFilter( QObject *, QEvent * ) { return false; }
QPointF QgsCurveEditorPlotEventFilter::mapPoint( QPointF point ) const { return point; }

// --- QgsGradientColorRampDialog ---
#include "qgsgradientcolorrampdialog.h"

// ANTIGRAVITY: real entries mirroring upstream qgsgradientcolorrampdialog.cpp
// (nullptr statics would segfault on dereference and drop the keys from QgsSettingsTree)
const QgsSettingsEntryBool *QgsGradientColorRampDialog::settingsPlotHue = new QgsSettingsEntryBool( u"plot-hue"_s, QgsSettingsTree::sTreeGradientEditor, false );
const QgsSettingsEntryBool *QgsGradientColorRampDialog::settingsPlotLightness = new QgsSettingsEntryBool( u"plot-lightness"_s, QgsSettingsTree::sTreeGradientEditor, true );
const QgsSettingsEntryBool *QgsGradientColorRampDialog::settingsPlotSaturation = new QgsSettingsEntryBool( u"plot-saturation"_s, QgsSettingsTree::sTreeGradientEditor, false );
const QgsSettingsEntryBool *QgsGradientColorRampDialog::settingsPlotAlpha = new QgsSettingsEntryBool( u"plot-alpha"_s, QgsSettingsTree::sTreeGradientEditor, false );

QgsGradientColorRampDialog::QgsGradientColorRampDialog( const QgsGradientColorRamp &ramp, QWidget *parent )
  : QDialog( parent )
  , mRamp( ramp )
{
  setLayout( new QVBoxLayout( this ) );
}

QgsGradientColorRampDialog::~QgsGradientColorRampDialog() = default;

void QgsGradientColorRampDialog::setRamp( const QgsGradientColorRamp &ramp ) { mRamp = ramp; emit changed(); }
QDialogButtonBox *QgsGradientColorRampDialog::buttonBox() const { return nullptr; }

// --- QgsRichTextEditor ---
#include "qgsrichtexteditor.h"
#include "qgsimagedroptextedit.h"
#include <QVBoxLayout>

QgsRichTextEditor::QgsRichTextEditor( QWidget *parent )
  : QWidget( parent )
{
  auto *l = new QVBoxLayout( this );
  l->setContentsMargins( 0, 0, 0, 0 );
  mTextEdit = new QgsImageDropTextEdit( this );
  l->addWidget( mTextEdit );
  connect( mTextEdit, &QTextEdit::textChanged, this, &QgsRichTextEditor::textChanged );
}

void QgsRichTextEditor::setMode( Mode mode ) { mMode = mode; }
QString QgsRichTextEditor::toPlainText() const { return mTextEdit ? mTextEdit->toPlainText() : QString(); }
QString QgsRichTextEditor::toHtml() const { return mTextEdit ? mTextEdit->toHtml() : QString(); }
void QgsRichTextEditor::setText( const QString &text ) { if ( mTextEdit ) mTextEdit->setText( text ); }
void QgsRichTextEditor::clearSource() { if ( mTextEdit ) mTextEdit->clear(); }
void QgsRichTextEditor::focusInEvent( QFocusEvent *e ) { QWidget::focusInEvent( e ); }
void QgsRichTextEditor::textRemoveFormat() {}
void QgsRichTextEditor::textRemoveAllFormat() {}
void QgsRichTextEditor::textBold() {}
void QgsRichTextEditor::textUnderline() {}
void QgsRichTextEditor::textStrikeout() {}
void QgsRichTextEditor::textItalic() {}
void QgsRichTextEditor::textSize( const QString & ) {}
void QgsRichTextEditor::textLink( bool ) {}
void QgsRichTextEditor::textStyle( int ) {}
void QgsRichTextEditor::textFgColor() {}
void QgsRichTextEditor::textBgColor() {}
void QgsRichTextEditor::listBullet( bool ) {}
void QgsRichTextEditor::listOrdered( bool ) {}
void QgsRichTextEditor::slotCurrentCharFormatChanged( const QTextCharFormat & ) {}
void QgsRichTextEditor::slotCursorPositionChanged() {}
void QgsRichTextEditor::slotClipboardDataChanged() {}
void QgsRichTextEditor::increaseIndentation() {}
void QgsRichTextEditor::decreaseIndentation() {}
void QgsRichTextEditor::insertImage() {}
void QgsRichTextEditor::editSource( bool ) {}
void QgsRichTextEditor::mergeFormatOnWordOrSelection( const QTextCharFormat & ) {}
void QgsRichTextEditor::fontChanged( const QFont & ) {}
void QgsRichTextEditor::fgColorChanged( const QColor & ) {}
void QgsRichTextEditor::bgColorChanged( const QColor & ) {}
void QgsRichTextEditor::list( bool, QTextListFormat::Style ) {}
void QgsRichTextEditor::indent( int ) {}

// --- QgsJsonEditWidget ---
#include "editorwidgets/qgsjsoneditwidget.h"

QgsJsonEditWidget::QgsJsonEditWidget( QWidget *parent )
  : QWidget( parent )
{
  setLayout( new QVBoxLayout( this ) );
}

QgsCodeEditorJson *QgsJsonEditWidget::jsonEditor() { return nullptr; }
void QgsJsonEditWidget::setJsonText( const QString &jsonText ) { mJsonText = jsonText; }
QString QgsJsonEditWidget::jsonText() const { return mJsonText; }
void QgsJsonEditWidget::setView( View ) const {}
void QgsJsonEditWidget::setFormatJsonMode( FormatJson mode ) { mFormatJsonMode = mode; }
void QgsJsonEditWidget::setControlsVisible( bool ) {}
void QgsJsonEditWidget::textToolButtonClicked( bool ) {}
void QgsJsonEditWidget::treeToolButtonClicked( bool ) {}
void QgsJsonEditWidget::copyValueActionTriggered() {}
void QgsJsonEditWidget::copyKeyActionTriggered() {}
void QgsJsonEditWidget::codeEditorJsonTextChanged() {}
void QgsJsonEditWidget::codeEditorJsonIndicatorClicked( int, int, Qt::KeyboardModifiers ) {}
void QgsJsonEditWidget::codeEditorJsonDwellStart( int, int, int ) {}
void QgsJsonEditWidget::codeEditorJsonDwellEnd( int, int, int ) {}
void QgsJsonEditWidget::refreshTreeView( const QJsonDocument & ) {}
void QgsJsonEditWidget::refreshTreeViewItem( QTreeWidgetItem *, const QJsonValue & ) {}
void QgsJsonEditWidget::refreshTreeViewItemValue( QTreeWidgetItem *, const QString &, const QColor & ) {}
QFont QgsJsonEditWidget::monospaceFont() const { return font(); }

// --- QgsSensorThingsSubsetEditor ---
#include "providers/sensorthings/qgssensorthingssubseteditor.h"

QgsSensorThingsSubsetEditor::QgsSensorThingsSubsetEditor( QgsVectorLayer *layer, const QgsFields &fields, QWidget *parent, Qt::WindowFlags fl )
  : QgsSubsetStringEditorInterface( parent, fl )
  , mLayer( layer )
  , mFields( fields )
{
  setLayout( new QVBoxLayout( this ) );
}

QString QgsSensorThingsSubsetEditor::subsetString() const { return property( "_qgs_subset" ).toString(); }
void QgsSensorThingsSubsetEditor::setSubsetString( const QString &subsetString ) { setProperty( "_qgs_subset", subsetString ); }
void QgsSensorThingsSubsetEditor::accept() { QDialog::accept(); }
void QgsSensorThingsSubsetEditor::reset() {}
void QgsSensorThingsSubsetEditor::lstFieldsDoubleClicked( const QModelIndex & ) {}

// --- QgsLayoutHtmlWidget ---
#include "layout/qgslayouthtmlwidget.h"
#include "layout/qgslayoutframe.h"
#include "layout/qgslayoutitemhtml.h"
#include "layout/qgslayoutitemregistry.h"
#include "qgscollapsiblegroupbox.h"
#include "layout/qgslayoutitemwidget.h"
#include <QComboBox>

// ANTIGRAVITY: mirrors upstream qgslayouthtmlwidget.cpp — hand the frame's multiframe
// to the base widget and wire real QgsLayoutItemHtml / QgsLayoutFrame state mutations
// through the layout UI controls (using QPlainTextEdit-backed Qt widgets without QScintilla).
QgsLayoutHtmlWidget::QgsLayoutHtmlWidget( QgsLayoutFrame *frame )
  : QgsLayoutItemBaseWidget( nullptr, frame ? qobject_cast<QgsLayoutItemHtml *>( frame->multiFrame() ) : nullptr )
  , mHtml( frame ? qobject_cast<QgsLayoutItemHtml *>( frame->multiFrame() ) : nullptr )
  , mFrame( frame )
{
  setupUi( this );
  connect( mUrlLineEdit, &QLineEdit::editingFinished, this, &QgsLayoutHtmlWidget::mUrlLineEdit_editingFinished );
  connect( mEvaluateExpressionsCheckbox, &QCheckBox::toggled, this, &QgsLayoutHtmlWidget::mEvaluateExpressionsCheckbox_toggled );
  connect( mUseSmartBreaksCheckBox, &QgsCollapsibleGroupBoxBasic::toggled, this, &QgsLayoutHtmlWidget::mUseSmartBreaksCheckBox_toggled );
  connect( mMaxDistanceSpinBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, &QgsLayoutHtmlWidget::mMaxDistanceSpinBox_valueChanged );
  connect( mUserStylesheetCheckBox, &QgsCollapsibleGroupBoxBasic::toggled, this, &QgsLayoutHtmlWidget::mUserStylesheetCheckBox_toggled );
  connect( mRadioManualSource, &QRadioButton::clicked, this, &QgsLayoutHtmlWidget::mRadioManualSource_clicked );
  connect( mRadioUrlSource, &QRadioButton::clicked, this, &QgsLayoutHtmlWidget::mRadioUrlSource_clicked );
  connect( mReloadPushButton, &QPushButton::clicked, this, &QgsLayoutHtmlWidget::mReloadPushButton_clicked );
  connect( mEmptyFrameCheckBox, &QCheckBox::toggled, this, &QgsLayoutHtmlWidget::mEmptyFrameCheckBox_toggled );
  connect( mHideEmptyBgCheckBox, &QCheckBox::toggled, this, &QgsLayoutHtmlWidget::mHideEmptyBgCheckBox_toggled );
  connect( mResizeModeComboBox, qOverload<int>( &QComboBox::currentIndexChanged ), this, &QgsLayoutHtmlWidget::mResizeModeComboBox_currentIndexChanged );
  connect( mReloadPushButton2, &QPushButton::clicked, this, &QgsLayoutHtmlWidget::mReloadPushButton_clicked );
  connect( mAddFramePushButton, &QPushButton::clicked, this, &QgsLayoutHtmlWidget::mAddFramePushButton_clicked );

  // setup html editor (upstream also creates a QgsCodeEditorCSS stylesheet editor,
  // which has no stub implementation in the QScintilla-less build)
  mHtmlEditor = new QgsCodeEditorHTML( this );
  connect( mHtmlEditor, &QsciScintilla::textChanged, this, &QgsLayoutHtmlWidget::htmlEditorChanged );
  htmlEditorLayout->addWidget( mHtmlEditor );

  blockSignals( true );
  mResizeModeComboBox->addItem( tr( "Use Existing Frames" ), QgsLayoutMultiFrame::UseExistingFrames );
  mResizeModeComboBox->addItem( tr( "Extend to Next Page" ), QgsLayoutMultiFrame::ExtendToNextPage );
  mResizeModeComboBox->addItem( tr( "Repeat on Every Page" ), QgsLayoutMultiFrame::RepeatOnEveryPage );
  mResizeModeComboBox->addItem( tr( "Repeat Until Finished" ), QgsLayoutMultiFrame::RepeatUntilFinished );
  blockSignals( false );
  setGuiElementValues();

  // embed widget for general options
  if ( mFrame )
  {
    mItemPropertiesWidget = new QgsLayoutItemPropertiesWidget( this, mFrame );
    mainLayout->addWidget( mItemPropertiesWidget );
  }
}

void QgsLayoutHtmlWidget::setMasterLayout( QgsMasterLayoutInterface *masterLayout )
{
  QgsLayoutItemBaseWidget::setMasterLayout( masterLayout );
  if ( mItemPropertiesWidget )
    mItemPropertiesWidget->setMasterLayout( masterLayout );
}
// ANTIGRAVITY: mirrors the upstream acceptance test (frame -> multiframe -> Html type).
// Returning true unconditionally made the layout designer accept any item as an HTML
// item and never report the failure.
bool QgsLayoutHtmlWidget::setNewItem( QgsLayoutItem *item )
{
  QgsLayoutFrame *frame = qobject_cast<QgsLayoutFrame *>( item );
  if ( !frame )
    return false;

  QgsLayoutMultiFrame *multiFrame = frame->multiFrame();
  if ( !multiFrame )
    return false;

  if ( multiFrame->type() != QgsLayoutItemRegistry::LayoutHtml )
    return false;

  mHtml = qobject_cast<QgsLayoutItemHtml *>( multiFrame );
  mFrame = frame;
  if ( mItemPropertiesWidget )
    mItemPropertiesWidget->setItem( frame );
  setGuiElementValues();
  return true;
}
void QgsLayoutHtmlWidget::mUrlLineEdit_editingFinished()
{
  if ( !mHtml || !mUrlLineEdit )
    return;
  // #2827: user edits belong on the layout undo stack — mirror upstream.
  mHtml->beginCommand( tr( "Change HTML Url" ) );
  mHtml->setUrl( QUrl( mUrlLineEdit->text() ) );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::mFileToolButton_clicked() {}
void QgsLayoutHtmlWidget::mResizeModeComboBox_currentIndexChanged( int index )
{
  if ( !mHtml || !mResizeModeComboBox )
    return;
  const int mode = mResizeModeComboBox->itemData( index ).toInt();
  mHtml->beginCommand( tr( "Change Resize Mode" ) );
  mHtml->setResizeMode( static_cast<QgsLayoutMultiFrame::ResizeMode>( mode ) );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::mEvaluateExpressionsCheckbox_toggled( bool checked )
{
  if ( !mHtml )
    return;
  mHtml->beginCommand( tr( "Change Evaluate Expressions" ) );
  mHtml->setEvaluateExpressions( checked );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::mUseSmartBreaksCheckBox_toggled( bool checked )
{
  if ( !mHtml )
    return;
  mHtml->beginCommand( tr( "Change Smart Breaks" ) );
  mHtml->setUseSmartBreaks( checked );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::mMaxDistanceSpinBox_valueChanged( double val )
{
  if ( !mHtml )
    return;
  mHtml->beginCommand( tr( "Change Page Break Distance" ), QgsLayoutMultiFrame::UndoHtmlBreakDistance );
  // VD-05-F03: no second loadHtml() here — setMaxBreakDistance already
  // recalculated the frame sizes, and the extra cache-bypassing load
  // re-downloaded a URL page just to apply a page-break distance.
  mHtml->setMaxBreakDistance( val );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::htmlEditorChanged()
{
  if ( !mHtml || !mHtmlEditor )
    return;
  mHtml->beginCommand( tr( "Change HTML" ), QgsLayoutMultiFrame::UndoHtmlSource );
  // setHtml() only stores the text (no reload inside), so this load IS the
  // refresh — it renders manual HTML without touching the network cache.
  mHtml->setHtml( mHtmlEditor->text() );
  mHtml->loadHtml();
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::stylesheetEditorChanged() {}
void QgsLayoutHtmlWidget::mUserStylesheetCheckBox_toggled( bool checked )
{
  if ( !mHtml )
    return;
  mHtml->beginCommand( tr( "Toggle User Stylesheet" ) );
  // VD-05-F03: no second loadHtml() — setUserStylesheetEnabled already ran
  // loadHtml( true ); the extra default-arg load bypassed the cache and
  // fetched the URL page a second time (nested fetch inside the checkbox
  // handler's event loop).
  mHtml->setUserStylesheetEnabled( checked );
  mHtml->endCommand();
}
void QgsLayoutHtmlWidget::mRadioManualSource_clicked( bool checked )
{
  if ( !mHtml || !checked )
    return;
  mHtml->beginCommand( tr( "Change HTML Source" ) );
  mHtml->setContentMode( QgsLayoutItemHtml::ManualHtml );
  mHtml->loadHtml();
  mHtml->endCommand();
  // the inactive source's editor must not stay editable — manual mode owns
  // the HTML editor, URL mode owns the url input
  if ( mHtmlEditor )
    mHtmlEditor->setEnabled( true );
  if ( mUrlLineEdit )
    mUrlLineEdit->setEnabled( false );
  if ( mFileToolButton )
    mFileToolButton->setEnabled( false );
}
void QgsLayoutHtmlWidget::mRadioUrlSource_clicked( bool checked )
{
  if ( !mHtml || !checked )
    return;
  mHtml->beginCommand( tr( "Change HTML Source" ) );
  mHtml->setContentMode( QgsLayoutItemHtml::Url );
  mHtml->loadHtml();
  mHtml->endCommand();
  if ( mHtmlEditor )
    mHtmlEditor->setEnabled( false );
  if ( mUrlLineEdit )
    mUrlLineEdit->setEnabled( true );
  if ( mFileToolButton )
    mFileToolButton->setEnabled( true );
}
void QgsLayoutHtmlWidget::mInsertExpressionButton_clicked() {}
void QgsLayoutHtmlWidget::mReloadPushButton_clicked()
{
  if ( mHtml )
    mHtml->loadHtml();
}
void QgsLayoutHtmlWidget::mAddFramePushButton_clicked()
{
  if ( mHtml )
    mHtml->addFrame( new QgsLayoutFrame( mHtml->layout(), mHtml ) );
}
void QgsLayoutHtmlWidget::mEmptyFrameCheckBox_toggled( bool checked )
{
  if ( !mFrame )
    return;
  mFrame->beginCommand( tr( "Toggle Empty Frame Mode" ) );
  mFrame->setHidePageIfEmpty( checked );
  mFrame->endCommand();
}
void QgsLayoutHtmlWidget::mHideEmptyBgCheckBox_toggled( bool checked )
{
  if ( !mFrame )
    return;
  mFrame->beginCommand( tr( "Toggle Hide Background" ) );
  mFrame->setHideBackgroundIfEmpty( checked );
  mFrame->endCommand();
}
void QgsLayoutHtmlWidget::setGuiElementValues()
{
  if ( !mHtml || !mFrame )
    return;
  blockSignals( true );
  if ( mUrlLineEdit )
    mUrlLineEdit->setText( mHtml->url().toString() );
  if ( mEvaluateExpressionsCheckbox )
    mEvaluateExpressionsCheckbox->setChecked( mHtml->evaluateExpressions() );
  if ( mUseSmartBreaksCheckBox )
    mUseSmartBreaksCheckBox->setChecked( mHtml->useSmartBreaks() );
  if ( mMaxDistanceSpinBox )
    mMaxDistanceSpinBox->setValue( mHtml->maxBreakDistance() );
  if ( mResizeModeComboBox )
    mResizeModeComboBox->setCurrentIndex( mResizeModeComboBox->findData( mHtml->resizeMode() ) );
  if ( mAddFramePushButton )
    mAddFramePushButton->setEnabled( mHtml->resizeMode() == QgsLayoutMultiFrame::UseExistingFrames );
  if ( mHtmlEditor )
    mHtmlEditor->setText( mHtml->html() );
  if ( mUserStylesheetCheckBox )
    mUserStylesheetCheckBox->setChecked( mHtml->userStylesheetEnabled() );
  if ( mRadioUrlSource && mRadioManualSource )
  {
    const bool isUrl = ( mHtml->contentMode() == QgsLayoutItemHtml::Url );
    mRadioUrlSource->setChecked( isUrl );
    mRadioManualSource->setChecked( !isUrl );
    // VD-05-F04: programmatic setChecked() fires toggled(), never clicked(),
    // so the mode-switch handlers that sync the editor enabled states do not
    // run while this widget is (re)populated for an existing item — URL mode
    // left the manual-HTML editor editable (and its edits silently dead),
    // manual mode left the URL field mutable. Sync explicitly, mirroring the
    // two radio handlers.
    if ( mHtmlEditor )
      mHtmlEditor->setEnabled( !isUrl );
    if ( mUrlLineEdit )
      mUrlLineEdit->setEnabled( isUrl );
    if ( mFileToolButton )
      mFileToolButton->setEnabled( isUrl );
  }
  if ( mEmptyFrameCheckBox )
    mEmptyFrameCheckBox->setChecked( mFrame->hidePageIfEmpty() );
  if ( mHideEmptyBgCheckBox )
    mHideEmptyBgCheckBox->setChecked( mFrame->hideBackgroundIfEmpty() );
  blockSignals( false );
}
void QgsLayoutHtmlWidget::populateDataDefinedButtons() {}
void QgsLayoutHtmlWidget::blockSignals( bool block )
{
  if ( mUrlLineEdit )
    mUrlLineEdit->blockSignals( block );
  if ( mEvaluateExpressionsCheckbox )
    mEvaluateExpressionsCheckbox->blockSignals( block );
  if ( mUseSmartBreaksCheckBox )
    mUseSmartBreaksCheckBox->blockSignals( block );
  if ( mMaxDistanceSpinBox )
    mMaxDistanceSpinBox->blockSignals( block );
  if ( mResizeModeComboBox )
    mResizeModeComboBox->blockSignals( block );
  if ( mHtmlEditor )
    mHtmlEditor->blockSignals( block );
  if ( mUserStylesheetCheckBox )
    mUserStylesheetCheckBox->blockSignals( block );
  if ( mRadioUrlSource )
    mRadioUrlSource->blockSignals( block );
  if ( mRadioManualSource )
    mRadioManualSource->blockSignals( block );
  if ( mEmptyFrameCheckBox )
    mEmptyFrameCheckBox->blockSignals( block );
  if ( mHideEmptyBgCheckBox )
    mHideEmptyBgCheckBox->blockSignals( block );
}

// --- QgsExpressionFinder ---
#include "qgsexpressionfinder.h"
#include <QPlainTextEdit>
#include <QTextEdit>

void QgsExpressionFinder::findExpressionAtPos( const QString &, int, int, int &, int &, QString &, const QString & ) {}
QString QgsExpressionFinder::findAndSelectActiveExpression( QgsCodeEditor *, const QString & ) { return QString(); }
QString QgsExpressionFinder::findAndSelectActiveExpression( QTextEdit *, const QString & ) { return QString(); }
QString QgsExpressionFinder::findAndSelectActiveExpression( QPlainTextEdit *, const QString & ) { return QString(); }

// --- QgsExpressionBuilderWidget additional stubs ---
void QgsExpressionBuilderWidget::showEvent( QShowEvent *e ) { QWidget::showEvent( e ); }
bool QgsExpressionBuilderWidget::parserError() const
{
  const QString text = property( "_qgs_expression" ).toString().trimmed();
  if ( text.isEmpty() )
    return false;
  const QgsExpression exp( text );
  return exp.hasParserError();
}
const QList<QgsExpressionItem *> QgsExpressionBuilderWidget::findExpressions( const QString & ) { return {}; }
void QgsExpressionBuilderWidget::autosave() {}
void QgsExpressionBuilderWidget::editSelectedUserExpression() {}
void QgsExpressionBuilderWidget::loadAllUsedValues() {}
void QgsExpressionBuilderWidget::loadAllValues() {}
void QgsExpressionBuilderWidget::loadSampleUsedValues() {}
void QgsExpressionBuilderWidget::loadSampleValues() {}
void QgsExpressionBuilderWidget::removeSelectedUserExpression() {}
void QgsExpressionBuilderWidget::storeCurrentUserExpression() {}
void QgsExpressionBuilderWidget::btnNewFile_pressed() {}
void QgsExpressionBuilderWidget::btnRemoveFile_pressed() {}
void QgsExpressionBuilderWidget::btnRun_pressed() {}
void QgsExpressionBuilderWidget::cmbFileNames_currentItemChanged( QListWidgetItem *, QListWidgetItem * ) {}
void QgsExpressionBuilderWidget::commentLinesClicked() {}
void QgsExpressionBuilderWidget::exportUserExpressions_pressed() {}
void QgsExpressionBuilderWidget::expressionTreeItemChanged( QgsExpressionItem * ) {}
void QgsExpressionBuilderWidget::importUserExpressions_pressed() {}
void QgsExpressionBuilderWidget::indicatorClicked( int, int, Qt::KeyboardModifiers ) {}
void QgsExpressionBuilderWidget::insertExpressionText( const QString & ) {}
void QgsExpressionBuilderWidget::mValuesListView_doubleClicked( const QModelIndex & ) {}
void QgsExpressionBuilderWidget::onExpressionParsed( bool ) {}
void QgsExpressionBuilderWidget::operatorButtonClicked() {}
void QgsExpressionBuilderWidget::txtExpressionString_textChanged() {}
void QgsExpressionBuilderWidget::txtPython_textChanged() {}
void QgsExpressionBuilderWidget::txtSearchEditValues_textChanged() {}

// --- QgsGradientColorRampDialog additional stubs ---
void QgsGradientColorRampDialog::setColor1( const QColor & ) {}
void QgsGradientColorRampDialog::setColor2( const QColor & ) {}
void QgsGradientColorRampDialog::updateColorButtons() {}
void QgsGradientColorRampDialog::updateRampFromStopEditor() {}
void QgsGradientColorRampDialog::updateStopEditor() {}
void QgsGradientColorRampDialog::btnInformation_pressed() {}
void QgsGradientColorRampDialog::cboType_currentIndexChanged( int ) {}
void QgsGradientColorRampDialog::colorWidgetChanged( const QColor & ) {}
void QgsGradientColorRampDialog::mPlotAlphaCheckbox_toggled( bool ) {}
void QgsGradientColorRampDialog::mPlotHueCheckbox_toggled( bool ) {}
void QgsGradientColorRampDialog::mPlotLightnessCheckbox_toggled( bool ) {}
void QgsGradientColorRampDialog::mPlotSaturationCheckbox_toggled( bool ) {}
void QgsGradientColorRampDialog::mPositionSpinBox_valueChanged( double ) {}
void QgsGradientColorRampDialog::plotMouseMove( QPointF ) {}
void QgsGradientColorRampDialog::plotMousePress( QPointF ) {}
void QgsGradientColorRampDialog::plotMouseRelease( QPointF ) {}
void QgsGradientColorRampDialog::selectedStopChanged( const QgsGradientStop & ) {}
void QgsGradientColorRampDialog::showHelp() {}

// --- QgsRasterHistogramWidget ---
#include "raster/qgsrasterhistogramwidget.h"

QgsRasterHistogramWidget::QgsRasterHistogramWidget( QgsRasterLayer *layer, QWidget *parent )
  : QgsMapLayerConfigWidget( layer, nullptr, parent )
{
  setLayout( new QVBoxLayout( this ) );
}
bool QgsRasterHistogramWidget::histoSaveAsImage( const QString &, int, int, int ) { return false; }
void QgsRasterHistogramWidget::setRendererWidget( const QString &, QgsRasterRendererWidget * ) {}
void QgsRasterHistogramWidget::setActive( bool ) {}
bool QgsRasterHistogramWidget::computeHistogram( bool ) { return false; }
void QgsRasterHistogramWidget::histoAction( const QString &, bool ) {}
void QgsRasterHistogramWidget::setSelectedBand( int ) {}
void QgsRasterHistogramWidget::refreshHistogram() {}
void QgsRasterHistogramWidget::apply() {}
void QgsRasterHistogramWidget::mSaveAsImageButton_clicked() {}
void QgsRasterHistogramWidget::cboHistoBand_currentIndexChanged( int ) {}
void QgsRasterHistogramWidget::applyHistoMin() {}
void QgsRasterHistogramWidget::applyHistoMax() {}
void QgsRasterHistogramWidget::btnHistoMin_toggled() {}
void QgsRasterHistogramWidget::btnHistoMax_toggled() {}
void QgsRasterHistogramWidget::histoPickerSelected( QPointF ) {}
void QgsRasterHistogramWidget::histoPickerSelectedQwt5( QwtDoublePoint ) {}
void QgsRasterHistogramWidget::histoActionTriggered( QAction * ) {}
void QgsRasterHistogramWidget::updateHistoMarkers() {}
void QgsRasterHistogramWidget::btnHistoCompute_clicked() {}

// --- QgsSQLComposerDialog ---
#include "qgssqlcomposerdialog.h"

QgsSQLComposerDialog::QgsSQLComposerDialog( QWidget *parent, Qt::WindowFlags fl )
  : QgsSubsetStringEditorInterface( parent, fl )
{
  setLayout( new QVBoxLayout( this ) );
}
QgsSQLComposerDialog::~QgsSQLComposerDialog() = default;
QString QgsSQLComposerDialog::sql() const { return QString(); }
void QgsSQLComposerDialog::setSql( const QString & ) {}
void QgsSQLComposerDialog::buildSQLFromFields() {}
void QgsSQLComposerDialog::mAddJoinButton_clicked() {}
void QgsSQLComposerDialog::mColumnsCombo_currentIndexChanged( int ) {}
void QgsSQLComposerDialog::mFunctionsCombo_currentIndexChanged( int ) {}
void QgsSQLComposerDialog::mOperatorsCombo_currentIndexChanged( int ) {}
void QgsSQLComposerDialog::mRemoveJoinButton_clicked() {}
void QgsSQLComposerDialog::mSpatialPredicatesCombo_currentIndexChanged( int ) {}
void QgsSQLComposerDialog::mTableJoins_itemSelectionChanged() {}
void QgsSQLComposerDialog::mTablesCombo_currentIndexChanged( int ) {}
void QgsSQLComposerDialog::reset() {}
void QgsSQLComposerDialog::showHelp() {}
void QgsSQLComposerDialog::splitSQLIntoFields() {}
bool QgsSQLComposerDialog::eventFilter( QObject *o, QEvent *e ) { return QDialog::eventFilter( o, e ); }
void QgsSQLComposerDialog::accept() { QDialog::accept(); }

// --- QgsQueryResultWidget & dialogs ---
#include "qgsqueryresultwidget.h"

// ANTIGRAVITY: real entry mirroring upstream qgsqueryresultwidget.cpp
// (a nullptr static would segfault on dereference and drop the key from QgsSettingsTree)
const QgsSettingsEntryString *QgsQueryResultWidget::settingLastSourceFolder = new QgsSettingsEntryString( u"last-source-folder"_s, sTreeSqlQueries, QString(), u"Last used folder for SQL source files"_s );

QgsQueryResultItemDelegate::QgsQueryResultItemDelegate( QObject *parent )
  : QStyledItemDelegate( parent ) {}
QString QgsQueryResultItemDelegate::displayText( const QVariant &value, const QLocale &locale ) const
{
  return QStyledItemDelegate::displayText( value, locale );
}

QgsQueryResultWidget::QgsQueryResultWidget( QWidget *parent, QgsAbstractDatabaseProviderConnection * )
  : QWidget( parent )
{
  setLayout( new QVBoxLayout( this ) );
}
QgsQueryResultWidget::~QgsQueryResultWidget() = default;
void QgsQueryResultWidget::setSqlVectorLayerOptions( const QgsAbstractDatabaseProviderConnection::SqlVectorLayerOptions & ) {}
void QgsQueryResultWidget::setWidgetMode( QueryWidgetMode ) {}
void QgsQueryResultWidget::setConnection( QgsAbstractDatabaseProviderConnection * ) {}
void QgsQueryResultWidget::setQuery( const QString & ) {}
bool QgsQueryResultWidget::promptUnsavedChanges() { return true; }
void QgsQueryResultWidget::notify( const QString &, const QString &, Qgis::MessageLevel ) {}
void QgsQueryResultWidget::executeQuery() {}
void QgsQueryResultWidget::showError( const QString &, const QString &, bool ) {}
void QgsQueryResultWidget::tokensReady( const QStringList & ) {}
void QgsQueryResultWidget::copyResults() {}
void QgsQueryResultWidget::copyResults( int, int, int, int ) {}
void QgsQueryResultWidget::openQuery() {}
void QgsQueryResultWidget::populatePresetQueryMenu() {}
void QgsQueryResultWidget::saveQuery( bool ) {}
void QgsQueryResultWidget::setHasChanged( bool ) {}
void QgsQueryResultWidget::showHistoryPanel( bool ) {}
void QgsQueryResultWidget::updateButtons() {}

QgsQueryResultPanelWidget::QgsQueryResultPanelWidget( QWidget *parent, QgsAbstractDatabaseProviderConnection * )
  : QgsPanelWidget( parent )
{
  setLayout( new QVBoxLayout( this ) );
}
QgsQueryResultPanelWidget::~QgsQueryResultPanelWidget() = default;
QgsCodeEditorSQL *QgsQueryResultPanelWidget::sqlEditor() { return nullptr; }
QgsCodeEditorWidget *QgsQueryResultPanelWidget::codeEditorWidget() { return nullptr; }
void QgsQueryResultPanelWidget::copySelection() {}
void QgsQueryResultPanelWidget::showCellContextMenu( QPoint ) {}
void QgsQueryResultPanelWidget::updateButtons() {}
void QgsQueryResultPanelWidget::copyResults( int, int, int, int ) {}
void QgsQueryResultPanelWidget::copyResults() {}
void QgsQueryResultPanelWidget::executeQuery() {}
void QgsQueryResultPanelWidget::notify( const QString &, const QString &, Qgis::MessageLevel ) {}
void QgsQueryResultPanelWidget::showError( const QString &, const QString &, bool ) {}
void QgsQueryResultPanelWidget::tokensReady( const QStringList & ) {}
void QgsQueryResultPanelWidget::setWidgetMode( QgsQueryResultWidget::QueryWidgetMode ) {}
void QgsQueryResultPanelWidget::setConnection( QgsAbstractDatabaseProviderConnection * ) {}
void QgsQueryResultPanelWidget::setSqlVectorLayerOptions( const QgsAbstractDatabaseProviderConnection::SqlVectorLayerOptions & ) {}
void QgsQueryResultPanelWidget::setQuery( const QString & ) {}

QgsQueryResultDialog::QgsQueryResultDialog( QgsAbstractDatabaseProviderConnection *, QWidget *parent )
  : QDialog( parent )
{
  setLayout( new QVBoxLayout( this ) );
}
void QgsQueryResultDialog::closeEvent( QCloseEvent *e ) { QDialog::closeEvent( e ); }

QgsQueryResultMainWindow::QgsQueryResultMainWindow( QgsAbstractDatabaseProviderConnection *, const QString & )
{
}
void QgsQueryResultMainWindow::closeEvent( QCloseEvent *e ) { QMainWindow::closeEvent( e ); }

// --- History Providers ---
#include "qgsdbqueryhistoryprovider.h"
#include "processing/qgsprocessinghistoryprovider.h"

QgsDatabaseQueryHistoryProvider::QgsDatabaseQueryHistoryProvider() = default;
QString QgsDatabaseQueryHistoryProvider::id() const { return QStringLiteral( "dbquery" ); }
QgsHistoryEntryNode *QgsDatabaseQueryHistoryProvider::createNodeForEntry( const QgsHistoryEntry &, const QgsHistoryWidgetContext & ) { return nullptr; }
void QgsDatabaseQueryHistoryProvider::updateNodeForEntry( QgsHistoryEntryNode *, const QgsHistoryEntry &, const QgsHistoryWidgetContext & ) {}

QgsDatabaseQueryHistoryWidget::QgsDatabaseQueryHistoryWidget( Qgis::HistoryProviderBackends backends, QgsHistoryProviderRegistry *registry, const QgsHistoryWidgetContext &context, QWidget *parent )
  : QgsHistoryWidget( QStringLiteral( "dbquery" ), backends, registry, context, parent )
{
}
void QgsDatabaseQueryHistoryWidget::emitSqlTriggered( const QString &, const QString &, const QString & ) {}

QgsProcessingHistoryProvider::QgsProcessingHistoryProvider() = default;
QString QgsProcessingHistoryProvider::id() const { return QStringLiteral( "processing" ); }
void QgsProcessingHistoryProvider::portOldLog() {}
QgsHistoryEntryNode *QgsProcessingHistoryProvider::createNodeForEntry( const QgsHistoryEntry &, const QgsHistoryWidgetContext & ) { return nullptr; }
void QgsProcessingHistoryProvider::updateNodeForEntry( QgsHistoryEntryNode *, const QgsHistoryEntry &, const QgsHistoryWidgetContext & ) {}



