// crash_record.cpp — implementation of the crash record contract (see
// crash_record.h). The crash-path section is deliberately primitive:
// fixed buffers, snprintf, clock_gettime, open/write/close only.
#include "platform/jsonio.h"
#include "platform/portable.h"
#include "crash_record.h"

#include "autosave_store.h" // writeFileSyncAtomic + session file helpers

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <unistd.h>

#if defined( _WIN32 )
#include <io.h>
#include <windows.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#endif

namespace sicnu::app::session
{
namespace
{

constexpr const char *kCrashRecordFile = "crash-record.json";
constexpr const char *kCrashRecordArchiveFile = "crash-record-last.json";
constexpr const char *kSessionLiveFile = "session-live.json";

// Payload budget: the live fragment is bounded at build time (≤ 20 entries
// each, short strings); the double buffer reserves a generous ceiling so a
// hostile/oversized payload can never overflow the handler's composition.
constexpr size_t kLivePayloadBytes = 32 * 1024;
constexpr size_t kSessionDirBytes = 1024;
constexpr size_t kBuildIdBytes = 128;

// ── Fixed storage the signal handler may read ─────────────────────────────
// Filled once by installSignalHandlers and never reallocated afterwards.
char g_sessionDir[ kSessionDirBytes ];
char g_buildId[ kBuildIdBytes ];

// Double-buffered live payload: the event loop writes the INACTIVE buffer,
// then flips the index. The handler reads only the buffer the current index
// names — a crash mid-publish leaves the previous complete payload visible.
char g_payload[ 2 ][ kLivePayloadBytes ];
std::atomic<unsigned> g_payloadIndex{ 0 };

#if !defined( _WIN32 )
// Alternate signal stack: a SIGSEGV caused by stack exhaustion has no usable
// stack left for the handler; SA_ONSTACK only helps when sigaltstack is
// registered (fixed-size buffer — SIGSTKSZ is not a constant on all glibc).
constexpr size_t kAltStackBytes = 64 * 1024;
char g_altStack[ kAltStackBytes ];
#endif

#if defined( _WIN32 )
/// open/write/close portability shim for the crash-path writer (the POSIX
/// lane is the tested one; this keeps the Windows filter compilable and
/// behaviorally identical at the syscall level).
int crashOpen( const char *path )
{
  // #2839: the path contract is UTF-8 — the narrow CRT open decodes through
  // the ANSI code page, so a Chinese session directory read as missing.
  return ::_wopen( sicnu::portable::wideFromUtf8( path ).c_str(),
                   _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0644 );
}
void crashClose( int fd ) { ::_close( fd ); }
int crashWrite( int fd, const char *data, unsigned len ) { return ::_write( fd, data, len ); }
#else
int crashOpen( const char *path )
{
  return ::open( path, O_WRONLY | O_CREAT | O_TRUNC, 0644 );
}
void crashClose( int fd ) { ::close( fd ); }
int crashWrite( int fd, const char *data, size_t len )
{
  return ::write( fd, data, len );
}
#endif

/// Shared fixed-buffer writer (signal handler + writeCrashRecordSync) is
/// defined at the crash-path section below, file-local, so the extern "C"
/// handler needs no class access.

bool fileExists( const std::string &path )
{
  std::error_code ec;
  return std::filesystem::is_regular_file( sicnu::portable::pathFromUtf8( path ), ec ) && !ec;
}

std::string readFileOrEmpty( const std::string &path )
{
  // Bounded read (X-IO-01-F02): the session markers are small by contract,
  // and an oversized or unreadable file must degrade to the empty-content
  // path — never slurp unbounded bytes into the startup recovery chain.
  std::string out;
  std::string error;
  if ( !sicnu::jsonio::readFileBounded( path, out, &error ) )
    return std::string();
  return out;
}

std::string joinPath( const std::string &dir, const char *fileName )
{
  if ( dir.empty() )
    return std::string();
  if ( dir.back() == '/' || dir.back() == '\\' )
    return dir + fileName;
  return dir + "/" + fileName;
}

} // namespace

long long crashRecordNowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::system_clock::now().time_since_epoch() )
    .count();
}

const char *CrashRecord::crashRecordFileName()
{
  return kCrashRecordFile;
}

const char *CrashRecord::sessionLiveFileName()
{
  return kSessionLiveFile;
}

bool CrashRecord::armSession( const std::string &sessionDir, const std::string &buildId,
                              long long startedAtMs )
{
  if ( sessionDir.empty() )
    return false;
  // Preserve the previous session's currentProjectPath when re-arming over
  // an unarchived marker: the recovery flow reads it even if a caller arms
  // before triaging (defense in depth for review #2 F-01).
  Json::Value root;
  const std::string existing =
    readFileOrEmpty( joinPath( sessionDir, kSessionLiveFile ) );
  if ( !existing.empty() )
  {
    std::string errors;
    sicnu::jsonio::parseBounded( existing, root, &errors );
  }
  if ( !root.isObject() )
    root = Json::Value( Json::objectValue );
  root[ "schema" ] = kLiveSchema;
  root[ "pid" ] = static_cast<Json::Int64>( ::getpid() );
  root[ "buildId" ] = buildId;
  root[ "startedAtMs" ] = static_cast<Json::Int64>( startedAtMs );
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  return writeFileSyncAtomic( joinPath( sessionDir, kSessionLiveFile ),
                              Json::writeString( builder, root ) );
}

bool CrashRecord::markCleanExit( const std::string &sessionDir )
{
  if ( sessionDir.empty() )
    return false;
  bool clean = true;
  for ( const char *name : { kSessionLiveFile, kCrashRecordFile } )
  {
    // ENOENT-equivalent semantics of the old unlink check: filesystem remove
    // reports "missing" as a non-error false, so any error_code IS a real
    // failure (the Windows-wide boundary rides pathFromUtf8, #2839).
    std::error_code rmEc;
    std::filesystem::remove( sicnu::portable::pathFromUtf8( joinPath( sessionDir, name ) ), rmEc );
    if ( rmEc )
      clean = false;
  }
  return clean;
}

CrashRecord::StartupDetection CrashRecord::detectAtStartup( const std::string &sessionDir )
{
  StartupDetection result;
  if ( sessionDir.empty() )
  {
    result.state = StartupState::Clean;
    result.error = "session directory unavailable";
    return result;
  }
  // The interrupted session's open project — read opportunistically from
  // whatever liveness marker survived.
  {
    const std::string liveBytes =
      readFileOrEmpty( joinPath( sessionDir, kSessionLiveFile ) );
    if ( !liveBytes.empty() )
    {
      Json::Value live;
      std::string errors;
      if ( sicnu::jsonio::parseBounded( liveBytes, live, &errors ) && live.isObject() &&
           live[ "currentProjectPath" ].isString() )
        result.liveProjectPath = live[ "currentProjectPath" ].asString();
    }
  }
  const std::string crashPath = joinPath( sessionDir, kCrashRecordFile );
  if ( fileExists( crashPath ) )
  {
    result.state = StartupState::Crashed;
    result.crashRecordJson = readFileOrEmpty( crashPath );
    return result;
  }
  if ( fileExists( joinPath( sessionDir, kSessionLiveFile ) ) )
  {
    // Liveness marker without a crash record: SIGKILL / power loss / a
    // fail-closed _Exit — no handler ran, no signal name is known.
    result.state = StartupState::Unclean;
    return result;
  }
  result.state = StartupState::Clean;
  return result;
}

bool CrashRecord::updateSessionProject( const std::string &sessionDir,
                                        const std::string &projectPath )
{
  const std::string livePath = joinPath( sessionDir, kSessionLiveFile );
  if ( livePath.empty() )
    return false;
  Json::Value root;
  // Preserve the armed identity when the marker already exists.
  const std::string existing = readFileOrEmpty( livePath );
  if ( !existing.empty() )
  {
    std::string errors;
    sicnu::jsonio::parseBounded( existing, root, &errors );
  }
  if ( !root.isObject() )
  {
    root = Json::Value( Json::objectValue );
    root[ "schema" ] = kLiveSchema;
    root[ "pid" ] = static_cast<Json::Int64>( ::getpid() );
    root[ "buildId" ] = g_buildId;
    root[ "startedAtMs" ] = static_cast<Json::Int64>( crashRecordNowMs() );
  }
  root[ "currentProjectPath" ] = projectPath;
  Json::StreamWriterBuilder outBuilder;
  outBuilder[ "indentation" ] = "";
  return writeFileSyncAtomic( livePath, Json::writeString( outBuilder, root ) );
}

bool CrashRecord::archiveCrashRecord( const std::string &sessionDir )
{
  if ( sessionDir.empty() )
    return false;
  const std::string crashPath = joinPath( sessionDir, kCrashRecordFile );
  const std::string archivePath = joinPath( sessionDir, kCrashRecordArchiveFile );
#if defined( _WIN32 )
  // std::filesystem::rename does not overwrite on Windows — drop the old
  // archive first (the newest crash replaces it, review F-18).
  {
    std::error_code archiveRmEc;
    std::filesystem::remove( sicnu::portable::pathFromUtf8( archivePath ), archiveRmEc );
  }
#endif
  std::error_code ec;
  std::filesystem::rename( sicnu::portable::pathFromUtf8( crashPath ), sicnu::portable::pathFromUtf8( archivePath ), ec );
  if ( ec && std::filesystem::exists( sicnu::portable::pathFromUtf8( crashPath ) ) )
    return false;
  // main() detects, then armSession() overwrites session-live.json with THIS
  // process before the recovery dialog archives. Deleting that file disarms
  // the running session. Only a marker that still belongs to the crashed
  // process (different pid, or unreadable) is stale.
  {
    const std::string livePath = joinPath( sessionDir, kSessionLiveFile );
    bool dropLive = true;
    const std::string liveBytes = readFileOrEmpty( livePath );
    if ( !liveBytes.empty() )
    {
      Json::Value live;
      std::string errors;
      if ( sicnu::jsonio::parseBounded( liveBytes, live, &errors ) && live.isObject() )
      {
        const Json::Value &pid = live[ "pid" ];
        const bool integralPid = pid.isInt() || pid.isUInt() || pid.isInt64() || pid.isUInt64();
        if ( integralPid && pid.asInt64() == static_cast<Json::Int64>( ::getpid() ) )
          dropLive = false;
      }
    }
    if ( dropLive )
    {
      std::error_code liveRmEc;
      std::filesystem::remove( sicnu::portable::pathFromUtf8( livePath ), liveRmEc );
    }
  }
  return !fileExists( crashPath );
}

std::string CrashRecord::buildLivePayload( const std::vector<CrashRecordEntry> &notifications,
                                           const std::vector<CrashTaskEntry> &tasks )
{
  // The fragment is embedded VERBATIM between the handler's record header
  // (ending in a comma) and its closing brace, so it must carry the object's
  // INNER members — no enclosing braces of its own.
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  builder[ "commentStyle" ] = "None";

  Json::Value notes( Json::arrayValue );
  const size_t noteCount =
    notifications.size() > static_cast<size_t>( kMaxNotifications )
      ? static_cast<size_t>( kMaxNotifications )
      : notifications.size();
  for ( size_t i = 0; i < noteCount; ++i )
  {
    Json::Value item( Json::objectValue );
    item[ "severity" ] = notifications[ i ].severity;
    item[ "title" ] = notifications[ i ].title;
    item[ "detail" ] = notifications[ i ].detail;
    item[ "atMs" ] = static_cast<Json::Int64>( notifications[ i ].atMs );
    notes.append( item );
  }

  Json::Value taskArray( Json::arrayValue );
  const size_t taskCount = tasks.size() > static_cast<size_t>( kMaxTasks )
                             ? static_cast<size_t>( kMaxTasks )
                             : tasks.size();
  for ( size_t i = 0; i < taskCount; ++i )
  {
    Json::Value item( Json::objectValue );
    item[ "name" ] = tasks[ i ].name;
    item[ "status" ] = tasks[ i ].status;
    item[ "startMs" ] = static_cast<Json::Int64>( tasks[ i ].startMs );
    taskArray.append( item );
  }

  // UI3-02-F15: the payload must stay a VALID JSON fragment. A raw byte
  // clamp cut mid-token and left the live record unparseable — the recovery
  // reader then discarded the recent notifications and task diagnostics
  // entirely. Shrink by dropping ENTRIES (oldest appended last, so resize
  // drops the tail) and, in the limit of one giant string field, fall back
  // to a minimal valid document with an explicit truncation marker.
  const auto assemble = [ & ]() {
    std::string out;
    out.reserve( 64 );
    out += "\"notifications\":";
    out += Json::writeString( builder, notes );
    out += ",\"tasks\":";
    out += Json::writeString( builder, taskArray );
    return out;
  };
  std::string bytes = assemble();
  const Json::ArrayIndex originalNotes = notes.size();
  const Json::ArrayIndex originalTasks = taskArray.size();
  while ( bytes.size() >= kLivePayloadBytes && notes.size() > 0 )
  {
    notes.resize( notes.size() - 1 );
    bytes = assemble();
  }
  while ( bytes.size() >= kLivePayloadBytes && taskArray.size() > 0 )
  {
    taskArray.resize( taskArray.size() - 1 );
    bytes = assemble();
  }
  // Honesty: an empty list after shrinking must not read as "there were no
  // notifications". Whenever entries were dropped the fragment carries the
  // marker; if even the marker no longer fits, the minimal document does.
  static constexpr char kTruncatedTag[] = ",\"truncated\":true";
  if ( notes.size() < originalNotes || taskArray.size() < originalTasks )
  {
    if ( bytes.size() + sizeof( kTruncatedTag ) - 1 < kLivePayloadBytes )
      bytes += kTruncatedTag;
    else
      bytes = "\"notifications\":[],\"tasks\":[],\"truncated\":true";
  }
  return bytes;
}

void CrashRecord::publishLivePayload( const std::string &payloadJsonFragment )
{
  const unsigned inactive = g_payloadIndex.load( std::memory_order_relaxed ) ^ 1u;
  if ( payloadJsonFragment.size() < kLivePayloadBytes )
  {
    std::memcpy( g_payload[ inactive ], payloadJsonFragment.data(),
                 payloadJsonFragment.size() );
    g_payload[ inactive ][ payloadJsonFragment.size() ] = '\0';
  }
  else
  {
    // UI3-02-F15: never a raw clamp at this seam either — a caller that
    // publishes an oversized fragment without the builder used to land a
    // mid-token cut here, making the live record unparseable. Publish the
    // minimal valid document with the explicit truncation marker instead.
    static constexpr char kTruncated[] =
      "\"notifications\":[],\"tasks\":[],\"truncated\":true";
    static_assert( sizeof( kTruncated ) <= kLivePayloadBytes,
                   "truncated fallback must fit the live payload slot" );
    std::memcpy( g_payload[ inactive ], kTruncated, sizeof( kTruncated ) );
  }
  g_payloadIndex.store( inactive, std::memory_order_release );
}

CrashRecordData CrashRecord::parseCrashRecord( const std::string &bytes )
{
  CrashRecordData data;
  if ( bytes.empty() )
  {
    data.error = "crash record is empty";
    return data;
  }
  Json::Value root;
  std::string errors;
  if ( !sicnu::jsonio::parseBounded( bytes, root, &errors ) || !root.isObject() )
  {
    // The record EXISTS but was torn or foreign: the crash still happened,
    // so the detection stands with whatever fields survived.
    data.error = "crash record unparsable" + ( errors.empty() ? std::string() : ": " + errors );
    return data;
  }
  const Json::Value &schema = root[ "schema" ];
  if ( !schema.isString() || schema.asString() != kCrashSchema )
  {
    data.error = "unsupported crash record schema";
    return data;
  }
  data.valid = true;
  data.buildId = root[ "buildId" ].isString() ? root[ "buildId" ].asString() : std::string();
  data.signal = root[ "signal" ].isString() ? root[ "signal" ].asString() : std::string();
  data.crashedAtMs = root[ "crashedAtMs" ].isInt64() ? root[ "crashedAtMs" ].asInt64() : 0;
  data.notifications = root[ "notifications" ];
  data.tasks = root[ "tasks" ];
  return data;
}

CrashRecordData CrashRecord::readCrashRecord( const std::string &sessionDir )
{
  return parseCrashRecord( readFileOrEmpty( joinPath( sessionDir, kCrashRecordFile ) ) );
}

// ── Crash path ──────────────────────────────────────────────────────────────

namespace
{

/// Shared fixed-buffer writer (signal handler + writeCrashRecordSync).
/// File-local so the extern "C" handler needs no class access.
bool composeAndWrite( const char *sessionDir, const char *buildId,
                      const char *signal, long long crashedAtMs )
{
  // ASYNC-SIGNAL-SAFE: snprintf + open + write + close only. No malloc (the
  // pre-serialized payload is copied verbatim from the fixed buffer), no Qt,
  // no locks. A failure here is swallowed by contract (GOAL default 2: the
  // crash path must never raise).
  char path[ kSessionDirBytes + 32 ];
  if ( std::snprintf( path, sizeof( path ), "%s/%s", sessionDir, kCrashRecordFile ) < 0 )
    return false;

  const unsigned index = g_payloadIndex.load( std::memory_order_acquire );
  const char *payload = g_payload[ index ];

  char header[ 512 ];
  const int headerLen = std::snprintf(
    header, sizeof( header ),
    "{\"schema\":\"%s\",\"buildId\":\"%s\",\"signal\":\"%s\",\"crashedAtMs\":%lld,"
    "\"pid\":%ld,",
    CrashRecord::kCrashSchema, buildId, signal, static_cast<long long>( crashedAtMs ),
    static_cast<long>( ::getpid() ) );
  if ( headerLen <= 0 || static_cast<size_t>( headerLen ) >= sizeof( header ) )
    return false;

  static const char *tail = "}";
  constexpr size_t tailLen = 1;
  const size_t payloadLen = std::strlen( payload );

  const int fd = crashOpen( path );
  if ( fd < 0 )
    return false;

  const bool ok = [ & ] {
    auto writeAll = [ & ]( const char *data, size_t len ) -> bool {
      size_t off = 0;
      while ( off < len )
      {
        const int n = crashWrite( fd, data + off, len - off );
        if ( n < 0 )
        {
          if ( errno == EINTR )
            continue;
          return false;
        }
        off += static_cast<size_t>( n );
      }
      return true;
    };
    if ( !writeAll( header, static_cast<size_t>( headerLen ) ) )
      return false;
    if ( payloadLen > 0 && !writeAll( payload, payloadLen ) )
      return false;
    return writeAll( tail, tailLen );
  }();

  crashClose( fd );
  return ok;
}

} // namespace

#if defined( _WIN32 )

LONG WINAPI sicnuUnhandledExceptionFilter( EXCEPTION_POINTERS *info )
{
  char signalName[ 32 ];
  std::snprintf( signalName, sizeof( signalName ), "SEH:0x%08lX",
                 info && info->ExceptionRecord
                   ? static_cast<unsigned long>( info->ExceptionRecord->ExceptionCode )
                   : 0ul );
  FILETIME ft;
  GetSystemTimeAsFileTime( &ft );
  const long long nowMs =
    ( ( static_cast<long long>( ft.dwHighDateTime ) << 32 ) |
      static_cast<long long>( ft.dwLowDateTime ) ) /
      10000LL -
    11644473600000LL; // 1601-01-01 → epoch ms.
  // Swallow every failure: the crash path must not raise (GOAL default 2).
  composeAndWrite( g_sessionDir, g_buildId, signalName, nowMs );
  return EXCEPTION_EXECUTE_HANDLER;
}

bool CrashRecord::installSignalHandlers( const std::string &sessionDir,
                                         const std::string &buildId )
{
  if ( sessionDir.empty() || sessionDir.size() >= kSessionDirBytes )
    return false;
  if ( buildId.size() >= kBuildIdBytes )
    return false;
  std::snprintf( g_sessionDir, sizeof( g_sessionDir ), "%s", sessionDir.c_str() );
  std::snprintf( g_buildId, sizeof( g_buildId ), "%s", buildId.c_str() );
  // Seed an EMPTY valid payload: a crash before the first event-loop refresh
  // must still produce well-formed JSON (no bare trailing comma). POSIX does
  // the same; an unseeded buffer is "" and the handler writes `"pid":N,}`.
  publishLivePayload( buildLivePayload( {}, {} ) );
  ::SetUnhandledExceptionFilter( &sicnuUnhandledExceptionFilter );
  return true;
}

bool CrashRecord::writeCrashRecordSync( const std::string &sessionDir,
                                        const std::string &buildId,
                                        const std::string &signal, long long crashedAtMs )
{
  if ( sessionDir.empty() || sessionDir.size() >= kSessionDirBytes )
    return false;
  if ( buildId.size() >= kBuildIdBytes )
    return false;
  char dirCopy[ kSessionDirBytes ];
  char idCopy[ kBuildIdBytes ];
  std::snprintf( dirCopy, sizeof( dirCopy ), "%s", sessionDir.c_str() );
  std::snprintf( idCopy, sizeof( idCopy ), "%s", buildId.c_str() );
  return composeAndWrite( dirCopy, idCopy, signal.c_str(), crashedAtMs );
}

#else // POSIX

extern "C" void sicnuCrashSignalHandler( int sig )
{
  // The interrupted code may be about to read errno (the autosave/atomic
  // write paths do) — preserve it across the record write (review F-12).
  const int savedErrno = errno;
  const char *signalName = "UNKNOWN";
  switch ( sig )
  {
    case SIGSEGV: signalName = "SIGSEGV"; break;
    case SIGBUS: signalName = "SIGBUS"; break;
    case SIGFPE: signalName = "SIGFPE"; break;
    case SIGILL: signalName = "SIGILL"; break;
    case SIGABRT: signalName = "SIGABRT"; break;
    default: break;
  }
  struct timespec ts;
  clock_gettime( CLOCK_REALTIME, &ts );
  const long long nowMs =
    static_cast<long long>( ts.tv_sec ) * 1000LL + ts.tv_nsec / 1000000LL;
  // Swallow every failure: the crash path must not raise (GOAL default 2).
  composeAndWrite( g_sessionDir, g_buildId, signalName, nowMs );
  // SA_RESETHAND already set the default disposition at delivery — re-raise
  // so core-dump/exit-code semantics the operator expects are preserved
  // (and _Exit-style paths still look fatal).
  errno = savedErrno;
  ::raise( sig );
}

bool CrashRecord::installSignalHandlers( const std::string &sessionDir,
                                         const std::string &buildId )
{
  if ( sessionDir.empty() || sessionDir.size() >= kSessionDirBytes )
    return false;
  if ( buildId.size() >= kBuildIdBytes )
    return false;
  std::snprintf( g_sessionDir, sizeof( g_sessionDir ), "%s", sessionDir.c_str() );
  std::snprintf( g_buildId, sizeof( g_buildId ), "%s", buildId.c_str() );
  // Seed an EMPTY valid payload: a crash before the first event-loop refresh
  // must still produce well-formed JSON (no bare trailing comma, review F-11).
  publishLivePayload( buildLivePayload( {}, {} ) );

  stack_t altStack;
  std::memset( &altStack, 0, sizeof( altStack ) );
  altStack.ss_sp = g_altStack;
  altStack.ss_size = kAltStackBytes;
  altStack.ss_flags = 0;
  if ( ::sigaltstack( &altStack, nullptr ) != 0 )
    return false;

  struct sigaction action;
  std::memset( &action, 0, sizeof( action ) );
  action.sa_handler = &sicnuCrashSignalHandler;
  // SA_RESETHAND: the disposition drops to SIG_DFL at delivery, so a SECOND
  // fault while the handler runs is immediately fatal instead of a
  // blocked-signal livelock; the handler's tail raise(sig) then goes to the
  // default action directly (core-dump semantics preserved). Deliberately
  // NOT blocking the other crash signals.
  sigemptyset( &action.sa_mask );
  action.sa_flags = SA_ONSTACK | SA_RESETHAND;
  for ( int sig : { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT } )
  {
    if ( ::sigaction( sig, &action, nullptr ) != 0 )
      return false;
  }
  return true;
}

bool CrashRecord::writeCrashRecordSync( const std::string &sessionDir,
                                        const std::string &buildId,
                                        const std::string &signal, long long crashedAtMs )
{
  if ( sessionDir.empty() || sessionDir.size() >= kSessionDirBytes )
    return false;
  if ( buildId.size() >= kBuildIdBytes )
    return false;
  char dirCopy[ kSessionDirBytes ];
  char idCopy[ kBuildIdBytes ];
  std::snprintf( dirCopy, sizeof( dirCopy ), "%s", sessionDir.c_str() );
  std::snprintf( idCopy, sizeof( idCopy ), "%s", buildId.c_str() );
  return composeAndWrite( dirCopy, idCopy, signal.c_str(), crashedAtMs );
}

#endif

} // namespace sicnu::app::session
