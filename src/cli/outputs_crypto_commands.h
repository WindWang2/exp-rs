// outputs_crypto_commands.h — `outputs pack` / `outputs unpack` CLI family
// (outputs encryption track, GOAL 04 / WP-B). Same shape as
// outputs_commands.h: one dispatcher, ADR 0211 exit codes, io.finish
// envelope. Dispatch wiring lands in cli_commands.cpp AFTER open PR #2863
// (which owns that file) merges — until then the test-only
// cli_outputs_crypto_shim executable drives this entry point (see the
// SICNU_CLI_CRYPTO_SHIM block at the bottom of outputs_crypto_commands.cpp).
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
