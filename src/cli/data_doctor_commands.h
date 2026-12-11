/***************************************************************************
 * data_doctor_commands.h — `data-doctor` subcommand (phase-2 WP B).
 *
 * Two subcommands over the Qt-free doctor kernels:
 *   data-doctor run <path…> [--timeout <s>]   batch diagnosis (concurrency 2,
 *                                             per-file 30 s budget default),
 *                                             report on stdout / --json data
 *   data-doctor report <in> --format html|json --out <path>
 *                                             re-render a sicnu.doctor-report/1
 *                                             document
 *
 * Exit codes are the exprs::ExitCode contract (docs/headless/README.md):
 * 0 batch/report finished (data-quality verdicts live IN the report),
 * 4 interrupted, 6 usage error / unreadable input. Report-only: this command
 * never repairs anything.
 ***************************************************************************/
#pragma once

#include <QStringList>

#include "cli_commands.h"

namespace sicnu::cli {

int commandDataDoctor( QStringList args, const CliIO &io );

} // namespace sicnu::cli
