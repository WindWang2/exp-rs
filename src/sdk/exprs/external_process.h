/***************************************************************************
 * exprs/external_process.h — safe external process execution
 *
 * Security contract (docs/plugins/external-process.md):
 *   - argv-only spawn: the command is exec'd directly, NEVER through a
 *     shell, so shell metacharacters are data, not syntax.
 *   - Process group isolation: the child runs in its own session (setsid);
 *     cancellation/timeout terminate the whole group, not just the leader.
 *   - Bounded output: stdout/stderr are captured up to per-stream byte
 *     limits; excess is drained and flagged, never allowed to exhaust
 *     memory.
 *   - Environment: by default the child inherits only PATH, HOME, TMPDIR
 *     and LANG. Full inheritance is opt-in (env can carry credentials).
 *   - Timeouts + cancellation: a cooperative cancel callback is polled.
 *     POSIX sends SIGTERM then SIGKILL to the group. Hosts that explicitly
 *     auto-reap children send SIGKILL immediately.
 *   - No zombie leakage: every spawn is reaped via waitpid before run()
 *     returns.
 *   - Workspace effect policy (issue #757): while SICNU_MCP_WORKSPACE is
 *     set, the resolved working directory, every absolute/escaping path in
 *     argv and every absolute path in manifest env values must resolve
 *     inside the workspace root or additionalAllowedRoots — otherwise
 *     run() refuses with refusedByPolicy=true BEFORE any spawn. argv[0]
 *     stays exempt ONLY while it names a program (an absolute system
 *     install or a bare PATH name); a relative argv[0] containing ".." is
 *     a path fragment and is containment-checked like any other argument
 *     (issue #1380). This is a PATH policy, not an OS sandbox: the
 *     executable resolved via PATH is not confined, and an
 *     allowed-but-malicious tool can still write inside the workspace.
 *   - No CWD program resolution on Windows (issue #1380): the spawn passes
 *     an explicit absolute lpApplicationName — bare names resolve through
 *     the child's PATH only, and empty PATH entries (the CWD convention)
 *     are skipped, so a planted .\name.exe never executes.
 ***************************************************************************/
#pragma once

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace exprs {

struct ExternalProcessRequest
{
    std::vector<std::string> argv;         ///< argv[0] = program (no shell)
    std::string workingDirectory;          ///< optional; must exist
    /// object: extra env vars (name -> string). EXPLICIT entries naming a
    /// loader-injection key (LD_PRELOAD, LD_AUDIT, LD_LIBRARY_PATH,
    /// LD_CONFIG_FILE, DYLD_INSERT_LIBRARIES / _LIBRARY_PATH /
    /// _FRAMEWORK_PATH / _FALLBACK_LIBRARY_PATH, case-insensitive) are a
    /// typed policy refusal (E5007) — they would load attacker-chosen
    /// code into the spawned tool. Values arriving via inheritEnvironment
    /// are host-controlled and not re-filtered.
    Json::Value environment;
    bool inheritEnvironment = false;       ///< full env inheritance (opt-in)
    int timeoutSeconds = 3600;             ///< wall-clock budget (<=0 = 3600)

    /// EN-22-F08: the documented request contract folds any non-positive
    /// budget onto the 3600 s default. (run() used to map ==0 to INT_MAX,
    /// so a manifest declaring "timeout_seconds": 0 — legal per
    /// plugin_manifest's non-negative check — ran with NO wall-clock budget.)
    /// Exposed as a constexpr for the regression test.
    static constexpr int effectiveTimeoutSeconds( int requested )
    {
        return requested > 0 ? requested : 3600;
    }
    long stdoutLimitBytes = 8 * 1024 * 1024;
    long stderrLimitBytes = 1 * 1024 * 1024;
    /// Polled during execution; returning true cancels (SIGTERM ladder).
    std::function<bool()> isCancelled;
    /// Optional progress sink receiving stdout chunk offsets (bytes so far).
    std::function<void( long stdoutBytes, long stderrBytes )> onOutput;
    /// Additional containment roots accepted beside the workspace root
    /// (e.g. the owning plugin's own directory for bundled payloads). Only
    /// consulted while the workspace policy is active (SICNU_MCP_WORKSPACE).
    std::vector<std::string> additionalAllowedRoots;
    /// Optional memory ceiling; 0 preserves the existing OS/host limits.
    /// Windows: committed memory for the whole Job Object. POSIX: RLIMIT_AS
    /// per-process virtual address space, inherited by descendants (not a
    /// tree-wide total). Setup failures refuse execution. On Darwin lowering
    /// below the forked host's existing address space may be refused.
    /// This limit does not restrict filesystem or network access.
    std::uint64_t memoryLimitBytes = 0;
};

struct ExternalProcessResult
{
    bool started = false;      ///< process was spawned successfully
    int exitCode = -1;         ///< raw waitpid exit status decoding
    int exitSignal = 0;        ///< non-zero when the child died from a signal
    bool exitedCleanly() const { return started && exitSignal == 0 && exitCode == 0; }
    bool timedOut = false;
    bool cancelled = false;
    /// True when a spawn was refused BEFORE anything executed: the
    /// workspace-effect policy (E5005, issue #757) or the loader-injection
    /// environment deny-list (E5007). @p error carries the reason.
    bool refusedByPolicy = false;
    bool truncatedStdout = false;
    bool truncatedStderr = false;
    std::string stdOut;        ///< bounded capture
    std::string stdErr;        ///< bounded capture
    std::string error;         ///< spawn failure or diagnostic message
    long durationMs = 0;
};

/// Pure PATH-walk used by ExternalProcess::validateArgv (POSIX side):
/// splits @p searchPath on @p separator and reports whether @p program
/// resolves to an executable in any entry, asking @p isExecutable for every
/// candidate "<entry>/<program>". An EMPTY entry means the current directory
/// (the POSIX exec convention — ":/bin" must find ./program, not /program).
/// The probe is injected so tests can mock it and drive entries far beyond
/// MAX_PATH without touching the filesystem.
bool programInSearchPath( const std::string &program, const std::string &searchPath,
                          char separator,
                          const std::function<bool( const std::string & )> &isExecutable );

/// The documented child-environment baseline as NAME=VALUE UTF-8 entries:
/// PATH/HOME/TMPDIR/LANG on POSIX, PATH/USERPROFILE/TEMP/LANG/SystemRoot
/// on Windows (read through the wide Win32 API and converted to UTF-8).
/// Every spawn path that executes arbitrary or semi-trusted
/// code (plugin workers, user-defined CLI tools, model workers) must
/// start from this baseline rather than full inheritance — environment
/// blocks commonly carry credentials (#2838). Full inheritance stays an
/// explicit opt-in at each site. Qt-based spawn sites convert the entries
/// into QProcessEnvironment locally (this SDK is Qt-free).
std::vector<std::pair<std::string, std::string>> baselineChildEnvironment();

class ExternalProcess
{
public:
    /// Synchronous run. Always reaps the child before returning.
    static ExternalProcessResult run( const ExternalProcessRequest &request );

    /// Diagnostics helper: verifies argv[0] is an existing absolute path or
    /// resolves in the PARENT's PATH. Advisory only — resolution at exec
    /// time uses the CHILD environment (a manifest may override PATH); the
    /// security boundary is argv-only spawn, never this check.
    static bool validateArgv( const std::vector<std::string> &argv, std::string &error );
};

} // namespace exprs
