// safe_mode.h — Qt-free one-shot safe-mode state (GOAL 02 WP-B,
// session-resilience track).
//
// Safe mode runs ONE session with a minimal stack: plugins disabled, the Pi
// conversation backend forced back to Native (through the existing
// `agent/conversationBackend` preference — the agent layer is untouched),
// and remote data sources offline (the existing
// sicnu::geo::offline gate, engaged by main.cpp).
//
// Engagement channels:
//   - environment `SICNU_SAFE_MODE=1` (session-only),
//   - argv `--safe-mode` (session-only),
//   - the one-shot request marker (`safe-mode-once.json`): written by the
//     in-app action, consumed by the NEXT launch.
//
// Crash-safe preference restore: when safe mode overrides a non-Native
// backend, the original value is written INTO the request marker. A clean
// exit restores the preference and removes the marker; a crashed safe
// session leaves the marker behind, so the next launch (safe or not)
// restores the preference from it before anything reads the key.
#ifndef SICNU_APP_SESSION_SAFE_MODE_H
#define SICNU_APP_SESSION_SAFE_MODE_H

#include <functional>
#include <string>

namespace sicnu::app::session
{

constexpr const char *kSafeModeSchema = "sicnu.safe-mode/1";
constexpr const char *kSafeModeRequestFileName = "safe-mode-once.json";
/// The backend preference safe mode overrides (owned by the agent layer).
constexpr const char *kConversationBackendKey = "agent/conversationBackend";
constexpr const char *kNativeBackend = "native";

/// Process-wide flag the window ctor consults to skip plugin loading.
/// Set once by main.cpp before window construction; never cleared.
void setSafeModeActive( bool active );
bool safeModeActive();

struct SafeModeRequest
{
  /// False when no usable marker exists (absent or corrupted).
  bool valid = false;
  /// Original `agent/conversationBackend` captured by the override; empty
  /// when the backend was already Native (nothing to restore).
  std::string originalBackend;
  long long requestedAtMs = 0;
};

/// Qt-free marker file owner (AppDataLocation/session/safe-mode-once.json).
class SafeMode
{
  public:
    static bool engagedFromEnvironment();
    static bool engagedFromArgv( int argc, char **argv );

    /// Writes a "next launch engages safe mode" request (no backend state).
    static bool writeRequestMarker( const std::string &sessionDir, long long atMs );
    /// Persists the override state (original backend) so a crash cannot
    /// lose the user's preference.
    static bool writeRequestMarkerWithState( const std::string &sessionDir,
                                             const SafeModeRequest &request );
    /// Reads the request marker. Corrupted / foreign schema → invalid=false
    /// (defensive per DECISIONS D-003: a broken file must never crash or
    /// brick startup).
    static SafeModeRequest readRequestMarker( const std::string &sessionDir );
    /// Removes the marker. True when absent afterwards.
    static bool clearRequestMarker( const std::string &sessionDir );
};

/// Forces the conversation backend to Native through INJECTED preference
/// accessors (main.cpp binds QSettings; tests bind in-memory state) — the
/// core stays Qt-free while the exact preference write the copilot dock
/// reads is covered by tests. Returns the original backend value
/// ("" = already Native/absent, nothing to restore).
std::string forceConversationBackendNative(
  const std::function<std::string()> &readBackend,
  const std::function<void( const std::string & )> &writeBackend );

/// Restores @p originalBackend through the injected accessor (no-op when
/// empty). True when a write happened.
bool restoreConversationBackend(
  const std::string &originalBackend,
  const std::function<void( const std::string & )> &writeBackend );

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_SAFE_MODE_H
