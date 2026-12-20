// autosave_store.h — Qt-free core of project autosave (GOAL 02 WP-A,
// session-resilience track). One sidecar per project file:
//
//   <dir>/<projectBaseName>.sicnu-autosave/
//       project.qgs    autosaved project copy (content produced by the GUI
//                      layer through QgsProject::write with its writeProject
//                      handlers detached — this core never links Qt)
//       state.json     `sicnu.autosave/1` commit marker: savedAtMs,
//                      sourceProjectPath, summary
//
// Crash-or-valid ordering: state.json is INVALIDATED before the copy is
// (re)written and re-published atomically after it, so a reader never treats
// a torn copy as recoverable — no state.json means no recovery. A corrupted
// or foreign-schema state.json is reported Corrupted and the files are kept
// (the user decides; the store never deletes on read).
//
// Same independence rules as NotificationStore: std::string / Json::Value /
// std::filesystem only, so headless tests link the core without Qt.
#ifndef SICNU_APP_SESSION_AUTOSAVE_STORE_H
#define SICNU_APP_SESSION_AUTOSAVE_STORE_H

#include <string>

namespace sicnu::app::session
{

/// Wall-clock epoch milliseconds (shared time base of every timestamp below).
long long autosaveNowMs();

/// Atomically publishes @p bytes to @p targetPath: temp file in the target's
/// directory, fsync, single rename publish. The target is either completely
/// the new bytes or completely its previous content. Returns false with a
/// reason on any failure (target untouched).
bool writeFileSyncAtomic( const std::string &targetPath, const std::string &bytes );

struct AutosaveSummary
{
  long long savedAtMs = 0;
  std::string sourceProjectPath;
  /// Short human-readable session digest (layer count, open time, …).
  std::string summary;
};

struct AutosaveWriteResult
{
  bool ok = false;
  std::string error;
};

enum class AutosaveReadStatus
{
  Missing,    ///< no state.json — nothing to recover (or a torn write).
  Ok,         ///< marker valid, copy usable.
  Corrupted,  ///< marker exists but is unparsable / foreign schema / version.
};

struct AutosaveReadResult
{
  AutosaveReadStatus status = AutosaveReadStatus::Missing;
  AutosaveSummary summary;
  /// Corrupted-only: why the marker was refused.
  std::string error;
};

/// Owner of the `<project>.sicnu-autosave/` sidecar contract (Qt-free).
class AutosaveStore
{
  public:
    static constexpr const char *kSchema = "sicnu.autosave/1";

    /// `<dir>/<baseName>.sicnu-autosave/` beside @p projectPath; empty for an
    /// empty/branchy path.
    static std::string sidecarDirFor( const std::string &projectPath );
    /// `<sidecarDir>/project.qgs`.
    static std::string sidecarProjectPathFor( const std::string &projectPath );
    /// `<sidecarDir>/state.json`.
    static std::string sidecarStatePathFor( const std::string &projectPath );

    static bool sidecarExists( const std::string &projectPath );

    /// Removes the commit marker so a torn copy can never read as Ok. The
    /// copy file is left in place until the next write overwrites it.
    static AutosaveWriteResult invalidateSidecar( const std::string &projectPath );

    /// Publishes the `sicnu.autosave/1` commit marker (the last write of every
    /// successful autosave).
    static AutosaveWriteResult writeSidecarState( const std::string &projectPath,
                                                  const AutosaveSummary &summary );

    /// One-shot helper (TESTS / non-GUI writers only): atomic copy + marker
    /// in a single call. The GUI path uses invalidateSidecar + its own
    /// QgsProject copy write + writeSidecarState instead (D-015).
    static AutosaveWriteResult writeSidecar( const std::string &projectPath,
                                             const std::string &projectFileBytes,
                                             const AutosaveSummary &summary );

    static AutosaveReadResult readSidecar( const std::string &projectPath );

    /// Removes the whole sidecar directory (recovery discarded, project
    /// saved, clean exit). Refuses an empty derived dir or one that resolves
    /// onto the project file itself. True when the dir is absent afterwards.
    static bool clearSidecar( const std::string &projectPath );
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_AUTOSAVE_STORE_H
