/*
 * SICNU GEO RS - Professional QGIS Desktop Interface (Pure C++)
 *
 * Full QGIS-compatible interface with:
 * - Layer tree with right-click context menu
 * - Raster/Vector layer properties dialogs
 * - CRS/Projection selection
 * - Native QGIS rendering performance
 */

#include <QThreadPool>
#include <QApplication>
#include <QGuiApplication>
#include <QTimer>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QFile>
#include <QFontDatabase>
#include <QIcon>
#include <QSettings>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QDateTime>
#include <QLocale>
#include <QStyleFactory>
#include <QToolBar>
#include <QToolButton>
#include <QSplitter>
#include <QDockWidget>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#include "application_language.h"
#include "workbench/mission_tool_host_install.h"
#include "data/data_manager.h"
#include "data/execution_identity_bridge.h"
#include "data/governance/workspace_service.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/remote/process_network_policy.h"
#include "geospatial/stac/stac_client.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/task_center.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "jobs/job_engine.h"
#include "workflow/workflow_run_coordinator.h"
#include "operators/framework/rs_operator_context.h"
#include "exprs/plugin_registry.h"

// QGIS C++ includes
#include <qgsapplication.h>
#include <qgsmessagelog.h>
#include <qgis.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgsstyle.h>
#include <qgsvectorlayer.h>
#include <qgsvectordataprovider.h>
#include <processing/qgsprocessingregistry.h>

// QgsGui singleton
#include <qgsgui.h>

// App includes
#include "app/app_paths.h"
#include "app/main_window.h"
#include "app/experiment_studio/experiment_studio_dock.h"
#include "app/experiment_studio/study_thread_registry.h"
#include "notification_store.h"
#include "session/autosave_store.h"
#include "session/session_paths.h"
#include "session/crash_record.h"
#include "session/recent_projects.h"
#include "session/recovery_dialog.h"
#include "session/start_page_dialog.h"
#include "session/safe_mode.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "agent/mcp_server.h"
#include "agent/mcp_http_bridge.h"
#include "app/shell/processing_job_adapter.h"
#include "processing/framework/run_record_store.h"
#include "agent/cartography/cartography_operators.h"
#include "agent/workspace_state.h"
#include "agent/tools/agent_session_adapter.h"
#include "agent_ops/ops_driver.h"
#include "operators/algorithms/temporal/temporal_workspace.h"
#include "agent/interaction_tool_registry.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "processing/framework/algorithm_engine.h"

// Processing providers
#include "processing/providers/gdal_tools/provider.h"
#include "processing/providers/otb_tools/provider.h"
#include "processing/providers/qgis_algorithms/provider.h"
#include "processing/providers/generic_cli/provider.h"
#include "data/tool_path_manager.h"
#include "runtime/observability/trace.h"
#include "app/sicnu_icons.h"

// Python embedding (disabled — Python runtime removed, pybind11 console deferred)
// #include "python/qgis_python.h"

// Qt message handler — routes qDebug/qWarning/qCritical to QgsMessageLog
static void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    Qgis::MessageLevel level;
    switch (type) {
        case QtDebugMsg:    level = Qgis::MessageLevel::Info; break;
        case QtWarningMsg:  level = Qgis::MessageLevel::Warning; break;
        case QtCriticalMsg: level = Qgis::MessageLevel::Critical; break;
        case QtFatalMsg:    level = Qgis::MessageLevel::Critical; break;
        case QtInfoMsg:     level = Qgis::MessageLevel::Info; break;
    }
    // Use context category as tag, fall back to "qt"
    QString tag = context.category && context.category[0]
        ? QString::fromUtf8(context.category) : QStringLiteral("qt");
    QgsMessageLog::logMessage(msg, tag, level);
}

// --mcp-http-allowed-origin value check (network-posture track): exact
// `scheme://host[:port]` serialized-origin shape, printable ASCII, no
// path/query/userinfo, no wildcard. Returns an empty string when the
// origin is acceptable, otherwise the startup-refusal reason.
static QString validateAllowedOrigin(const QString &origin)
{
    static const QRegularExpression asciiVisible(QStringLiteral("^[\\x21-\\x7E]+$"));
    if (origin.isEmpty())
        return QStringLiteral("--mcp-http-allowed-origin expects a non-empty origin");
    if (!asciiVisible.match(origin).hasMatch())
        return QStringLiteral("--mcp-http-allowed-origin refuses non-visible-ASCII bytes "
                              "(origin withheld)");
    const int schemeEnd = origin.indexOf(QStringLiteral("://"));
    if (schemeEnd <= 0)
        return QStringLiteral("--mcp-http-allowed-origin expects scheme://host[:port] "
                              "(no scheme separator)");
    const QString scheme = origin.left(schemeEnd).toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return QStringLiteral("--mcp-http-allowed-origin supports http/https schemes only");
    const QString remainder = origin.mid(schemeEnd + 3);
    if (remainder.isEmpty())
        return QStringLiteral("--mcp-http-allowed-origin expects a non-empty host");
    // no userinfo, no path, no query, no fragment, no wildcard
    if (remainder.contains(QLatin1Char('@')) || remainder.contains(QLatin1Char('/'))
        || remainder.contains(QLatin1Char('?')) || remainder.contains(QLatin1Char('#'))
        || remainder.contains(QLatin1Char('*')))
        return QStringLiteral("--mcp-http-allowed-origin accepts scheme://host[:port] only "
                              "(no userinfo, path, query, fragment or wildcard)");
    QString hostPort = remainder;
    const int colon = hostPort.lastIndexOf(QLatin1Char(':'));
    if (colon >= 0) {
        bool ok = false;
        const qint64 portValue = hostPort.mid(colon + 1).toLongLong(&ok);
        if (!ok || portValue < 1 || portValue > 65535)
            return QStringLiteral("--mcp-http-allowed-origin port must be 1..65535");
        if (hostPort.left(colon).contains(QLatin1Char(':')))
            return QStringLiteral("--mcp-http-allowed-origin: wrap an IPv6 host in brackets "
                                  "(scheme://[host]:port)");
        hostPort = hostPort.left(colon);
    }
    if (hostPort.isEmpty())
        return QStringLiteral("--mcp-http-allowed-origin expects a non-empty host");
    return QString();
}

#ifdef Q_OS_UNIX
// --mcp-http graceful exit (ADR 0227): the stdio host leaves app->exec()
// when stdin closes; the HTTP host has no transport-side end, so SIGINT and
// SIGTERM are its only exit triggers. On the default disposition the process
// dies with tasks still in flight and the drain chain after exec() (bounded
// TaskCenter join, cancel on timeout) never runs. The handler is
// async-signal-safe: one byte into the pipe, then the default disposition
// back so a second signal ends the process at once even mid-drain.
static int g_mcpHttpExitPipe[2] = { -1, -1 };
extern "C" void mcpHttpExitSignalHandler( int )
{
    const ssize_t written = ::write( g_mcpHttpExitPipe[1], "x", 1 );
    Q_UNUSED( written );
    std::signal( SIGINT, SIG_DFL );
    std::signal( SIGTERM, SIG_DFL );
}
#endif

int main(int argc, char *argv[])
{
  // Unified trace (Verification 7.0): opt-in via SICNU_TRACE=1 / SICNU_TRACE_DIR;
  // a no-op (one getenv) when the env is unset.
  sicnu::runtime::observability::trace::installFileSinkFromEnv();
    qInstallMessageHandler(messageHandler);
    qDebug() << "Starting SICNU GEO RS...";

    // Offline gate (goal D7 / D9 precondition): the GUI/MCP binary honors
    // SICNU_OFFLINE like the CLI — engage the process-wide refusal of remote
    // inputs (and the GDAL cloud-source deny) before any init can open a
    // network source. Same env semantics as the worker and CLI entry points.
    if ( sicnu::geo::offline::enabledFromEnv() )
    {
        sicnu::geo::offline::setEnabled( true );
        sicnu::geo::offline::applyGdalNetworkDeny();
        qInfo() << "offline mode enabled (SICNU_OFFLINE): remote inputs will be refused";
    }

    // SSRF baseline (#1765): the GUI process opens remote COGs itself (the
    // STAC browser loads /vsicurl/ assets in-process), so it must carry the
    // same process-wide private-network policy the CLI and worker engage —
    // /vsicurl/ opens are re-routed through the guarded range cache (host
    // check, per-hop redirect guard, DNS pinning) instead of raw libcurl.
    // Opt-out for intranet/lab deployments mirrors the CLI's
    // --allow-private-network escape hatch.
    if ( qEnvironmentVariableIsSet( "SICNU_ALLOW_PRIVATE_NETWORK" ) )
    {
        qInfo() << "private-network blocking disabled (SICNU_ALLOW_PRIVATE_NETWORK)";
    }
    else
    {
        sicnu::geo::network_policy::engageProcessPrivateNetworkBlocking();
        qInfo() << "private-network blocking engaged: /vsicurl/ opens are guarded";
    }

    // Register GDAL drivers and apply the process-wide nested-parallelism cap
    // (OpenCV internal thread pool, #692) before any operator or provider can
    // run. Idempotent — the CLI/MCP entry points call it too.
    ensureGdalInit();

    // Data Fabric 8.0: remote inputs participate in execution-cache identity
    // through the geospatial remote-identity resolver (fail-closed: inputs
    // without a provable strong-ETag identity stay uncacheable).
    sicnu::data::installGeospatialInputIdentityResolver();

    bool mcpMode = false;
    bool mcpHttpMode = false;
    unsigned mcpHttpPort = 0;
    // --mcp-http transport options (ADR 0222). Defaults keep the historical
    // loopback / no-auth / single-session posture byte for byte.
    QString mcpHttpHost = QStringLiteral( "127.0.0.1" );
    QString mcpHttpTokenFile;
    int mcpHttpMaxSessions = mcphttp::kMaxSessionsDefault;
    // --mcp-http-token-grace (network-posture track): rotation grace in
    // seconds; the bridge option carries milliseconds.
    long long mcpHttpTokenGraceSeconds = 300;
    // --mcp-http-max-sessions-per-client (network-posture track): 0 =
    // follow the global capacity (the GOAL default).
    int mcpHttpMaxSessionsPerClient = 0;
    // --mcp-http-allowed-origin (network-posture track): repeatable; the
    // entry accepts the flag only for a NON-loopback bind with a token
    // source (DECISIONS D-2).
    QStringList mcpHttpAllowedOrigins;
    // TLS material pair + plaintext allowance (tls-and-push track). Both
    // default empty/false: without the new flags the plaintext loopback
    // posture stays byte-identical.
    QString mcpHttpTlsCert;
    QString mcpHttpTlsKey;
    bool mcpHttpAllowPlaintext = false;
    bool toolQueryMode = false;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--mcp") == 0) {
            mcpMode = true;
        }
        else if (strcmp(argv[i], "--mcp-http") == 0) {
            // MCP Streamable HTTP transport (ADR 0217, wiring follow-up):
            // `--mcp-http <port>`, 0 = pick a random free port; the resolved
            // port is announced as one JSON line on stdout. Loopback-only by
            // design — this entry takes no address argument.
            mcpHttpMode = true;
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http <port> (0 = random free port)\n", stderr);
                return EXIT_FAILURE;
            }
            const QString portText = QString::fromLatin1(argv[++i]);
            // Digits only: the port is a decimal literal, not a number a
            // QString numeric conversion would coerce — "+80" or " 80" is
            // refused, never silently bound.
            bool digitsOnly = !portText.isEmpty();
            for (const QChar c : portText)
                digitsOnly = digitsOnly && c.isDigit();
            bool portOk = digitsOnly;
            const unsigned long parsedPort = digitsOnly ? portText.toULong(&portOk) : 0;
            if (!portOk || parsedPort > 65535) {
                std::fputs("sicnu_geo_rs: --mcp-http expects a port in 0..65535\n", stderr);
                return EXIT_FAILURE;
            }
            mcpHttpPort = static_cast<unsigned>(parsedPort);
        }
        else if (strcmp(argv[i], "--mcp-http-host") == 0) {
            // Bind address (ADR 0222): a literal IPv4/IPv6 address only —
            // hostnames are never resolved, so a name that would resolve to
            // loopback cannot widen the binding silently. A non-loopback
            // address requires --mcp-http-token-file; the bridge refuses the
            // missing item at listen time with a typed message.
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-host <literal IPv4/IPv6 address>\n", stderr);
                return EXIT_FAILURE;
            }
            mcpHttpHost = QString::fromLatin1(argv[++i]);
        }
        else if (strcmp(argv[i], "--mcp-http-token-file") == 0) {
            // Opt-in bearer auth (ADR 0222): the token is read from an
            // owner-only file at listen time, never from argv (argv is
            // readable by the same user through /proc). An empty value is
            // a usage error, not "auth off": `--mcp-http-token-file
            // "$unsetVar"` must not silently start an unauthenticated server.
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-token-file <path>\n", stderr);
                return EXIT_FAILURE;
            }
            mcpHttpTokenFile = QString::fromLatin1(argv[++i]);
            if (mcpHttpTokenFile.isEmpty()) {
                std::fputs("sicnu_geo_rs: --mcp-http-token-file expects a non-empty path\n", stderr);
                return EXIT_FAILURE;
            }
        }
        else if (strcmp(argv[i], "--mcp-http-max-sessions") == 0) {
            // Session capacity (ADR 0222): 1 = the historical single session.
            // Digits only, the same discipline as the port — no sign, padding
            // or coercion is silently accepted.
            if (i + 1 >= argc) {
                std::fprintf(stderr, "usage: sicnu_geo_rs --mcp-http-max-sessions <1..%d>\n",
                             mcphttp::kMaxSessionsCeiling);
                return EXIT_FAILURE;
            }
            const QString countText = QString::fromLatin1(argv[++i]);
            bool digitsOnly = !countText.isEmpty();
            for (const QChar c : countText)
                digitsOnly = digitsOnly && c.isDigit();
            bool countOk = digitsOnly;
            const unsigned long parsedCount = digitsOnly ? countText.toULong(&countOk) : 0;
            if (!countOk || parsedCount < 1
                || parsedCount > static_cast<unsigned long>( mcphttp::kMaxSessionsCeiling )) {
                std::fprintf(stderr, "sicnu_geo_rs: --mcp-http-max-sessions expects a value in 1..%d\n",
                             mcphttp::kMaxSessionsCeiling);
                return EXIT_FAILURE;
            }
            mcpHttpMaxSessions = static_cast<int>(parsedCount);
        }
        else if (strcmp(argv[i], "--mcp-http-token-grace") == 0) {
            // Token rotation grace (network-posture track): seconds an
            // old token keeps authenticating after a token-FILE rotation
            // removed it. Digits only; 0 = no grace; an absent value is a
            // usage error like every other --mcp-http-* flag.
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-token-grace <seconds>\n", stderr);
                return EXIT_FAILURE;
            }
            const QString graceText = QString::fromLatin1(argv[++i]);
            bool digitsOnly = !graceText.isEmpty();
            for (const QChar c : graceText)
                digitsOnly = digitsOnly && c.isDigit();
            bool graceOk = digitsOnly;
            const unsigned long parsedGrace = digitsOnly ? graceText.toULong(&graceOk) : 0;
            if (!graceOk || parsedGrace > 86400) {
                std::fputs("sicnu_geo_rs: --mcp-http-token-grace expects a value in 0..86400 seconds\n",
                           stderr);
                return EXIT_FAILURE;
            }
            mcpHttpTokenGraceSeconds = static_cast<long long>(parsedGrace);
        }
        else if (strcmp(argv[i], "--mcp-http-max-sessions-per-client") == 0) {
            // Per-client session ceiling (network-posture track): how many
            // concurrent sessions ONE origin address may hold. Digits only.
            if (i + 1 >= argc) {
                std::fprintf(stderr, "usage: sicnu_geo_rs --mcp-http-max-sessions-per-client <1..%d>\n",
                             mcphttp::kMaxSessionsCeiling);
                return EXIT_FAILURE;
            }
            const QString perClientText = QString::fromLatin1(argv[++i]);
            bool digitsOnly = !perClientText.isEmpty();
            for (const QChar c : perClientText)
                digitsOnly = digitsOnly && c.isDigit();
            bool perClientOk = digitsOnly;
            const unsigned long parsedPerClient = digitsOnly ? perClientText.toULong(&perClientOk) : 0;
            if (!perClientOk || parsedPerClient < 1
                || parsedPerClient > static_cast<unsigned long>( mcphttp::kMaxSessionsCeiling )) {
                std::fprintf(stderr, "sicnu_geo_rs: --mcp-http-max-sessions-per-client expects a value in 1..%d\n",
                             mcphttp::kMaxSessionsCeiling);
                return EXIT_FAILURE;
            }
            mcpHttpMaxSessionsPerClient = static_cast<int>(parsedPerClient);
        }
        else if (strcmp(argv[i], "--mcp-http-allowed-origin") == 0) {
            // Remote Origin allow-list entry (network-posture track):
            // exact `scheme://host[:port]` matches, repeatable. Accepted
            // only for a NON-loopback bind WITH a token source — checked
            // after the whole argv parse (the host/token may follow this
            // flag in any order); anything else is a startup refusal.
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-allowed-origin <scheme://host[:port]>\n",
                           stderr);
                return EXIT_FAILURE;
            }
            const QString origin = QString::fromLatin1(argv[++i]);
            const QString originError = validateAllowedOrigin(origin);
            if (!originError.isEmpty()) {
                std::fprintf(stderr, "sicnu_geo_rs: %s\n", originError.toUtf8().constData());
                return EXIT_FAILURE;
            }
            mcpHttpAllowedOrigins.append(origin);
        }
        else if (strcmp(argv[i], "--mcp-http-tls-cert") == 0) {
            // TLS material pair, first half (tls-and-push track): PEM
            // certificate. Accepted with the key check after the whole
            // argv parse — the pair may be given in any order; exactly one
            // half is a startup refusal naming the missing item.
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-tls-cert <pem>\n", stderr);
                return EXIT_FAILURE;
            }
            mcpHttpTlsCert = QString::fromLatin1(argv[++i]);
            if (mcpHttpTlsCert.isEmpty()) {
                std::fputs("sicnu_geo_rs: --mcp-http-tls-cert expects a non-empty path\n", stderr);
                return EXIT_FAILURE;
            }
        }
        else if (strcmp(argv[i], "--mcp-http-tls-key") == 0) {
            // TLS material pair, second half: PEM private key. The file
            // must satisfy the token-file contract (owner-only POSIX
            // permissions) — enforced in the bridge's listen().
            if (i + 1 >= argc) {
                std::fputs("usage: sicnu_geo_rs --mcp-http-tls-key <pem>\n", stderr);
                return EXIT_FAILURE;
            }
            mcpHttpTlsKey = QString::fromLatin1(argv[++i]);
            if (mcpHttpTlsKey.isEmpty()) {
                std::fputs("sicnu_geo_rs: --mcp-http-tls-key expects a non-empty path\n", stderr);
                return EXIT_FAILURE;
            }
        }
        else if (strcmp(argv[i], "--mcp-http-allow-plaintext") == 0) {
            // Explicit plaintext allowance for a non-loopback bind
            // (tls-and-push track): without TLS the bridge refuses such a
            // bind unless this flag is given; the entry then warns on
            // stderr once (DECISIONS D-5).
            mcpHttpAllowPlaintext = true;
        }
        else if (strcmp(argv[i], "--export-tools") == 0
                 || strcmp(argv[i], "--export-openai-tools") == 0
                 || strcmp(argv[i], "--list-tools") == 0) {
            toolQueryMode = true;
        }
    }

    // Second token source (ADR 0222 §4): SICNU_MCP_HTTP_TOKEN carries the
    // token itself under the same byte contract the file enforces. Weaker
    // than the owner-only file (/proc/<pid>/environ is same-user readable),
    // kept for deployments that cannot provision a 0600 file. Exactly one
    // source may be given, and a set-but-empty variable is a usage error
    // rather than a silent "auth off" — both are pre-QGIS refusals.
    QString mcpHttpToken;
    if (mcpHttpMode) {
        mcpHttpToken = qEnvironmentVariable("SICNU_MCP_HTTP_TOKEN");
        const bool envSet = qEnvironmentVariableIsSet("SICNU_MCP_HTTP_TOKEN");
        if (envSet && mcpHttpToken.isEmpty()) {
            std::fputs("sicnu_geo_rs: SICNU_MCP_HTTP_TOKEN is set but empty\n", stderr);
            return EXIT_FAILURE;
        }
        if (!mcpHttpTokenFile.isEmpty() && !mcpHttpToken.isEmpty()) {
            std::fputs("sicnu_geo_rs: give either --mcp-http-token-file or SICNU_MCP_HTTP_TOKEN, "
                       "not both\n", stderr);
            return EXIT_FAILURE;
        }

        // Remote Origin allow-list gate (network-posture track, DECISIONS
        // D-2): the entry-level rule — `--mcp-http-allowed-origin` is
        // accepted only for a NON-loopback bind WITH a token source. The
        // wire-level CORS behavior is enforced in the bridge; this gate
        // keeps the CLI contract tight (a loopback or tokenless start with
        // an allow-list is a startup refusal naming the missing item).
        if (!mcpHttpAllowedOrigins.isEmpty()) {
            const bool loopbackHost = QHostAddress(mcpHttpHost).isLoopback();
            const bool hasTokenSource = !mcpHttpTokenFile.isEmpty() || !mcpHttpToken.isEmpty();
            if (loopbackHost || !hasTokenSource) {
                std::fputs("sicnu_geo_rs: --mcp-http-allowed-origin requires a non-loopback "
                           "--mcp-http-host and a token source (--mcp-http-token-file or "
                           "SICNU_MCP_HTTP_TOKEN); the loopback posture keeps its fixed "
                           "origin allow-list\n", stderr);
                return EXIT_FAILURE;
            }
        }

        // TLS pair gate (tls-and-push track, DECISIONS D-2): the material
        // is accepted only as a whole; exactly one half is a startup
        // refusal naming the missing item (file-level checks ride the
        // bridge's listen()).
        if (mcpHttpTlsCert.isEmpty() != mcpHttpTlsKey.isEmpty()) {
            if (mcpHttpTlsCert.isEmpty())
                std::fputs("sicnu_geo_rs: --mcp-http-tls-key requires the matching "
                           "--mcp-http-tls-cert <pem>; give both or neither\n", stderr);
            else
                std::fputs("sicnu_geo_rs: --mcp-http-tls-cert requires the matching "
                           "--mcp-http-tls-key <pem>; give both or neither\n", stderr);
            return EXIT_FAILURE;
        }
    }

    // Pass through fractional DPI scale factors without rounding jumps
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy( Qt::HighDpiScaleFactorRoundingPolicy::PassThrough );

    // Create QGIS application (inherits QApplication, handles all Qt + QGIS init)
    // Heap-allocated to avoid destructor crash during DSO cleanup. Machine-readable
    // tool queries must work on display-less hosts just like --mcp, so they use
    // the non-GUI application path as well.
    QgsApplication *app = new QgsApplication(argc, argv, !( mcpMode || mcpHttpMode || toolQueryMode ));
    app->setApplicationName("SICNU GEO RS");
    app->setApplicationDisplayName(QStringLiteral("RS Studio"));
    app->setApplicationVersion("1.0");
    app->setOrganizationName("SICNU");
    // icons.qrc / help_content.qrc are compiled into sicnu_geo_rs_shell (a
    // static library). Their RCC initializers are only linked when explicitly
    // referenced, so register them before the first ":/" lookup below — the
    // application icon used to be created against an empty resource tree.
    initShellResources();
    // Application / window icon (resources/icons/app_icon.svg via icons.qrc)
    {
        const QIcon appIcon(SicnuIcons::kAppIcon);
        if (!appIcon.isNull())
            app->setWindowIcon(appIcon);
    }


    // ── Session resilience: crash markers (GOAL 02 WP-B) ───────────────
    // Armed before the heavy init so startup-time crashes are covered too
    // (org/app identity is set above; sessionDataDir needs nothing more).
    // Safe mode deliberately comes LATER: it reads/writes the backend
    // preference, which is only correct after QgsApplication::init()
    // redirects QSettings to the INI store.
    const QString sessionDirPath = sicnu::app::session::sessionDataDir();
    QDir().mkpath( sessionDirPath );
    const std::string sessionDir = sessionDirPath.toStdString();
    const std::string buildId = app->applicationVersion().toStdString();
    sicnu::app::session::CrashRecord::installSignalHandlers( sessionDir, buildId );
    // Triage BEFORE arming: armSession overwrites session-live.json, so the
    // crashed session's currentProjectPath (whose sidecar recovery must
    // offer) is only readable from the marker of the PREVIOUS session —
    // detect first, then take ownership of this session's marker
    // (review #2 F-01).
    const auto crashDetection =
        sicnu::app::session::CrashRecord::detectAtStartup( sessionDir );
    sicnu::app::session::CrashRecord::armSession( sessionDir, buildId,
                                                  sicnu::app::session::crashRecordNowMs() );
    sicnu::app::session::RecoveryContext recoveryContext;
    recoveryContext.state = crashDetection.state;
    if ( crashDetection.state != sicnu::app::session::CrashRecord::StartupState::Clean )
    {
        recoveryContext.record =
            sicnu::app::session::CrashRecord::parseCrashRecord( crashDetection.crashRecordJson );
        recoveryContext.sidecarProjectPath = crashDetection.liveProjectPath;
        if ( !recoveryContext.sidecarProjectPath.empty() )
            recoveryContext.sidecar =
                sicnu::app::session::AutosaveStore::readSidecar( recoveryContext.sidecarProjectPath );
    }

    // Select the QGIS profile before reading preferences: init() redirects
    // QSettings to the INI store used by the Preferences dialog.
    qDebug() << "Setting prefix path...";
    QgsApplication::setPrefixPath(AppPaths::prefixPath(), true);
    QgsApplication::init();

    // Resolve the saved language before providers and widgets are created.
    // A new choice takes effect only on the next launch.
    const QString uiLanguage = SicnuUi::installUiTranslations( *app );
    std::cerr << "UI language: " << uiLanguage.toStdString() << std::endl;

    // Initialize providers (GDAL, PROJ, etc.) after installing translations.
    qDebug() << "Initializing QGIS...";
    QgsApplication::initQgis();
    qDebug() << "QGIS initialized";

    // Import predefined color ramps (Viridis, Magma, Spectral, etc.)
    QgsStyle *style = QgsStyle::defaultStyle();
    if (style->colorRampNames().isEmpty()) {
        const QString resDir = AppPaths::qgisRefResourcesDir();
        const QString xmlPath = resDir.isEmpty()
            ? QString()
            : QDir( resDir ).filePath( QStringLiteral( "symbology-style.xml" ) );
        if ( !xmlPath.isEmpty() && QFileInfo::exists( xmlPath ) ) {
            style->importXml(xmlPath);
            qDebug() << "Imported color ramps from:" << xmlPath;
        } else {
            qWarning() << "symbology-style.xml not found (tried refs/qgis and qgis_ref resources)";
        }
    }

    // Initialize AlgorithmEngine facade (registers providers and tool paths)
    sicnu::AlgorithmEngine::instance().initialize();
    qDebug() << "AlgorithmEngine initialized with" << sicnu::processing::AtomicAlgorithmRegistry::instance().adapterCount() << "algorithms";

    // Workbench 10.0 (C-1): the cartography engine becomes a workflow-node
    // operator family — same registry, same dispatch as rs:/gdal:/io:.
    sicnu::agent::cartography::initCartographyOperators();

    // ADR 0062: bridge the unified registry to JobEngine. Provider algorithms
    // (gdal:/otb:/native:) that the Agent already sees in the exported tool
    // catalog become executable when submitted as jobs — the fallback fires
    // after prefix executors and RSOperatorRegistry both miss an algorithm id.
    sicnu::jobs::JobEngine::instance().setFallbackExecutor(
        []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx ) {
            const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( req.algorithmId );
            if ( !adapter )
                throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
            sicnu::processing::ProgressCallback progressBridge;
            progressBridge = [&ctx]( int percent, const std::string &message ) {
                ctx.reportProgress( percent / 100.0, message );
            };
            // Bridge JobEngine's cancellation flag (carried by ctx) into the
            // adapter's cancel predicate so provider algorithms and RS
            // operators observe an external TaskCenter/JobEngine cancel
            // mid-run, not only before execution starts.
            return adapter->execute( req.params, progressBridge,
                                     [&ctx]() { return ctx.isCancelled(); } );
        } );

    // Handle CLI tool queries (--export-tools / --list-tools)
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--export-tools") == 0 || strcmp(argv[i], "--export-openai-tools") == 0) {
            const auto tools = sicnu::agent::tool_catalog::AgentToolCatalog::instance().exportOpenAiToolDefinitions();
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "  ";
            std::cout << Json::writeString(builder, tools) << std::endl;
            // UI3-02-F11: armSession already wrote session-live.json. A
            // successful tool query is not a crash — clear the marker or
            // the next GUI launch offers a false recovery. Then the same
            // teardown as the MCP/GUI chains (exitQgis before delete).
            sicnu::app::session::CrashRecord::markCleanExit( sessionDir );
            QThreadPool::globalInstance()->waitForDone( 5000 );
            QgsApplication::exitQgis();
            delete app;
            return 0;
        }
        if (strcmp(argv[i], "--list-tools") == 0) {
            const auto tools = sicnu::agent::tool_catalog::AgentToolCatalog::instance().listTools();
            for (const auto &t : tools) {
                std::cout << "[" << sicnu::agent::tool_catalog::toolCategoryToString(t.category) << "] "
                          << t.name << " - " << t.displayName << "\n  "
                          << t.description << std::endl;
            }
            // UI3-02-F11: same clean-exit marker as --export-tools.
            sicnu::app::session::CrashRecord::markCleanExit( sessionDir );
            QThreadPool::globalInstance()->waitForDone( 5000 );
            QgsApplication::exitQgis();
            delete app;
            return 0;
        }
    }

    if (mcpMode || mcpHttpMode) {
        std::cerr << "Initializing MCP Mode..." << std::endl;
        // Review P1-1/P1-2: resolve the workspace sandbox (default-deny: an
        // unset SICNU_MCP_WORKSPACE falls back to the CWD, or
        // ~/.exp-rs/workspace when the CWD is / or $HOME), publish it and
        // make it the working directory BEFORE any service reads it.
        McpServer::installWorkspaceSandbox();
        // Bare DataManager gives the MCP tool-call dispatcher its asset
        // authority headlessly (same idiom as RsPipelineRunner, TICKET-23).
        auto mcpDataManager = std::make_unique<sicnu::data::DataManager>();
        // Workspace Governance 3.0: governance tools read project state through
        // this service. The store lives under the workspace root (or temp when
        // unset) so governed state survives MCP sessions per workspace.
        auto mcpWorkspaceService = std::make_unique<sicnu::workspace::WorkspaceService>();
        bool mcpGovernanceStoreOpen = false;
        {
          const QString wsRoot = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" );
          const QString storeDir = wsRoot.isEmpty()
              ? QDir::temp().filePath( QStringLiteral( "exp-rs-governance" ) )
              : QDir( wsRoot ).filePath( QStringLiteral( ".exp-rs-governance" ) );
          const QString storePath = QDir( storeDir ).filePath( QStringLiteral( "mcp.governance.db" ) );
          QString storeError;
          if ( !QDir().mkpath( storeDir ) )
          {
            qWarning().noquote() << "MCP governance store directory cannot be created:" << storeDir;
          }
          else if ( !mcpWorkspaceService->openStore( storePath, &storeError ) )
          {
            qWarning().noquote() << "MCP governance store cannot be opened:" << storePath
                                 << "-" << storeError;
          }
          else
          {
            mcpWorkspaceService->bindDataManager( mcpDataManager.get() );
            mcpGovernanceStoreOpen = true;
          }
        }
        // Revision-aware execution cache + provenance identity (#667): the
        // TaskCenter reads the catalog read-only, on this (owner) thread.
        sicnu::TaskCenter::instance().setCatalog( mcpDataManager.get() );
        sicnu::temporal::setWorkspaceCatalog( mcpDataManager.get() );
        // Headless data tools (data:list_layers etc.) work without GUI;
        // GUI-only view/roi/canvas/raster tools stay unregistered headlessly
        // and are filtered from tools/list (see McpServer::handleListTools).
        sicnu::agent::InteractionToolRegistry::instance().registerDataTools( mcpDataManager.get() );
        // Workspace Understanding 3.0: spatial tools read the workspace via
        // AgentServices; workflow-run summaries flow through the provider seam
        // (agent layer must not link the workflow engine).
        sicnu::agent::AgentServices::instance().setDataManager( mcpDataManager.get() );
        sicnu::agent::AgentServices::instance().setWorkspaceService(
            mcpGovernanceStoreOpen ? mcpWorkspaceService.get() : nullptr );
        sicnu::agent::setWorkflowRunsProvider( [] {
          Json::Value runs( Json::arrayValue );
          for ( const auto &run : sicnu::workflow::WorkflowRunCoordinator::instance().runs() )
          {
            if ( !run )
              continue;
            Json::Value entry( Json::objectValue );
            entry["run_id"] = run->runId();
            entry["state"] = sicnu::workflow::workflowRunStateToString( run->state() );
            entry["progress"] = run->progress();
            runs.append( entry );
          }
          return runs;
        } );
        // Crash recovery (#697): mark interrupted runs resumable before any
        // new work is accepted. No silent auto-resume headlessly — an agent
        // can resume explicitly once it discovers the runs.
        sicnu::workflow::WorkflowRunCoordinator::instance().recoverAtStartup( /*autoResume=*/false );
        // Mission Runtime 13.0: the same host wiring the desktop shell
        // installs, so the mission:* tools work headless (fail closed when
        // no project is open rather than guessing).
        sicnu::app::installMissionToolHost();
        // R28-T03: the production session seams over the real engines
        // (science_context broker → planScientificWork → preflightIntent →
        // WorkflowRunCoordinator → harness verification/diagnosis). Without
        // a driver the scientific:agent_session tool fails closed
        // (AGENT_OPS_UNAVAILABLE); with it, sessions run REAL science. A
        // seam whose authority is unavailable stays null and the driver
        // refuses SEAMS_UNAVAILABLE per run mode before any work starts.
        // R29-T03: ONE shared assembly (also carrying the live
        // repair-capability provider) for the MCP host, the CLI session
        // command, and the desktop Control Center — productionAgentOpsDriver
        // owns the process-lifetime seams/driver/provider.
        int result = 0;
        if ( mcpHttpMode ) {
            // Streamable HTTP transport (ADR 0217 wiring follow-up): the
            // bridge owns a transport-adapted McpServer; the stdio start()
            // seam is NOT used (no StdinReader), so the two public headless
            // services start() performs are registered here explicitly —
            // dependency injection at the host, not a new authority in the
            // bridge.
            McpHttpBridge bridge;
            // ADR 0222: every session owns a fresh McpServer instance, so
            // the two headless dependencies the stdio start() would install
            // ride the per-instance hook — applied to the primary instance
            // now and to each instance a later session creates (dependency
            // injection at the host, not a new authority in the bridge).
            bridge.setServerSetup( [&]( McpServer *server ) {
                server->setDataManager( mcpDataManager.get() );
                server->setAgentOpsDriver( sicnu::agent::productionAgentOpsDriver() );
            } );
            McpHttpBridge::Options httpOptions;
            httpOptions.host = mcpHttpHost;
            httpOptions.tokenSource = mcpHttpTokenFile;
            httpOptions.token = mcpHttpToken;
            httpOptions.maxSessions = mcpHttpMaxSessions;
            httpOptions.tokenGraceMs = mcpHttpTokenGraceSeconds * 1000;
            httpOptions.maxSessionsPerClient = mcpHttpMaxSessionsPerClient;
            httpOptions.allowedOrigins = mcpHttpAllowedOrigins;
            httpOptions.tlsCertPath = mcpHttpTlsCert;
            httpOptions.tlsKeyPath = mcpHttpTlsKey;
            httpOptions.allowPlaintextNonLoopback = mcpHttpAllowPlaintext;
            bridge.setOptions( httpOptions );
            ProcessingJobAdapter::registerProcessingJobExecutor();
            // Same provider the stdio start() installs (mcp_server.cpp — the
            // verbatim twin), so MCP sessions persist run records per
            // workspace on this transport too.
            sicnu::run_history::setRunRecordStorePathProvider( []() -> std::string {
              sicnu::workspace::WorkspaceService *service =
                  sicnu::agent::AgentServices::instance().workspaceService();
              if ( !service || !service->isStoreOpen() )
                  return {};
              return service->storePath().toStdString();
            } );
            QString bindError;
            // Loopback by default (ADR 0222). A non-loopback literal binds only
            // with a token source and a hostname is refused without resolution
            // — both enforced inside the bridge's listen(), the single binding
            // path; every refusal names the missing item (transportRejected).
            QObject::connect( &bridge, &McpHttpBridge::transportRejected, &bridge,
                              [&bindError]( const QString &reason ) { bindError = reason; } );
            if ( !bridge.listen( static_cast<quint16>( mcpHttpPort ) ) ) {
                std::fputs( "sicnu_geo_rs: --mcp-http could not start: ", stderr );
                std::fputs( bindError.toUtf8().constData(), stderr );
                std::fputs( "\n", stderr );
                result = EXIT_FAILURE;
            } else {
                // The plaintext warning rides the SUCCESS path (DECISIONS
                // D-5; review #2 F-4): the line describes a transport that
                // is actually running, so it prints only after listen()
                // succeeded — a failed start (port occupied, refused bind)
                // must not be logged as plaintext-exposed. The refusal
                // variant (no allowance) needs no line here — the bridge's
                // typed rejection names both remedies and the failure path
                // prints it. With TLS configured the flag is moot (TLS is
                // on) and nothing is printed.
                if (mcpHttpTlsCert.isEmpty()
                    && !QHostAddress(mcpHttpHost).isLoopback()
                    && mcpHttpAllowPlaintext) {
                    std::fputs("sicnu_geo_rs: warning: plaintext transport on a non-loopback bind "
                               "(--mcp-http-allow-plaintext); tokens and payloads are visible on "
                               "the wire\n", stderr);
                }
                std::printf( "{\"mcp_http_port\": %u}\n", static_cast<unsigned>( bridge.port() ) );
                std::fflush( stdout );
#ifdef Q_OS_UNIX
                // SIGINT/SIGTERM → quit() → the shared drain chain below. The
                // handler only writes to the pipe; the notifier does the Qt
                // work on the main thread.
                QSocketNotifier *exitNotifier = nullptr;
                if ( ::pipe( g_mcpHttpExitPipe ) == 0 )
                {
                    exitNotifier = new QSocketNotifier( g_mcpHttpExitPipe[0], QSocketNotifier::Read, app );
                    QObject::connect( exitNotifier, &QSocketNotifier::activated, app, [exitNotifier, app]() {
                        exitNotifier->setEnabled( false );
                        app->quit();
                    } );
                    std::signal( SIGINT, mcpHttpExitSignalHandler );
                    std::signal( SIGTERM, mcpHttpExitSignalHandler );
                }
#endif
                result = app->exec();
#ifdef Q_OS_UNIX
                delete exitNotifier;
                if ( g_mcpHttpExitPipe[0] >= 0 )
                {
                    ::close( g_mcpHttpExitPipe[0] );
                    ::close( g_mcpHttpExitPipe[1] );
                }
#endif
            }
            // The bridge closes the listener, every connection and the
            // session in its destructor. End its lifetime before shutting
            // down the engines and before deleting QApplication.
        }
        else
        {
            McpServer server;
            server.setDataManager( mcpDataManager.get() );
            server.setAgentOpsDriver( sicnu::agent::productionAgentOpsDriver() );
            server.start(app);
            result = app->exec();
            // The server owns the stdin reader/session worker and flushes the
            // experiment monitor in its destructor. End its lifetime before
            // shutting down the engines and before deleting QApplication.
        }
        // #2233: join studio workers while TaskCenter/QGIS are still alive.
        // A hung provider must not turn into UAF during static destruction.
        if ( !sicnu::app::StudyThreadRegistry::instance().drain( std::chrono::seconds( 90 ) ) )
        {
            std::fputs( "GUI shutdown refused: live study workers did not drain\n", stderr );
            std::_Exit( EXIT_FAILURE );
        }
        sicnu::TaskCenter::instance().shutdown();
        // X-UI-07-F03: same stuck-worker fail-closed as the GUI chain — a
        // worker detached past the join deadline must not race the seam
        // resets and QApplication teardown below.
        if ( sicnu::jobs::JobEngine::instance().shutdown() > 0 )
        {
            std::fputs( "MCP shutdown refused: JobEngine workers stuck at teardown\n", stderr );
            std::_Exit( EXIT_FAILURE );
        }
        // Sever process-wide workspace/catalog seams before destroying their
        // pointees. TaskCenter::shutdown already clears its catalog, and the
        // explicit reset keeps the destruction-order contract visible at this
        // host boundary; the temporal and AgentServices seams are raw pointers.
        sicnu::TaskCenter::instance().setCatalog( nullptr );
        sicnu::temporal::setWorkspaceCatalog( nullptr );
        sicnu::agent::AgentServices::instance().setDataManager( nullptr );
        sicnu::agent::AgentServices::instance().setWorkspaceService( nullptr );
        mcpWorkspaceService.reset();
        mcpDataManager.reset();
        // X-UI-07-F02: standard teardown before the QApplication dies.
        // QtConcurrent stragglers joined here still see a live Qt/QGIS
        // world; exitQgis runs the auth/provider/GDAL cleanup while the
        // application object exists — both used to fall into static
        // destruction against a dead Qt.
        QThreadPool::globalInstance()->waitForDone( 5000 );
        QgsApplication::exitQgis();
        delete app;
        return result;
    }

    // Initialize QgsGui singleton (required for QGIS dialogs)
    qDebug() << "Initializing QgsGui...";
    QgsGui::instance();
    qDebug() << "QgsGui initialized";

    // ── Session resilience: safe mode (GOAL 02 WP-B) ───────────────────
    // AFTER QgsApplication::init(): the backend override reads/writes
    // agent/conversationBackend, which must hit the redirected INI store.
    // Crash-safe restore first: a crashed SAFE session leaves the original
    // backend inside the request marker — restore it (any launch) before
    // anything reads the preference, then the marker's duty is done.
    const auto readBackendPref = []() {
        QSettings settings;
        return settings
            .value( QString::fromLatin1( sicnu::app::session::kConversationBackendKey ),
                    QStringLiteral( "native" ) )
            .toString()
            .toStdString();
    };
    const auto writeBackendPref = []( const std::string &value ) {
        QSettings settings;
        settings.setValue(
            QString::fromLatin1( sicnu::app::session::kConversationBackendKey ),
            QString::fromStdString( value ) );
    };
    std::string safeModeOriginalBackend; // empty = the backend was never touched
    {
        const auto leftover = sicnu::app::session::SafeMode::readRequestMarker( sessionDir );
        if ( leftover.valid && !leftover.originalBackend.empty() )
        {
            sicnu::app::session::restoreConversationBackend( leftover.originalBackend,
                                                             writeBackendPref );
            sicnu::app::session::SafeMode::clearRequestMarker( sessionDir );
        }
    }

    // One-shot safe mode: SICNU_SAFE_MODE=1, --safe-mode, or the unconsumed
    // request marker (written by the in-app action) — one session only.
    bool safeMode = sicnu::app::session::SafeMode::engagedFromEnvironment()
                    || sicnu::app::session::SafeMode::engagedFromArgv( argc, argv );
    {
        const auto request = sicnu::app::session::SafeMode::readRequestMarker( sessionDir );
        if ( !safeMode && request.valid )
            safeMode = true; // engage request pending; consumed below
    }
    if ( safeMode )
    {
        sicnu::app::session::SafeMode::clearRequestMarker( sessionDir );
        sicnu::app::session::setSafeModeActive( true );
        // Remote data sources offline for this session (the existing D7/D9
        // offline gate — same semantics as SICNU_OFFLINE).
        sicnu::geo::offline::setEnabled( true );
        sicnu::geo::offline::applyGdalNetworkDeny();
        qInfo() << "safe mode engaged: plugins disabled, backend -> native, remote sources offline";
        // Pi backend falls back to Native THROUGH the existing preference
        // (the copilot dock reads agent/conversationBackend when built).
        safeModeOriginalBackend = sicnu::app::session::forceConversationBackendNative(
            readBackendPref, writeBackendPref );
        if ( !safeModeOriginalBackend.empty() )
        {
            sicnu::app::session::SafeModeRequest request;
            request.valid = true;
            request.requestedAtMs =
                sicnu::app::session::crashRecordNowMs();
            request.originalBackend = safeModeOriginalBackend;
            sicnu::app::session::SafeMode::writeRequestMarkerWithState( sessionDir, request );
        }
    }

    // Log-to-file support
    QSettings appSettings;
    QFile *logFile = nullptr;
    if (appSettings.value("logging/logToFile", false).toBool()) {
        QString logPath = appSettings.value("logging/logFilePath").toString();
        if (logPath.isEmpty()) {
            logPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                      + "/sicnu_geo.log";
        }
        logFile = new QFile(logPath);
        if (logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QObject::connect(QgsApplication::messageLog(), &QgsMessageLog::messageReceivedWithFormat,
                             logFile, [logFile](const QString &message, const QString &tag,
                                                Qgis::MessageLevel level, Qgis::StringFormat) {
                                 static const char *levelNames[] = {"INFO", "WARNING", "CRITICAL", "SUCCESS", ""};
                                 const char *lvl = (static_cast<int>(level) >= 0 && static_cast<int>(level) < 5)
                                                    ? levelNames[static_cast<int>(level)] : "INFO";
                                 QString line = QDateTime::currentDateTime().toString(Qt::ISODate)
                                                + " [" + QString::fromUtf8(lvl) + "] " + tag + ": " + message + "\n";
                                 logFile->write(line.toUtf8());
                             });
            qDebug() << "Logging to file:" << logPath;
        } else {
            qWarning() << "Failed to open log file:" << logPath;
            delete logFile;
            logFile = nullptr;
        }
    }

    // Register fonts
    QString fontDir = AppPaths::resolveDataPath("resources/fonts");
    QFontDatabase::addApplicationFont(fontDir + "/IBMPlexSans.ttf");
    QFontDatabase::addApplicationFont(fontDir + "/IBMPlexMono-Regular.ttf");

    // Light theme: Fusion + Canopy Lab QSS
    if ( QStyle *fusion = QStyleFactory::create( QStringLiteral( "Fusion" ) ) )
        app->setStyle( fusion );
    QString qssPath = AppPaths::resolveDataPath("resources/styles.qss");
    QFile styleFile(qssPath);
    if (styleFile.open(QFile::ReadOnly)) {
        app->setStyleSheet(QString::fromUtf8(styleFile.readAll()));
        styleFile.close();
        qDebug() << "Theme loaded:" << qssPath;
    } else {
        qWarning() << "Could not load theme:" << qssPath;
    }

    // Crash recovery (#697): interrupted workflow runs become resumable
    // before the user starts new work (the panel surfaces them; nothing is
    // silently re-executed).
    sicnu::workflow::WorkflowRunCoordinator::instance().recoverAtStartup( /*autoResume=*/false );

    // Heap-allocated: must be destroyed before QgsApplication teardown
    qDebug() << "Creating window...";
    auto window = std::make_unique<QgisDesktopWindow>();
    window->setWindowIcon(app->windowIcon());
    qDebug() << "Initializing layer tree...";
    window->initLayerTree();

    qDebug() << "Showing window...";
    window->show();
    qDebug() << "Window shown";

    // Session resilience: the safe-mode notice and the recovery prompt land
    // AFTER the shell is visible (the notification store's workspace DB
    // opens during dock setup, so the safe-mode row is persisted too).
    if ( safeMode )
    {
        sicnu::app::NotificationStore::instance().append(
            "session", "warning",
            QObject::tr( "Safe mode" ).toStdString(),
            QObject::tr( "This session runs in safe mode: plugins disabled, Pi "
                         "backend falls back to Native, remote sources offline "
                         "(this session only)." )
                .toStdString() );
    }
    // Session resilience (WP-C): reopen-last / start page. A session that
    // just showed the recovery dialog already made its startup choice —
    // never stack a second startup surface on top of it.
    if ( recoveryContext.state == sicnu::app::session::CrashRecord::StartupState::Clean )
    {
        QSettings sessionSettings;
        const bool reopenLast = sessionSettings
                                    .value( QStringLiteral( "preferences/session/reopenLastProject" ),
                                            false )
                                    .toBool();
        const bool showStartPage = sessionSettings
                                       .value( QStringLiteral( "preferences/session/showStartPage" ),
                                               true )
                                       .toBool();
        if ( reopenLast )
        {
            const auto entries = sicnu::app::session::RecentProjects::list( sessionDir );
            if ( !entries.empty() && !entries.front().missing )
            {
                const QString lastProject = QString::fromStdString( entries.front().path );
                QPointer<QgisDesktopWindow> safeWindow( window.get() );
                QTimer::singleShot( 0, app, [ safeWindow, lastProject ]() {
                    if ( safeWindow )
                        safeWindow->openProjectFrom( lastProject );
                } );
            }
        }
        else if ( showStartPage )
        {
            QPointer<QgisDesktopWindow> safeWindow( window.get() );
            QTimer::singleShot( 0, app, [ safeWindow ]() {
                if ( !safeWindow )
                    return;
                sicnu::app::session::StartPageDialog dialog( safeWindow.data() );
                QObject::connect( &dialog, &sicnu::app::session::StartPageDialog::newProjectRequested,
                                  safeWindow, [ safeWindow ]() {
                                      if ( safeWindow )
                                          safeWindow->newProject();
                                  } );
                QObject::connect( &dialog, &sicnu::app::session::StartPageDialog::openProjectRequested,
                                  safeWindow, [ safeWindow ]() {
                                      if ( safeWindow )
                                          safeWindow->openProject();
                                  } );
                QObject::connect( &dialog, &sicnu::app::session::StartPageDialog::quickCheckupRequested,
                                  safeWindow, &QgisDesktopWindow::quickHealthCheckup );
                QObject::connect( &dialog, &sicnu::app::session::StartPageDialog::projectChosen,
                                  safeWindow, [ safeWindow ]( const QString &path ) {
                                      if ( safeWindow )
                                          safeWindow->openProjectFrom( path );
                                  } );
                dialog.exec();
            } );
        }
    }
    if ( recoveryContext.state != sicnu::app::session::CrashRecord::StartupState::Clean )
    {
        QPointer<QgisDesktopWindow> safeWindow( window.get() );
        QTimer::singleShot( 0, app, [ safeWindow, recoveryContext, sessionDir ]() {
            if ( !safeWindow )
                return; // window died before the prompt: the markers stay
                        // armed, the NEXT launch re-prompts (honest default).
            sicnu::app::session::RecoveryDialog dialog( recoveryContext, safeWindow.data() );
            dialog.exec();
            if ( dialog.action() == sicnu::app::session::RecoveryAction::Recover
                 && !dialog.recoveryProjectPath().isEmpty() )
            {
                safeWindow->openProjectFrom( dialog.recoveryProjectPath() );
            }
            // The record has been consumed (shown to the user): archive it so
            // the next launch does not re-prompt, while the diagnostics
            // bundle keeps picking up the archived copy.
            sicnu::app::session::CrashRecord::archiveCrashRecord( sessionDir );
        } );
    }

    // Diagnostic feedback loop (diagnosing-bugs): geometry dump for under-ribbon
    // toolbars. Run: SICNU_DUMP_CHROME=1 QT_QPA_PLATFORM=offscreen ./build/sicnu_geo_rs
    // Exit 0 = strip+map toolbar visible with height>0 under band rail; 1 = red.
    if ( qEnvironmentVariableIsSet( "SICNU_DUMP_CHROME" ) )
    {
        QPointer<QgisDesktopWindow> safeWindow( window.get() );
        QTimer::singleShot( 200, [safeWindow, app]() {
            if ( !safeWindow )
            {
                std::cerr << "[DEBUG-tb] FAIL: window gone\n";
                app->exit( 1 );
                return;
            }
            auto dumpW = []( const char *tag, QWidget *w ) {
                if ( !w )
                {
                    std::cerr << "[DEBUG-tb] " << tag << " = null\n";
                    return;
                }
                const QRect g = w->geometry();
                const QPoint tl = w->mapToGlobal( QPoint( 0, 0 ) );
                std::cerr << "[DEBUG-tb] " << tag
                          << " name=" << w->objectName().toStdString()
                          << " class=" << w->metaObject()->className()
                          << " visible=" << w->isVisible()
                          << " hidden=" << w->isHidden()
                          << " geom=" << g.x() << "," << g.y()
                          << " " << g.width() << "x" << g.height()
                          << " globalY=" << tl.y()
                          << " minH=" << w->minimumHeight()
                          << " maxH=" << w->maximumHeight()
                          << " parent=" << ( w->parentWidget()
                                               ? w->parentWidget()->objectName().toStdString()
                                               : std::string( "null" ) )
                          << " winFlags=0x" << std::hex << int( w->windowFlags() ) << std::dec
                          << "\n";
            };

            QWidget *chrome = safeWindow->findChild<QWidget *>( QStringLiteral( "rsTopChrome" ) );
            QWidget *strip = safeWindow->findChild<QWidget *>( QStringLiteral( "rsToolbarStrip" ) );
            QDockWidget *ribbonDock = safeWindow->findChild<QDockWidget *>( QStringLiteral( "rsRibbonDock" ) );
            QToolBar *mapTb = safeWindow->findChild<QToolBar *>( QStringLiteral( "mapToolsToolBar" ) );
            QToolBar *digTb = safeWindow->findChild<QToolBar *>( QStringLiteral( "digitizeToolBar" ) );

            dumpW( "window", safeWindow.data() );
            dumpW( "ribbonDock", ribbonDock );
            dumpW( "chrome", chrome );
            dumpW( "strip", strip );
            dumpW( "mapTools", mapTb );
            dumpW( "digitize", digTb );

            if ( mapTb && mapTb->toggleViewAction() )
            {
                std::cerr << "[DEBUG-tb] mapTools.toggleChecked="
                          << mapTb->toggleViewAction()->isChecked()
                          << " actions=" << mapTb->actions().size()
                          << "\n";
            }

            int toolBtnVisible = 0;
            int toolBtnWithIcon = 0;
            if ( mapTb )
            {
                const auto buttons = mapTb->findChildren<QToolButton *>();
                std::cerr << "[DEBUG-tb] mapTools.toolButtons=" << buttons.size() << "\n";
                for ( QToolButton *btn : buttons )
                {
                    if ( !btn )
                        continue;
                    const QRect bg = btn->geometry();
                    const bool vis = btn->isVisible();
                    const bool hasIcon = !btn->icon().isNull();
                    if ( vis )
                        ++toolBtnVisible;
                    if ( hasIcon )
                        ++toolBtnWithIcon;
                    if ( toolBtnVisible + toolBtnWithIcon < 8 ) // sample first few
                    {
                        std::cerr << "[DEBUG-tb]   btn text=" << btn->text().toStdString()
                                  << " vis=" << vis
                                  << " icon=" << hasIcon
                                  << " geom=" << bg.width() << "x" << bg.height()
                                  << "+" << bg.x() << "+" << bg.y()
                                  << "\n";
                    }
                }
            }

            // List all QToolBars and their parents
            for ( QToolBar *tb : safeWindow->findChildren<QToolBar *>() )
            {
                dumpW( "toolbar", tb );
            }

            bool ok = true;
            if ( !strip || !strip->isVisible() || strip->height() < 28 )
            {
                std::cerr << "[DEBUG-tb] FAIL: rsToolbarStrip not visible or height<28"
                          << " (height=" << ( strip ? strip->height() : -1 ) << ")\n";
                ok = false;
            }
            if ( !mapTb || !mapTb->isVisible() || mapTb->height() < 28 )
            {
                std::cerr << "[DEBUG-tb] FAIL: mapToolsToolBar not visible or height<28\n";
                ok = false;
            }
            if ( toolBtnVisible < 3 )
            {
                std::cerr << "[DEBUG-tb] FAIL: mapTools has too few visible toolbuttons ("
                          << toolBtnVisible << ")\n";
                ok = false;
            }
            if ( toolBtnWithIcon < 3 )
            {
                std::cerr << "[DEBUG-tb] FAIL: mapTools has too few icons ("
                          << toolBtnWithIcon << ")\n";
                ok = false;
            }
            if ( mapTb && strip && !strip->isAncestorOf( mapTb ) )
            {
                std::cerr << "[DEBUG-tb] FAIL: mapToolsToolBar is not under rsToolbarStrip"
                          << " (parent=" << ( mapTb->parentWidget()
                                                ? mapTb->parentWidget()->objectName().toStdString()
                                                : "null" )
                          << ")\n";
                ok = false;
            }
            // Ribbon 126 + one toolbar row 32 => expect ~158
            if ( ribbonDock && ribbonDock->height() < 150 )
            {
                std::cerr << "[DEBUG-tb] FAIL: rsRibbonDock height too small for toolbar row"
                          << " (height=" << ribbonDock->height() << ", expect>=158)\n";
                ok = false;
            }
            // Flow host: map tools should live under rsToolbarFlowHost when visible.
            if ( mapTb && mapTb->isVisible() )
            {
                QWidget *flow = safeWindow->findChild<QWidget *>( QStringLiteral( "rsToolbarFlowHost" ) );
                if ( !flow || !flow->isAncestorOf( mapTb ) )
                {
                    std::cerr << "[DEBUG-tb] FAIL: mapToolsToolBar not under rsToolbarFlowHost\n";
                    ok = false;
                }
            }
            // Digitize default-off; when forced on, strip must grow to two rows.
            if ( digTb )
            {
                digTb->setProperty( "rsWantVisible", true );
                if ( digTb->toggleViewAction() )
                    digTb->toggleViewAction()->setChecked( true );
                if ( mapTb )
                {
                    mapTb->setProperty( "rsWantVisible", true );
                    if ( mapTb->toggleViewAction() )
                        mapTb->toggleViewAction()->setChecked( true );
                }
                safeWindow->layoutToolbarsUnderRibbon();
                QCoreApplication::processEvents();
                strip = safeWindow->findChild<QWidget *>( QStringLiteral( "rsToolbarStrip" ) );
                dumpW( "stripAfterDigitize", strip );
                dumpW( "digitizeForced", digTb );
                // Adaptive flow: both bars may share one row when widths fit —
                // strip height is 32 (1 row) or 64 (2 rows). Either is valid.
                if ( strip && strip->height() < 28 )
                {
                    std::cerr << "[DEBUG-tb] FAIL: strip collapsed when digitize forced on"
                              << " (height=" << strip->height() << ")\n";
                    ok = false;
                }
                if ( !digTb->isVisible() )
                {
                    std::cerr << "[DEBUG-tb] FAIL: digitizeToolBar not visible when forced on\n";
                    ok = false;
                }
                if ( mapTb && !mapTb->isVisible() )
                {
                    std::cerr << "[DEBUG-tb] FAIL: mapTools hidden after digitize forced on\n";
                    ok = false;
                }
            }

            // Product shell: empty Task Center should not be open by default.
            QDockWidget *jobDock = safeWindow->findChild<QDockWidget *>( QStringLiteral( "rsJobPanelDock" ) );
            dumpW( "jobPanel", jobDock );
            if ( jobDock && jobDock->isVisible() )
            {
                std::cerr << "[DEBUG-tb] FAIL: rsJobPanelDock should be hidden by default\n";
                ok = false;
            }
            if ( ok )
                std::cerr << "[DEBUG-tb] PASS: under-ribbon toolbar + task chrome defaults OK\n";
            else
                std::cerr << "[DEBUG-tb] RED: under-ribbon toolbar / task chrome failed\n";
            app->exit( ok ? 0 : 1 );
        } );
    }
    else
    {
        // Auto-load sample data if available
        QString samplePath = AppPaths::resolveDataPath( "data/sample_crops.tif" );
        if ( QFileInfo::exists( samplePath ) )
        {
            QPointer<QgisDesktopWindow> safeWindow( window.get() );
            QTimer::singleShot( 500, [safeWindow, samplePath]() {
                if ( !safeWindow )
                    return;
                ( void ) safeWindow->loadDataLayer( samplePath );
            } );
        }
    }

    const int result = app->exec();

    // #2233: dock destruction is deliberately prompt (F18), so process exit
    // owns the bounded wait. First retire workers from docks that are STILL
    // alive; draining before this handoff would miss their live threads, and
    // waiting until window.reset() would be too late for TaskCenter/QGIS.
    // Then join every transferred worker BEFORE TaskCenter, plugin code,
    // widgets, Qt and QGIS are torn down. The 90 s budget exceeds the study's
    // 60 s per-point deadline; a provider that ignores it still cannot make
    // us destroy objects underneath a live thread: fail closed without
    // running static destructors.
    if ( window )
    {
        for ( auto *dock : window->findChildren<sicnu::app::ExperimentStudioDock *>() )
            dock->retireLiveStudyForShutdown();
    }
    if ( !sicnu::app::StudyThreadRegistry::instance().drain( std::chrono::seconds( 90 ) ) )
    {
        std::fputs( "GUI shutdown refused: live study workers did not drain\n", stderr );
        std::_Exit( EXIT_FAILURE );
    }

    // Python embedding disabled
    // QgisPython::instance().finalize();

    // #650: cancel and join the execution machinery BEFORE the widget tree
    // goes away. Destroying the window first freed dialog-owned state
    // (e.g. QgsProcessingFeedback) that JobEngine workers still dereferenced
    // from progress callbacks - a teardown use-after-free on long runs
    // (#177). shutdown() cancels in-flight tasks and joins the workers, so
    // nothing executes against GUI-owned objects during window destruction.
    // GUI-mode recovery happens in runMainWindow (before interactive use);
    // shutdown ordering is unaffected by the coordinator (process-lifetime
    // singleton, checkpoint saves are atomic).
    sicnu::TaskCenter::instance().shutdown();
    // X-UI-07-F03: shutdown() returns the count of workers still stuck past
    // its join deadline (detached, possibly unwinding). Tearing down
    // TaskCenter/plugin/Qt state underneath such a thread repeats the
    // #177 use-after-free shape — fail closed like the study drain above.
    if ( sicnu::jobs::JobEngine::instance().shutdown() > 0 )
    {
        std::fputs( "GUI shutdown refused: JobEngine workers stuck at teardown\n", stderr );
        std::_Exit( EXIT_FAILURE );
    }
    // Plugin shutdown BEFORE widget/app destruction (#747, CLI ShutdownGuard
    // parity): drain executor pools first (above), then quiesce + revoke +
    // dlclose every exprs plugin while the full Qt/widget world is alive —
    // plugin UI contributions are released through the window's shell sink,
    // and plugin shutdown()/destructors never run after QApplication died.
    // Without this, plugins unload in the registry static destructor after
    // `delete app`, executing plugin code in a dead-Qt process.
    exprs::PluginRegistry::instance().unloadAll();
    // Same reasoning, #1456: detached STAC page fetches marshal their result
    // back onto the application thread and touch Qt objects, so they must be
    // joined while that world is still alive. drainDetachedRequests() also
    // refuses any further detached work from here on.
    sicnu::geo::StacClient::drainDetachedRequests();
    window.reset();
    // Session resilience: the exit survived the full teardown — a clean
    // exit. Drop the liveness/crash markers (the archived record stays for
    // the bundle) and restore a safe-mode-overridden backend.
    sicnu::app::session::CrashRecord::markCleanExit( sessionDir );
    sicnu::app::session::restoreConversationBackend( safeModeOriginalBackend,
                                                     writeBackendPref );
    if ( !safeModeOriginalBackend.empty() )
    {
        sicnu::app::session::SafeMode::clearRequestMarker( sessionDir );
    }
    delete logFile;
    // X-UI-07-F02: same standard teardown as the MCP chain — drain the
    // global pool and run exitQgis while the application object lives.
    QThreadPool::globalInstance()->waitForDone( 5000 );
    QgsApplication::exitQgis();
    delete app;
    return result;
}
// NOTE: the former trailing `#include "main.moc"` is gone — main.cpp holds no
// Q_OBJECT/Q_GADGET types, and the dangling include turned AUTOMOC into a hard
// failure (Workbench 5.0 fresh-build finding; stale incremental trees hid it).
