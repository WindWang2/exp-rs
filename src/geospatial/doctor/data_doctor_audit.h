/***************************************************************************
  geospatial/doctor/data_doctor_audit.{h,cpp}
  Geospatial I/O — repair-action audit trail (Desktop track 02 phase 2, WP A).
  Qt-free; one JSON line per repair submission.
  ---------------------------
  Contract:
  * the audit records ACTIONS (a repair was submitted through the Task
    Center seam), never outcomes — the doctor itself stays read-only
  * append-only JSON-lines: one record per call, flushed before return;
    callers own the file location (the panel passes its per-user path)
  * schema "sicnu.doctor-audit/1": {kind, schema, submittedAt (epoch ms),
    operator, path, source}
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_DATA_DOCTOR_AUDIT_H
#define SICNU_GEOSPATIAL_DATA_DOCTOR_AUDIT_H

#include <json/json.h>

#include <cstdint>
#include <string>

namespace sicnu::geo
{

struct DoctorAuditRecord
{
    std::string operatorId;   ///< the repair operator the advice named
    std::string path;         ///< the dataset the repair targets
    std::string source;       ///< submitting surface (e.g. "data_doctor_dialog")
    /// 0 = stamp with the current time (the usual case; tests pin values).
    std::int64_t submittedAtEpochMs = 0;
};

/// Wire form of one record (schema "sicnu.doctor-audit/1").
Json::Value doctorAuditRecordToJson( const DoctorAuditRecord &record );

/// Appends @p record as one JSON line to @p auditFilePath (creating the file
/// when missing) and flushes. Returns false when the file cannot be opened —
/// an audit failure never blocks the repair action itself.
bool appendDoctorAuditRecord( const std::string &auditFilePath, const DoctorAuditRecord &record );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_DATA_DOCTOR_AUDIT_H
