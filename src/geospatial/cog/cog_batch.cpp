/***************************************************************************
  geospatial/cog/cog_batch.cpp — see the header contract.
 ***************************************************************************/

#include "geospatial/cog/cog_batch.h"

#include "geospatial/util/resource_uri.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <thread>
#include <utility>

namespace sicnu::geo
{
namespace
{

/// One asset's bounded validation — the batch supplies the kernel's cancelled
/// predicate: the batch-level stop OR this asset's wall-clock budget.
CogBatchItem runOneAsset( const std::string &url, const CogBatchOptions &options,
                          const std::function<bool( const std::string &url )> &cancelled )
{
  if ( cancelled && cancelled( url ) )
  {
    CogBatchItem item;
    item.url = url;
    item.state = "cancelled";
    item.reason = "Batch cancelled before this asset was validated";
    item.report.url = url;
    return item;
  }

  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds( options.perAssetBudgetSeconds );

  CogRemoteOptions assetOptions = options.perAsset;
  assetOptions.cancelled = [&cancelled, &url, &deadline]() -> bool {
    if ( cancelled && cancelled( url ) )
      return true;
    return std::chrono::steady_clock::now() >= deadline; // phase-boundary budget
  };

  CogBatchItem item;
  item.url = url;
  // validateCogRemote catches its own GeoError layer, but the concurrent
  // runner must keep its "one usable report per asset" promise against any
  // other unwinding (transport/allocator) too — an exception escaping a bare
  // std::thread worker would terminate the whole process (review A-1; same
  // hardening the doctor batch carries in runOneFile).
  try
  {
    item.report = validateCogRemote( url, assetOptions );
  }
  catch ( const std::exception &e )
  {
    item.report = CogRemoteReport{};
    item.report.url = url;
    item.report.state = "unreachable";
    item.report.reason = std::string( "validation aborted by an internal exception: " ) + e.what();
  }
  catch ( ... )
  {
    item.report = CogRemoteReport{};
    item.report.url = url;
    item.report.state = "unreachable";
    item.report.reason = "validation aborted by an unknown internal exception";
  }
  item.state = item.report.state;
  item.reason = item.report.reason;

  const bool batchCancelled = cancelled && cancelled( url );
  const bool budgetRanOut = std::chrono::steady_clock::now() >= deadline;
  if ( batchCancelled )
  {
    // Honest batch-level state: a cancelled asset never reports a badge
    // verdict, even when the kernel already landed one mid-boundary.
    item.state = "cancelled";
    item.reason = "Batch cancelled during validation; checks so far are included";
  }
  else if ( budgetRanOut && item.report.state == "cancelled" )
  {
    // The kernel stopped at a boundary because THIS asset's budget ran out:
    // GOAL failure default — the asset reports "unreachable" with a
    // distinguishing reason and never blocks the remaining assets. A verdict
    // that already landed before the deadline keeps its badge state.
    item.state = "unreachable";
    item.reason = "Per-asset budget of " + std::to_string( options.perAssetBudgetSeconds ) +
                  " s exhausted at a phase boundary; checks so far are included";
  }
  return item;
}

} // namespace

Json::Value CogBatchItem::toJson() const
{
  Json::Value json;
  // #2850: redacted export form — see CogRemoteReport::toJson.
  json["url"] = ResourceUri::parse( url ).display();
  json["state"] = state;
  if ( !reason.empty() )
    json["reason"] = reason;
  json["report"] = report.toJson();
  return json;
}

std::vector<CogBatchItem> validateCogBatch(
    const std::vector<std::string> &urls,
    const CogBatchOptions &options,
    const std::function<bool( const std::string &url )> &cancelled,
    const std::function<void( int finished, int total )> &onProgress )
{
  std::vector<CogBatchItem> items( urls.size() );
  if ( urls.empty() )
    return items;

  std::atomic<std::size_t> next{ 0 };
  std::atomic<int> finished{ 0 };
  const auto worker = [&]() {
    // EN-16-P3-8: runOneAsset contains its own unwinding, but a throwing
    // progress callback (or user cancellation predicate outside that wrap)
    // escaping a bare std::thread is std::terminate for the whole process —
    // absorb it; the per-asset item already carries its own verdict.
    try
    {
      for ( ;; )
      {
        const std::size_t index = next.fetch_add( 1 );
        if ( index >= urls.size() )
          return;
        items[index] = runOneAsset( urls[index], options, cancelled );
        const int done = finished.fetch_add( 1 ) + 1;
        if ( onProgress )
          onProgress( done, static_cast<int>( urls.size() ) );
      }
    }
    catch ( ... )
    {
    }
  };

  unsigned workers = static_cast<unsigned>( options.maxConcurrency );
  const unsigned hardware = std::thread::hardware_concurrency();
  if ( hardware > 0 && workers > hardware )
    workers = hardware;
  if ( workers < 1 )
    workers = 1;

  std::vector<std::thread> threads;
  threads.reserve( workers - 1 );
  // X-EN-05-F07: thread construction can fail under resource pressure, and
  // destroying a joinable thread is std::terminate — an uncatchable process
  // death mid-batch. Whatever started is joined below; work distribution is
  // atomic, so a smaller fan-out simply degrades towards serial completion.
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

Json::Value cogBatchReportToJson( const std::vector<CogBatchItem> &items )
{
  Json::Value json;
  json["kind"] = "cog_batch";

  int pass = 0;
  int fail = 0;
  int notApplicable = 0;
  int unreachable = 0;
  int cancelledCount = 0;
  Json::Value array( Json::arrayValue );
  for ( const CogBatchItem &item : items )
  {
    array.append( item.toJson() );
    if ( item.state == "pass" )
      ++pass;
    else if ( item.state == "fail" )
      ++fail;
    else if ( item.state == "not-applicable" )
      ++notApplicable;
    else if ( item.state == "cancelled" )
      ++cancelledCount;
    else
      ++unreachable;
  }
  json["items"] = array;

  Json::Value counts;
  counts["total"] = static_cast<Json::ArrayIndex>( items.size() );
  counts["pass"] = pass;
  counts["fail"] = fail;
  counts["not_applicable"] = notApplicable;
  counts["unreachable"] = unreachable;
  counts["cancelled"] = cancelledCount;
  json["counts"] = counts;
  return json;
}

} // namespace sicnu::geo
