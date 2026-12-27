// start_page_dialog.cpp — the startup start page (see start_page_dialog.h).
// A thin chooser over the shell's own capabilities: four entries, the
// recent list projected from RecentProjects, no backend logic of its own.
#include "start_page_dialog.h"

#include "session/session_paths.h"

#include "app/design_tokens.h"
#include "dialogs/dialog_utils.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace sicnu::app::session
{
namespace
{
/// Latest entries first; pinned block on top of the list.
std::vector<RecentProjectEntry> orderedEntries(
  const std::vector<RecentProjectEntry> &entries )
{
  std::vector<RecentProjectEntry> ordered = entries;
  std::stable_sort( ordered.begin(), ordered.end(),
                    []( const RecentProjectEntry &a, const RecentProjectEntry &b ) {
                      return a.pin != b.pin ? a.pin > b.pin : a.openedAtMs > b.openedAtMs;
                    } );
  return ordered;
}
} // namespace

StartPageDialog::StartPageDialog( QWidget *parent )
  : QDialog( parent )
{
  setWindowTitle( tr( "Welcome to SICNU GEO RS" ) );
  setObjectName( QStringLiteral( "SessionStartPageDialog" ) );
  SicnuUi::polishDialog( this, 520 );

  auto *layout = SicnuUi::makeDialogRootLayout( this );

  // ── Entries (新建 / 打开 / 最近 / 快速体检) ──────────────────────────
  auto *entryCard = SicnuUi::makeSection( this, tr( "Start" ), QString() );
  auto *entryRow = new QHBoxLayout();
  auto *newButton = new QPushButton( tr( "New Project" ), entryCard );
  newButton->setObjectName( QStringLiteral( "startPageNewButton" ) );
  auto *openButton = new QPushButton( tr( "Open Project…" ), entryCard );
  openButton->setObjectName( QStringLiteral( "startPageOpenButton" ) );
  auto *checkupButton = new QPushButton( tr( "Quick Checkup" ), entryCard );
  checkupButton->setObjectName( QStringLiteral( "startPageCheckupButton" ) );
  checkupButton->setToolTip( tr( "Open the Data Doctor to check data and environment availability" ) );
  entryRow->addWidget( newButton );
  entryRow->addWidget( openButton );
  entryRow->addWidget( checkupButton );
  entryRow->addStretch( 1 );
  {
    auto *cardLayout = entryCard->layout();
    if ( auto *v = qobject_cast<QVBoxLayout *>( cardLayout ) )
      v->addLayout( entryRow );
  }
  layout->addWidget( entryCard );

  // ── Recent projects ──────────────────────────────────────────────────
  auto *recentCard = SicnuUi::makeSection( this, tr( "Recent Projects" ), QString() );
  m_recentList = new QListWidget( recentCard );
  m_recentList->setObjectName( QStringLiteral( "startPageRecentList" ) );
  m_recentList->setAccessibleName( tr( "Recent projects" ) );
  m_recentHint = new QLabel( recentCard );
  m_recentHint->setObjectName( QStringLiteral( "startPageRecentHint" ) );
  {
    auto *cardLayout = qobject_cast<QVBoxLayout *>( recentCard->layout() );
    if ( cardLayout )
    {
      cardLayout->addWidget( m_recentList, 1 );
      cardLayout->addWidget( m_recentHint );
    }
  }
  layout->addWidget( recentCard, 1 );

  auto *closeRow = new QHBoxLayout();
  auto *closeButton = new QPushButton( tr( "Enter Empty Session" ), this );
  closeButton->setObjectName( QStringLiteral( "startPageCloseButton" ) );
  closeRow->addStretch( 1 );
  closeRow->addWidget( closeButton );
  layout->addLayout( closeRow );

  SicnuUi::markPrimary( newButton );
  SicnuUi::markSecondary( openButton );
  SicnuUi::markSecondary( checkupButton );
  SicnuUi::markSecondary( closeButton );

  connect( newButton, &QPushButton::clicked, this, [this]() {
    m_chosenProjectPath.clear();
    emit newProjectRequested();
    accept();
  } );
  connect( openButton, &QPushButton::clicked, this, [this]() {
    m_chosenProjectPath.clear();
    emit openProjectRequested();
    accept();
  } );
  connect( checkupButton, &QPushButton::clicked, this, [this]() {
    emit quickCheckupRequested();
    accept();
  } );
  connect( closeButton, &QPushButton::clicked, this, &QDialog::accept );
  connect( m_recentList, &QListWidget::itemActivated, this,
           &StartPageDialog::onRecentActivated );
  connect( m_recentList, &QListWidget::itemDoubleClicked, this,
           &StartPageDialog::onRecentActivated );

  // ── Project the recent list (read-time missing marks) ────────────────
  m_entries = orderedEntries( RecentProjects::list( sessionDataDir().toStdString() ) );
  if ( m_entries.empty() )
  {
    m_recentHint->setText( tr( "No project has been opened yet." ) );
    m_recentList->setEnabled( false );
    return;
  }
  const bool dark = SicnuUi::Tokens::themeIsDark( this );
  for ( const RecentProjectEntry &entry : m_entries )
  {
    const QString path = QString::fromStdString( entry.path );
    QString label = QFileInfo( path ).fileName();
    if ( label.isEmpty() )
      label = path;
    if ( entry.pin )
      label = QStringLiteral( "★ " ) + label;
    auto *item = new QListWidgetItem( label, m_recentList );
    item->setToolTip( path );
    item->setData( Qt::UserRole, path );
    if ( entry.missing )
    {
      item->setText( label + tr( " (missing)" ) );
      item->setFlags( item->flags() & ~Qt::ItemIsEnabled );
      const QColor err = SicnuUi::Tokens::statusError( dark );
      item->setForeground( err );
      item->setToolTip( path + QStringLiteral( "\n" ) + tr( "File does not exist" ) );
    }
    m_recentList->addItem( item );
  }
  if ( m_recentList->count() > 0 )
    m_recentList->setCurrentRow( 0 );
}

void StartPageDialog::onRecentActivated( QListWidgetItem *item )
{
  if ( !item || !item->flags().testFlag( Qt::ItemIsEnabled ) )
    return;
  m_chosenProjectPath = item->data( Qt::UserRole ).toString();
  if ( m_chosenProjectPath.isEmpty() )
    return;
  emit projectChosen( m_chosenProjectPath );
  accept();
}

} // namespace sicnu::app::session
