/***************************************************************************
  geospatial/doctor/data_doctor_batch.{h,cpp}
  Geospatial I/O — Qt-free BATCH diagnosis (Desktop track 02, WP A).
  ---------------------------
  Contract:
  * strictly read-only like runDoctor: reports only, never repairs
  * sequential over the caller's ordered path list; every input yields a
    usable DoctorBatchItem, a bad file is a report — never an error
  * whole-batch cancellation (polled before each file and at the doctor's
    phase boundaries) and a per-file wall-clock budget enforced at those same
    boundaries; an in-flight GDAL open is bounded by its own transport
    timeouts, not by this budget — stated here so callers can say it too
  * non-completed states carry the partial report: findings accumulated so
    far, counts and remediation still finalized
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_DATA_DOCTOR_BATCH_H
#define SICNU_GEOSPATIAL_DATA_DOCTOR_BATCH_H

#include "geospatial/doctor/data_doctor.h"

#include <json/json.h>

#include <functional>
#include <string>
#include <vector>

namespace sicnu::geo
{

struct DoctorBatchOptions
{
    InspectOptions inspect;          ///< forwarded to every per-file doctor pass
    int perFileTimeoutSeconds = 30;  ///< wall-clock budget per file, enforced at
                                     ///< phase boundaries; 0 = budget exhausted
                                     ///< before the first checkpoint; < 0 = no budget
};

struct DoctorBatchItem
{
    std::string path;
    std::string state;    ///< "completed" | "cancelled" | "timeout"
    std::string detail;   ///< reason for non-completed states ("" when completed)
    DoctorReport report;  ///< always valid; partial when not completed

    Json::Value toJson() const;
};

/// Batch diagnosis over an ordered path list. Qt-free, synchronous — callers
/// that must not block their thread run it on a worker. @p cancelled is the
/// path-aware stop predicate: returning true for a path skips that file
/// (state "cancelled", never opened) and stops it at the next phase boundary
/// if it is already being examined.
std::vector<DoctorBatchItem> runBatch(
    const std::vector<std::string> &paths,
    const DoctorBatchOptions &options = {},
    const std::function<bool( const std::string &path )> &cancelled = {} );

/// Phase-2 WP A: same per-item contract as runBatch (path-aware cancel,
/// per-file phase-boundary budget, one usable report per input), examined by
/// up to @p maxConcurrency workers at a time (production passes 2 — the GOAL
/// cap). Results are placed back in input order; @p cancelled is invoked
/// concurrently from the worker threads and must be thread-safe (the panel's
/// RsScanPool::isStale predicate is mutex-protected). maxConcurrency < 1
/// degrades to the sequential runner.
std::vector<DoctorBatchItem> runBatchConcurrent(
    const std::vector<std::string> &paths,
    const DoctorBatchOptions &options = {},
    const std::function<bool( const std::string &path )> &cancelled = {},
    int maxConcurrency = 2 );

/// Aggregate wire document: kind "doctor_batch", doctor_version 2, items plus
/// honest completion counters.
Json::Value batchReportToJson( const std::vector<DoctorBatchItem> &items );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_DATA_DOCTOR_BATCH_H
