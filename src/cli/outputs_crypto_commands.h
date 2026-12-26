// outputs_crypto_commands.h — `outputs pack` / `outputs unpack` CLI family
// (outputs encryption track, GOAL 04 / WP-B). Same shape as
// outputs_commands.h: one dispatcher, ADR 0211 exit codes, io.finish
// envelope. Dispatch lives in cli_commands.cpp (`outputs pack|unpack` →
// commandOutputsCrypto); tests/cli_outputs_crypto.py drives the real
// sicnu_geo_rs_cli binary end-to-end.
//
//   outputs pack   <dir> --out=<vault.vault> [--iterations=N]
//   outputs unpack <vault.vault> --dest=<dir>
//
// The password is read from SICNU_EXPORT_VAULT_PASSWORD or, interactively,
// from the terminal with echo disabled — never from argv.
#pragma once

#include <QStringList>

#include "cli_commands.h"

namespace sicnu::cli
{

/// Dispatches one `outputs pack|unpack` subcommand. `sub` is the word after
/// "outputs"; `args` are the remaining arguments. Returns the exit code.
int commandOutputsCrypto( const QString &sub, QStringList args, const CliIO &io );

} // namespace sicnu::cli
