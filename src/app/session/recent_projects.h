// recent_projects.h — Qt-free recent-projects list (GOAL 02 WP-C,
// session-resilience track). Schema `sicnu.recent-projects/1` in the
// user-level session directory (recent-projects.json):
//   [{ "path": …, "openedAtMs": …, "pin": bool }, …]
//
// Contract: dedupe by path (a re-open bumps the entry to the front with a
// fresh openedAtMs), rolling cap of 20 with pinned entries exempt from
// eviction, missing-file marking computed at READ time (never persisted —
// existence is only ever reported about the moment it is asked). A
// corrupted store is treated as empty and never blocks the caller; the
// file is left untouched until the next write replaces it.
#ifndef SICNU_APP_SESSION_RECENT_PROJECTS_H
#define SICNU_APP_SESSION_RECENT_PROJECTS_H

#include <string>
#include <vector>

namespace sicnu::app::session
{

struct RecentProjectEntry
{
  std::string path;
  long long openedAtMs = 0;
  bool pin = false;
  /// Computed at read time: the file no longer exists on disk.
  bool missing = false;
};

class RecentProjects
{
  public:
    static constexpr const char *kSchema = "sicnu.recent-projects/1";
    static constexpr size_t kMaxEntries = 20;

    /// Default store path under @p sessionDir.
    static std::string storePathFor( const std::string &sessionDir );

    /// Records an open: dedupe (move the existing entry to the front),
    /// refresh openedAtMs, enforce the rolling cap (oldest unpinned evicted;
    /// when every candidate for eviction is pinned the cap may exceed).
    static bool recordOpen( const std::string &sessionDir, const std::string &projectPath,
                            long long openedAtMs );

    /// Newest-first entries with @p missing computed against the disk NOW.
    static std::vector<RecentProjectEntry> list( const std::string &sessionDir );

    static bool setPinned( const std::string &sessionDir, const std::string &projectPath,
                           bool pinned );

    static bool clear( const std::string &sessionDir );
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_RECENT_PROJECTS_H
