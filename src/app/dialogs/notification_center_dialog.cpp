/***************************************************************************
  app/dialogs/notification_center_dialog.cpp — Notification Center panel
  (GOAL 02 WP A). Contract in the header.
 ***************************************************************************/

#include "app/dialogs/notification_center_dialog.h"

#include "app/diagnostics_bundle.h"
#include "app/notification_store.h"
#include "app/design_tokens.h"
#include "processing/framework/task_center.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <QtConcurrent/QtConcurrentRun>

#include <QFutureWatcher>

namespace sicnu::app
{
namespace
{

constexpr int kRoleNotificationId = Qt::UserRole;
constexpr int kPollIntervalMs = 1000;

QString severityText( const std::string &severity )
{
    return QString::fromStdString( severity );
}

QString formatTime( long long createdAtMs )
{
    return QDateTime::fromMSecsSinceEpoch( createdAtMs )
        .toString( QStringLiteral( "yyyy-MM-dd HH:mm:ss" ) );
}

} // namespace

NotificationCenterDialog::NotificationCenterDialog( QWidget *parent )
    : QWidget( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( SicnuUi::Tokens::spacing( 2 ),
                                SicnuUi::Tokens::spacing( 2 ),
                                SicnuUi::Tokens::spacing( 2 ),
                                SicnuUi::Tokens::spacing( 2 ) );
    layout->setSpacing( SicnuUi::Tokens::spacing( 1 ) );

    auto *filterRow = new QHBoxLayout();
    filterRow->setSpacing( SicnuUi::Tokens::spacing( 1 ) );
    m_sourceFilter = new QComboBox( this );
    m_sourceFilter->setToolTip( tr( "Filter by alert source" ) );
    m_severityFilter = new QComboBox( this );
    m_severityFilter->setToolTip( tr( "Filter by severity" ) );
    m_unacknowledgedOnly = new QCheckBox( tr( "Unacknowledged only" ), this );
    m_countLabel = new QLabel( this );
    m_countLabel->setStyleSheet(
        QStringLiteral( "color: %1;" )
            .arg( SicnuUi::Tokens::themeIsDark( this )
                      ? SicnuUi::Tokens::Dark::inkSecondary.name()
                      : SicnuUi::Tokens::Light::inkSecondary.name() ) );
    filterRow->addWidget( m_sourceFilter );
    filterRow->addWidget( m_severityFilter );
    filterRow->addWidget( m_unacknowledgedOnly );
    filterRow->addStretch();
    filterRow->addWidget( m_countLabel );

    m_tree = new QTreeWidget( this );
    m_tree->setObjectName( QStringLiteral( "notificationTree" ) );
    m_tree->setRootIsDecorated( false );
    m_tree->setAllColumnsShowFocus( true );
    m_tree->setSelectionMode( QAbstractItemView::ExtendedSelection );
    m_tree->setColumnCount( 5 );
    m_tree->setHeaderLabels( { tr( "Source" ),
                               tr( "Severity" ),
                               tr( "Title" ),
                               tr( "Detail" ),
                               tr( "Time" ) } );
    m_tree->header()->setSectionResizeMode( 2, QHeaderView::Stretch );
    m_tree->header()->setSectionResizeMode( 3, QHeaderView::Stretch );

    auto *buttonRow = new QHBoxLayout();
    buttonRow->setSpacing( SicnuUi::Tokens::spacing( 1 ) );
    m_acknowledgeButton = new QPushButton( tr( "Acknowledge selected" ), this );
    m_acknowledgeButton->setObjectName( QStringLiteral( "notificationAcknowledgeButton" ) );
    m_acknowledgeAllButton = new QPushButton( tr( "Acknowledge all" ), this );
    m_acknowledgeAllButton->setObjectName( QStringLiteral( "notificationAcknowledgeAllButton" ) );
    m_clearButton = new QPushButton( tr( "Clear acknowledged" ), this );
    m_clearButton->setObjectName( QStringLiteral( "notificationClearButton" ) );
    m_bundleButton = new QPushButton( tr( "Create support bundle" ), this );
    m_bundleButton->setObjectName( QStringLiteral( "notificationBundleButton" ) );
    m_bundleButton->setToolTip(
        tr( "Package environment diagnosis, receipts, metrics, fault registry "
            "and log tails into one redacted zip for support" ) );
    buttonRow->addWidget( m_acknowledgeButton );
    buttonRow->addWidget( m_acknowledgeAllButton );
    buttonRow->addWidget( m_clearButton );
    buttonRow->addWidget( m_bundleButton );
    buttonRow->addStretch();

    layout->addLayout( filterRow );
    layout->addWidget( m_tree );
    layout->addLayout( buttonRow );

    connect( m_sourceFilter, &QComboBox::currentIndexChanged,
             this, &NotificationCenterDialog::refresh );
    connect( m_severityFilter, &QComboBox::currentIndexChanged,
             this, &NotificationCenterDialog::refresh );
    connect( m_unacknowledgedOnly, &QCheckBox::toggled,
             this, &NotificationCenterDialog::refresh );
    connect( m_acknowledgeButton, &QPushButton::clicked,
             this, &NotificationCenterDialog::acknowledgeSelected );
    connect( m_acknowledgeAllButton, &QPushButton::clicked,
             this, &NotificationCenterDialog::acknowledgeAll );
    connect( m_clearButton, &QPushButton::clicked,
             this, &NotificationCenterDialog::clearAcknowledged );
    connect( m_bundleButton, &QPushButton::clicked,
             this, &NotificationCenterDialog::createSupportBundle );

    // Task Center failed-terminal source: the dock lives as long as the main
    // window, so failures land here even while the panel is hidden. Queued:
    // taskUpdated can fire on worker threads (DECISIONS D-009).
    connect( &TaskCenter::instance(), &TaskCenter::taskUpdated,
             this, &NotificationCenterDialog::onTaskUpdated,
             Qt::QueuedConnection );

    // Event-driven refresh would need Qt signals in the Qt-free store; poll
    // at the observability panel's cadence while visible (same precedent).
    m_refreshTimer = new QTimer( this );
    m_refreshTimer->setInterval( kPollIntervalMs );
    connect( m_refreshTimer, &QTimer::timeout, this, &NotificationCenterDialog::refresh );
}

void NotificationCenterDialog::showEvent( QShowEvent *event )
{
    QWidget::showEvent( event );
    refresh();
    m_refreshTimer->start();
}

void NotificationCenterDialog::hideEvent( QHideEvent *event )
{
    QWidget::hideEvent( event );
    m_refreshTimer->stop();
}

NotificationCenterDialog::~NotificationCenterDialog() = default;

void NotificationCenterDialog::setStorePathProvider(
    std::function<std::string()> provider )
{
    m_storePathProvider = std::move( provider );
    refresh();
}

void NotificationCenterDialog::refreshForTests()
{
    refresh();
}

void NotificationCenterDialog::refresh()
{
    if ( m_storePathProvider )
    {
        const std::string path = m_storePathProvider();
        if ( !path.empty() && path != NotificationStore::instance().databasePath() )
            NotificationStore::instance().open( path );
        else if ( path.empty() && !NotificationStore::instance().databasePath().empty() )
            NotificationStore::instance().close(); // workspace closed (review R2-15)
    }

    NotificationFilter filter;
    const QString source = currentSourceFilter();
    if ( !source.isEmpty() )
        filter.sources = { source.toStdString() };
    const QString severity = currentSeverityFilter();
    if ( !severity.isEmpty() )
        filter.severities = { severity.toStdString() };
    filter.unacknowledgedOnly = m_unacknowledgedOnly->isChecked();

    const std::vector<NotificationRecord> rows =
        NotificationStore::instance().list( filter );
    const NotificationStore::Counts counts = NotificationStore::instance().counts();

    const QSignalBlocker sourceBlocker( m_sourceFilter );
    const QSignalBlocker severityBlocker( m_severityFilter );
    const QString previousSource = m_sourceFilter->currentData().toString();
    const QString previousSeverity = m_severityFilter->currentData().toString();
    rebuildSourceFilter();
    int sourceIndex = m_sourceFilter->findData( previousSource );
    if ( sourceIndex < 0 )
        sourceIndex = 0;
    m_sourceFilter->setCurrentIndex( sourceIndex );
    int severityIndex = m_severityFilter->findData( previousSeverity );
    if ( severityIndex < 0 )
        severityIndex = 0;
    m_severityFilter->setCurrentIndex( severityIndex );

    m_tree->clear();
    const bool dark = SicnuUi::Tokens::themeIsDark( this );
    for ( const NotificationRecord &row : rows )
    {
        auto *sourceItem = new QTreeWidgetItem( m_tree );
        sourceItem->setText( 0, QString::fromStdString( row.source ) );
        sourceItem->setText( 1, severityText( row.severity ) );
        sourceItem->setText( 2, QString::fromStdString( row.title ) );
        sourceItem->setText( 3, QString::fromStdString( row.detail ) );
        sourceItem->setText( 4, formatTime( row.createdAtMs ) );
        sourceItem->setData( 0, kRoleNotificationId, static_cast<qulonglong>( row.id ) );
        sourceItem->setToolTip( 2, QString::fromStdString( row.detail ) );
        if ( row.acknowledgedAtMs > 0 )
            sourceItem->setText( 1, tr( "%1 · acknowledged" ).arg( severityText( row.severity ) ) );
        QColor severityColor;
        if ( row.severity == "error" )
            severityColor = SicnuUi::Tokens::statusError( dark );
        else if ( row.severity == "warning" )
            severityColor = SicnuUi::Tokens::statusWarn( dark );
        else
            severityColor = dark ? SicnuUi::Tokens::Dark::inkSecondary
                                 : SicnuUi::Tokens::Light::inkSecondary;
        sourceItem->setForeground( 1, severityColor );
        if ( row.acknowledgedAtMs > 0 )
            sourceItem->setForeground(
                0, dark ? SicnuUi::Tokens::Dark::inkSecondary
                        : SicnuUi::Tokens::Light::inkSecondary );
    }
    m_countLabel->setText( tr( "%1 alerts · %2 unacknowledged" )
                               .arg( counts.total )
                               .arg( counts.unacknowledged ) );
}

void NotificationCenterDialog::rebuildSourceFilter()
{
    m_sourceFilter->clear();
    m_sourceFilter->addItem( tr( "All sources" ), QString() );
    m_severityFilter->clear();
    m_severityFilter->addItem( tr( "All severities" ), QString() );
    QStringList sources;
    QStringList severities;
    for ( const NotificationRecord &row : NotificationStore::instance().list( {} ) )
    {
        const QString source = QString::fromStdString( row.source );
        const QString severity = QString::fromStdString( row.severity );
        if ( !sources.contains( source ) )
            sources.append( source );
        if ( !severities.contains( severity ) )
            severities.append( severity );
    }
    sources.sort();
    severities.sort();
    for ( const QString &source : sources )
        m_sourceFilter->addItem( source, source );
    for ( const QString &severity : severities )
        m_severityFilter->addItem( severity, severity );
}

QString NotificationCenterDialog::currentSourceFilter() const
{
    return m_sourceFilter->currentData().toString();
}

QString NotificationCenterDialog::currentSeverityFilter() const
{
    return m_severityFilter->currentData().toString();
}

void NotificationCenterDialog::onTaskUpdated( const sicnu::AlgorithmTaskInfo &info )
{
    if ( info.status != TaskStatus::Failed )
        return;
    const QString name = info.algorithmName.isEmpty() ? info.algorithmId
                                                      : info.algorithmName;
    NotificationStore::instance().append(
        "task-center", "error",
        tr( "Task failed: %1" ).arg( name ).toStdString(),
        info.errorMessage.toStdString() );
    refresh();
}

void NotificationCenterDialog::acknowledgeSelected()
{
    std::vector<long long> ids;
    for ( QTreeWidgetItem *item : m_tree->selectedItems() )
        ids.push_back( static_cast<long long>(
            item->data( 0, kRoleNotificationId ).toULongLong() ) );
    if ( ids.empty() )
        return;
    NotificationStore::instance().acknowledge( ids, 0 );
    emit notificationActionFeedback( tr( "Acknowledged %1 notification(s)" ).arg( ids.size() ) );
    refresh();
}

void NotificationCenterDialog::acknowledgeAll()
{
    const long long count = NotificationStore::instance().acknowledgeAll( 0 );
    emit notificationActionFeedback( tr( "Acknowledged %1 notification(s)" ).arg( count ) );
    refresh();
}

void NotificationCenterDialog::clearAcknowledged()
{
    const long long count = NotificationStore::instance().clearAcknowledged();
    emit notificationActionFeedback( tr( "Cleared %1 acknowledged notification(s)" ).arg( count ) );
    refresh();
}

void NotificationCenterDialog::createSupportBundle()
{
    const QString suggested = QStringLiteral( "sicnu-support-bundle-%1.zip" )
        .arg( QDateTime::fromMSecsSinceEpoch( sicnu::app::notificationNowMs() )
                  .toString( QStringLiteral( "yyyyMMdd-HHmmss" ) ) );
    QString target = QFileDialog::getSaveFileName(
        this, tr( "Create support bundle" ), suggested,
        tr( "Zip archives (*.zip)" ) );
    if ( target.isEmpty() )
        return;
    if ( !target.endsWith( QStringLiteral( ".zip" ), Qt::CaseInsensitive ) )
        target += QStringLiteral( ".zip" );

    // Collection runs on a worker (review R2-10): the trace tail + five
    // regex passes can take seconds, and the GUI thread must not freeze.
    auto staging = std::make_shared<QTemporaryDir>();
    if ( !staging->isValid() )
    {
        emit notificationActionFeedback(
            tr( "Support bundle failed: no staging directory" ) );
        return;
    }
    sicnu::app::bundle::BundleOptions options;
    // X-EN-04-F09: the BundleOptions string fields carry UTF-8 bytes.
    // toStdString() on a QString is the process ANSI code page on Windows —
    // a Chinese staging/target path would arrive mangled. toUtf8() is
    // byte-exact on every platform, and the fs::path conversion inside the
    // bundle builder decodes through portable::pathFromUtf8.
    options.stagingDir = staging->path().toUtf8().toStdString();
    options.targetZip = target.toUtf8().toStdString();
    options.installationPrefix = QDir::cleanPath(
        QCoreApplication::applicationDirPath() + QStringLiteral( "/.." ) )
        .toUtf8().toStdString();
    options.version = QCoreApplication::applicationVersion().toStdString();
    options.logFilePaths = sicnu::app::bundle::defaultTraceLogPaths();

    m_bundleButton->setEnabled( false );
    auto *watcher = new QFutureWatcher<sicnu::app::bundle::BundleOutcome>( this );
    connect( watcher, &QFutureWatcher<sicnu::app::bundle::BundleOutcome>::finished,
             this, [ this, watcher, target ]()
             {
                 watcher->deleteLater();
                 m_bundleButton->setEnabled( true );
                 const sicnu::app::bundle::BundleOutcome outcome = watcher->result();
                 if ( !outcome.ok )
                 {
                     emit notificationActionFeedback(
                         tr( "Support bundle failed: %1" ).arg(
                             QString::fromStdString( outcome.error ) ) );
                     return;
                 }
                 emit notificationActionFeedback(
                     outcome.partial
                         ? tr( "Support bundle written: %1 (partial — %2 member(s) unavailable)" )
                               .arg( target )
                               .arg( outcome.manifest.missing.size() )
                         : tr( "Support bundle written: %1" ).arg( target ) );
             } );
    watcher->setFuture( QtConcurrent::run(
        [ options, staging ]()
        { return sicnu::app::bundle::prepareSupportBundle( options ); } ) );
}

} // namespace sicnu::app
