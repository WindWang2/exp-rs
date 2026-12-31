/***************************************************************************
  geospatial/doctor/data_doctor_batch.cpp — Qt-free batch diagnosis (track 02).
  See the header for the contract.
 ***************************************************************************/

#include "geospatial/doctor/data_doctor_batch.h"

#include "geospatial/doctor/data_doctor_internal.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <thread>
#include <utility>

namespace sicnu::geo
{
namespace
{

/// One file's doctor pass — the exact loop body shared by the sequential and
/// the concurrent runner, so the two stay semantics-identical by construction.
DoctorBatchItem runOneFile( const std::string &path, const DoctorBatchOptions &options,
                            const std::function<bool( const std::string &path )> &cancelled )
{
  if ( cancelled && cancelled( path ) )
  {
    DoctorBatchItem item;
    item.path = path;
    item.state = "cancelled";
    item.detail = "Batch cancelled before this file was examined";
    item.report.path = path;
    // EN-16-P3-5: every other path returns findings as an array — the
    // cancelled-before-examined item keeps the same shape so consumers can
    // iterate uniformly.
    item.report.findings = Json::Value( Json::arrayValue );
    return item;
  }

  DoctorRunControl control;
  if ( cancelled )
    control.cancelled = [&cancelled, &path] { return cancelled( path ); };
  if ( options.perFileTimeoutSeconds >= 0 )
    control.deadline = std::chrono::steady_clock::now() +
                       std::chrono::seconds( options.perFileTimeoutSeconds );

  DoctorBatchItem item;
  item.path = path;
  // runDoctorImpl's contract is "never fails loudly", but the concurrent
  // runner (and the sequential one) must keep that promise even against
  // transport/allocator exceptions thrown from within a phase: the file
  // yields a usable report with the internal error as a finding instead of
  // unwinding through a worker thread (std::terminate) or aborting the batch.
  try
  {
    item.report = runDoctorImpl( path, options.inspect, &control );
  }
  catch ( const std::exception &e )
  {
    item.report = DoctorReport{};
    item.report.path = path;
    item.report.findings = Json::Value( Json::arrayValue );
    Json::Value finding;
    finding["check"] = "internal";
    finding["severity"] = "error";
    finding["message"] = std::string( "examination aborted by an internal exception: " ) + e.what();
    item.report.findings.append( finding );
    item.report.errorCount = 1;
    item.report.readable = false;
  }
  catch ( ... )
  {
    item.report = DoctorReport{};
    item.report.path = path;
    item.report.findings = Json::Value( Json::arrayValue );
    Json::Value finding;
    finding["check"] = "internal";
    finding["severity"] = "error";
    finding["message"] = "examination aborted by an unknown internal exception";
    item.report.findings.append( finding );
    item.report.errorCount = 1;
    item.report.readable = false;
  }

  if ( control.wasCancelled )
  {
    item.state = "cancelled";
    item.detail = "Cancelled mid-examination; findings accumulated so far are included";
  }
  else if ( control.deadlineExceeded )
  {
    item.state = "timeout";
    item.detail = "Per-file budget of " + std::to_string( options.perFileTimeoutSeconds ) +
                  " s exhausted at a phase boundary; findings accumulated so far are included";
  }
  else
  {
    item.state = "completed";
  }
  return item;
}

} // namespace

Json::Value DoctorBatchItem::toJson() const
{
  Json::Value json;
  json["path"] = path;
  json["state"] = state;
  if ( !detail.empty() )
    json["detail"] = detail;
  json["report"] = report.toJson();
  return json;
}

std::vector<DoctorBatchItem> runBatch(
    const std::vector<std::string> &paths,
    const DoctorBatchOptions &options,
    const std::function<bool( const std::string &path )> &cancelled )
{
  std::vector<DoctorBatchItem> items;
  items.reserve( paths.size() );

  for ( const std::string &path : paths )
    items.push_back( runOneFile( path, options, cancelled ) );

  return items;
}

std::vector<DoctorBatchItem> runBatchConcurrent(
    const std::vector<std::string> &paths,
    const DoctorBatchOptions &options,
    const std::function<bool( const std::string &path )> &cancelled,
    int maxConcurrency )
{
  std::vector<DoctorBatchItem> items( paths.size() );
  if ( paths.empty() )
    return items;
  if ( maxConcurrency < 2 )
    return runBatch( paths, options, cancelled );

  // Worker-pull fan-out: every worker claims the next unclaimed index
  // atomically, examines it with the shared per-file contract, and writes the
  // result into its slot — input order without any ordering pass.
  std::atomic<std::size_t> next{ 0 };
  const auto worker = [&]() {
    for ( ;; )
    {
      const std::size_t index = next.fetch_add( 1 );
      if ( index >= paths.size() )
        return;
      items[index] = runOneFile( paths[index], options, cancelled );
    }
  };

  const unsigned hardware = std::thread::hardware_concurrency();
  unsigned workers = static_cast<unsigned>( maxConcurrency );
  if ( hardware > 0 && workers > hardware )
    workers = hardware;
  std::vector<std::thread> threads;
  threads.reserve( workers - 1 );
  // X-EN-05-F08: thread construction can fail under resource pressure, and
  // destroying a joinable thread is std::terminate. Whatever started is
  // joined below; atomic work distribution degrades the fan-out towards
  // serial completion instead of failing the batch.
  try
  {
    for ( unsigned i = 1; i < workers; ++i )
      threads.emplace_back( worker );
  }
  catch ( const std::exception & )
  {
  }
  worker(); // the calling thread is one of the workers
  for ( std::thread &thread : threads )
    thread.join();

  return items;
}

Json::Value batchReportToJson( const std::vector<DoctorBatchItem> &items )
{
  Json::Value json;
  json["kind"] = "doctor_batch";
  json["doctor_version"] = 2;

  int completed = 0;
  int cancelledCount = 0;
  int timedOut = 0;
  Json::Value itemArray( Json::arrayValue );
  for ( const DoctorBatchItem &item : items )
  {
    itemArray.append( item.toJson() );
    if ( item.state == "completed" )
      ++completed;
    else if ( item.state == "cancelled" )
      ++cancelledCount;
    else
      ++timedOut;
  }
  json["items"] = itemArray;

  Json::Value counts;
  counts["total"] = static_cast<Json::ArrayIndex>( items.size() );
  counts["completed"] = completed;
  counts["cancelled"] = cancelledCount;
  counts["timeout"] = timedOut;
  json["counts"] = counts;
  return json;
}

} // namespace sicnu::geo
