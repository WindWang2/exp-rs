/***************************************************************************
  geospatial/doctor/data_doctor_batch.cpp — Qt-free batch diagnosis (track 02).
  See the header for the contract.
 ***************************************************************************/

#include "geospatial/doctor/data_doctor_batch.h"

#include "geospatial/doctor/data_doctor_internal.h"

#include <chrono>
#include <utility>

namespace sicnu::geo
{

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
  {
    if ( cancelled && cancelled( path ) )
    {
      DoctorBatchItem item;
      item.path = path;
      item.state = "cancelled";
      item.detail = "Batch cancelled before this file was examined";
      item.report.path = path;
      items.push_back( std::move( item ) );
      continue;
    }

    DoctorRunControl control;
    if ( cancelled )
      control.cancelled = [&cancelled, &path] { return cancelled( path ); };
    if ( options.perFileTimeoutSeconds >= 0 )
      control.deadline = std::chrono::steady_clock::now() +
                         std::chrono::seconds( options.perFileTimeoutSeconds );

    DoctorBatchItem item;
    item.path = path;
    item.report = runDoctorImpl( path, options.inspect, &control );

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
    items.push_back( std::move( item ) );
  }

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
