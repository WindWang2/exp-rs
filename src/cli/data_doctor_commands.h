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
 * GOAL 02 WP-B adds the doctor command family home:
 *   doctor bundle --out <path.zip>            one-shot support bundle
 *                                             (sicnu.support-bundle/1;
 *                                             redacted; manifest lists every
 *                                             member)
 *
 * Exit codes are the exprs::ExitCode contract (docs/headless/README.md):
 * data-doctor: 0 batch/report finished (data-quality verdicts live IN the
 * report), 4 interrupted, 6 usage error / unreadable input. doctor bundle:
 * 0 every member collected, 2 partial success — the zip IS generated and
 * manifest.missing[] lists the unavailable members (GOAL autonomy default 2,
 * same code env-doctor uses for degraded verdicts), 3 zip write failure,
 * 6 usage error, 7 staging directory unusable. Report-only: neither command
 * repairs anything, and the bundle is only written where --out points.
 ***************************************************************************/
#pragma once

#include <QStringList>

#include "cli_commands.h"

namespace sicnu::cli {

int commandDataDoctor( QStringList args, const CliIO &io );
int commandDoctor( QStringList args, const CliIO &io );

} // namespace sicnu::cli
