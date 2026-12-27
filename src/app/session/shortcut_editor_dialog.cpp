// shortcut_editor_dialog.cpp — implementation of the shortcut editor (see
// shortcut_editor_dialog.h).
#include "shortcut_editor_dialog.h"

#include "app/design_tokens.h"
#include "dialogs/dialog_utils.h"
#include "main_window.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace sicnu::app::session
{
namespace
{
constexpr const char *kShortcutsGroup = "preferences/shortcuts";

/// The editor lists named actions only: unnamed ones cannot be addressed by
/// a persistence key, and shortcut-less actions are not part of the editor's
/// population (DECISIONS D-014).
bool editorPopulation( QAction *action )
{
  return action && !action->objectName().isEmpty() && !action->shortcut().isEmpty();
}
} // namespace

QString ShortcutEditorDialog::persistedShortcut( const QString &objectName )
{
  if ( objectName.isEmpty() )
    return QString();
  QSettings settings;
  settings.beginGroup( QLatin1String( kShortcutsGroup ) );
  return settings.value( objectName ).toString();
}

void ShortcutEditorDialog::setPersistedShortcut( const QString &objectName,
                                                 const QString &portableSequence )
{
  if ( objectName.isEmpty() )
    return;
  QSettings settings;
  settings.beginGroup( QLatin1String( kShortcutsGroup ) );
  if ( portableSequence.isEmpty() )
    settings.remove( objectName );
  else
    settings.setValue( objectName, portableSequence );
}

void ShortcutEditorDialog::applyPersistedShortcuts( QWidget *window )
{
  if ( !window )
    return;
  QSettings settings;
  settings.beginGroup( QLatin1String( kShortcutsGroup ) );
  const QStringList overriddenNames = settings.childKeys();
  if ( overriddenNames.isEmpty() )
    return;
  for ( const QString &name : overriddenNames )
  {
    const QString portable = settings.value( name ).toString();
    const QKeySequence sequence = QKeySequence( portable, QKeySequence::PortableText );
    for ( QAction *action : window->findChildren<QAction *>() )
    {
      if ( action->objectName() != name )
        continue;
      // An empty portable string (or an unparsable one) means "no shortcut"
      // — the persisted state wins over the factory default, honestly.
      action->setShortcut( sequence );
      break;
    }
  }
}

ShortcutEditorDialog::ShortcutEditorDialog( QWidget *parent )
  : QDialog( parent )
{
  setWindowTitle( tr( "Keyboard Shortcuts" ) );
  setObjectName( QStringLiteral( "SessionShortcutEditorDialog" ) );
  SicnuUi::polishDialog( this, 560 );
  // Factory semantics (review #2 F-02): when hosted by the shell, "restore
  // default" reads the shell's PRE-OVERRIDE snapshot (factoryShortcut) —
  // reaching the build's real default even though the live actions already
  // carry persisted overrides. A non-shell parent (tests, plain widgets)
  // falls back to snapshotting the CURRENT sequences; a null parent is
  // legal per the header default — guard the snapshot (review #2 F-19).
  if ( parentWidget() )
  {
    for ( QAction *action : parentWidget()->findChildren<QAction *>() )
    {
      if ( editorPopulation( action ) )
        m_factoryShortcuts.insert( action->objectName(), action->shortcut() );
    }
  }

  auto *layout = SicnuUi::makeDialogRootLayout( this );

  m_filter = new QLineEdit( this );
  m_filter->setObjectName( QStringLiteral( "shortcutEditorFilter" ) );
  m_filter->setPlaceholderText( tr( "Search by name, object name or sequence" ) );
  m_filter->setClearButtonEnabled( true );
  m_filter->setAccessibleName( tr( "Shortcut search" ) );
  layout->addWidget( m_filter );

  m_table = new QTableWidget( this );
  m_table->setObjectName( QStringLiteral( "shortcutEditorTable" ) );
  m_table->setColumnCount( 3 );
  m_table->setHorizontalHeaderLabels(
    { tr( "Action" ), tr( "Shortcut" ), QString() } );
  m_table->horizontalHeader()->setSectionResizeMode( 0, QHeaderView::Stretch );
  m_table->horizontalHeader()->setSectionResizeMode( 1, QHeaderView::Stretch );
  m_table->horizontalHeader()->setSectionResizeMode( 2, QHeaderView::ResizeToContents );
  m_table->verticalHeader()->setVisible( false );
  m_table->setSelectionBehavior( QAbstractItemView::SelectRows );
  m_table->setEditTriggers( QAbstractItemView::NoEditTriggers );
  layout->addWidget( m_table, 1 );

  const bool dark = SicnuUi::Tokens::themeIsDark( this );
  m_conflictLabel = new QLabel( this );
  m_conflictLabel->setObjectName( QStringLiteral( "shortcutEditorConflictLabel" ) );
  m_conflictLabel->setStyleSheet(
    QStringLiteral( "color: %1;" )
      .arg( SicnuUi::Tokens::statusWarn( dark ).name() ) );
  layout->addWidget( m_conflictLabel );

  auto *buttonRow = new QHBoxLayout();
  m_restoreAllButton = new QPushButton( tr( "Restore all defaults" ), this );
  m_restoreAllButton->setObjectName( QStringLiteral( "shortcutEditorRestoreAllButton" ) );
  auto *okButton = new QPushButton( tr( "OK" ), this );
  okButton->setObjectName( QStringLiteral( "shortcutEditorOkButton" ) );
  auto *cancelButton = new QPushButton( tr( "Cancel" ), this );
  buttonRow->addStretch( 1 );
  buttonRow->addWidget( m_restoreAllButton );
  buttonRow->addWidget( okButton );
  buttonRow->addWidget( cancelButton );
  layout->addLayout( buttonRow );
  SicnuUi::markPrimary( okButton );
  SicnuUi::markSecondary( m_restoreAllButton );
  SicnuUi::markSecondary( cancelButton );

  connect( m_filter, &QLineEdit::textChanged, this, &ShortcutEditorDialog::onFilterChanged );
  connect( m_restoreAllButton, &QPushButton::clicked, this,
           &ShortcutEditorDialog::onRestoreAll );
  connect( okButton, &QPushButton::clicked, this, &ShortcutEditorDialog::onAccept );
  connect( cancelButton, &QPushButton::clicked, this, &QDialog::reject );

  populate();
  refreshConflicts();
}

void ShortcutEditorDialog::populate()
{
  // Population = named, shortcut-bearing actions of the owning window,
  // sorted by visible text for a scannable list.
  QList<QAction *> actions;
  if ( parentWidget() )
  {
    for ( QAction *action : parentWidget()->findChildren<QAction *>() )
    {
      if ( editorPopulation( action ) )
        actions.append( action );
    }
  }
  std::sort( actions.begin(), actions.end(),
             []( QAction *a, QAction *b ) { return a->text() < b->text(); } );

  m_table->setRowCount( actions.size() );
  for ( int row = 0; row < actions.size(); ++row )
  {
    QAction *action = actions[ row ];
    auto *nameItem = new QTableWidgetItem( action->text().remove( QLatin1Char( '&' ) ) );
    nameItem->setToolTip( action->objectName() );
    nameItem->setFlags( nameItem->flags() & ~Qt::ItemIsEditable );
    m_table->setItem( row, 0, nameItem );

    auto *editor = new QKeySequenceEdit( action->shortcut(), m_table );
    editor->setObjectName( QStringLiteral( "shortcutEditorSequence_%1" )
                             .arg( action->objectName() ) );
    editor->setAccessibleName( tr( "Shortcut for %1" ).arg( nameItem->text() ) );
    m_table->setCellWidget( row, 1, editor );

    auto *resetButton = new QPushButton( tr( "Default" ), m_table );
    resetButton->setObjectName( QStringLiteral( "shortcutEditorReset_%1" )
                                  .arg( action->objectName() ) );
    SicnuUi::markSecondary( resetButton );
    m_table->setCellWidget( row, 2, resetButton );

    connect( editor, &QKeySequenceEdit::keySequenceChanged, this,
             &ShortcutEditorDialog::onSequenceEdited );
    connect( resetButton, &QPushButton::clicked, this, &ShortcutEditorDialog::onRestoreRow );

    Row record;
    record.action = action;
    record.editor = editor;
    record.resetButton = resetButton;
    m_rows.append( record );
  }
}

QKeySequence ShortcutEditorDialog::factorySequence( QAction *action ) const
{
  // Shell-hosted: the window's pre-override snapshot is the factory truth.
  if ( const auto *shell = qobject_cast<const QgisDesktopWindow *>( parentWidget() ) )
  {
    const QKeySequence factory = shell->factoryShortcut( action->objectName() );
    if ( !factory.isEmpty() )
      return factory;
  }
  return m_factoryShortcuts.value( action->objectName() );
}

ShortcutEditorDialog::Row *ShortcutEditorDialog::rowForEditor( QObject *editor )
{
  for ( Row &row : m_rows )
  {
    if ( row.editor == editor )
      return &row;
  }
  return nullptr;
}

void ShortcutEditorDialog::onSequenceEdited()
{
  refreshConflicts();
}

void ShortcutEditorDialog::onRestoreRow()
{
  QPushButton *button = qobject_cast<QPushButton *>( sender() );
  if ( !button )
    return;
  for ( Row &row : m_rows )
  {
    if ( row.resetButton != button )
      continue;
    row.editor->setKeySequence( factorySequence( row.action ) );
    refreshConflicts();
    return;
  }
}

void ShortcutEditorDialog::onRestoreAll()
{
  for ( Row &row : m_rows )
    row.editor->setKeySequence( factorySequence( row.action ) );
  refreshConflicts();
}

void ShortcutEditorDialog::refreshConflicts()
{
  const bool dark = SicnuUi::Tokens::themeIsDark( this );
  const QColor conflictColor = SicnuUi::Tokens::statusError( dark );

  // Count rows sharing a non-empty sequence.
  QMultiMap<QString, int> bySequence;
  for ( int row = 0; row < m_table->rowCount(); ++row )
  {
    auto *editor = qobject_cast<QKeySequenceEdit *>( m_table->cellWidget( row, 1 ) );
    const QString sequence =
      editor ? editor->keySequence().toString( QKeySequence::PortableText ) : QString();
    if ( !sequence.isEmpty() )
      bySequence.insert( sequence, row );
  }

  int conflictRows = 0;
  for ( int row = 0; row < m_table->rowCount(); ++row )
  {
    auto *editor = qobject_cast<QKeySequenceEdit *>( m_table->cellWidget( row, 1 ) );
    const QString sequence =
      editor ? editor->keySequence().toString( QKeySequence::PortableText ) : QString();
    const bool conflict = !sequence.isEmpty() && bySequence.count( sequence ) > 1;
    m_table->item( row, 0 )->setBackground( conflict ? conflictColor : QColor() );
    if ( conflict )
      ++conflictRows;
  }
  m_conflictLabel->setText(
    conflictRows == 0
      ? tr( "No conflicts." )
      : tr( "%1 action(s) share a shortcut with another action." ).arg( conflictRows ) );
}

int ShortcutEditorDialog::conflictCount() const
{
  QMultiMap<QString, int> bySequence;
  for ( int row = 0; row < m_table->rowCount(); ++row )
  {
    auto *editor = qobject_cast<QKeySequenceEdit *>( m_table->cellWidget( row, 1 ) );
    const QString sequence =
      editor ? editor->keySequence().toString( QKeySequence::PortableText ) : QString();
    if ( !sequence.isEmpty() )
      bySequence.insert( sequence, row );
  }
  int conflictRows = 0;
  for ( auto it = bySequence.constBegin(); it != bySequence.constEnd(); ++it )
  {
    if ( bySequence.count( it.key() ) > 1 )
      ++conflictRows;
  }
  return conflictRows;
}

void ShortcutEditorDialog::onFilterChanged( const QString &text )
{
  const QString needle = text.trimmed();
  for ( int row = 0; row < m_table->rowCount(); ++row )
  {
    const QString name = m_table->item( row, 0 )->text();
    auto *editor = qobject_cast<QKeySequenceEdit *>( m_table->cellWidget( row, 1 ) );
    const QString sequence =
      editor ? editor->keySequence().toString( QKeySequence::NativeText ) : QString();
    const QString objectName = m_table->item( row, 0 )->toolTip();
    const bool visible = needle.isEmpty() || name.contains( needle, Qt::CaseInsensitive )
                         || objectName.contains( needle, Qt::CaseInsensitive )
                         || sequence.contains( needle, Qt::CaseInsensitive );
    m_table->setRowHidden( row, !visible );
  }
}

void ShortcutEditorDialog::onAccept()
{
  // Persist + apply in one pass. A row equal to the factory default clears
  // its persisted key (the default needs no override row in the INI).
  for ( const Row &row : m_rows )
  {
    const QString portable =
      row.editor->keySequence().toString( QKeySequence::PortableText );
    const QString factoryPortable =
      factorySequence( row.action ).toString( QKeySequence::PortableText );
    if ( portable == factoryPortable )
      setPersistedShortcut( row.action->objectName(), QString() );
    else
      setPersistedShortcut( row.action->objectName(), portable );
    row.action->setShortcut( row.editor->keySequence() );
  }
  accept();
}

} // namespace sicnu::app::session
