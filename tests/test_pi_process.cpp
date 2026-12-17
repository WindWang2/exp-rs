#include <QJsonArray>
#include <QJsonObject>
#include <catch2/catch_test_macros.hpp>

#include "agent/runtime/pi_process.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <functional>

using sicnu::agent::runtime::PiProcess;

namespace
{
void application()
{
  if ( QCoreApplication::instance() ) return;
  static int argc = 1;
  static char name[] = "test_pi_process";
  static char *argv[] = { name, nullptr };
  new QCoreApplication( argc, argv );
}

// Allow the managed runtime's 120-second cold handshake plus a small fixture
// verification margin; these tests assert protocol behavior, not startup speed.
bool until( const std::function<bool()> &predicate, int timeout = 130000 )
{
  QElapsedTimer timer;
  timer.start();
  while ( !predicate() && timer.elapsed() < timeout )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    QThread::msleep( 5 );
  }
  return predicate();
}

QByteArray bytes( const QString &path )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  return file.readAll();
}
QString hash( const QByteArray &value )
{
  return QString::fromLatin1( QCryptographicHash::hash( value, QCryptographicHash::Sha256 ).toHex() );
}
void write( const QString &path, const QByteArray &value )
{
  REQUIRE( QDir().mkpath( QFileInfo( path ).absolutePath() ) );
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  REQUIRE( file.write( value ) == value.size() );
}

const QByteArray fixture = R"JS(import {createInterface} from 'node:readline';
import {writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
let init, mode, run='', call='', cancelled=false, seq=0, checkpointRequests=0;
function send(type, fields={}, runId=run) {
  const event={protocol:'sicnu.pi/1',sessionId:init.sessionId,generation:init.generation,runId,seq:++seq,type,...fields};
  if(mode==='wrong-session')event.sessionId='foreign';
  if(mode==='wrong-generation')event.generation='stale';
  if(mode==='wrong-seq')event.seq++;
  process.stdout.write(JSON.stringify(event)+'\n');
}
function settled(){send('settled',{aborted:cancelled,status:cancelled?'cancelled':'completed'});run='';}
const rl=createInterface({input:process.stdin});
rl.on('line',line=>{
 const m=JSON.parse(line);
 if(m.type==='initialize'){
  init=m;const options=JSON.parse(m.systemPrompt);mode=options.mode;
  writeFileSync(options.marker,'initialize received; no secret stored');
  if(process.env.NODE_OPTIONS||process.env.NODE_PATH||process.env.OPENAI_API_KEY||process.argv.includes(m.profile.apiKey)||process.cwd()!==resolve(m.cwd)||process.env.HOME===options.forbiddenHome)process.exit(19);
  if(mode==='eof')process.exit(0);
  if(mode==='never-ready')return;
  if(mode==='late-ready')return;
  if(mode==='malformed'){process.stdout.write('{not json}\n');return;}
  if(mode==='huge'){process.stdout.write('x'.repeat(2*1024*1024+1));return;}
  if(mode==='stderr'||mode==='short-secret'){
   process.stderr.write('prefix '+m.profile.apiKey.slice(0,4));
   setTimeout(()=>process.stderr.write(m.profile.apiKey.slice(4)+' suffix\n'+'x'.repeat(70000)+'\n'),5);
  }
  send('ready',{nodeVersion:mode==='bad-ready'?'0.0.0':'24.22.3',piVersion:'1.10.0',sdkReceiptSha256:m.sdkReceiptSha256,toolRevision:m.toolRevision},'');
 }else if(m.type==='prompt'){
  run=m.runId;
  if(mode==='invalid-utf8'){
   const e={protocol:'sicnu.pi/1',sessionId:init.sessionId,generation:init.generation,runId:run,seq:++seq,type:'content',text:'BAD_BYTE'};
   const b=Buffer.from(JSON.stringify(e)+'\n');const at=b.indexOf('BAD_BYTE');b[at]=255;process.stdout.write(b);return;
  }
  if(mode==='stall')return;
  if(mode==='compaction-reason'){send('compaction',{stage:'started',reason:'threshold'});settled();return;}
  if(mode==='metrics-observation'||mode==='metrics-extra'||mode==='metrics-foreign'||mode==='metrics-usage-extra'||mode==='metrics-usage-unknown'){
   send('model.request',mode==='metrics-extra'?{unexpected:'private-prompt'}:{},mode==='metrics-foreign'?'foreign-run':run);
   if(mode==='metrics-usage-extra'||mode==='metrics-usage-unknown'){
    const usage={input:30,output:20,cacheRead:0,cacheWrite:0,totalTokens:50};
    const extra={usage:{input:5,output:2,cacheRead:0,cacheWrite:0,totalTokens:7}};
    if(mode==='metrics-usage-extra')send('usage',{usage:{input:0,output:0,cacheRead:0,cacheWrite:0,totalTokens:0},cumulativeUsage:usage,extraUsage:extra});
    else send('usage',{usage,cumulativeUsage:usage,extraUsage:extra,unexpected:'x'});
    settled();return;
   }
   if(mode!=='metrics-observation')return;
   const usage={input:30,output:20,cacheRead:0,cacheWrite:0,totalTokens:50};
   send('usage',{usage,cumulativeUsage:usage});settled();return;
  }
  if(mode==='tool'||mode==='cancel-tool'||mode==='wrong-run'||mode==='wrong-call'){
   call='call-1';const t=init.tools[0];send('tool.request',{callId:call,name:t.name,canonicalId:t.canonicalId,arguments:{value:7},toolRevision:init.toolRevision},mode==='wrong-run'?'stale':run);
  }else {send('content',{text:mode==='short-secret'?'reply '+init.profile.apiKey:'fixture text'});settled();}
 }else if(m.type==='checkpoint.request'){
  if(!init.checkpointBinding||m.hostSettled!==true||m.hostIdle!==true||typeof m.checkpointId!=='string')process.exit(21);
  checkpointRequests++;
  const reply=()=>{
   if(mode==='checkpoint-failed'){send('checkpoint.failed',{checkpointId:m.checkpointId,code:'CHECKPOINT_REDACTION_FAILED'},m.runId);return;}
   const fields={checkpointId:m.checkpointId,checkpoint:{schema:'sicnu.pi-checkpoint/1',piVersion:'1.10.0',fixtureCheckpointId:m.checkpointId}};
   if(mode==='checkpoint-wrong-id')fields.checkpointId='foreign-checkpoint';
   if(mode==='checkpoint-wrong-seq')fields.seq=seq+2;
   if(mode==='checkpoint-extra-field')fields.unexpected=true;
   if(mode==='checkpoint-huge')fields.checkpoint.blob='x'.repeat(1024*1024+1);
   if(mode==='checkpoint-secret-key')fields.checkpoint[m.profile?.apiKey||init.profile.apiKey]='unsafe';
   if(mode==='short-secret')fields.checkpoint.echo='checkpoint '+init.profile.apiKey;
   send('checkpoint',fields,mode==='checkpoint-wrong-run'?'foreign-run':m.runId);
  };
  if(mode==='checkpoint-close')return;
  if(mode==='checkpoint-timeout'&&checkpointRequests===1){
   setTimeout(()=>{reply();writeFileSync(JSON.parse(init.systemPrompt).marker,'late checkpoint reply sent');},20000);return;
  }
  reply();
 }else if(m.type==='tool.result'){
  send('content',{text:'asset:'+m.result.assetId});settled();
 }else if(m.type==='cancel'){
  cancelled=true;if(call)send('tool.cancel',{callId:mode==='wrong-call'?'unknown':call});else settled();
 }else if(m.type==='shutdown'){
  if(mode==='late-ready'){
   send('ready',{nodeVersion:'24.22.3',piVersion:'1.10.0',sdkReceiptSha256:init.sdkReceiptSha256,toolRevision:init.toolRevision},'');
  }
  if(mode==='ignore-close')return;
  send('closed',{reason:'shutdown'},'');setImmediate(()=>process.exit(0));
 }
});
)JS";

// Mirror of pi_process.cpp's target selection (see the rationale there); the
// fixture receipts must name the same native target the runtime verifies,
// and the staged executable must match the runtime's launch layout.
#if defined(Q_OS_WIN)
#define SICNU_TEST_PI_NATIVE_TARGET "x86_64-pc-windows-msvc"
#define SICNU_TEST_PI_NODE_EXECUTABLE "node.exe"
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
#define SICNU_TEST_PI_NATIVE_TARGET "x86_64-unknown-linux-gnu"
#define SICNU_TEST_PI_NODE_EXECUTABLE "node"
#else
#define SICNU_TEST_PI_NATIVE_TARGET "x86_64-pc-windows-msvc"
#define SICNU_TEST_PI_NODE_EXECUTABLE "node.exe"
#endif

struct Prefix
{
  QTemporaryDir directory;
  QString prefix;
  QString marker;
  QJsonObject sdk;
  QJsonArray sdkFiles;

  Prefix()
  {
    REQUIRE( directory.isValid() );
    prefix = directory.filePath( QStringLiteral( "安装 Prefix" ) );
    marker = directory.filePath( QStringLiteral( "initialized.txt" ) );
    const QString node = qEnvironmentVariable( "SICNU_TEST_PI_NODE" );
    REQUIRE( QDir::isAbsolutePath( node ) );
    // The pinned executable follows the preparing host's target (node.exe on
    // the shipped Windows stage, node on the Linux verification stage); the
    // fixture prefix stages it under the same host target's launch layout.
    const QString nodeFileName = QFileInfo( node ).fileName();
    REQUIRE( nodeFileName == QStringLiteral( SICNU_TEST_PI_NODE_EXECUTABLE ) );
    const QString stage = QDir::cleanPath( QFileInfo( node ).absolutePath() + QStringLiteral( "/../../.." ) );
    const auto original = QJsonDocument::fromJson( bytes( QDir( stage ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ) ) ).object();
    REQUIRE( original.value( QStringLiteral( "node_version" ) ).toString() == QStringLiteral( "24.22.3" ) );
    auto add = [&]( const QString &path, const QByteArray &data ) {
      write( QDir( prefix ).filePath( path ), data );
      sdkFiles.append( QJsonObject{ { QStringLiteral( "path" ), path }, { QStringLiteral( "size" ), static_cast<double>( data.size() ) }, { QStringLiteral( "sha256" ), hash( data ) } } );
    };
    const QString stagedNode = QDir( prefix ).filePath(
      QStringLiteral( "libexec/sicnu-geo-rs/node/" SICNU_TEST_PI_NODE_EXECUTABLE ) );
    add( QStringLiteral( "libexec/sicnu-geo-rs/node/" SICNU_TEST_PI_NODE_EXECUTABLE ), bytes( node ) );
    // QProcess exec on POSIX needs the executable bit; the Windows-hosted
    // fixture never set one because CreateProcess ignores it. Receipt hashes
    // cover content only, so this does not weaken any verification.
    REQUIRE( QFile::setPermissions( stagedNode,
      QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup
        | QFileDevice::ReadOther | QFileDevice::ExeOther ) );
    const auto recipes = original.value( QStringLiteral( "recipes" ) ).toObject();
    for ( auto it = recipes.begin(); it != recipes.end(); ++it )
    {
      const QString relative = QStringLiteral( "share/sicnu-geo-rs/pi/" ) + it.key();
      add( relative, bytes( QDir( stage ).filePath( relative ) ) );
    }
    REQUIRE( QDir().mkpath( QDir( prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/pi-agent" ) ) ) );
    sdk = { { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-runtime/1" ) },
      { QStringLiteral( "target" ), QStringLiteral( SICNU_TEST_PI_NATIVE_TARGET ) },
      { QStringLiteral( "pi_version" ), QStringLiteral( "1.10.0" ) }, { QStringLiteral( "node_version" ), QStringLiteral( "24.22.3" ) },
      { QStringLiteral( "recipes" ), recipes }, { QStringLiteral( "files" ), sdkFiles } };
    receipts();
  }

  void receipts()
  {
    const QByteArray sdkBytes = QJsonDocument( sdk ).toJson( QJsonDocument::Compact );
    write( QDir( prefix ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ), sdkBytes );
    QJsonArray files, sources;
    // Five wrapper modules since the pinned-version centralization: the
    // process verify admission set and this fixture must move together.
    for ( const QString &name : { QStringLiteral( "main.mjs" ), QStringLiteral( "protocol.mjs" ), QStringLiteral( "controlled-session.mjs" ), QStringLiteral( "checkpoint.mjs" ), QStringLiteral( "version.mjs" ) } )
    {
      const auto data = name == QLatin1String( "main.mjs" ) ? fixture : QByteArray( "// fixture\n" );
      const QString relative = QStringLiteral( "libexec/sicnu-geo-rs/pi-product/" ) + name;
      write( QDir( prefix ).filePath( relative ), data );
      files.append( QJsonObject{ { QStringLiteral( "path" ), relative }, { QStringLiteral( "size" ), static_cast<double>( data.size() ) }, { QStringLiteral( "sha256" ), hash( data ) } } );
      sources.append( QJsonObject{ { QStringLiteral( "path" ), QStringLiteral( "pi/product-runtime/" ) + name }, { QStringLiteral( "sha256" ), hash( data ) } } );
    }
    const auto recipeHash = hash( QJsonDocument( sdk.value( QStringLiteral( "recipes" ) ).toObject() ).toJson( QJsonDocument::Compact ) );
    const QJsonObject product{ { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-product/1" ) }, { QStringLiteral( "protocol_version" ), 1 },
      { QStringLiteral( "entry" ), QStringLiteral( "libexec/sicnu-geo-rs/pi-product/main.mjs" ) },
      { QStringLiteral( "requires_sdk" ), QJsonObject{ { QStringLiteral( "target" ), sdk.value( QStringLiteral( "target" ) ) },
        { QStringLiteral( "pi_version" ), QStringLiteral( "1.10.0" ) }, { QStringLiteral( "node_version" ), QStringLiteral( "24.22.3" ) },
        { QStringLiteral( "recipe_digest" ), recipeHash }, { QStringLiteral( "receipt_sha256" ), hash( sdkBytes ) } } },
      { QStringLiteral( "files" ), files }, { QStringLiteral( "sources" ), sources } };
    write( QDir( prefix ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-product.json" ) ), QJsonDocument( product ).toJson( QJsonDocument::Compact ) );
  }

  PiProcess::Config config( const QString &mode = QStringLiteral( "valid" ) ) const
  {
    PiProcess::Config value;
    value.prefixPath = prefix; value.sessionId = QStringLiteral( "session-fixture" ); value.generation = QStringLiteral( "opaque-generation" );
    value.apiKey = QByteArray( "secret-fixture-DoNotLog" );
    value.profile = { { QStringLiteral( "baseUrl" ), QStringLiteral( "http://127.0.0.1:9/v1" ) }, { QStringLiteral( "model" ), QStringLiteral( "fixture" ) },
      { QStringLiteral( "contextWindow" ), 32768 }, { QStringLiteral( "maxTokens" ), 4096 } };
    value.systemPrompt = QString::fromUtf8( QJsonDocument( QJsonObject{ { QStringLiteral( "mode" ), mode }, { QStringLiteral( "marker" ), marker },
      { QStringLiteral( "forbiddenHome" ), QDir::homePath() } } ).toJson( QJsonDocument::Compact ) );
    value.tools = { QJsonObject{ { QStringLiteral( "name" ), QStringLiteral( "host_tool" ) }, { QStringLiteral( "canonicalId" ), QStringLiteral( "python:run_script" ) },
      { QStringLiteral( "description" ), QStringLiteral( "Fixture only" ) }, { QStringLiteral( "parameters" ), QJsonObject{ { QStringLiteral( "type" ), QStringLiteral( "object" ) } } } } };
    return value;
  }
};

bool nodeAvailable() { return !qEnvironmentVariableIsEmpty( "SICNU_TEST_PI_NODE" ); }

PiProcess::Config checkpointConfig( const Prefix &files, const QString &mode )
{
  auto config = files.config( mode );
  config.checkpointBinding = {
    { QStringLiteral( "conversationId" ), config.sessionId },
    { QStringLiteral( "projectId" ), QStringLiteral( "fixture-project" ) },
    { QStringLiteral( "systemPromptSha256" ), hash( config.systemPrompt.toUtf8() ) } };
  return config;
}
} // namespace

TEST_CASE( "Pi process rejects a relative prefix without starting a child", "[agent][pi][process]" )
{
  application();
  PiProcess process;
  int failures = 0;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString &message ) { ++failures; CHECK_FALSE( message.contains( "secret" ) ); } );
  PiProcess::Config config;
  config.prefixPath = QStringLiteral( "relative" ); config.apiKey = "secret";
  config.sessionId = QStringLiteral( "relative-prefix-oracle" );
  config.generation = QStringLiteral( "1" );
  config.systemPrompt = QStringLiteral( "Only the relative prefix is invalid." );
  config.profile = { { QStringLiteral( "baseUrl" ), QStringLiteral( "http://127.0.0.1:9/v1" ) },
    { QStringLiteral( "model" ), QStringLiteral( "fixture" ) }, { QStringLiteral( "contextWindow" ), 32768 },
    { QStringLiteral( "maxTokens" ), 4096 } };
  process.start( config );
  CHECK( failures == 1 );
  CHECK( process.state() == PiProcess::State::Closed );
}

TEST_CASE( "Pi process verifies before credentials and rejects modified or extra resources", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE from an explicitly prepared SDK stage" );
  Prefix files;
  SECTION( "Modified entry" ) { write( QDir( files.prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/pi-product/main.mjs" ) ), "changed" ); }
  SECTION( "Extra file" ) { write( QDir( files.prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/pi-product/extra.mjs" ) ), "extra" ); }
  SECTION( "Extra empty directory" ) { REQUIRE( QDir().mkpath( QDir( files.prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/pi-product/unrecorded" ) ) ) ); }
  SECTION( "Missing Node" ) { REQUIRE( QFile::remove( QDir( files.prefix ).filePath( QStringLiteral( "libexec/sicnu-geo-rs/node/" SICNU_TEST_PI_NODE_EXECUTABLE ) ) ) ); }
  SECTION( "Wrong platform" ) { files.sdk.insert( QStringLiteral( "target" ), QStringLiteral( "aarch64-linux" ) ); files.receipts(); }
  SECTION( "Changed recipe identity" ) { files.sdk.insert( QStringLiteral( "recipes" ), QJsonObject{} ); files.receipts(); }
  PiProcess process;
  int failures = 0;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  process.start( files.config() );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CHECK( failures == 1 );
  CHECK_FALSE( QFileInfo::exists( files.marker ) );
}

TEST_CASE( "Pi process owned Node round trip validates tool association and redacts stderr", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0, settled = 0;
  QString output, failureCode;
  QStringList states, eventTypes;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) { ++failures; failureCode = code; } );
  QObject::connect( &process, &PiProcess::stateChanged, [&]( PiProcess::State state ) { states.append( QString::number( static_cast<int>( state ) ) ); } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    const QString type = event.value( QStringLiteral( "type" ) ).toString();
    eventTypes.append( type );
    if ( type == QLatin1String( "tool.request" ) )
    {
      CHECK_FALSE( process.completeTool( QStringLiteral( "stale" ), QStringLiteral( "call-1" ), {} ) );
      CHECK( process.completeTool( QStringLiteral( "run-1" ), QStringLiteral( "call-1" ), { { QStringLiteral( "assetId" ), QStringLiteral( "fixture-asset" ) } } ) );
      CHECK_FALSE( process.completeTool( QStringLiteral( "run-1" ), QStringLiteral( "call-1" ), {} ) );
    }
    if ( type == QLatin1String( "settled" ) ) ++settled;
    if ( type == QLatin1String( "content" ) ) output += event.value( QStringLiteral( "text" ) ).toString();
  } );
  process.start( files.config( QStringLiteral( "tool" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  CAPTURE( failureCode.toStdString(), states.join( ',' ).toStdString(), eventTypes.join( ',' ).toStdString() );
  CAPTURE( QFileInfo::exists( files.marker ), process.stderrTail().toStdString() );
  REQUIRE( failures == 0 );
  CHECK_FALSE( process.sendPrompt( QStringLiteral( "too-big" ), QString( 65537, QLatin1Char( 'x' ) ) ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-1" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled == 1 || failures; } ) );
  CHECK( output == QStringLiteral( "asset:fixture-asset" ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CAPTURE( failureCode.toStdString(), states.join( ',' ).toStdString(), eventTypes.join( ',' ).toStdString() );
  CHECK( failures == 0 );

  PiProcess noisy;
  noisy.start( files.config( QStringLiteral( "stderr" ) ) );
  REQUIRE( until( [&] { return noisy.state() == PiProcess::State::Ready || noisy.state() == PiProcess::State::Closed; } ) );
  REQUIRE( noisy.state() == PiProcess::State::Ready );
  REQUIRE( until( [&] { return noisy.stderrTail().contains( QStringLiteral( "exceeded limit" ) ); } ) );
  CHECK_FALSE( noisy.stderrTail().contains( QStringLiteral( "secret-fixture-DoNotLog" ) ) );
  CHECK( noisy.stderrTail().contains( QStringLiteral( "[redacted]" ) ) );
  CHECK( noisy.stderrTail().toUtf8().size() <= 256 * 1024 );
  noisy.close();
  REQUIRE( until( [&] { return noisy.state() == PiProcess::State::Closed; } ) );
}

TEST_CASE( "Pi process scrubs short credentials from text and stderr and refuses leaked checkpoints",
           "[agent][pi][process][checkpoint][short-secret]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  auto config = checkpointConfig( files, QStringLiteral( "short-secret" ) );
  config.apiKey = QByteArray( "abc1234" );
  PiProcess process;
  int failures = 0, settled = 0, captures = 0;
  QString failureCode, content;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) {
    failureCode = code;
    ++failures;
  } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "content" ) )
      content = event.value( QStringLiteral( "text" ) ).toString();
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++settled;
  } );
  QObject::connect( &process, &PiProcess::checkpointReady,
    [&]( const QString &, const QString &, const QJsonObject & ) { ++captures; } );
  process.start( config );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( failures == 0 );
  REQUIRE( until( [&] { return process.stderrTail().contains( QStringLiteral( "exceeded limit" ) ); } ) );
  CHECK_FALSE( process.stderrTail().contains( QStringLiteral( "abc1234" ) ) );
  CHECK( process.stderrTail().contains( QStringLiteral( "prefix [redacted] suffix" ) ) );

  REQUIRE( process.sendPrompt( QStringLiteral( "run-short" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled == 1 || failures; } ) );
  REQUIRE( failures == 0 );
  CHECK( content == QStringLiteral( "reply [redacted]" ) );

  // A sidecar-provided checkpoint is integrity-bearing: refuse a secret
  // echo before checkpointReady, rather than rewriting the saved history.
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run-short" ), QStringLiteral( "capture-short" ) ) );
  REQUIRE( until( [&] { return captures > 0 || failures; } ) );
  CHECK( captures == 0 );
  CHECK( failures == 1 );
  CHECK( failureCode == QStringLiteral( "protocol_checkpoint_redaction" ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
}

TEST_CASE( "Pi process refuses credential collisions before exposing protocol identities",
           "[agent][pi][process][short-secret]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  const QByteArray receiptSecret = hash( bytes( QDir( files.prefix ).filePath(
    QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ) ) ).left( 7 ).toUtf8();
  // Protocol/schema, locked Node version, and receipt hashes are structural
  // facts. None may be silently rewritten or emitted with a credential echo.
  for ( const QByteArray &secret : { QByteArray( "1" ), QByteArray( "24.22.3" ), receiptSecret } )
  {
    PiProcess process;
    auto config = files.config();
    config.apiKey = secret;
    int ready = 0, events = 0, failures = 0;
    QString failureCode;
    QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { ++ready; } );
    QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject & ) { ++events; } );
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) {
      failureCode = code;
      ++failures;
    } );
    process.start( config );
    REQUIRE( until( [&] { return ready > 0 || failures; } ) );
    CHECK( ready == 0 );
    CHECK( events == 0 );
    CHECK( failures == 1 );
    CHECK( failureCode == QStringLiteral( "protocol_identity_redaction" ) );
    process.close();
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  }

  // A collision that appears only in a later run identity must also fail
  // before the content event reaches the conversation runtime.
  PiProcess process;
  auto config = files.config();
  config.apiKey = QByteArray( "abc1234" );
  int failures = 0, contentEvents = 0, settled = 0;
  QString failureCode;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) {
    failureCode = code;
    ++failures;
  } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "content" ) ) ++contentEvents;
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++settled;
  } );
  process.start( config );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( failures == 0 );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-abc1234" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled > 0 || failures; } ) );
  CHECK( contentEvents == 0 );
  CHECK( failures == 1 );
  CHECK( failureCode == QStringLiteral( "protocol_identity_redaction" ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );

  // reason is a machine lifecycle value on both compaction and closed
  // events, even when a runtime currently projects only the stage/type.
  for ( const bool closing : { false, true } )
  {
    PiProcess reasonProcess;
    auto reasonConfig = files.config( closing ? QStringLiteral( "valid" )
                                             : QStringLiteral( "compaction-reason" ) );
    reasonConfig.apiKey = closing ? QByteArray( "shut" ) : QByteArray( "hold" );
    int reasonFailures = 0, reasonEvents = 0, reasonSettled = 0;
    QString reasonFailureCode;
    QObject::connect( &reasonProcess, &PiProcess::failed, [&]( const QString &code, const QString & ) {
      reasonFailureCode = code;
      ++reasonFailures;
    } );
    QObject::connect( &reasonProcess, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
      if ( event.contains( QStringLiteral( "reason" ) ) ) ++reasonEvents;
      if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++reasonSettled;
    } );
    reasonProcess.start( reasonConfig );
    REQUIRE( until( [&] { return reasonProcess.state() == PiProcess::State::Ready || reasonFailures; } ) );
    REQUIRE( reasonFailures == 0 );
    if ( closing )
    {
      reasonProcess.close();
      REQUIRE( until( [&] { return reasonProcess.state() == PiProcess::State::Closed; } ) );
    }
    else
    {
      REQUIRE( reasonProcess.sendPrompt( QStringLiteral( "run-reason" ), QStringLiteral( "fixture" ) ) );
      REQUIRE( until( [&] { return reasonSettled > 0 || reasonFailures; } ) );
    }
    CHECK( reasonEvents == 0 );
    CHECK( reasonFailures == 1 );
    CHECK( reasonFailureCode == QStringLiteral( "protocol_identity_redaction" ) );
    reasonProcess.close();
    REQUIRE( until( [&] { return reasonProcess.state() == PiProcess::State::Closed; } ) );
  }
}

TEST_CASE( "Pi process refuses invalid identity frames and unexpected EOF without replay", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "wrong-session" ), QStringLiteral( "wrong-generation" ), QStringLiteral( "wrong-seq" ),
                                QStringLiteral( "bad-ready" ), QStringLiteral( "malformed" ), QStringLiteral( "huge" ), QStringLiteral( "eof" ), QStringLiteral( "invalid-utf8" ) } )
  {
    INFO( mode.toStdString() );
    PiProcess process;
    int failures = 0;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
    QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { if ( mode == QLatin1String( "invalid-utf8" ) ) process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ); } );
    process.start( files.config( mode ) );
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
    CHECK( failures == 1 );
  }
}

TEST_CASE( "Pi process rejects foreign runs and unknown cancellation calls", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "wrong-run" ), QStringLiteral( "wrong-call" ) } )
  {
    INFO( mode.toStdString() );
    PiProcess process;
    int failures = 0;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
    QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { CHECK( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) ); } );
    QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
      if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "tool.request" ) ) process.cancel();
    } );
    process.start( files.config( mode ) );
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
    CHECK( failures == 1 );
  }
}

TEST_CASE( "Pi process deadlines and destruction bound session cleanup", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "never-ready" ), QStringLiteral( "ignore-close" ) } )
  {
    INFO( mode.toStdString() );
    PiProcess process;
    int failures = 0;
    bool readyReached = false;
    QString failureCode;
    auto config = files.config( mode );
    if ( mode == QLatin1String( "never-ready" ) ) config.readyTimeoutMs = 100;
    config.closeTimeoutMs = 100;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) { ++failures; failureCode = code; } );
    QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { readyReached = true; } );
    process.start( config );
    if ( mode == QLatin1String( "never-ready" ) )
    {
      const bool stopped = until( [&] { return process.state() == PiProcess::State::Closed; } );
      CAPTURE( failureCode.toStdString(), readyReached );
      REQUIRE( stopped );
      CHECK_FALSE( readyReached );
      CHECK( failures == 1 );
      CHECK( failureCode == QStringLiteral( "handshake_timeout" ) );
    }
    else
    {
      const bool started = until( [&] { return readyReached || failures; } );
      CAPTURE( failureCode.toStdString(), readyReached );
      REQUIRE( started );
      REQUIRE( failures == 0 );
      REQUIRE( readyReached );
      REQUIRE( process.state() == PiProcess::State::Ready );
      process.close();
      const bool stopped = until( [&] { return process.state() == PiProcess::State::Closed; }, 5000 );
      CAPTURE( failureCode.toStdString() );
      REQUIRE( stopped );
      CHECK( failures == 1 );
      CHECK( failureCode == QStringLiteral( "shutdown_timeout" ) );
    }
  }
  REQUIRE( QFile::remove( files.marker ) );
  QElapsedTimer destruction;
  destruction.start();
  {
    PiProcess preparing;
    preparing.start( files.config() );
    REQUIRE( preparing.state() == PiProcess::State::Verifying );
  }
  CHECK( destruction.elapsed() < 1500 );
  QCoreApplication::processEvents();
  CHECK_FALSE( QFileInfo::exists( files.marker ) );
}

TEST_CASE( "Pi process cancellation waits for the host result and preparation stays responsive", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  bool requested = false, cancelled = false, settled = false;
  int failures = 0;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    const QString type = event.value( QStringLiteral( "type" ) ).toString();
    if ( type == QLatin1String( "tool.request" ) ) { requested = true; process.cancel(); }
    if ( type == QLatin1String( "tool.cancel" ) )
    {
      cancelled = true;
      CHECK_FALSE( settled );
      CHECK( process.completeTool( QStringLiteral( "run" ), QStringLiteral( "call-1" ), { { QStringLiteral( "status" ), QStringLiteral( "canceled" ) } } ) );
    }
    if ( type == QLatin1String( "settled" ) ) { settled = true; CHECK( event.value( QStringLiteral( "aborted" ) ).toBool() ); }
  } );
  process.start( files.config( QStringLiteral( "cancel-tool" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( failures == 0 );
  REQUIRE( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled || failures; } ) );
  CHECK( requested ); CHECK( cancelled ); CHECK( failures == 0 );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );

  PiProcess preparing;
  bool ticked = false;
  preparing.start( files.config() );
  QTimer::singleShot( 0, &preparing, [&] { ticked = true; preparing.close(); } );
  REQUIRE( until( [&] { return preparing.state() == PiProcess::State::Closed; } ) );
  CHECK( ticked );
}

TEST_CASE( "Pi process cancel outlasts a long host cleanup instead of the close deadline", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  bool settled = false;
  int failures = 0;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { CHECK( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) ); } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    const QString type = event.value( QStringLiteral( "type" ) ).toString();
    if ( type == QLatin1String( "tool.request" ) ) process.cancel();
    else if ( type == QLatin1String( "tool.cancel" ) )
    {
      // #2076: a host tool cleanup that deliberately outlasts the 3 s
      // transport close window must still settle the cancelled run.
      QTimer::singleShot( 4200, &process, [&process] {
        process.completeTool( QStringLiteral( "run" ), QStringLiteral( "call-1" ), { { QStringLiteral( "status" ), QStringLiteral( "canceled" ) } } );
      } );
    }
    else if ( type == QLatin1String( "settled" ) ) settled = true;
  } );
  auto config = files.config( QStringLiteral( "cancel-tool" ) );
  config.cancelTimeoutMs = 20000;
  process.start( config );
  REQUIRE( until( [&] { return settled || failures; } ) );
  CHECK( failures == 0 );
  CHECK( process.state() == PiProcess::State::Ready );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
}

TEST_CASE( "Pi process cancel fails closed on its own bounded deadline when cleanup hangs", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0;
  QString failureCode;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) { ++failures; failureCode = code; } );
  QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { CHECK( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) ); } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "tool.request" ) ) process.cancel();
  } );
  auto config = files.config( QStringLiteral( "tool" ) );
  config.cancelTimeoutMs = 200;
  process.start( config );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CAPTURE( failureCode.toStdString() );
  CHECK( failures == 1 );
  CHECK( failureCode == QStringLiteral( "cancel_timeout" ) );
}

TEST_CASE( "Pi process close in the Starting window completes cleanly with or without the late ready", "[agent][pi][process]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "late-ready" ), QStringLiteral( "never-ready" ) } )
  {
    INFO( mode.toStdString() );
    QStringList states;
    QElapsedTimer preparation;
    preparation.start();
    PiProcess process;
    int failures = 0;
    QString failureCode;
    QObject::connect( &process, &PiProcess::stateChanged, [&]( PiProcess::State state ) {
      states.append( QStringLiteral( "%1@%2ms" ).arg( static_cast<int>( state ) ).arg( preparation.elapsed() ) );
    } );
    bool readyEmitted = false;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) { ++failures; failureCode = code; } );
    QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject & ) { readyEmitted = true; } );
    auto config = files.config( mode );
    // Windows process creation can hold the event pump beyond 30 seconds.
    // Keep the normal cold-start budget: this case tests close in Starting,
    // while the dedicated deadline cases test handshake timeout separately.
    process.start( config );
    const bool reachedStarting = until( [&] { return process.state() == PiProcess::State::Starting; } );
    CAPTURE( reachedStarting, static_cast<int>( process.state() ), failures, failureCode.toStdString(),
             readyEmitted, preparation.elapsed(), states.join( ',' ).toStdString(),
             QFileInfo::exists( files.marker ), config.verifyTimeoutMs, config.readyTimeoutMs );
    REQUIRE( reachedStarting );
    process.close();
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; }, 20000 ) );
    CAPTURE( failureCode.toStdString() );
    CHECK( failures == 0 );
    CHECK_FALSE( readyEmitted );
  }
}

TEST_CASE( "Pi process verifies and launches the complete installed SDK without a model request", "[agent][pi][process][installed]" )
{
  application();
  const QString prefix = qEnvironmentVariable( "SICNU_TEST_PI_PRODUCT_PREFIX" );
  if ( prefix.isEmpty() ) SKIP( "Requires SICNU_TEST_PI_PRODUCT_PREFIX containing the complete prepared SDK and product runtime" );
  REQUIRE( QDir::isAbsolutePath( prefix ) );
  const QByteArray receipt = bytes( QDir( prefix ).filePath( QStringLiteral( "share/sicnu-geo-rs/pi-runtime.json" ) ) );
  const auto sdk = QJsonDocument::fromJson( receipt ).object();
  REQUIRE( sdk.value( QStringLiteral( "node_version" ) ).toString() == QStringLiteral( "24.22.3" ) );
  REQUIRE( sdk.value( QStringLiteral( "pi_version" ) ).toString() == QStringLiteral( "1.10.0" ) );
  REQUIRE( sdk.value( QStringLiteral( "files" ) ).toArray().size() > 10000 );

  PiProcess::Config config;
  config.prefixPath = prefix;
  config.sessionId = QStringLiteral( "installed-sdk-startup-oracle" );
  config.generation = QStringLiteral( "installed-sdk-generation" );
  config.toolRevision = QStringLiteral( "installed-empty-catalog-v1" );
  config.apiKey = QByteArray( "offline-fixture-key-not-a-real-credential" );
  config.profile = { { QStringLiteral( "baseUrl" ), QStringLiteral( "https://model.invalid/v1" ) },
    { QStringLiteral( "model" ), QStringLiteral( "offline-startup-fixture" ) },
    { QStringLiteral( "contextWindow" ), 32768 }, { QStringLiteral( "maxTokens" ), 4096 } };
  config.systemPrompt = QStringLiteral( "Offline startup oracle. No prompt or model request is submitted." );
  // No receipt or payload is rewritten: this exercises production verification,
  // Qt-owned launch/containment, and the actual SDK's private initialization.
  PiProcess process;
  QJsonObject handshake;
  QString failureCode;
  int failures = 0, toolRequests = 0;
  bool closedEvent = false;
  QObject::connect( &process, &PiProcess::ready, [&]( const QJsonObject &event ) { handshake = event; } );
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &code, const QString & ) { ++failures; failureCode = code; } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    const QString type = event.value( QStringLiteral( "type" ) ).toString();
    if ( type == QLatin1String( "tool.request" ) ) ++toolRequests;
    if ( type == QLatin1String( "closed" ) ) closedEvent = true;
  } );
  process.start( config );
  const bool reachedHandshake = until( [&] { return !handshake.isEmpty() || process.state() == PiProcess::State::Closed; },
    config.verifyTimeoutMs + config.readyTimeoutMs + 1000 );
  INFO( failureCode.toStdString() );
  REQUIRE( reachedHandshake );
  REQUIRE( failures == 0 );
  REQUIRE( process.state() == PiProcess::State::Ready );
  CHECK( handshake.value( QStringLiteral( "nodeVersion" ) ).toString() == QStringLiteral( "24.22.3" ) );
  CHECK( handshake.value( QStringLiteral( "piVersion" ) ).toString() == QStringLiteral( "1.10.0" ) );
  CHECK( handshake.value( QStringLiteral( "sdkReceiptSha256" ) ).toString() == hash( receipt ) );
  CHECK( handshake.value( QStringLiteral( "toolRevision" ) ).toString() == config.toolRevision );
  CHECK( toolRequests == 0 );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; }, 10000 ) );
  CHECK( failures == 0 );
  CHECK( closedEvent );
  CHECK( toolRequests == 0 );
}

TEST_CASE( "Pi checkpoints require completed runs and block prompts until the correlated reply", "[agent][pi][process][checkpoint]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0, settled = 0, toolRequests = 0, captures = 0, captureFailures = 0;
  QJsonObject checkpoint;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "tool.request" ) ) ++toolRequests;
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++settled;
  } );
  QObject::connect( &process, &PiProcess::checkpointReady, [&]( const QString &run, const QString &id, const QJsonObject &value ) {
    ++captures;
    CHECK( run == QStringLiteral( "run-1" ) );
    CHECK( id == QStringLiteral( "capture-1" ) );
    checkpoint = value;
  } );
  QObject::connect( &process, &PiProcess::checkpointFailed, [&]( const QString &, const QString &, const QString & ) { ++captureFailures; } );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "idle" ) ) );
  process.start( checkpointConfig( files, QStringLiteral( "tool" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( failures == 0 );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "before-prompt" ) ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-1" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return toolRequests == 1 || failures; } ) );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "pending-tool" ) ) );
  CHECK_FALSE( process.completeTool( QStringLiteral( "old-run" ), QStringLiteral( "call-1" ), {} ) );
  CHECK_FALSE( process.completeTool( QStringLiteral( "run-1" ), QStringLiteral( "old-call" ), {} ) );
  REQUIRE( process.completeTool( QStringLiteral( "run-1" ), QStringLiteral( "call-1" ), {} ) );
  REQUIRE( until( [&] { return settled == 1 || failures; } ) );
  REQUIRE( failures == 0 );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "old-run" ), QStringLiteral( "stale-run" ) ) );
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "capture-1" ) ) );
  CHECK_FALSE( process.sendPrompt( QStringLiteral( "run-2" ), QStringLiteral( "blocked" ) ) );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "capture-2" ) ) );
  CHECK_FALSE( process.completeTool( QStringLiteral( "run-1" ), QStringLiteral( "call-1" ), {} ) );
  REQUIRE( until( [&] { return captures == 1 || failures; } ) );
  CHECK( checkpoint.value( QStringLiteral( "fixtureCheckpointId" ) ) == QStringLiteral( "capture-1" ) );
  CHECK( captureFailures == 0 );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "capture-1" ) ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-2" ), QStringLiteral( "after capture" ) ) );
  REQUIRE( until( [&] { return toolRequests == 2 || failures; } ) );
  REQUIRE( process.completeTool( QStringLiteral( "run-2" ), QStringLiteral( "call-1" ), {} ) );
  REQUIRE( until( [&] { return settled == 2 || failures; } ) );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "old-completion" ) ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CHECK( failures == 0 );
}

TEST_CASE( "A checkpoint failure is correlated and does not replay or close the conversation", "[agent][pi][process][checkpoint]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0, settled = 0, captureFailures = 0;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++settled;
  } );
  QObject::connect( &process, &PiProcess::checkpointFailed, [&]( const QString &run, const QString &id, const QString &code ) {
    ++captureFailures;
    CHECK( run == QStringLiteral( "run-1" ) );
    CHECK( id == QStringLiteral( "capture-1" ) );
    CHECK( code == QStringLiteral( "CHECKPOINT_REDACTION_FAILED" ) );
  } );
  process.start( checkpointConfig( files, QStringLiteral( "checkpoint-failed" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-1" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled == 1 || failures; } ) );
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "capture-1" ) ) );
  REQUIRE( until( [&] { return captureFailures == 1 || failures; } ) );
  CHECK( process.state() == PiProcess::State::Ready );
  CHECK( settled == 1 );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-2" ), QStringLiteral( "explicit next prompt" ) ) );
  REQUIRE( until( [&] { return settled == 2 || failures; } ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CHECK( failures == 0 );
}

TEST_CASE( "Checkpoint replies retain strict sequence identity schema and size validation", "[agent][pi][process][checkpoint]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "checkpoint-wrong-run" ), QStringLiteral( "checkpoint-wrong-id" ),
          QStringLiteral( "checkpoint-wrong-seq" ), QStringLiteral( "checkpoint-extra-field" ),
          QStringLiteral( "checkpoint-huge" ), QStringLiteral( "checkpoint-secret-key" ) } )
  {
    INFO( mode.toStdString() );
    PiProcess process;
    int failures = 0, captures = 0;
    bool settled = false;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
    QObject::connect( &process, &PiProcess::checkpointReady, [&]( const QString &, const QString &, const QJsonObject & ) { ++captures; } );
    QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
      if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) settled = true;
    } );
    process.start( checkpointConfig( files, mode ) );
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
    REQUIRE( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) );
    REQUIRE( until( [&] { return settled || failures; } ) );
    REQUIRE( process.requestCheckpoint( QStringLiteral( "run" ), QStringLiteral( "capture" ) ) );
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
    CHECK( failures == 1 );
    CHECK( captures == 0 );
  }
}

TEST_CASE( "Checkpoint timeout clears its pending request and ignores only the correlated late reply", "[agent][pi][process][checkpoint]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0, settled = 0;
  QStringList failedIds, capturedIds;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) ++settled;
  } );
  QObject::connect( &process, &PiProcess::checkpointFailed, [&]( const QString &run, const QString &id, const QString &code ) {
    CHECK( run == QStringLiteral( "run-1" ) );
    CHECK( code == QStringLiteral( "CHECKPOINT_TIMEOUT" ) );
    failedIds.append( id );
  } );
  QObject::connect( &process, &PiProcess::checkpointReady, [&]( const QString &run, const QString &id, const QJsonObject & ) {
    CHECK( run == QStringLiteral( "run-2" ) );
    capturedIds.append( id );
  } );
  process.start( checkpointConfig( files, QStringLiteral( "checkpoint-timeout" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-1" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled == 1 || failures; } ) );
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run-1" ), QStringLiteral( "expired" ) ) );
  REQUIRE( until( [&] { return !failedIds.isEmpty() || failures; }, 20000 ) );
  CHECK( failedIds == QStringList{ QStringLiteral( "expired" ) } );
  CHECK( capturedIds.isEmpty() );
  CHECK( settled == 1 );
  REQUIRE( process.state() == PiProcess::State::Ready );
  REQUIRE( process.sendPrompt( QStringLiteral( "run-2" ), QStringLiteral( "explicit after timeout" ) ) );
  REQUIRE( until( [&] { return settled == 2 || failures; } ) );
  REQUIRE( until( [&] { return bytes( files.marker ).contains( "late checkpoint reply sent" ) || failures; }, 12000 ) );
  // The fresh reply is queued after the late one on the same pipe. Receiving
  // it proves that the old reply was consumed without delivery or replay.
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run-2" ), QStringLiteral( "fresh" ) ) );
  REQUIRE( until( [&] { return !capturedIds.isEmpty() || failures; } ) );
  CHECK( capturedIds == QStringList{ QStringLiteral( "fresh" ) } );
  CHECK( failedIds.size() == 1 );
  CHECK( settled == 2 );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CHECK( failures == 0 );
}

TEST_CASE( "Closing a pending checkpoint produces one failure and clears admission", "[agent][pi][process][checkpoint]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  PiProcess process;
  int failures = 0, captureFailures = 0, captures = 0;
  bool settled = false;
  QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
  QObject::connect( &process, &PiProcess::checkpointReady, [&]( const QString &, const QString &, const QJsonObject & ) { ++captures; } );
  QObject::connect( &process, &PiProcess::checkpointFailed, [&]( const QString &run, const QString &id, const QString &code ) {
    ++captureFailures;
    CHECK( run == QStringLiteral( "run" ) );
    CHECK( id == QStringLiteral( "closing" ) );
    CHECK( code == QStringLiteral( "CHECKPOINT_SESSION_CLOSED" ) );
  } );
  QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
    if ( event.value( QStringLiteral( "type" ) ) == QLatin1String( "settled" ) ) settled = true;
  } );
  process.start( checkpointConfig( files, QStringLiteral( "checkpoint-close" ) ) );
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
  REQUIRE( process.sendPrompt( QStringLiteral( "run" ), QStringLiteral( "fixture" ) ) );
  REQUIRE( until( [&] { return settled || failures; } ) );
  REQUIRE( process.requestCheckpoint( QStringLiteral( "run" ), QStringLiteral( "closing" ) ) );
  CHECK_FALSE( process.sendPrompt( QStringLiteral( "blocked" ), QStringLiteral( "fixture" ) ) );
  process.close();
  REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  CHECK( captureFailures == 1 );
  CHECK( captures == 0 );
  CHECK( failures == 0 );
  CHECK_FALSE( process.requestCheckpoint( QStringLiteral( "run" ), QStringLiteral( "after-close" ) ) );
}


TEST_CASE( "Pi process validates payload-free model request observations with normal run identity",
           "[agent][pi][process][metrics]" )
{
  application();
  if ( !nodeAvailable() ) SKIP( "Requires pinned SICNU_TEST_PI_NODE" );
  Prefix files;
  for ( const QString &mode : { QStringLiteral( "metrics-observation" ), QStringLiteral( "metrics-extra" ), QStringLiteral( "metrics-foreign" ),
                                QStringLiteral( "metrics-usage-extra" ), QStringLiteral( "metrics-usage-unknown" ) } )
  {
    INFO( mode.toStdString() );
    PiProcess process;
    int requests = 0, reports = 0, terminal = 0, failures = 0;
    QJsonObject lastUsageFrame;
    QObject::connect( &process, &PiProcess::failed, [&]( const QString &, const QString & ) { ++failures; } );
    QObject::connect( &process, &PiProcess::eventReceived, [&]( const QJsonObject &event ) {
      const QString type = event.value( QStringLiteral( "type" ) ).toString();
      if ( type == QLatin1String( "model.request" ) ) { ++requests; CHECK( event.size() == 6 ); }
      if ( type == QLatin1String( "usage" ) ) { ++reports; lastUsageFrame = event; }
      if ( type == QLatin1String( "settled" ) ) ++terminal;
    } );
    process.start( files.config( mode ) );
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Ready || failures; } ) );
    REQUIRE( failures == 0 );
    REQUIRE( process.sendPrompt( QStringLiteral( "metrics-run" ), QStringLiteral( "fixture" ) ) );
    REQUIRE( until( [&] { return terminal || failures; } ) );
    if ( mode == QLatin1String( "metrics-observation" ) )
    {
      CHECK( requests == 1 ); CHECK( reports == 1 ); CHECK( terminal == 1 ); CHECK( failures == 0 );
      CHECK_FALSE( lastUsageFrame.contains( QStringLiteral( "extraUsage" ) ) );
    }
    else if ( mode == QLatin1String( "metrics-usage-extra" ) )
    {
      // The optional pi.appendUsage() field passes the strict schema: the
      // zero delta carries the extra record isolated from the cumulative totals.
      CHECK( requests == 1 ); CHECK( reports == 1 ); CHECK( terminal == 1 ); CHECK( failures == 0 );
      CHECK( lastUsageFrame.value( QStringLiteral( "usage" ) ).toObject().value( QStringLiteral( "totalTokens" ) ).toInt() == 0 );
      CHECK( lastUsageFrame.value( QStringLiteral( "extraUsage" ) ).toObject().value( QStringLiteral( "usage" ) ).toObject().value( QStringLiteral( "totalTokens" ) ).toInt() == 7 );
    }
    else if ( mode == QLatin1String( "metrics-usage-unknown" ) )
    {
      // The valid model.request observation passes; the poisoned usage frame
      // rejects the whole run: no usage report, no settle, exactly one failure.
      CHECK( requests == 1 ); CHECK( reports == 0 ); CHECK( terminal == 0 ); CHECK( failures == 1 );
    }
    else
    {
      // metrics-extra / metrics-foreign: the poisoned model.request itself is
      // rejected before any observation is forwarded.
      CHECK( requests == 0 ); CHECK( reports == 0 ); CHECK( terminal == 0 ); CHECK( failures == 1 );
    }
    process.close();
    REQUIRE( until( [&] { return process.state() == PiProcess::State::Closed; } ) );
  }
}
