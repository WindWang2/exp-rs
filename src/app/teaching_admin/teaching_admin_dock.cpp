#include "teaching_admin_dock.h"

#include "teaching_admin/batch_assessment.h"
#include "teaching_admin/class_summary.h"
#include "teaching_admin/curriculum_editor.h"
#include "teaching_admin/data_pack_manager.h"
#include "teaching_admin/feedback_pack.h"
#include "teaching_admin/feedback_delivery.h"
#include "teaching_admin/grader_cli_adapter.h"
#include "teaching_admin/labspec_authoring.h"
#include "teaching_admin/operator_catalog.h"
#include "teaching_admin/release_preflight.h"
#include "teaching_admin/rubric_builder.h"
#include "teaching_admin/script_adapters.h"
#include "teaching_admin/student_projection.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#if defined( Q_OS_LINUX )
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace sicnu::app::teaching_admin {
namespace
{

constexpr const char kDiscoveryCancelledMessage[] =
  "batch cancelled during discovery (nothing graded, nothing published)";

class BatchDiscoveryCancelled final : public std::runtime_error
{
  public:
    BatchDiscoveryCancelled() : std::runtime_error( kDiscoveryCancelledMessage ) {}
};

void loadJsonIntoEditor( QWidget *parent, QPlainTextEdit *editor, const QString &caption )
{
    const QString path = QFileDialog::getOpenFileName(
        parent, caption, QString(), TeachingAdminDock::tr( "JSON Files (*.json);;All Files (*)" ) );
    if ( path.isEmpty() )
        return;
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    {
        QMessageBox::warning( parent, caption, TeachingAdminDock::tr( "Cannot open %1." ).arg( path ) );
        return;
    }
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson( file.readAll(), &parseError );
    if ( parseError.error != QJsonParseError::NoError )
    {
        QMessageBox::warning( parent, caption,
                              TeachingAdminDock::tr( "%1 is not valid JSON: %2" ).arg( path, parseError.errorString() ) );
        return;
    }
    editor->setPlainText( QString::fromUtf8( document.toJson( QJsonDocument::Indented ) ) );
}

/// SIGKILL the grader child this batch's runScript() is blocked in.
/// gradeViaCli's argv is `program lab --lab … --grade <artifact> --out …`,
/// and the artifact lives under the class submissions directory. Match all
/// three so a pack-build python, a second dock's grader, or any other child
/// is left alone. The child shares this process's group — do not signal the
/// group. Linux only: the pid is published nowhere else, so it is read from
/// /proc/<tid>/children (direct children of our threads).
void terminateInFlightBatchGraders( const QString &program, const QString &submissionsDir )
{
#if !defined( Q_OS_LINUX )
    Q_UNUSED( program );
    Q_UNUSED( submissionsDir );
#else
    if ( program.isEmpty() )
        return;
    const QByteArray programArg = QFile::encodeName( program );
    const QByteArray gradeFlag = QByteArrayLiteral( "--grade" );
    const QByteArray submissionRoot =
      submissionsDir.isEmpty() ? QByteArray() : QFile::encodeName( submissionsDir );
    const QByteArray submissionPrefix =
      submissionRoot.isEmpty() ? QByteArray() : submissionRoot + '/';

    QSet<qint64> children;
    const QDir tasks( QStringLiteral( "/proc/self/task" ) );
    const QStringList tids = tasks.entryList( QDir::Dirs | QDir::NoDotAndDotDot );
    for ( const QString &tid : tids )
    {
        QFile kids( QStringLiteral( "/proc/self/task/%1/children" ).arg( tid ) );
        if ( !kids.open( QIODevice::ReadOnly ) )
            continue;
        const QByteArray raw = kids.readAll();
        for ( const QByteArray &tok : raw.split( ' ' ) )
        {
            const QByteArray trimmed = tok.trimmed();
            if ( trimmed.isEmpty() )
                continue;
            bool ok = false;
            const qint64 pid = trimmed.toLongLong( &ok );
            if ( ok && pid > 0 )
                children.insert( pid );
        }
    }

    const qint64 self = static_cast<qint64>( ::getpid() );
    for ( const qint64 pid : children )
    {
        if ( pid == self )
            continue;
        QFile cmd( QStringLiteral( "/proc/%1/cmdline" ).arg( pid ) );
        if ( !cmd.open( QIODevice::ReadOnly ) )
            continue;
        const QList<QByteArray> argv = cmd.readAll().split( '\0' );
        bool isGrader = false;
        bool grades = false;
        bool inClass = submissionRoot.isEmpty();
        for ( const QByteArray &arg : argv )
        {
            if ( arg.isEmpty() )
                continue;
            if ( arg == programArg )
                isGrader = true;
            else if ( arg == gradeFlag )
                grades = true;
            else if ( !submissionRoot.isEmpty()
                      && ( arg == submissionRoot || arg.startsWith( submissionPrefix ) ) )
                inClass = true;
        }
        if ( isGrader && grades && inClass )
            ::kill( static_cast<pid_t>( pid ), SIGKILL );
    }
#endif
}

} // namespace

TeachingAdminDock::~TeachingAdminDock()
{
    // A destroyed console must not leave a batch thread touching `this`.
    // Cancel is cooperative and is only observed between rows, so the join
    // used to block the GUI thread for the in-flight grader's whole timeout.
    // Kill that child (see terminateInFlightBatchGraders), then join. A
    // helper joins so a grader that starts after the first scan is still
    // reaped before this destructor returns.
    m_batchCancel.store( true );
    if ( m_batchThread.joinable() )
    {
        // The joiner is the only caller of m_batchThread.join(). The GUI
        // thread keeps killing the in-flight grader until that join finishes,
        // including a child that has not been spawned yet at the first scan.
        try
        {
            std::atomic<bool> joined{ false };
            std::thread joiner( [this, &joined]() {
                if ( m_batchThread.joinable() )
                    m_batchThread.join();
                joined.store( true, std::memory_order_release );
            } );
            while ( !joined.load( std::memory_order_acquire ) )
            {
                try
                {
                    terminateInFlightBatchGraders( m_batchGraderProgram, m_batchSubmissionsDir );
                }
                catch ( ... )
                {
                }
                std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
            }
            joiner.join();
        }
        catch ( ... )
        {
            // std::thread failed to start: fall back to one kill, then join
            // on this thread. Nothing else is joining m_batchThread.
            try
            {
                terminateInFlightBatchGraders( m_batchGraderProgram, m_batchSubmissionsDir );
            }
            catch ( ... )
            {
            }
            if ( m_batchThread.joinable() )
                m_batchThread.join();
        }
    }
    // The verify/drift ops have no cooperative cancel, so a destruction
    // mid-op joins them here — worst case bounded by their subprocess
    // timeout, never a detached thread touching a dead `this` (#2289).
    if ( m_verifyThread.joinable() )
        m_verifyThread.join();
    if ( m_driftThread.joinable() )
        m_driftThread.join();
    std::lock_guard<std::mutex> lock( m_retiredMutex );
    for ( auto &r : m_retiredThreads )
    {
        if ( r.thread.joinable() )
            r.thread.join();
    }
    m_retiredThreads.clear();
}

TeachingAdminDock::TeachingAdminDock( QWidget *parent )
    : QWidget( parent )
{
    auto *root = new QVBoxLayout( this );
    m_tabs = new QTabWidget( this );
    root->addWidget( m_tabs, 1 );

    // --- Course builder ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_curriculumEdit = new QPlainTextEdit;
        m_curriculumEdit->setPlaceholderText( tr( "Paste sicnu.curriculum/1 JSON or load an existing file…" ) );
        lay->addWidget( m_curriculumEdit, 1 );
        auto *loadBtn = new QPushButton( tr( "Load Curriculum JSON…" ) );
        connect( loadBtn, &QPushButton::clicked, this, [this] {
            loadJsonIntoEditor( this, m_curriculumEdit, tr( "Load Curriculum" ) );
        } );
        lay->addWidget( loadBtn );
        auto *row = new QHBoxLayout;
        m_labsDirEdit = new QLineEdit( QDir( repoRoot() ).filePath( QStringLiteral( "data/labs" ) ) );
        row->addWidget( new QLabel( tr( "Labs Directory" ) ) );
        row->addWidget( m_labsDirEdit, 1 );
        auto *btn = new QPushButton( tr( "Validate + Preview" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onValidateCurriculum );
        row->addWidget( btn );
        lay->addLayout( row );
        m_tabs->addTab( page, tr( "Courses" ) );
    }

    // --- Lab authoring ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_labSpecEdit = new QPlainTextEdit;
        m_labSpecEdit->setPlaceholderText( tr( "Paste LabSpec JSON or load an existing file…" ) );
        lay->addWidget( m_labSpecEdit, 1 );
        auto *loadBtn = new QPushButton( tr( "Load LabSpec JSON…" ) );
        connect( loadBtn, &QPushButton::clicked, this, [this] {
            loadJsonIntoEditor( this, m_labSpecEdit, tr( "Load LabSpec" ) );
        } );
        lay->addWidget( loadBtn );
        // Real registry truth only: operator ids/param schemas come from the
        // repo's capability sidecars — never a hand-typed allow-list.
        m_operatorRegistryLabel = new QLabel;
        m_operatorRegistryLabel->setObjectName( QStringLiteral( "teachingAdminOperatorRegistry" ) );
        m_operatorRegistryLabel->setWordWrap( true );
        lay->addWidget( m_operatorRegistryLabel );
        auto *row = new QHBoxLayout;
        auto *btn = new QPushButton( tr( "Validate LabSpec" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onValidateLabSpec );
        row->addWidget( btn );
        lay->addLayout( row );
        m_tabs->addTab( page, tr( "Lab Authoring" ) );
    }

    // --- Rubric ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_rubricKindHint = new QLabel(
            tr( "Supports lab rules (sicnu.lab.rules/1) or process rubric (sicnu.grader.rubric/1)." ) );
        lay->addWidget( m_rubricKindHint );
        m_rubricEdit = new QPlainTextEdit;
        lay->addWidget( m_rubricEdit, 1 );
        auto *loadBtn = new QPushButton( tr( "Load Rubric JSON…" ) );
        connect( loadBtn, &QPushButton::clicked, this, [this] {
            loadJsonIntoEditor( this, m_rubricEdit, tr( "Load Rubric" ) );
        } );
        lay->addWidget( loadBtn );
        auto *btn = new QPushButton( tr( "Validate Rubric" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onValidateRubric );
        lay->addWidget( btn );
        m_tabs->addTab( page, tr( "Rubrics" ) );
    }

    // --- D Packs ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_packsDirEdit = new QLineEdit( QDir( repoRoot() ).filePath( QStringLiteral( "data/labs/packs" ) ) );
        auto *row = new QHBoxLayout;
        row->addWidget( new QLabel( tr( "Packs Directory" ) ) );
        row->addWidget( m_packsDirEdit, 1 );
        auto *btn = new QPushButton( tr( "Inventory" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onInventoryPacks );
        row->addWidget( btn );
        lay->addLayout( row );
        auto *driftBtn = new QPushButton( tr( "Check Pack Drift" ) );
        driftBtn->setObjectName( QStringLiteral( "teachingAdminPackDriftButton" ) );
        driftBtn->setToolTip( tr( "Reuses the pack foundry contract: exit 0 = in sync, DRIFT lines are listed." ) );
        connect( driftBtn, &QPushButton::clicked, this, &TeachingAdminDock::onCheckPackDrift );
        lay->addWidget( driftBtn );
        m_driftButton = driftBtn;
        lay->addStretch( 1 );
        m_tabs->addTab( page, tr( "Data Packs" ) );
    }

    // --- Release preflight ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_softwareVersionEdit = new QLineEdit( QStringLiteral( "exp-rs-dev" ) );
        lay->addWidget( new QLabel( tr( "Software Version" ) ) );
        lay->addWidget( m_softwareVersionEdit );
        auto *btn = new QPushButton( tr( "Run Release Preflight" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onRunPreflight );
        lay->addWidget( btn );
        lay->addStretch( 1 );
        m_tabs->addTab( page, tr( "Release Preflight" ) );
    }

    // --- F Offline ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        m_bundleDirEdit = new QLineEdit;
        m_bundleDirEdit->setPlaceholderText( tr( "Path to assembled offline bundle dir" ) );
        lay->addWidget( m_bundleDirEdit );
        auto *btn = new QPushButton( tr( "Verify Bundle Manifest" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onVerifyBundle );
        lay->addWidget( btn );
        m_verifyButton = btn;
        lay->addWidget( new QLabel(
            tr( "Build uses scripts/build_offline_bundle.sh via structured adapter (not reimplemented)." ) ) );
        lay->addStretch( 1 );
        m_tabs->addTab( page, tr( "Offline Bundle" ) );
    }

    // --- G Batch ---
    {
        auto *page = new QWidget;
        auto *lay = new QFormLayout( page );
        m_submissionsDirEdit = new QLineEdit;
        m_submissionsDirEdit->setObjectName( QStringLiteral( "teachingAdminSubmissionsDir" ) );
        m_labIdEdit = new QLineEdit( QStringLiteral( "lab15_data_inspection" ) );
        m_labIdEdit->setObjectName( QStringLiteral( "teachingAdminLabId" ) );
        m_batchOutEdit = new QLineEdit( QDir::temp().filePath( QStringLiteral( "teaching_admin_batch" ) ) );
        m_batchOutEdit->setObjectName( QStringLiteral( "teachingAdminBatchOut" ) );
        lay->addRow( tr( "Submissions Directory" ), m_submissionsDirEdit );
        lay->addRow( tr( "Lab ID" ), m_labIdEdit );
        lay->addRow( tr( "Output Prefix" ), m_batchOutEdit );
        auto *btn = new QPushButton( tr( "Start Batch Grading" ) );
        btn->setObjectName( QStringLiteral( "teachingAdminBatchButton" ) );
        btn->setToolTip(
            tr( "Grades via sicnu_geo_rs_cli lab --grade (OutputVerifier authority). "
                "Missing CLI ⇒ typed unavailable rows, never fabricated scores." ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onRunBatch );
        lay->addRow( btn );
        m_batchRunButton = btn;
        m_batchCancelButton = new QPushButton( tr( "Cancel Batch" ) );
        m_batchCancelButton->setObjectName( QStringLiteral( "teachingAdminBatchCancelButton" ) );
        m_batchCancelButton->setEnabled( false );
        m_batchCancelButton->setToolTip(
            tr( "Stops before the next not-yet-started submission: completed rows are kept, "
                "never-started rows are typed cancelled (never disguised failures)." ) );
        connect( m_batchCancelButton, &QPushButton::clicked, this, &TeachingAdminDock::onCancelBatch );
        lay->addRow( m_batchCancelButton );
        m_batchProgressLabel = new QLabel( tr( "idle" ) );
        m_batchProgressLabel->setObjectName( QStringLiteral( "teachingAdminBatchProgress" ) );
        lay->addRow( m_batchProgressLabel );
        // Progress is push-based (worker → queued UI update); the timer
        // member stays for future pull-based diagnostics.
        m_tabs->addTab( page, tr( "Batch Grading" ) );
    }

    // --- Feedback + class summary ---
    {
        auto *page = new QWidget;
        auto *lay = new QVBoxLayout( page );
        auto *btn = new QPushButton( tr( "Build Feedback Packs + Class Summary from last batch out" ) );
        connect( btn, &QPushButton::clicked, this, &TeachingAdminDock::onBuildFeedbackAndSummary );
        lay->addWidget( btn );
        // R30-T07 WP11: explicit LOCAL destination + guarded delivery. No
        // upload, no messaging; the destination is always shown to the user.
        auto *destRow = new QHBoxLayout;
        destRow->addWidget( new QLabel( tr( "Local feedback destination" ) ) );
        m_feedbackOutEdit = new QLineEdit;
        m_feedbackOutEdit->setObjectName( QStringLiteral( "teachingAdminFeedbackOut" ) );
        m_feedbackOutEdit->setPlaceholderText(
          tr( "Choose a local directory for the portable feedback packs" ) );
        destRow->addWidget( m_feedbackOutEdit, 1 );
        auto *chooseBtn = new QPushButton( tr( "Choose…" ) );
        connect( chooseBtn, &QPushButton::clicked, this,
                 &TeachingAdminDock::onChooseFeedbackDestination );
        destRow->addWidget( chooseBtn );
        lay->addLayout( destRow );
        m_deliverFeedbackButton = new QPushButton(
          tr( "Deliver guarded feedback packs + summary locally" ) );
        m_deliverFeedbackButton->setObjectName(
          QStringLiteral( "teachingAdminDeliverFeedback" ) );
        connect( m_deliverFeedbackButton, &QPushButton::clicked, this,
                 &TeachingAdminDock::onDeliverFeedbackLocally );
        lay->addWidget( m_deliverFeedbackButton );
        lay->addStretch( 1 );
        m_tabs->addTab( page, tr( "Feedback & Class Summary" ) );
    }

    m_log = new QPlainTextEdit;
    m_log->setObjectName( QStringLiteral( "teachingAdminLog" ) );
    m_log->setReadOnly( true );
    m_log->setMaximumBlockCount( 2000 );
    root->addWidget( new QLabel( tr( "Diagnostics" ) ) );
    root->addWidget( m_log, 1 );

    refreshOperatorRegistryLabel();
}

QString TeachingAdminDock::repoRoot() const
{
    const QByteArray env = qgetenv( "SICNU_SOURCE_DIR" );
    if ( !env.isEmpty() )
        return QString::fromLocal8Bit( env );
    QDir d( QCoreApplication::applicationDirPath() );
    for ( int i = 0; i < 6; ++i )
    {
        if ( QFileInfo::exists( d.filePath( QStringLiteral( "data/labs/lab-registry.json" ) ) ) )
            return d.absolutePath();
        if ( !d.cdUp() )
            break;
    }
    return QDir::currentPath();
}

void TeachingAdminDock::appendLog( const QString &text )
{
    m_log->appendPlainText( text );
}

sicnu::teaching_admin::OperatorCatalog TeachingAdminDock::loadOperatorCatalog() const
{
    return sicnu::teaching_admin::loadOperatorCatalog(
        QDir( repoRoot() ).filePath( QStringLiteral( "data/processing/algorithm_meta/capability" ) ) );
}

void TeachingAdminDock::refreshOperatorRegistryLabel()
{
    if ( !m_operatorRegistryLabel )
        return;
    const auto catalog = loadOperatorCatalog();
    m_operatorRegistryLabel->setText(
        catalog.operatorIds.isEmpty()
          ? tr( "operator registry: unavailable (%1 issues) — validation stays fail-closed" )
              .arg( catalog.issues.size() )
          : tr( "operator registry: %1 operators (capability sidecars)" )
              .arg( catalog.operatorIds.size() ) );
}

void TeachingAdminDock::onValidateCurriculum()
{
    const auto doc = QJsonDocument::fromJson( m_curriculumEdit->toPlainText().toUtf8() );
    if ( !doc.isObject() )
    {
        appendLog( tr( "curriculum: invalid JSON" ) );
        return;
    }
    using namespace sicnu::teaching_admin;
    CurriculumPaths paths;
    paths.labsDir = m_labsDirEdit->text();
    paths.packsDir = QDir( paths.labsDir ).filePath( QStringLiteral( "packs" ) );
    paths.registryPath = QDir( paths.labsDir ).filePath( QStringLiteral( "lab-registry.json" ) );
    const auto labs = discoverKnownLabIds( paths );
    const auto packs = discoverKnownPackIds( paths );
    const auto vr = validateCurriculum( doc.object(), labs, packs );
    appendLog( QString::fromUtf8( QJsonDocument( vr.toJson() ).toJson( QJsonDocument::Compact ) ) );
    const auto preview = projectCourseHomePreview( doc.object() );
    appendLog( tr( "preview modules: %1" ).arg( preview.value( QStringLiteral( "modules" ) ).toArray().size() ) );
}

void TeachingAdminDock::onValidateLabSpec()
{
    const auto doc = QJsonDocument::fromJson( m_labSpecEdit->toPlainText().toUtf8() );
    if ( !doc.isObject() )
    {
        appendLog( tr( "labspec: invalid JSON" ) );
        return;
    }
    const auto catalog = loadOperatorCatalog();
    refreshOperatorRegistryLabel();
    const auto vr = sicnu::teaching_admin::validateLabSpec( doc.object(), catalog.operatorIds,
                                                            catalog.paramSchemas, repoRoot() );
    appendLog( QString::fromUtf8( QJsonDocument( vr.toJson() ).toJson( QJsonDocument::Compact ) ) );
    // Both projections derive from the same authoring truth: the teacher sees
    // the recipe compile view, the student-side view is answer-masked.
    const auto recipe = sicnu::teaching_admin::projectRecipeCompileView( doc.object() );
    appendLog( QString::fromUtf8( QJsonDocument( recipe ).toJson( QJsonDocument::Compact ) ) );
    const auto student = sicnu::teaching_admin::projectStudentLabView( doc.object() );
    appendLog( QString::fromUtf8( QJsonDocument( student ).toJson( QJsonDocument::Compact ) ) );
}

void TeachingAdminDock::onValidateRubric()
{
    const auto doc = QJsonDocument::fromJson( m_rubricEdit->toPlainText().toUtf8() );
    if ( !doc.isObject() )
    {
        appendLog( tr( "rubric: invalid JSON" ) );
        return;
    }
    const QJsonObject obj = doc.object();
    sicnu::teaching_admin::ValidationResult vr;
    if ( obj.value( QStringLiteral( "schema" ) ).toString() == QLatin1String( "sicnu.grader.rubric/1" ) )
        vr = sicnu::teaching_admin::validateProcessRubric( obj );
    else
        vr = sicnu::teaching_admin::validateLabRules( obj );
    appendLog( QString::fromUtf8( QJsonDocument( vr.toJson() ).toJson( QJsonDocument::Compact ) ) );
}

void TeachingAdminDock::onInventoryPacks()
{
    const auto inv = sicnu::teaching_admin::inventoryPacks( m_packsDirEdit->text(), repoRoot() );
    appendLog( QString::fromUtf8( QJsonDocument( inv.toJson() ).toJson( QJsonDocument::Compact ) ) );
}

void TeachingAdminDock::onCheckPackDrift()
{
    // #2289: checkLabPackDrift spawns a python subprocess and waits up to
    // 120 s for it — on the GUI thread that froze the whole window. Same
    // worker shape as onRunBatch: disable the affordance, do the blocking
    // work off-thread behind an exception barrier, post the outcome back.
    if ( m_driftThread.joinable() )
    {
        appendLog( tr( "pack drift check already running" ) );
        return;
    }
    if ( m_driftButton )
        m_driftButton->setEnabled( false );
    const QString root = repoRoot();
    try
    {
        m_driftThread = std::thread( [this, root]() {
            // Exception barrier: a throw leaving a std::thread function is
            // std::terminate — the GUI must survive a failed check.
            try
            {
                const auto check = sicnu::teaching_admin::checkLabPackDrift( root );
                QMetaObject::invokeMethod(
                  this, [this, check]() { finishDriftOnUiThread( check.toJson() ); },
                  Qt::QueuedConnection );
            }
            catch ( const std::exception &e )
            {
                const QString why = QString::fromUtf8( e.what() );
                QMetaObject::invokeMethod(
                  this, [this, why]() { failDriftOnUiThread( why ); }, Qt::QueuedConnection );
            }
            catch ( ... )
            {
                QMetaObject::invokeMethod(
                  this, [this]() { failDriftOnUiThread( QStringLiteral( "unknown error" ) ); },
                  Qt::QueuedConnection );
            }
        } );
    }
    catch ( ... )
    {
        // Spawn barrier: a throwing std::thread constructor (resource
        // exhaustion) must re-arm the button — no worker exists to post the
        // completion that would re-enable it.
        if ( m_driftButton )
            m_driftButton->setEnabled( true );
        appendLog( tr( "pack drift check failed to start (thread spawn failed)" ) );
    }
}

void TeachingAdminDock::finishDriftOnUiThread( const QJsonObject &result )
{
    retireThreadOnUiThread( m_driftThread );
    if ( m_driftButton )
        m_driftButton->setEnabled( true );
    appendLog( tr( "foundry drift: %1" ).arg( result.value( QStringLiteral( "summary" ) ).toString() ) );
    appendLog( QString::fromUtf8( QJsonDocument( result ).toJson( QJsonDocument::Compact ) ) );
}

void TeachingAdminDock::failDriftOnUiThread( const QString &why )
{
    retireThreadOnUiThread( m_driftThread );
    if ( m_driftButton )
        m_driftButton->setEnabled( true );
    appendLog( tr( "pack drift check failed: %1" ).arg( why ) );
}

void TeachingAdminDock::onRunPreflight()
{
    using namespace sicnu::teaching_admin;
    PreflightInput in;
    in.softwareVersion = m_softwareVersionEdit->text();
    in.repoRoot = repoRoot();
    const auto cur = QJsonDocument::fromJson( m_curriculumEdit->toPlainText().toUtf8() );
    if ( cur.isObject() )
        in.curriculum = cur.object();
    const auto lab = QJsonDocument::fromJson( m_labSpecEdit->toPlainText().toUtf8() );
    if ( lab.isObject() )
        in.labSpec = lab.object();
    const auto rub = QJsonDocument::fromJson( m_rubricEdit->toPlainText().toUtf8() );
    if ( rub.isObject() )
    {
        if ( rub.object().value( QStringLiteral( "schema" ) ).toString() == QLatin1String( "sicnu.grader.rubric/1" ) )
            in.processRubric = rub.object();
        else
            in.labRules = rub.object();
    }
    const auto catalog = loadOperatorCatalog();
    in.knownOperators = catalog.operatorIds;
    in.operatorParamSchemas = catalog.paramSchemas;
    CurriculumPaths paths;
    paths.labsDir = m_labsDirEdit->text();
    paths.packsDir = QDir( paths.labsDir ).filePath( QStringLiteral( "packs" ) );
    paths.registryPath = QDir( paths.labsDir ).filePath( QStringLiteral( "lab-registry.json" ) );
    in.knownLabIds = discoverKnownLabIds( paths );
    const auto report = runPreflight( in );
    m_lastFeedbackConfigDigest = report.ok ? report.canonicalDigest() : QString();
    appendLog( QString::fromUtf8( QJsonDocument( report.toJson() ).toJson( QJsonDocument::Indented ) ) );
    appendLog( tr( "release digest: %1" ).arg( report.canonicalDigest() ) );
}

void TeachingAdminDock::onVerifyBundle()
{
    // #2289: same GUI-thread freeze as the drift check — verifyOfflineBundle
    // additionally probes python interpreter candidates in its default
    // argument (worst case ~52 s on Windows before the script even starts).
    if ( m_verifyThread.joinable() )
    {
        appendLog( tr( "verify already running" ) );
        return;
    }
    if ( m_verifyButton )
        m_verifyButton->setEnabled( false );
    // Widget reads stay on the GUI thread; only the blocking call moves.
    const QString root = repoRoot();
    const QString bundleDir = m_bundleDirEdit->text();
    try
    {
        m_verifyThread = std::thread( [this, root, bundleDir]() {
            try
            {
                const auto r = sicnu::teaching_admin::verifyOfflineBundle( root, bundleDir );
                QMetaObject::invokeMethod(
                  this, [this, r]() { finishVerifyOnUiThread( r.toJson() ); },
                  Qt::QueuedConnection );
            }
            catch ( const std::exception &e )
            {
                const QString why = QString::fromUtf8( e.what() );
                QMetaObject::invokeMethod(
                  this, [this, why]() { failVerifyOnUiThread( why ); }, Qt::QueuedConnection );
            }
            catch ( ... )
            {
                QMetaObject::invokeMethod(
                  this, [this]() { failVerifyOnUiThread( QStringLiteral( "unknown error" ) ); },
                  Qt::QueuedConnection );
            }
        } );
    }
    catch ( ... )
    {
        if ( m_verifyButton )
            m_verifyButton->setEnabled( true );
        appendLog( tr( "verify failed to start (thread spawn failed)" ) );
    }
}

void TeachingAdminDock::finishVerifyOnUiThread( const QJsonObject &result )
{
    retireThreadOnUiThread( m_verifyThread );
    if ( m_verifyButton )
        m_verifyButton->setEnabled( true );
    appendLog( QString::fromUtf8( QJsonDocument( result ).toJson( QJsonDocument::Compact ) ) );
}

void TeachingAdminDock::failVerifyOnUiThread( const QString &why )
{
    retireThreadOnUiThread( m_verifyThread );
    if ( m_verifyButton )
        m_verifyButton->setEnabled( true );
    appendLog( tr( "verify failed: %1" ).arg( why ) );
}

void TeachingAdminDock::retireThreadOnUiThread( std::thread &slot )
{
    if ( !slot.joinable() )
        return;
    std::lock_guard<std::mutex> lock( m_retiredMutex );
    pruneRetiredThreadsLocked();
    auto done = std::make_shared<std::atomic<bool>>( false );
    auto worker = std::make_shared<std::thread>( std::move( slot ) );
    try
    {
        // The worker object must never be owned directly by a lambda whose
        // destruction can follow a failed std::thread construction: that
        // would destroy a joinable thread and terminate the process.
        std::thread reaper( [worker, done]() {
            if ( worker->joinable() )
                worker->join();
            done->store( true, std::memory_order_release );
        } );
        m_retiredThreads.push_back( { std::move( reaper ), done } );
    }
    catch ( ... )
    {
        // The worker is already at its completion callback; joining it here
        // is bounded and safer than risking terminate in the reaper path.
        if ( worker->joinable() )
            worker->join();
        done->store( true, std::memory_order_release );
    }
}

void TeachingAdminDock::onRunBatch()
{
    using namespace sicnu::teaching_admin;
    if ( m_batchThread.joinable() )
    {
        appendLog( tr( "a batch is already running — cancel it first" ) );
        return;
    }

    // Arm the console state honestly for the run's duration (#1453/WP02):
    // the run affordance and the out-prefix edit go inert — the batch reads
    // the prefix once at start, so a mid-run edit must not be able to point
    // the class summary at a different file than the one being written.
    m_batchRunButton->setEnabled( false );
    m_batchOutEdit->setEnabled( false );

    // Real grading authority only: the lab CLI shell of
    // OutputVerifier::gradeArtifact. When the CLI is absent every row is
    // typed unavailable with a reason — the console never scores by itself.
    GraderCliConfig grader;
    grader.cliPath = resolveGraderCli();
    grader.labIdOrRulesPath = m_labIdEdit->text();
    if ( grader.cliPath.isEmpty() )
        appendLog( tr( "grader CLI not found (set SICNU_GEO_RS_CLI); rows will be typed unavailable" ) );

    BatchAssessmentConfig cfg;
    cfg.labId = m_labIdEdit->text();
    cfg.submissionsDir = m_submissionsDirEdit->text();
    cfg.outDir = QFileInfo( m_batchOutEdit->text() ).path();
    // #1694: version labels come from the actual authored documents (or a
    // short content fingerprint of the grading authority when no document
    // carries an explicit version) — never a hardcoded constant. The
    // documents are PARSED here on the GUI thread (widget reads); the
    // file-hashing part of the identity (rules content, grader binary —
    // potentially a ~100 MB stream) is computed inside the worker below,
    // off the GUI thread (R2 finding 4).
    const QJsonObject rubricDoc =
      QJsonDocument::fromJson( m_rubricEdit->toPlainText().toUtf8() ).object();
    const QJsonObject labSpecDoc =
      QJsonDocument::fromJson( m_labSpecEdit->toPlainText().toUtf8() ).object();
    cfg.softwareVersion = m_softwareVersionEdit->text();
    // Remember the exact program gradeViaCli will exec and the class
    // directory its --grade artifacts live under, so destruction can stop
    // that child without signalling any other process.
    m_batchGraderProgram = grader.cliPath;
    m_batchSubmissionsDir =
      cfg.submissionsDir.isEmpty()
        ? QString()
        : QDir::cleanPath( QFileInfo( cfg.submissionsDir ).absoluteFilePath() );
    // Durable partial results beside the published outputs: a re-run over
    // the same class resumes instead of re-grading completed submissions,
    // and a cancelled run still publishes the completed rows. The digest
    // covering rules content + grader identity means a resume only ever
    // adopts grades produced by the authority currently in force.
    cfg.checkpointPath = m_batchOutEdit->text() + QStringLiteral( ".checkpoint.json" );
    const QString gradingSearchRoot = repoRoot();
    m_batchCancel.store( false );

    // #1695-3 (r24-c): discovery walks the whole submissions directory — on
    // a network share or a large class that scan blocked the GUI thread for
    // seconds. It now runs as the worker's first step below; the console
    // honestly shows "discovering…" until the preview posts back.
    // runBatchAssessment keeps its own internal discovery for grading,
    // exactly as before.
    m_batchProgressLabel->setText( tr( "discovering submissions…" ) );
    m_batchCancelButton->setEnabled( true );

    const QString outPrefix = m_batchOutEdit->text();
    // Spawn barrier (review finding): a throwing std::thread constructor
    // (resource exhaustion) must re-arm the console — otherwise no worker
    // ever posts a completion callback and the run button stays disabled
    // forever. The catch is non-const by std::thread's copy requirement.
    try
    {
        m_batchThread = std::thread( [this, cfg, grader, outPrefix, rubricDoc, labSpecDoc,
                                      gradingSearchRoot]() {
            // Exception barrier: a throw leaving a std::thread function is
            // std::terminate — the GUI must survive a failed batch.
            try
            {
                // #1695-3 (r24-c): discovery preview off the GUI thread. The
                // scan walks every entry of the submissions directory, so it
                // belongs beside the other blocking work, not on the event
                // loop. Preview honesty (#1466) is preserved: refusals are
                // visible BEFORE the first row is graded (the fingerprint
                // below takes longer than the scan on any real class), with
                // the same per-entry names and the report carrying reasons.
                // CT-C6 (r25-E): the scan is now cooperative (it observes
                // m_batchCancel before every entry, so ~TeachingAdminDock's
                // cancel-then-join is bounded by one directory listing plus
                // one entry, not a whole-class walk) and its result feeds
                // the batch through
                // BatchAssessmentConfig::preDiscovered — the directory is
                // walked ONCE per run instead of twice (the orchestrator
                // used to re-discover internally).
                QVector<sicnu::teaching_admin::DiscoverySkip> discoverySkips;
                const auto discoveredItems = sicnu::teaching_admin::discoverSubmissions(
                  cfg.submissionsDir, &discoverySkips, &m_batchCancel );
                if ( m_batchCancel.load() )
                {
                    // Cancelled during discovery: zero rows were graded, so
                    // there is nothing durable to keep — publish NOTHING
                    // (an empty gradebook would read as "the class submitted
                    // nothing") and re-arm the console instead.
                    throw BatchDiscoveryCancelled();
                }
                const int discoveredTotal = discoveredItems.size();
                QMetaObject::invokeMethod(
                  this,
                  [this, discoveredTotal, discoverySkips]() {
                    m_batchProgressLabel->setText(
                      tr( "running 0 / %1" ).arg( discoveredTotal ) );
                    if ( !discoverySkips.isEmpty() )
                    {
                        QStringList names;
                        for ( const auto &skip : discoverySkips )
                            names << QFileInfo( skip.path ).fileName();
                        // %n plural form (#1695): the "entr%2" y/ies splice fed the plural
                        // suffix through .arg(), which no translation can re-order.
                        appendLog( tr( "discovery refused %n entry(ies) (skipped, not graded): %1 — "
                                       "see the report for each refusal's reason and remedy",
                                       nullptr, discoverySkips.size() )
                                     .arg( names.join( QStringLiteral( ", " ) ) ) );
                    }
                  },
                  Qt::QueuedConnection );
                // #1694, off the GUI thread (R2 finding 4): the authority
                // identity streams the rules file and the full grader
                // binary — potentially ~100 MB — before any row is graded.
                BatchAssessmentConfig runCfg = cfg;
                // CT-C6: the preview scan IS the discovery — hand it to the
                // orchestrator instead of walking the directory a second
                // time.
                runCfg.preDiscovered = discoveredItems;
                runCfg.preDiscoveredSkips = discoverySkips;
                runCfg.gradingRulesFingerprint =
                  sicnu::teaching_admin::gradingRulesFingerprint( grader, gradingSearchRoot );
                runCfg.graderIdentity = sicnu::teaching_admin::graderCliIdentity( grader.cliPath );
                const auto versionLabels = sicnu::teaching_admin::gradingVersionLabels(
                  rubricDoc, labSpecDoc, runCfg.labId, runCfg.gradingRulesFingerprint );
                runCfg.rubricVersion = versionLabels.rubricVersion;
                runCfg.labVersion = versionLabels.labVersion;
                sicnu::teaching_admin::BatchProgressFn progress =
                  [this]( int done, int processedTotal ) {
                      QMetaObject::invokeMethod(
                        this,
                        [this, done, processedTotal]() {
                            m_batchProgressLabel->setText(
                              tr( "running %1 / %2" ).arg( done ).arg( processedTotal ) );
                        },
                        Qt::QueuedConnection );
                  };
                const auto report =
                  runBatchAssessment( runCfg, cliGradeCallable( grader ), &m_batchCancel, progress );
                // A publish failure must be a TYPED failure, never a silent
                // fake success (#1453/WP02): routing it through the same catch
                // makes the console fail visibly and re-arm.
                if ( !publishBatchOutputsAtomic( report, outPrefix ) )
                    throw std::runtime_error( "publishing batch outputs failed (unwritable out prefix)" );
                QMetaObject::invokeMethod(
                  this,
                  [this, report, outPrefix]() { finishBatchOnUiThread( report.toJson(), outPrefix ); },
                  Qt::QueuedConnection );
            }
            catch ( const BatchDiscoveryCancelled & )
            {
                // Discovery cancellation is a typed cancellation, not a grading
                // failure. Route it through the same UI reaper/re-arm path but
                // keep its text in the cancellation vocabulary.
                QMetaObject::invokeMethod(
                  this, [this]() { failBatchOnUiThread( QString::fromUtf8( kDiscoveryCancelledMessage ) ); },
                  Qt::QueuedConnection );
            }
            catch ( const std::exception &e )
            {
                const QString what = QString::fromUtf8( e.what() );
                QMetaObject::invokeMethod(
                  this, [this, what]() { failBatchOnUiThread( what ); }, Qt::QueuedConnection );
            }
            catch ( ... )
            {
                QMetaObject::invokeMethod(
                  this, [this]() { failBatchOnUiThread( QString() ); }, Qt::QueuedConnection );
            }
        } );
    }
    catch ( ... )
    {
        m_batchCancelButton->setEnabled( false );
        m_batchRunButton->setEnabled( true );
        m_batchOutEdit->setEnabled( true );
        m_batchProgressLabel->setText( tr( "batch failed (could not start worker thread)" ) );
        appendLog( tr( "batch failed (could not start worker thread)" ) );
    }
}

void TeachingAdminDock::onCancelBatch()
{
    // Typed cooperation, not a kill: the orchestrator finishes the item in
    // flight, keeps completed rows, and types the remainder cancelled.
    m_batchCancel.store( true );
    m_batchCancelButton->setEnabled( false );
    m_batchProgressLabel->setText( m_batchProgressLabel->text() + tr( " — cancelling…" ) );
}



void TeachingAdminDock::pruneRetiredThreadsLocked()
{
    for ( auto it = m_retiredThreads.begin(); it != m_retiredThreads.end(); )
    {
        if ( it->done && it->done->load( std::memory_order_acquire ) )
        {
            if ( it->thread.joinable() )
                it->thread.join();
            it = m_retiredThreads.erase( it );
        }
        else
        {
            ++it;
        }
    }
}

void TeachingAdminDock::finishBatchOnUiThread( QJsonObject reportJson, const QString &outPrefix )
{
    if ( m_batchThread.joinable() )
    {
        std::lock_guard<std::mutex> lock( m_retiredMutex );
        pruneRetiredThreadsLocked();
        auto done = std::make_shared<std::atomic<bool>>( false );
        auto worker = std::make_shared<std::thread>( std::move( m_batchThread ) );
        try
        {
            // The worker object must never be owned directly by a lambda whose
            // destruction can follow a failed std::thread construction: that
            // would destroy a joinable thread and terminate the process.
            std::thread reaper( [worker, done]() {
                if ( worker->joinable() )
                    worker->join();
                done->store( true, std::memory_order_release );
            } );
            m_retiredThreads.push_back( { std::move( reaper ), done } );
        }
        catch ( ... )
        {
            // The worker is already at its completion callback; joining it
            // here is bounded and safer than risking terminate in the reaper
            // construction path. The console is re-armed by the caller below.
            if ( worker->joinable() )
                worker->join();
            done->store( true, std::memory_order_release );
        }
    }
    // Re-arm the console for the next run (#1453/WP02): the run affordance
    // and the out-prefix edit were disabled for the run's duration.
    m_batchCancelButton->setEnabled( false );
    m_batchRunButton->setEnabled( true );
    m_batchOutEdit->setEnabled( true );
    const QString state =
      reportJson.value( QStringLiteral( "cancelled_early" ) ).toBool()
        ? ( reportJson.value( QStringLiteral( "rows" ) ).toArray().isEmpty()
              ? tr( "cancelled (nothing graded — previous outputs and checkpoint "
                    "left untouched)" )
              : tr( "cancelled (durable partial results published)" ) )
        : tr( "finished" );
    // Skipped refusals ride the summary (#1466): graded + skipped is the
    // full accounting of what discovery saw.
    QString summary =
      tr( "%1 — graded %2 / %3" )
        .arg( state )
        .arg( reportJson.value( QStringLiteral( "graded" ) ).toInt() )
        .arg( reportJson.value( QStringLiteral( "total" ) ).toInt() );
    const int skippedCount = reportJson.value( QStringLiteral( "skipped" ) ).toInt();
    if ( skippedCount > 0 )
        summary += tr( " — %1 file(s) skipped (reserved names, see report)" ).arg( skippedCount );
    m_batchProgressLabel->setText( summary );
    // #1694: a durable checkpoint existed but was NOT adopted — the grading
    // config changed (rules content, grader binary, versions) or the
    // checkpoint predates this build's digest scheme. Either way every row
    // was re-graded under the authority currently in force.
    if ( reportJson.value( QStringLiteral( "checkpoint_invalidated" ) ).toBool() )
        appendLog( tr( "checkpoint not adopted — grading rules/grader/config changed "
                       "(or checkpoint from an older build); all submissions re-graded" ) );
    appendLog( QString::fromUtf8( QJsonDocument( reportJson ).toJson( QJsonDocument::Compact ) ) );

    // Class summary from the SAME published truth (the report on disk), not
    // from a parallel in-memory copy — read from the prefix the run STARTED
    // with, never from a (now impossible) mid-run edit of the field.
    // Fail-closed (restored from the r15-E fix lost in merge c8f5e0805422):
    // an unreadable/corrupt report is reported as such, never summarized as
    // "0 submissions, 0% completion".
    sicnu::teaching_admin::BatchAssessmentReport report;
    QString loadError;
    QString loadWarning;
    if ( !sicnu::teaching_admin::loadBatchReportFromFile( outPrefix + QStringLiteral( ".json" ),
                                                          report, loadError, &loadWarning ) )
    {
        appendLog( tr( "class summary skipped: %1" ).arg( loadError ) );
    }
    else
    {
        if ( !loadWarning.isEmpty() )
            appendLog( tr( "class summary warning: %1" ).arg( loadWarning ) );
        appendLog( QString::fromUtf8( QJsonDocument(
          sicnu::teaching_admin::buildClassSummary( report ) ).toJson( QJsonDocument::Compact ) ) );
    }
}

void TeachingAdminDock::failBatchOnUiThread( const QString &why )
{
    // The worker ran to completion (or died) on a typed failure: reap it and
    // re-arm the console without blocking GUI event loop.
    if ( m_batchThread.joinable() )
    {
        std::lock_guard<std::mutex> lock( m_retiredMutex );
        pruneRetiredThreadsLocked();
        auto done = std::make_shared<std::atomic<bool>>( false );
        auto worker = std::make_shared<std::thread>( std::move( m_batchThread ) );
        try
        {
            // The worker object must never be owned directly by a lambda whose
            // destruction can follow a failed std::thread construction: that
            // would destroy a joinable thread and terminate the process.
            std::thread reaper( [worker, done]() {
                if ( worker->joinable() )
                    worker->join();
                done->store( true, std::memory_order_release );
            } );
            m_retiredThreads.push_back( { std::move( reaper ), done } );
        }
        catch ( ... )
        {
            // The worker is already at its completion callback; joining it
            // here is bounded and safer than risking terminate in the reaper
            // construction path. The console is re-armed by the caller below.
            if ( worker->joinable() )
                worker->join();
            done->store( true, std::memory_order_release );
        }
    }
    m_batchCancelButton->setEnabled( false );
    m_batchRunButton->setEnabled( true );
    m_batchOutEdit->setEnabled( true );
    QString text;
    if ( why == QLatin1String( kDiscoveryCancelledMessage ) )
        text = tr( "cancelled (nothing graded — previous outputs and checkpoint left untouched)" );
    else if ( why.isEmpty() )
        text = tr( "batch failed (unknown error)" );
    else
        text = tr( "batch failed: %1" ).arg( why );
    m_batchProgressLabel->setText( text );
    appendLog( text );
}

void TeachingAdminDock::onBuildFeedbackAndSummary()
{
    // A refused rebuild disarms the previous emission, rather than
    // silently delivering an older batch under the next authoring context.
    m_lastFeedbackPacks.clear();
    m_lastFeedbackSummary = QJsonObject{};
    m_lastFeedbackBlocked.clear();
    m_lastFeedbackRefusals.clear();
    m_lastFeedbackCohort.clear();
    m_lastFeedbackBatchPath.clear();
    m_lastFeedbackBatchDigest.clear();
    m_lastFeedbackLabId.clear();
    m_lastFeedbackConfigDigest.clear();
    m_lastFeedbackDelivery = QJsonObject{};
    // Fail-closed (restored from the r15-E fix lost in merge c8f5e0805422):
    // an unreadable, truncated or non-batch JSON file must not produce a
    // "0 submissions, 0% completion" summary that looks legitimate.
    sicnu::teaching_admin::BatchAssessmentReport report;
    QString loadError;
    QString loadWarning;
    const QString reportPath = m_batchOutEdit->text() + QStringLiteral( ".json" );
    QString sourceDigest;
    if ( !sicnu::teaching_admin::loadBatchReportFromFile( reportPath, report, loadError,
                                                        &loadWarning, &sourceDigest ) )
    {
        // loadError already carries the full path; prefixing it here would
        // print the same path twice.
        appendLog( tr( "no usable batch report: %1" ).arg( loadError ) );
        return;
    }
    if ( !loadWarning.isEmpty() )
        appendLog( tr( "batch report warning: %1" ).arg( loadWarning ) );

    // #1689: packs are built AND guarded before anything reaches the log —
    // the guard runs on the production path with the full cohort roster, so
    // a numeric student number or a Chinese name in another student's pack
    // is a visible refusal, not content that ships. The cohort is the batch
    // report's own roster (the same truth the packs were graded from).
    QVector<sicnu::teaching_admin::FeedbackPackInput> packInputs;
    QStringList cohort;
    cohort.reserve( report.rows.size() );
    for ( const sicnu::teaching_admin::BatchRowResult &row : report.rows )
    {
        sicnu::teaching_admin::FeedbackPackInput fin;
        fin.row = row;
        // R30-T07 WP11: fill the EXISTING feedback fields from the REAL
        // batch row. No invented score/finding: a row without evidence keeps
        // visibly empty members and its typed missing-evidence reason.
        if ( row.missingEvidence )
            fin.missingEvidence.append( row.message );
        if ( !row.topDeduction.isEmpty() || !row.graderDigest.isEmpty()
             || !row.unavailableReason.isEmpty() )
        {
            QJsonObject finding;
            finding.insert( QStringLiteral( "status" ), row.status );
            finding.insert( QStringLiteral( "message" ), row.message );
            finding.insert( QStringLiteral( "top_deduction" ), row.topDeduction );
            finding.insert( QStringLiteral( "grader_digest" ), row.graderDigest );
            finding.insert( QStringLiteral( "unavailable_reason" ), row.unavailableReason );
            fin.verifierFindings.append( finding );
        }
        fin.reproducibility = QJsonObject{
            { QStringLiteral( "artifact_path" ), row.artifactPath },
            { QStringLiteral( "rubric_version" ), row.rubricVersion },
            { QStringLiteral( "lab_version" ), row.labVersion },
            { QStringLiteral( "software_version" ), row.softwareVersion },
            { QStringLiteral( "grader_digest" ), row.graderDigest },
        };
        packInputs.append( fin );
        cohort.append( row.studentId );
    }
    const sicnu::teaching_admin::FeedbackPackEmission emission =
      sicnu::teaching_admin::buildGuardedFeedbackPacks( packInputs, cohort );
    for ( const QString &refusal : emission.refusals )
        appendLog( tr( "feedback pack BLOCKED (possible cross-student leak): %1" ).arg( refusal ) );
    for ( const QJsonObject &fb : emission.packs )
        appendLog( QString::fromUtf8( QJsonDocument( fb ).toJson( QJsonDocument::Compact ) ) );
    appendLog( QString::fromUtf8(
        QJsonDocument( sicnu::teaching_admin::buildClassSummary( report ) ).toJson( QJsonDocument::Indented ) ) );
    // Cache the guard-passed emission for the explicit delivery action; the
    // build step itself writes NO files, exactly as before.
    m_lastFeedbackPacks = emission.packs;
    m_lastFeedbackBlocked = emission.blockedStudents;
    m_lastFeedbackRefusals = emission.refusals;
    m_lastFeedbackCohort = cohort;
    m_lastFeedbackBatchPath = reportPath;
    m_lastFeedbackLabId = report.labId;
    m_lastFeedbackBatchDigest = sourceDigest;
    m_lastFeedbackSummary = sicnu::teaching_admin::buildClassSummary( report );
    appendLog( tr( "%1 guarded pack(s) ready for LOCAL delivery. Choose a destination and "
                   "press Deliver; nothing is uploaded or sent." )
                 .arg( emission.packs.size() ) );
}

void TeachingAdminDock::onChooseFeedbackDestination()
{
    const QString dir = QFileDialog::getExistingDirectory(
      this, tr( "Choose local feedback destination" ),
      m_feedbackOutEdit ? m_feedbackOutEdit->text() : QString() );
    if ( !dir.isEmpty() && m_feedbackOutEdit )
        m_feedbackOutEdit->setText( dir );
}

void TeachingAdminDock::onDeliverFeedbackLocally()
{
    using namespace sicnu::teaching_admin;
    if ( m_lastFeedbackPacks.isEmpty() )
    {
        appendLog( tr( "No guarded feedback packs ready. Build them from a real batch first." ) );
        return;
    }
    FeedbackDeliveryRequest request;
    request.destinationDir = m_feedbackOutEdit ? m_feedbackOutEdit->text().trimmed()
                                               : QString();
    request.courseId = QStringLiteral( "undergraduate_rs" );
    request.labId = m_lastFeedbackLabId;
    request.batchReportPath = m_lastFeedbackBatchPath;
    request.batchConfigDigest = m_lastFeedbackConfigDigest;
    request.expectedBatchReportDigest = m_lastFeedbackBatchDigest;
    request.overwriteExisting = false; // explicit conflict policy
    // The summary is the one built from the REAL loaded batch report above;
    // an edited next draft in the authoring tabs cannot leak into this run.
    const FeedbackDeliveryResult delivered = deliverGuardedFeedback(
      m_lastFeedbackPacks, m_lastFeedbackSummary, m_lastFeedbackBlocked,
      m_lastFeedbackRefusals, request );
    m_lastFeedbackDelivery = delivered.toJson();
    appendLog( QString::fromUtf8(
        QJsonDocument( m_lastFeedbackDelivery ).toJson( QJsonDocument::Indented ) ) );
    appendLog( tr( "Local feedback delivery: %1 (%2). Manifest: %3" )
                 .arg( delivered.code, delivered.message,
                       delivered.manifestPath.isEmpty() ? tr( "(none)" )
                                                       : delivered.manifestPath ) );
}

} // namespace sicnu::app::teaching_admin
