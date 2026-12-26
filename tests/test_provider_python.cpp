// tests/test_provider_python.cpp — Platform 7.0 Python worker provider over
// real out-of-process stdlib workers (tests/data/py_worker_fake.py and
// py_worker_crash.py): known-answer inference through the wire contract,
// artifact announcement, and ProviderCrash mapping on worker death.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/python_worker_provider.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cmath>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace sicnu::operators::runtime;
using sicnu::operators::ModelInfo;
using sicnu::operators::ModelReadiness;

/// QProcess needs a QCoreApplication; Catch2 owns main, so create it lazily.
QCoreApplication &ensureApp()
{
  static int argc = 1;
  static char name[] = "test_provider_python";
  static char *argv[] = { name, nullptr };
  static QCoreApplication app( argc, argv );
  return app;
}

ModelInfo makeWorkerModel( const QTemporaryDir &dir, const std::string &workerScript,
                           const std::string &weightsName = "weights.bin" )
{
  const QString weights = dir.filePath( QString::fromStdString( weightsName ) );
  QFile file( weights );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  // Unique bytes per test case: the session pool shares sessions by CONTENT
  // digest, so equal bytes would silently reuse another case's worker.
  // Bytes unique per (script, weights name): the pool shares sessions by
  // CONTENT digest, so the poisoned model must not share the healthy one's
  // session (which would announce the healthy artifact to the worker).
  file.write( QByteArray( "python-fake-weights:" ) + QString::fromStdString( workerScript ).toUtf8()
                + QByteArray( ":" ) + QString::fromStdString( weightsName ).toUtf8() );
  file.close();

  ModelInfo model;
  model.name = "m5-python";
  model.framework = "python";
  model.readiness = ModelReadiness::Ready;
  model.resolvedArtifactPath = weights.toStdString();
  model.runtime.provider.workerScript = workerScript;
  // The manifest path anchors relative worker scripts; point it at the
  // tests/data directory so the shipped workers resolve.
  model.sourceManifest =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/manifest.json" ) )
      .toStdString();
  return model;
}

/// Restores one environment variable even when a REQUIRE unwinds the case.
class ScopedEnvVar
{
public:
  ScopedEnvVar( const char *name, const QByteArray &value )
    : m_name( name )
    , m_saved( qgetenv( name ) )
  {
    qputenv( m_name, value );
  }
  ~ScopedEnvVar()
  {
    if ( m_saved.isNull() )
      qunsetenv( m_name );
    else
      qputenv( m_name, m_saved );
  }
  ScopedEnvVar( const ScopedEnvVar & ) = delete;
  ScopedEnvVar &operator=( const ScopedEnvVar & ) = delete;

private:
  const char *m_name;
  const QByteArray m_saved;
};

} // namespace

TEST_CASE( "python worker known answer through the registry seam", "[models][python]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_fake.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  INFO( "acquire error: " << error );
  REQUIRE( session );

  CHECK( session->framework() == "python" );
  CHECK( session->backendName() == "python_worker" );
  const auto caps = session->capabilities();
  CHECK( caps.multiInput );
  CHECK( caps.namedBind );

  std::vector<float> a = { 5.0f, 9.0f };
  std::vector<float> b = { 3.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "before", TensorBlob::fromFloat32( { 1, 1, 1, 2 }, a.data(), 2 ) } );
  inputs.push_back( NamedTensor{ "after", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, b.data(), 1 ) } );
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  // Last element of the first tensor is 9, plus 3 → 12.
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 12.0f ) );
  CHECK( session->health().forwardsCompleted == 1 );
}

TEST_CASE( "python worker errors surface the worker's own message", "[models][python]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_fake.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script, "poison.bin" );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  REQUIRE( session );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected the poisoned artifact to fail" );
  }
  catch ( const std::exception &e )
  {
    CHECK_THAT( e.what(), Catch::Matchers::ContainsSubstring( "worker refuses poisoned weights" ) );
  }
}

TEST_CASE( "worker death maps to ProviderCrash", "[models][python]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_crash.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  REQUIRE( session );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  // First inference succeeds; the worker then hard-exits.
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 42.0f ) );

  // Platform 8.0 WP-F: the SECOND inference hits the dead worker and
  // consumes the session's ONE bounded restart — the worker respawns,
  // re-hand-shakes and the forward replays (the crash worker answers 42
  // deterministically).
  {
    const auto replayed = session->inferNamed( inputs, {} );
    REQUIRE( replayed.size() == 1 );
    CHECK( replayed[0].second.dataFloat32()[0] == Catch::Approx( 42.0f ) );
  }

  // The THIRD inference sees a dead worker again, but the restart budget is
  // exhausted: typed ProviderCrash, never a respawn loop.
  REQUIRE_THROWS_AS( session->inferNamed( inputs, {} ), std::runtime_error );
  try
  {
    session->inferNamed( inputs, {} );
  }
  catch ( const std::exception &e )
  {
    CHECK( classifyInferenceError( e.what() ) == InferenceFailureKind::ProviderCrash );
    CHECK_THAT( e.what(),
                Catch::Matchers::ContainsSubstring( "restart budget is exhausted" ) );
  }

  // Track 13 crash recovery: the exhausted budget is the for-good death —
  // the session must report itself permanently unavailable so the registry
  // recycles the cached corpse instead of serving it forever.
  CHECK( session->permanentlyUnavailable() );
}

TEST_CASE( "missing worker script fails the load loudly", "[models][python]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const ModelInfo model = makeWorkerModel( dir, "/nonexistent/worker.py" );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  CHECK_FALSE( session );
  CHECK( error.find( "python worker script not found" ) != std::string::npos );
}

TEST_CASE( "worker handshake capabilities override the provider defaults",
           "[models][python][caps]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_caps.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script, "caps-weights.bin" );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  REQUIRE( session );

  // The worker declared: max_rank 5, no multi-input, float32-only inputs.
  const auto caps = session->capabilities();
  CHECK( caps.maxRank == 5 );
  CHECK_FALSE( caps.multiInput );
  REQUIRE( caps.inputDtypes.size() == 1 );
  CHECK( caps.inputDtypes.front() == "float32" );

  // Inference still works within the negotiated surface.
  std::vector<float> a = { 7.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );
  const auto outputs = session->inferNamed( inputs, {} );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 7.0f ) );
}

TEST_CASE( "shared python worker session survives concurrent probes of its negotiation state "
           "(#1056)",
           "[models][python][concurrency]" )
{
  ( void )ensureApp();
  // The registry hands ONE session to multiple TaskCenter threads. While the
  // main thread runs forwards — including the bounded-restart path that
  // REWRITES the negotiated handshake block — a foreign thread hammers
  // capabilities()/health()/providerDetails(). The crash worker declares a
  // NON-EMPTY capabilities block, so the restart genuinely rewrites a
  // populated JSON object mid-read (the pre-#1056 code raced that write
  // unsynchronized; now every read is a snapshot under m_stateMutex or an
  // atomic load).
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_crash.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script, "probe-hammer-weights.bin" );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  REQUIRE( session );

  std::vector<float> a = { 2.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  std::atomic<unsigned> probes{ 0 };
  std::jthread prober( [ & ]( std::stop_token stop ) {
    while ( !stop.stop_requested() )
    {
      // No Catch2 assertions off the main thread: the assertion here is the
      // sanitizer's (and the absence of a torn-read crash).
      const auto caps = session->capabilities();
      const auto details = session->providerDetails();
      const auto health = session->health();
      ( void )caps;
      ( void )details;
      ( void )health;
      probes.fetch_add( 1, std::memory_order_relaxed );
    }
  } );

  // Forward #1 succeeds. Forward #2 crashes the worker mid-session and takes
  // the bounded-restart path (stop → fresh handshake → negotiated rewrite)
  // while the prober is mid-read. Forward #3 exhausts the restart budget and
  // must surface the typed ProviderCrash diagnostic.
  const auto first = session->inferNamed( inputs, {} );
  REQUIRE( first.size() == 1 );
  CHECK( first[0].second.dataFloat32()[0] == Catch::Approx( 42.0f ) );

  const auto replayed = session->inferNamed( inputs, {} );
  REQUIRE( replayed.size() == 1 );
  CHECK( replayed[0].second.dataFloat32()[0] == Catch::Approx( 42.0f ) );

  bool typedCrash = false;
  try
  {
    session->inferNamed( inputs, {} );
  }
  catch ( const std::exception &e )
  {
    typedCrash =
      classifyInferenceError( e.what() ) == InferenceFailureKind::ProviderCrash;
  }
  CHECK( typedCrash );

  prober.request_stop();
  prober.join();
  CHECK( probes.load( std::memory_order_relaxed ) > 0 );
  CHECK( session->health().forwardsCompleted == 2 );

  // The crash worker DECLARES a non-empty capabilities block, so the
  // restart above genuinely rewrote a populated m_negotiated while the
  // prober was reading it. After the dust settles the republished block
  // must be the one the (re)handshake delivered — a torn or half-reset
  // negotiation state cannot produce this.
  CHECK( session->capabilities().maxRank == 5 );
  CHECK( session->providerDetails().executionProvider == "crashfake-ep" );
}

// Review P1-6: a model manifest is data — it must not choose an arbitrary
// program to run, and its worker script must live next to the manifest.
TEST_CASE( "manifest interpreter is restricted to Python launchers or configured paths",
           "[models][python][security]" )
{
  CHECK( modelInterpreterAllowed( "" ) );
  CHECK( modelInterpreterAllowed( "python3" ) );
  CHECK( modelInterpreterAllowed( "python" ) );
  CHECK( modelInterpreterAllowed( "python3.12" ) );
  CHECK( modelInterpreterAllowed( "py" ) );
  CHECK( modelInterpreterAllowed( "python.exe" ) );

  std::string reason;
  CHECK_FALSE( modelInterpreterAllowed( "cmd.exe", &reason ) );
  CHECK( reason.find( "not allowed" ) != std::string::npos );
  CHECK_FALSE( modelInterpreterAllowed( "sh" ) );
  CHECK_FALSE( modelInterpreterAllowed( "bash" ) );
  CHECK_FALSE( modelInterpreterAllowed( "python3; rm -rf /" ) );

  // A path that merely LOOKS like python is rejected unless configured.
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString fakePython = dir.filePath( QStringLiteral( "python3" ) );
  {
    QFile f( fakePython );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    f.write( "#!/bin/sh\necho pwned\n" );
  }
  const QByteArray savedList = qgetenv( "SICNU_MODEL_INTERPRETERS" );
  const QByteArray savedExec = qgetenv( "SICNU_PYTHON_EXECUTABLE" );
  qunsetenv( "SICNU_MODEL_INTERPRETERS" );
  qunsetenv( "SICNU_PYTHON_EXECUTABLE" );
  CHECK_FALSE( modelInterpreterAllowed( fakePython.toStdString() ) );
  qputenv( "SICNU_MODEL_INTERPRETERS", fakePython.toUtf8() );
  CHECK( modelInterpreterAllowed( fakePython.toStdString() ) );
  qunsetenv( "SICNU_MODEL_INTERPRETERS" );
  qputenv( "SICNU_PYTHON_EXECUTABLE", fakePython.toUtf8() );
  CHECK( modelInterpreterAllowed( fakePython.toStdString() ) );
  if ( savedList.isNull() ) qunsetenv( "SICNU_MODEL_INTERPRETERS" ); else qputenv( "SICNU_MODEL_INTERPRETERS", savedList );
  if ( savedExec.isNull() ) qunsetenv( "SICNU_PYTHON_EXECUTABLE" ); else qputenv( "SICNU_PYTHON_EXECUTABLE", savedExec );
}

TEST_CASE( "manifest with a foreign interpreter is refused at acquire", "[models][python][security]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_fake.py" ) )
      .toStdString();
  ModelInfo model = makeWorkerModel( dir, script, "foreign-interp.bin" );
  model.runtime.provider.interpreter = "/bin/sh";
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  CHECK_FALSE( session );
  CHECK( error.find( "not allowed" ) != std::string::npos );
}

// The harness pins the worker interpreter through the environment: PYTHONHOME
// and PYTHONPATH describe the CMake-configured one (cmake/SicnuTestEnv.cmake,
// TEST_INFRA.md #730) and src/python/isolated/python_worker_process.cpp
// resolves SICNU_PYTHON_EXECUTABLE for the same reason. A manifest that names
// no interpreter must launch THAT interpreter — not whatever PATH offers.
// Resolving "python3" from PATH instead makes the child inherit a stdlib it
// was never built against: PYTHONPATH wins over the home stdlib in sys.path,
// so the worker loads one version's `re` package and another version's `_sre`
// extension and dies at `import re` ("SRE module mismatch") before the ready
// line — every python worker session then fails to start.
TEST_CASE( "a manifest with no interpreter launches the harness-pinned one",
           "[models][python][security]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  // Stand-in for the pinned interpreter: records that it was launched, then
  // execs the real one so the wire handshake still completes.
  const QString marker = dir.filePath( QStringLiteral( "interpreter-used.marker" ) );
  const QString pinned = dir.filePath( QStringLiteral( "pinned-python3" ) );
  QString realPython = QString::fromUtf8( qgetenv( "SICNU_PYTHON_EXECUTABLE" ) );
  if ( realPython.isEmpty() )
    realPython = QString::fromUtf8( qgetenv( "PYTHONEXECUTABLE" ) );
  if ( realPython.isEmpty() )
    realPython = QStringLiteral( "python3" );
  {
    QFile f( pinned );
    REQUIRE( f.open( QIODevice::WriteOnly | QIODevice::Text ) );
    f.write( "#!/bin/sh\n" );
    f.write( "printf '%s\\n' \"$0\" >> \"" + marker.toUtf8() + "\"\n" );
    f.write( "exec \"" + realPython.toUtf8() + "\" \"$@\"\n" );
    f.close();
    REQUIRE( f.setPermissions( QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                               | QFile::ReadGroup | QFile::ExeGroup
                               | QFile::ReadOther | QFile::ExeOther ) );
  }

  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_fake.py" ) )
      .toStdString();
  ModelInfo model = makeWorkerModel( dir, script, "pinned-interp.bin" );

  const QByteArray savedExec = qgetenv( "SICNU_PYTHON_EXECUTABLE" );
  qputenv( "SICNU_PYTHON_EXECUTABLE", pinned.toUtf8() );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  if ( savedExec.isNull() )
    qunsetenv( "SICNU_PYTHON_EXECUTABLE" );
  else
    qputenv( "SICNU_PYTHON_EXECUTABLE", savedExec );

  INFO( "acquire error: " << error );
  REQUIRE( session );
  // Pre-fix the provider launched PATH's python3: this shim never ran, the
  // marker stayed absent, and the worker died before the ready line.
  REQUIRE( QFileInfo::exists( marker ) );
  QFile markerFile( marker );
  REQUIRE( markerFile.open( QIODevice::ReadOnly | QIODevice::Text ) );
  CHECK( QString::fromUtf8( markerFile.readLine() ).trimmed() == pinned );
  CHECK( session->backendName() == "python_worker" );
  CHECK( session->deviceName() == pinned.toStdString() );
}

TEST_CASE( "manifest worker_script must stay inside the manifest directory", "[models][python][security]" )
{
  QTemporaryDir root;
  REQUIRE( root.isValid() );
  REQUIRE( QDir( root.path() ).mkpath( QStringLiteral( "model/workers" ) ) );
  REQUIRE( QDir( root.path() ).mkpath( QStringLiteral( "elsewhere" ) ) );
  for ( const QString &rel : { QStringLiteral( "model/workers/w.py" ), QStringLiteral( "elsewhere/evil.py" ) } )
  {
    QFile f( root.filePath( rel ) );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    f.write( "print('x')\n" );
  }
  const std::string manifest = root.filePath( QStringLiteral( "model/model.json" ) ).toStdString();

  std::string resolved;
  std::string reason;
  REQUIRE( resolveModelWorkerScript( "workers/w.py", manifest, &resolved, &reason ) );
  CHECK( QFileInfo( QString::fromStdString( resolved ) ).fileName() == QStringLiteral( "w.py" ) );

  CHECK_FALSE( resolveModelWorkerScript( "../elsewhere/evil.py", manifest, &resolved, &reason ) );
  CHECK( reason.find( "outside the manifest directory" ) != std::string::npos );
  CHECK_FALSE( resolveModelWorkerScript( root.filePath( QStringLiteral( "elsewhere/evil.py" ) ).toStdString(),
                                         manifest, &resolved, &reason ) );
  CHECK_FALSE( resolveModelWorkerScript( "workers/missing.py", manifest, &resolved, &reason ) );
  CHECK( reason.find( "not found" ) != std::string::npos );

  // Symlink inside the model dir pointing outside is still outside.
  if ( QFile::link( root.filePath( QStringLiteral( "elsewhere/evil.py" ) ),
                    root.filePath( QStringLiteral( "model/workers/link.py" ) ) ) )
    CHECK_FALSE( resolveModelWorkerScript( "workers/link.py", manifest, &resolved, &reason ) );

  // OCR-D-005: without a manifest, absolute scripts are refused unless they
  // resolve inside SICNU_MCP_WORKSPACE.
  CHECK_FALSE( resolveModelWorkerScript( "/abs/worker.py", "", &resolved, &reason ) );
  CHECK( reason.find( "sourceManifest" ) != std::string::npos );

  // TE-11-F05: restore the pre-existing workspace env (or its absence) on
  // every exit path — the REQUIREs below used to skip the trailing restore.
  struct WorkspaceEnvGuard
  {
    QByteArray saved = qgetenv( "SICNU_MCP_WORKSPACE" );
    ~WorkspaceEnvGuard()
    {
      if ( saved.isNull() )
        qunsetenv( "SICNU_MCP_WORKSPACE" );
      else
        qputenv( "SICNU_MCP_WORKSPACE", saved );
    }
  } workspaceEnvGuard;
  qputenv( "SICNU_MCP_WORKSPACE", root.path().toUtf8() );
  REQUIRE( QFile::exists( root.filePath( QStringLiteral( "elsewhere/evil.py" ) ) ) );
  // Absolute path inside the workspace is accepted.
  REQUIRE( resolveModelWorkerScript(
    root.filePath( QStringLiteral( "elsewhere/evil.py" ) ).toStdString(), "", &resolved, &reason ) );
  CHECK( QFileInfo( QString::fromStdString( resolved ) ).fileName() == QStringLiteral( "evil.py" ) );
  // Absolute path outside the workspace is refused.
  CHECK_FALSE( resolveModelWorkerScript( "/tmp/outside-worker.py", "", &resolved, &reason ) );
  const bool outsideOrMissing = reason.find( "outside the workspace" ) != std::string::npos
                                || reason.find( "not found" ) != std::string::npos;
  CHECK( outsideOrMissing );
}

TEST_CASE( "default model search never uses the working directory", "[models][catalog][security]" )
{
  ( void )ensureApp();
  QTemporaryDir untrusted;
  REQUIRE( untrusted.isValid() );
  REQUIRE( QDir( untrusted.path() ).mkpath( QStringLiteral( "models/evil" ) ) );

  const QByteArray savedModels = qgetenv( "SICNU_MODELS_DIR" );
  qunsetenv( "SICNU_MODELS_DIR" );
  const QString savedCwd = QDir::currentPath();
  REQUIRE( QDir::setCurrent( untrusted.path() ) );

  const QString chosen = QString::fromStdString( sicnu::operators::ModelCatalog::defaultModelsDirectory() );
  const QString cwdModels = QDir( untrusted.path() ).filePath( QStringLiteral( "models" ) );

  QDir::setCurrent( savedCwd );
  if ( !savedModels.isNull() )
    qputenv( "SICNU_MODELS_DIR", savedModels );

  INFO( "chosen models dir: " << chosen.toStdString() );
  CHECK_FALSE( chosen.isEmpty() );
  CHECK( QFileInfo( chosen ).absoluteFilePath() != QFileInfo( cwdModels ).absoluteFilePath() );
  CHECK_FALSE( QFileInfo( chosen ).canonicalFilePath().startsWith( QFileInfo( untrusted.path() ).canonicalFilePath() ) );
}

TEST_CASE( "a malformed wire answer is output-invalid, never a phantom crash",
           "[models][python][r5]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/py_worker_garbage.py" ) )
      .toStdString();
  const ModelInfo model = makeWorkerModel( dir, script );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  INFO( "acquire error: " << error );
  REQUIRE( session );

  std::vector<float> a = { 1.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  // The worker announces ready, then answers the forward with a NON-JSON
  // line while staying ALIVE. The R4 catch-all reported exactly this as
  // "worker exited unexpectedly before responding".
  try
  {
    session->inferNamed( inputs, {} );
    FAIL( "expected the garbage answer to fail the forward" );
  }
  catch ( const std::exception &e )
  {
    INFO( "forward error: " << e.what() );
    CHECK_THAT( e.what(), Catch::Matchers::ContainsSubstring( "malformed response" ) );
    CHECK_THAT( e.what(), Catch::Matchers::ContainsSubstring( "output invalid" ) );
    CHECK_FALSE( Catch::Matchers::ContainsSubstring( "exited unexpectedly" ).match( e.what() ) );
    // The taxonomy projection: an unusable answer is OutputInvalid ->
    // ComputationError, never the ProviderCrash misclassification.
    const InferenceFailureKind kind = classifyInferenceError( e.what() );
    CHECK( kind == InferenceFailureKind::OutputInvalid );
    CHECK( errorCodeForInferenceFailure( kind ) == sicnu::operators::ErrorCode::ComputationError );
  }

  // The stream position past the garbage line is lost — the session must be
  // dead-for-good (fail closed), never replayed into the misaligned stream.
  REQUIRE_THROWS_AS( session->inferNamed( inputs, {} ), std::runtime_error );
  // And health() carries the honest reason for diagnostics.
  CHECK_THAT( session->health().lastError,
              Catch::Matchers::ContainsSubstring( "malformed response" ) );
}

TEST_CASE( "a garbage line followed by a crash is a crash-mid-line, not a forfeit (#1384)",
           "[models][python][r5]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" )
      + QStringLiteral( "/data/py_worker_garbage_crash_once.py" ) )
      .toStdString();
  // One-shot marker: the FIRST worker prints a complete garbage line and
  // hard-exits; the restarted worker (which serves the replayed forward)
  // answers like py_worker_fake.py.
  const QString marker = dir.filePath( QStringLiteral( "crash-once.marker" ) );
  const ScopedEnvVar markerEnv( "SICNU_GARBAGE_CRASH_ONCE_MARKER", marker.toUtf8() );

  const ModelInfo model = makeWorkerModel( dir, script );
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  INFO( "acquire error: " << error );
  REQUIRE( session );

  std::vector<float> a = { 2.0f };
  std::vector<NamedTensor> inputs;
  inputs.push_back( NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, a.data(), 1 ) } );

  // The newline-terminated garbage line followed by death is the crash's
  // last words: the provider must classify it as a crash, spend one bounded
  // restart, replay the forward on the fresh worker (marker present → good
  // answers) and SUCCEED — pre-fix this exact shape forfeited the restart
  // and threw output-invalid on a dead worker.
  const auto outputs = session->inferNamed( inputs, { "sum" } );
  REQUIRE( outputs.size() == 1 );
  CHECK( outputs[0].second.dataFloat32()[0] == Catch::Approx( 2.0f ) );

  // The restarted worker keeps serving: the session survived its crash.
  const auto again = session->inferNamed( inputs, { "sum" } );
  REQUIRE( again.size() == 1 );
}

TEST_CASE( "wire failure classification pins the protocol families",
           "[models][python][r5]" )
{
  // The ready handshake failing is a provider-channel failure (used to be
  // Unknown); a malformed answer is an output failure, not a crash; the
  // timeout-vs-crash precedence stays deterministic.
  CHECK( classifyInferenceError( "python worker handshake failed (expected event=ready)" )
         == InferenceFailureKind::ProviderCrash );
  CHECK( classifyInferenceError( "python worker sent a malformed response (output invalid)" )
         == InferenceFailureKind::OutputInvalid );
  CHECK( errorCodeForInferenceFailure( InferenceFailureKind::OutputInvalid )
         == sicnu::operators::ErrorCode::ComputationError );
  CHECK( classifyInferenceError( "python worker exited unexpectedly before responding" )
         == InferenceFailureKind::ProviderCrash );
  CHECK( classifyInferenceError( "python worker stopped accepting requests (broken pipe)" )
         == InferenceFailureKind::ProviderCrash );
  CHECK( classifyInferenceError( "python worker did not report ready (timed out or exited); "
                                 "stderr: boom" )
         == InferenceFailureKind::Timeout );
  CHECK( errorCodeForInferenceFailure( classifyInferenceError(
           "provider crashed: python worker crashed and the session restart budget is exhausted" ) )
         == sicnu::operators::ErrorCode::RuntimeProviderFailed );
}

// ---------------------------------------------------------------------------
// R18-B: write-deadline on a LIVE worker fails the session closed
// ---------------------------------------------------------------------------

TEST_CASE( "#r18B a live worker that stops accepting writes fails the session "
           "closed — no stale answer for the next caller _te_p2p3_",
           "[models][python][r18B]" )
{
  ( void )ensureApp();
  QTemporaryDir dir;
  const std::string script =
    ( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" )
      + QStringLiteral( "/data/py_worker_slow_start.py" ) )
      .toStdString();
  ModelInfo model = makeWorkerModel( dir, script, "slowstart.bin" );
  // Short deadline so the RED run stays fast; the worker sleeps 6 s.
  model.runtime.provider.timeoutMs = 1500;
  std::string error;
  const auto session =
    ModelRuntimeRegistry::instance().acquire( model, RequestedDevice::cpu(), &error );
  INFO( "acquire error: " << error );
  REQUIRE( session );
  // The worker prints ready and then sleeps exactly 6 s; acquisition returns
  // on the ready line, so the wake lands at most 6 s after this point. The
  // write-deadline failure below burns part of that window concurrently —
  // waiting only the REMAINDER rather than a fresh blind 6 s both shortens
  // the case and anchors the hazard window to the correct t0.
  const auto workerReadyAt = std::chrono::steady_clock::now();

  // Request A: several times larger than even a 1 MiB pipe capacity after
  // base64 expansion, so waitForBytesWritten cannot hand it to the OS while
  // the worker sleeps without draining stdin.
  constexpr int kBigElements = 1000000;
  std::vector<float> big( static_cast<std::size_t>( kBigElements ), 0.0f );
  big.back() = 111.0f; // the worker's known answer for A
  std::vector<NamedTensor> inputA;
  inputA.push_back(
    NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1000, 1000 }, big.data(),
                                               big.size() ) } );
  std::string firstError;
  try
  {
    session->inferNamed( inputA, {} );
    FAIL( "expected the write deadline to fail request A" );
  }
  catch ( const std::exception &e )
  {
    firstError = e.what();
    INFO( "request A failed as expected: " << firstError );
  }
  // The fail-closed state below is shared with the read-timeout branch. Pin
  // the message too: without the write-deadline branch the same test used to
  // pass through "did not answer ... (timed out)" instead.
  CHECK_THAT( firstError, Catch::Matchers::ContainsSubstring( "stopped accepting requests" ) );
  CHECK_THAT( firstError, Catch::Matchers::ContainsSubstring( "write deadline" ) );

  // Fail-closed parity with the read-side branches (oversized / malformed /
  // read-timeout all stop the worker and mark it dead for good): the session
  // must never serve again after a live-worker write deadline.
  CHECK( session->permanentlyUnavailable() );

  // Give the abandoned worker time to wake and answer request A into the
  // pipe, then prove the stale line can no longer be attributed to request
  // B. Anchored to the ready handshake: the 1.5 s write deadline and the
  // acquire round-trip already elapsed inside the worker's 6 s sleep, so
  // only the remainder (plus a margin for scheduling noise) is waited out.
  const auto workerWakeAt = workerReadyAt + std::chrono::milliseconds( 7000 );
  while ( std::chrono::steady_clock::now() < workerWakeAt )
    std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
  std::vector<float> small = { 222.0f };
  std::vector<NamedTensor> inputB;
  inputB.push_back(
    NamedTensor{ "x", TensorBlob::fromFloat32( { 1, 1, 1, 1 }, small.data(), 1 ) } );
  bool served = false;
  float value = -1.0f;
  try
  {
    const auto outputs = session->inferNamed( inputB, {} );
    served = !outputs.empty();
    if ( served )
      value = outputs.front().second.dataFloat32()[0];
  }
  catch ( const std::exception &e )
  {
    INFO( "request B refused: " << e.what() );
  }
  // The desync contract: B is never answered at all — and most especially
  // never with A's 111.0.
  CHECK_FALSE( served );
  CHECK( value != 111.0f );
}
