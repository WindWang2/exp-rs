#include "python_plugin_host.h"
#include <mutex>

#include "python_plugin_adapter.h"
#include "python_worker_process_pool.h"
#include "processing/framework/algorithm_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/json_params_converter.h"
#include "jobs/job_engine.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

using namespace sicnu::python::isolated;

namespace
{

/// py: prefix executor body (ADR 0064). Runs directly on the JobEngine worker
/// thread: adapter->execute() -> sendRequestSync uses waitForReadyRead (no
/// QEventLoop), so the worker blocks on the socket while the main thread / GUI
/// stays responsive. This replaces the former BlockingQueuedConnection marshal
/// to the main thread, which froze the UI for up to 5 minutes per py: task.
Json::Value runPythonPrefixJob( const sicnu::jobs::JobRequest &req,
                                sicnu::operators::RSOperatorContext &operatorContext )
{
  const std::string algoId = req.algorithmId;
  const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( algoId );
  if ( !adapter )
  {
    throw std::runtime_error( "Python algorithm not found in registry: " + algoId );
  }

  auto progressBridge = [&operatorContext]( int progress, const std::string &message ) {
    operatorContext.reportProgress( static_cast<double>( progress ) / 100.0, message );
  };
  auto isCancelledBridge = [&operatorContext]() -> bool {
    return operatorContext.isCancelled();
  };
  return adapter->execute( req.params, progressBridge, isCancelledBridge );
}

} // namespace

PythonPluginHost::PythonPluginHost( int poolSize, QObject *parent )
  : QObject( parent )
  , m_poolSize( poolSize )
{
  // X-EN-05-F13: the executor is a stateless free function — it resolves
  // adapters through the process-global registry and captures no host
  // state, so the entry is process-lifetime by design and registration is
  // idempotent-once rather than per-host (re-registration used to churn
  // the same value on every construction).
  static std::once_flag executorRegistered;
  std::call_once( executorRegistered, [] {
    sicnu::jobs::JobEngine::instance().registerExecutor( "py:", &runPythonPrefixJob );
  } );
}

PythonPluginHost::~PythonPluginHost()
{
  unloadAll();
  if ( m_pool )
  {
    m_pool->shutdown();
    delete m_pool;
    m_pool = nullptr;
  }
}

bool PythonPluginHost::ensurePool( QString *errorOut )
{
  if ( m_pool )
    return true;

  // Resolve worker_daemon.py from common layouts: installed app, source tree
  // relative to the binary, and cwd when developing from the repo root.
  const QString appDir = QCoreApplication::applicationDirPath();
  QStringList candidates = {
    QDir( appDir ).filePath( QStringLiteral( "../share/sicnu_geo_rs/scripts/worker_daemon.py" ) ),
    QDir( appDir ).filePath( QStringLiteral( "share/sicnu_geo_rs/scripts/worker_daemon.py" ) ),
    QDir( appDir ).filePath( QStringLiteral( "scripts/worker_daemon.py" ) ),
    QDir( appDir ).filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) ),
    QDir( appDir ).filePath( QStringLiteral( "../../src/python/scripts/worker_daemon.py" ) ),
    QDir::current().filePath( QStringLiteral( "src/python/scripts/worker_daemon.py" ) ),
    QDir::current().filePath( QStringLiteral( "../src/python/scripts/worker_daemon.py" ) ),
  };
  // Uninstalled build-tree test runs sit three levels below the checkout;
  // resolve worker_daemon.py via the injected source root when present.
  const QString sourceRoot = qEnvironmentVariable( "SICNU_SOURCE_DIR" );
  if ( !sourceRoot.isEmpty() )
    candidates.prepend( QDir( sourceRoot ).filePath( QStringLiteral( "src/python/scripts/worker_daemon.py" ) ) );
  QString scriptPath;
  for ( const QString &candidate : candidates )
  {
    if ( QFileInfo::exists( candidate ) )
    {
      scriptPath = QFileInfo( candidate ).absoluteFilePath();
      break;
    }
  }
  if ( scriptPath.isEmpty() )
  {
    if ( errorOut ) *errorOut = QStringLiteral( "worker_daemon.py not found in any standard location: %1; Python plugins cannot load" ).arg( candidates.join( QStringLiteral( ", " ) ) );
    return false;
  }

  m_pool = new PythonWorkerProcessPool( m_poolSize, this );
  if ( !m_pool->initialize( QString(), scriptPath ) )
  {
    if ( errorOut ) *errorOut = QStringLiteral( "PythonWorkerProcessPool initialize failed: %1" ).arg( scriptPath );
    delete m_pool;
    m_pool = nullptr;
    return false;
  }
  return true;
}

PythonPluginAdapter *PythonPluginHost::loadPlugin( const QString &pluginDir,
                                                   const PluginLoadContext &context,
                                                   QString *errorOut )
{
  const QString metadataPath = pluginDir + QStringLiteral( "/metadata.txt" );
  if ( !QFileInfo::exists( metadataPath ) )
  {
    if ( errorOut ) *errorOut = QStringLiteral( "No metadata.txt in %1" ).arg( pluginDir );
    return nullptr;
  }

  QMap<QString, QString> metadata;
  QFile file( metadataPath );
  if ( file.open( QIODevice::ReadOnly | QIODevice::Text ) )
  {
    QTextStream in( &file );
    while ( !in.atEnd() )
    {
      QString line = in.readLine().trimmed();
      if ( line.isEmpty() || line.startsWith( '#' ) || line.startsWith( '[' ) )
        continue;
      const int idx = line.indexOf( '=' );
      if ( idx > 0 )
        metadata[line.left( idx ).trimmed()] = line.mid( idx + 1 ).trimmed();
    }
  }

  if ( !ensurePool( errorOut ) )
    return nullptr;

  const QString packageName = QDir( pluginDir ).dirName();
  const QString name = metadata.value( QStringLiteral( "name" ), packageName );
  const QString description = metadata.value( QStringLiteral( "description" ), QString() );
  const QString version = metadata.value( QStringLiteral( "version" ), QStringLiteral( "1.0" ) );

  auto adapter = std::make_unique<PythonPluginAdapter>( pluginDir, packageName, name, description, version,
                                                        context, m_pool );
  if ( !adapter->initialize( nullptr ) )
  {
    if ( errorOut ) *errorOut = QStringLiteral( "Python plugin initialization failed: %1" ).arg( name );
    return nullptr;
  }

  PythonPluginAdapter *raw = adapter.get();
  m_adapters.push_back( std::move( adapter ) );
  return raw;
}

void PythonPluginHost::unloadAll()
{
  for ( auto &adapter : m_adapters )
  {
    adapter->unload();
  }
  m_adapters.clear();
}

QStringList PythonPluginHost::loadedPlugins() const
{
  QStringList names;
  for ( const auto &adapter : m_adapters )
    names << adapter->name();
  return names;
}
