/***************************************************************************
  geospatial/doctor/data_doctor_audit.cpp — see the header contract.
 ***************************************************************************/

#include "geospatial/doctor/data_doctor_audit.h"

#include <chrono>
#include <fstream>

namespace sicnu::geo
{
namespace
{

std::int64_t nowEpochMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::system_clock::now().time_since_epoch() )
    .count();
}

} // namespace

Json::Value doctorAuditRecordToJson( const DoctorAuditRecord &record )
{
  Json::Value json;
  json["kind"] = "doctor_audit";
  json["schema"] = "sicnu.doctor-audit/1";
  json["submittedAt"] = static_cast<Json::Int64>(
    record.submittedAtEpochMs > 0 ? record.submittedAtEpochMs : nowEpochMs() );
  json["operator"] = record.operatorId;
  json["path"] = record.path;
  json["source"] = record.source;
  return json;
}

bool appendDoctorAuditRecord( const std::string &auditFilePath, const DoctorAuditRecord &record )
{
  if ( auditFilePath.empty() )
    return false;
  std::ofstream out( auditFilePath, std::ios::app );
  if ( !out.is_open() )
    return false;
  const Json::Value json = doctorAuditRecordToJson( record );
  Json::StreamWriterBuilder builder; // one record = exactly one line
  builder["indentation"] = "";
  out << Json::writeString( builder, json ) << "\n";
  out.flush();
  return out.good();
}

} // namespace sicnu::geo
