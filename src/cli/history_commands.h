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
int commandHistory( const QString &sub, QStringList args, const CliIO &io );

} // namespace sicnu::cli

#endif // SICNU_CLI_HISTORY_COMMANDS_H
