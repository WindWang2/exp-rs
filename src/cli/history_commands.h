// history_commands.h — the `history` CLI command family (GOAL 04 WP C).
// Read-only access to the persisted sicnu.run-record/1 history in a
// workspace governance DB. Errors follow the ADR 0211 stable contract
// (exit codes 0-7 + the E-n:SYMBOL four-tuple; --json adds error_details).
#ifndef SICNU_CLI_HISTORY_COMMANDS_H
#define SICNU_CLI_HISTORY_COMMANDS_H

#include <QString>
#include <QStringList>

namespace sicnu::cli
{
class CliIO;

/// history list <project|.governance.db> [--status=s][--algorithm=a]
///   [--surface=gui|cli|mcp|pi][--from-ms=N][--to-ms=N][--search=s][--limit=N]
/// history show <project|.governance.db> --execution=task-N
/// history export <project|.governance.db> --format=csv|json --out=<path>
///   [filters as history list] — sanitized sicnu.run-history-export/1
/// history prune <project|.governance.db> [--older-than=<days>][--dry-run|--apply]
int commandHistory( const QString &sub, QStringList args, const CliIO &io );

/// history export (GOAL 05 WP B): writes the sanitized CSV/JSON export of
/// the store's records (same filter grammar as `history list`) to the
/// operator-provided --out path. The export family never creates or appends
/// to a store (read-only open, exactly like list/show).
int commandHistoryExport( QStringList args, const CliIO &io );

/// history prune (GOAL 05 WP B): dry-run by default — prints the
/// sicnu.run-history-prune-plan/1 (candidates = older than --older-than and
/// unpinned; pinned records are never candidates). Only --apply executes,
/// in one per-store transaction with rollback-on-failure.
int commandHistoryPrune( QStringList args, const CliIO &io );

} // namespace sicnu::cli

#endif // SICNU_CLI_HISTORY_COMMANDS_H
