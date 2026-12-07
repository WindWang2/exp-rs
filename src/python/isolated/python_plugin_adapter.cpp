// python_plugin_adapter.cpp — C++ adapter wrapping Python plugins for PluginManager
#include "python_plugin_adapter.h"
#include "app_interface_bridge.h"
#include "python_worker_process_pool.h"

#include "app/project_context.h"
#include "app/python/sicnu_app_interface.h"
#include "data/data_manager.h"

#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonObject>
#include <QTimer>

using namespace sicnu::python::isolated;

PythonPluginAdapter::PythonPluginAdapter( const QString &pluginDir,
                                          const QString &packageName,
                                          const QString &name,
                                          const QString &description,
                                          const QString &version,
                                          const PluginLoadContext &context,
                                          PythonWorkerProcessPool *pool )
    : m_pluginDir( pluginDir )
    , m_packageName( packageName )
    , m_name( name )
    , m_description( description )
    , m_version( version )
    , m_dataManager( context.dataManager )
    , m_pluginMenu( context.pluginMenu )
    , m_activeViewHost( context.activeViewHost )
    , m_pool( pool )
{
    const QString iconPath = QDir( pluginDir ).filePath( QStringLiteral( "icon.png" ) );
    if ( QFileInfo::exists( iconPath ) )
    {
        m_icon = QIcon( iconPath );
    }
}

PythonPluginAdapter::~PythonPluginAdapter()
{
    if ( m_initialized )
    {
        unload();
    }
    // Belt and braces: unload() early-returns when the plugin was never fully
    // initialized, but the crash-logger connection may still be alive (#522).
    QObject::disconnect( m_workerCrashedConnection );
    // #624: the restart-rebind connection captures the raw WorkerNode; a
    // failed initialize() that never reached unload() left it armed for the
    // pool's lifetime (UAF window if the node is later destroyed).
    QObject::disconnect( m_restartRebindConnection );
}

bool PythonPluginAdapter::initialize( SicnuAppInterface *iface )
{
    if ( iface )
    {
        if ( !m_dataManager && iface->projectContext() )
        {
            m_dataManager = &iface->projectContext()->dataManager();
        }
        if ( !m_pluginMenu )
        {
            m_pluginMenu = iface->pluginMenu();
        }
        if ( !m_activeViewHost )
        {
            m_activeViewHost = iface->activeViewHost();
        }
    }

    if ( m_initialized )
        return true;

    if ( !m_pool )
    {
        qWarning() << "PythonPluginAdapter: No PythonWorkerProcessPool provided";
        return false;
    }

    // #1462: the pool's own bounded wait (event-loop driven on its thread)
    // replaces this nested QEventLoop + 50 ms poll — the nesting was the
    // re-entrancy amplifier around acquireWorker's processEvents spin.
    if ( !m_workerNode )
        m_workerNode = m_pool->acquireWorker( 4000 );

    if ( !m_workerNode || !m_workerNode->server )
    {
        qWarning() << "PythonPluginAdapter: Failed to acquire worker process from pool";
        // A node acquired without a live server must be RELEASED: returning
        // early used to leave it marked busy forever (the pool slot leaked).
        if ( m_workerNode )
        {
            m_pool->releaseWorker( m_workerNode );
            m_workerNode = nullptr;
        }
        return false;
    }

    // Attach AppInterfaceBridge (headless asset seam: DataManager is the
    // asset authority; menu and view host remain optional GUI enhancements).
    m_bridge = std::make_unique<AppInterfaceBridge>( m_dataManager, m_activeViewHost, m_pluginMenu );
    m_bridge->bindIpcServer( m_workerNode->server );

    // A worker crash replaces the node's server; re-bind the bridge so the
    // IPC channel stays alive after the pool's self-healing restart
    // (ADR 0064). Plugin-side state is lost with the daemon and must be
    // reloaded by the caller. The adapter is not a QObject, so the bridge is
    // captured through a QPointer (no-op after unload) and the node id is
    // matched; the connection is severed in unload().
    const int workerId = m_workerNode->id;
    m_restartRebindConnection = QObject::connect(
        m_pool, &PythonWorkerProcessPool::workerRestarted, m_pool,
        [pool = m_pool, workerId, bridgePtr = QPointer<AppInterfaceBridge>( m_bridge.get() )]( int id ) {
            if ( workerId == id && pool && bridgePtr )
            {
                if ( auto *server = pool->serverForWorker( id ) )
                    bridgePtr->bindIpcServer( server );
            }
        } );
    // DATAPY-3: if the worker dies while this plugin owns the node, the pool
    // keeps isBusy=true (reserved). Listen for workerCrashed to avoid re-using
    // a stale server pointer; the next RPC will fail and trigger re-acquire via
    // the normal error path. This prevents crossed IPC where a second plugin
    // binds to the same server. The adapter is not a QObject: store the
    // connection and sever it in unload()/#dtor, otherwise the lambda's
    // captured this dangles once the adapter is destroyed (#522).
    m_workerCrashedConnection = QObject::connect( m_pool, &PythonWorkerProcessPool::workerCrashed, m_pool,
                      [this, workerId]( int id ) {
                          if ( m_workerNode && workerId == id )
                          {
                              // The pool deleteLater()s the old server: the
                              // bridge must stop pointing at it NOW. A null
                              // server makes in-flight/new py: calls fail
                              // typed instead of touching freed memory;
                              // workerRestarted binds the replacement.
                              if ( m_bridge )
                                  m_bridge->bindIpcServer( nullptr );
                              qWarning() << "PythonPluginAdapter: worker crashed for plugin"
                                         << m_packageName << "node" << id;
                          }
                      } );

    // Send RPC load_plugin request
    QJsonObject params;
    params[QStringLiteral( "plugin_dir" )] = m_pluginDir;
    params[QStringLiteral( "package_name" )] = m_packageName;

    QEventLoop loop;
    auto successState = std::make_shared<bool>( false );
    QPointer<QEventLoop> loopPtr( &loop );
    QTimer timer;
    timer.setSingleShot( true );
    timer.setInterval( 5000 ); // 5 second timeout

    // The callback outlives this frame when the pool replays it after a worker
    // crash (ADR 0064 recovery), so it must not capture stack locals: the
    // result lives on the heap and the loop is accessed through a QPointer.
    const int loadRequestId = m_workerNode->server->sendRequest( QStringLiteral( "load_plugin" ), params,
      [successState, loopPtr]( const QJsonObject &response, bool isError ) {
        if ( !isError && response.contains( QStringLiteral( "status" ) ) && response[QStringLiteral( "status" )].toString() == QStringLiteral( "loaded" ) )
        {
          *successState = true;
        }
        else if ( isError )
        {
          qWarning() << "PythonPluginAdapter load_plugin error:" << response;
        }
        if ( loopPtr )
            loopPtr->quit();
      } );

    QObject::connect( &timer, &QTimer::timeout, &loop, &QEventLoop::quit );
    timer.start();
    loop.exec();

    const bool success = *successState;
    if ( !success )
    {
        qWarning() << "PythonPluginAdapter: Timed out or failed to load plugin:" << m_packageName;
        // #1691: revoke whatever the plugin managed to register BEFORE the
        // timeout/failure — it ran with a live bridge bound and may already
        // have pushed py: algorithms into the engine/registry. Without this
        // the failed load leaves ghost catalog entries that always fail
        // with "IPC Server not available" (the success-path unload does the
        // same revocation, #755). A late daemon-side registration racing
        // this revocation is not possible: registrations flow through THIS
        // bridge's IPC handler, which dies with the bridge below.
        if ( m_bridge )
        {
            m_bridge->unregisterRegisteredAlgorithms();
            m_bridge.reset();
        }
        if ( m_pool && m_workerNode )
        {
            // Sever the crash/rebind connections BEFORE releasing the node
            // (#1462): both lambdas capture this raw WorkerNode, and the
            // connection context is the POOL — the adapter's dtor disconnect
            // comes too late for the window where the pool shrinks and
            // deletes the released node while this adapter still lives.
            QObject::disconnect( m_workerCrashedConnection );
            QObject::disconnect( m_restartRebindConnection );
            // #1384: a TIMEOUT is not an answer — the load RPC may still be
            // in flight. Retire it before releasing the node: otherwise the
            // pool's crash replay re-injects THIS plugin into whatever
            // worker later owns the node, and releaseWorker hands a daemon
            // that is mid-load (sys.path polluted, plugin half-registered)
            // to the NEXT plugin's initialize() — crossed IPC. A best-effort
            // daemon-side unload undoes a load that completes late
            // (unloading a not-loaded package is a daemon no-op).
            if ( m_workerNode->server )
            {
                m_workerNode->server->cancelInFlight( loadRequestId );
                QJsonObject unloadParams;
                unloadParams[QStringLiteral( "plugin_dir" )] = m_pluginDir;
                unloadParams[QStringLiteral( "package_name" )] = m_packageName;
                m_workerNode->server->sendRequest( QStringLiteral( "unload_plugin" ), unloadParams,
                                                   nullptr, 0 );
            }
            m_pool->releaseWorker( m_workerNode );
            m_workerNode = nullptr;
        }
        return false;
    }

    m_initialized = true;
    return true;
}

void PythonPluginAdapter::unload()
{
    if ( !m_initialized )
        return;
    // #624: after kMaxWorkerRestarts the node keeps server == nullptr; the
    // old early-return left BOTH connections armed and the node marked busy
    // forever. Tear down bookkeeping first, then bail out of the IPC parts.
    QObject::disconnect( m_workerCrashedConnection );
    QObject::disconnect( m_restartRebindConnection );
    if ( !m_workerNode || !m_workerNode->server )
    {
        // The pool deleteLater's the server when the worker is lost and
        // leaves node->server null. Returning here used to keep the bridge,
        // whose m_ipcServer still pointed at that deleted server.
        if ( m_bridge )
        {
            m_bridge->unregisterRegisteredAlgorithms();
            m_bridge->bindIpcServer( nullptr );
            m_bridge.reset();
        }
        if ( m_workerNode )
        {
            if ( m_pool )
                m_pool->releaseWorker( m_workerNode );
            m_workerNode = nullptr;
        }
        m_initialized = false;
        return;
    }

    QJsonObject params;
    params[QStringLiteral( "package_name" )] = m_packageName;

    QEventLoop loop;
    QPointer<QEventLoop> loopPtr( &loop );
    QTimer timer;
    timer.setSingleShot( true );
    timer.setInterval( 3000 );

    // Durable capture: may be replayed after a worker crash (ADR 0064).
    m_workerNode->server->sendRequest( QStringLiteral( "unload_plugin" ), params, [loopPtr]( const QJsonObject &, bool ) {
        if ( loopPtr )
            loopPtr->quit();
    } );

    QObject::connect( &timer, &QTimer::timeout, &loop, &QEventLoop::quit );
    timer.start();
    loop.exec();

    QObject::disconnect( m_restartRebindConnection );
    QObject::disconnect( m_workerCrashedConnection );
    if ( m_bridge )
    {
        // #755: revoke this plugin's py: algorithm registrations BEFORE the
        // bridge (and its worker bindings) go away, so the agent catalog and
        // the atomic registry never keep dead py: entries across unload.
        m_bridge->unregisterRegisteredAlgorithms();
        m_bridge.reset();
    }

    if ( m_pool && m_workerNode )
    {
        m_pool->releaseWorker( m_workerNode );
        m_workerNode = nullptr;
    }

    m_initialized = false;
}
