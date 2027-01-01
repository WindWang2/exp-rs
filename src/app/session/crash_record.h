// crash_record.h — Qt-free crash record + unclean-exit detection (GOAL 02
// WP-B, session-resilience track).
//
// Two files under the caller-provided session directory:
//   session-live.json   written at startup, removed at clean exit. Present
//                       without a crash record at next startup = the process
//                       died without running its handler (SIGKILL, power
//                       loss, _Exit fail-closed paths) → Unclean.
//   crash-record.json   `sicnu.crash-record/1`, written ONLY from the signal
//                       handler / unhandled-exception filter.
//
// Async-signal-safety contract (the whole point of this file): the handler
// runs after arbitrary corruption, with no heap guarantees. It therefore
// touches NOTHING but fixed buffers, snprintf, clock_gettime and the
// open/write/close syscalls. The rich payload (recent notifications ≤ 20,
// recent tasks ≤ 20) is PRE-SERIALIZED on the event loop into a fixed-size
// double buffer swapped by an atomic index — the handler only copies from
// the buffer the index names, so it can never observe a torn payload. Mutex
// stores (NotificationStore), Qt and sqlite are never touched on the crash
// path. On Windows the same record is written from a
// SetUnhandledExceptionFilter (not locally executable; POSIX is the tested
// lane).
#ifndef SICNU_APP_SESSION_CRASH_RECORD_H
#define SICNU_APP_SESSION_CRASH_RECORD_H

#include <json/json.h>

#include <string>
#include <vector>

namespace sicnu::app::session
{

long long crashRecordNowMs();

struct CrashRecordEntry
{
  std::string title;
  std::string detail;
  std::string severity;
  long long atMs = 0;
};

struct CrashTaskEntry
{
  std::string name;
  std::string status;
  long long startMs = 0;
};

/// A parsed `sicnu.crash-record/1`.
struct CrashRecordData
{
  bool valid = false;
  std::string buildId;
  std::string signal;
  long long crashedAtMs = 0;
  /// Raw embedded arrays (empty when absent); ≤ 20 items each, as written.
  Json::Value notifications = Json::nullValue;
  Json::Value tasks = Json::nullValue;
  std::string error;
};

class CrashRecord
{
  public:
    static constexpr const char *kCrashSchema = "sicnu.crash-record/1";
    static constexpr const char *kLiveSchema = "sicnu.session-live/1";
    static constexpr int kMaxNotifications = 20;
    static constexpr int kMaxTasks = 20;

    /// Fixed file names inside the session directory.
    static const char *crashRecordFileName();
    static const char *sessionLiveFileName();

    // ── Event-loop side (may allocate freely) ────────────────────────────

    /// Writes `session-live.json` (the liveness marker). Fails silently in
    /// the sense that the caller decides: a false return means unclean-exit
    /// detection stays disabled for this session.
    static bool armSession( const std::string &sessionDir, const std::string &buildId,
                            long long startedAtMs );
    /// Removes both markers (clean exit). True when they are absent after.
    static bool markCleanExit( const std::string &sessionDir );

    enum class StartupState { Clean, Crashed, Unclean };
    struct StartupDetection
    {
      StartupState state = StartupState::Clean;
      /// Raw crash-record.json bytes (empty when not Crashed / unreadable).
      std::string crashRecordJson;
      /// The project the interrupted session had open (parsed from
      /// session-live.json); empty when unknown / no marker survived.
      std::string liveProjectPath;
      std::string error;
    };
    /// Startup triage: crash record beats a stale liveness marker.
    static StartupDetection detectAtStartup( const std::string &sessionDir );

    /// Records the currently open project into session-live.json (the
    /// recovery dialog reads it back after a crash to know whose sidecar to
    /// offer). Rewrites the marker atomically; recreates it when absent.
    static bool updateSessionProject( const std::string &sessionDir,
                                      const std::string &projectPath );

    /// Moves crash-record.json → crash-record-last.json (archive). Drops
    /// session-live.json only when it is not the current process's marker
    /// (a stale crashed-session marker). armSession runs before the recovery
    /// dialog, so the live file at archive time is normally this process and
    /// must stay. True when no active crash record remains.
    static bool archiveCrashRecord( const std::string &sessionDir );

    /// Builds the compact JSON fragment ({"notifications":[…],"tasks":[…]})
    /// from the bounded inputs; empty vectors produce empty arrays.
    static std::string buildLivePayload( const std::vector<CrashRecordEntry> &notifications,
                                         const std::vector<CrashTaskEntry> &tasks );

    /// Publishes the pre-serialized payload the handler will embed. Atomic
    /// double-buffer swap: a crash mid-publish leaves the PREVIOUS payload
    /// visible to the handler, never a torn one. Call at most every few
    /// seconds from the event loop.
    static void publishLivePayload( const std::string &payloadJsonFragment );

    /// Parses a crash-record.json body (detectAtStartup's raw bytes or the
    /// file content re-read by the caller).
    static CrashRecordData parseCrashRecord( const std::string &bytes );

    /// The records the recovery dialog / diagnostics bundle consume. Reads
    /// and parses crash-record.json from @p sessionDir (missing → invalid).
    static CrashRecordData readCrashRecord( const std::string &sessionDir );

    // ── Crash-path side (async-signal-safe only) ─────────────────────────

    /// Installs POSIX handlers (SIGSEGV/SIGBUS/SIGFPE/SIGILL/SIGABRT) or the
    /// Windows unhandled-exception filter. @p sessionDir and @p buildId are
    /// copied into fixed buffers at install time and never reallocated.
    /// Returns false when the session dir is unusable (handlers not armed).
    /// A previously armed installation is replaced.
    static bool installSignalHandlers( const std::string &sessionDir,
                                       const std::string &buildId );

    /// Test seam: runs the same fixed-buffer composition + single-file write
    /// the real handler performs, from normal context (POSIX only — the
    /// signal-safe primitives are portable userspace calls).
    static bool writeCrashRecordSync( const std::string &sessionDir, const std::string &buildId,
                                      const std::string &signal, long long crashedAtMs );
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_CRASH_RECORD_H
