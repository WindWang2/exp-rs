// outputs_commands.h — `outputs` CLI command family (Outputs management
// track, GOAL 05 / WP-D; 三期 adds archive/restore). Same governed-project
// seam as `project` ops (cli_project_ops); exit codes follow ADR 0211's
// stable contract.
//
//   outputs list   <project.qgz> [--execution=task-N] [--state=S]
//                  [--from-ms=N] [--to-ms=N] [--limit=N] [--cursor=N]
//   outputs export <project.qgz> --dest=<dir> (--execution=task-N |
//                  --asset=<assetId>[,...]) [--zip[=<path>]]
//   outputs verify <dir-with-manifest.json>
//   outputs purge  --temp <project.qgz> [--dry-run]
//   outputs archive <project.qgz> (--execution=task-N | --older-than=<days>)
//                   --dest=<cold-dir> [--dry-run] [--force]
//   outputs restore <project.qgz> --asset=<assetId>[,...]
#pragma once

#include <QStringList>

#include "cli_commands.h"

namespace sicnu::cli
{

/// Dispatches one `outputs` subcommand. `sub` is the word after "outputs";
/// `args` are the remaining arguments. Returns the process exit code.
int commandOutputs( const QString &sub, QStringList args, const CliIO &io );

} // namespace sicnu::cli
