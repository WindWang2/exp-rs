/***************************************************************************
  geospatial/doctor/data_doctor_report_render.{h,cpp}
  Geospatial I/O — doctor report export documents (Desktop track 02 phase 2,
  WP A). Qt-free; input is the public batch item list, output is a wire
  document or a standalone HTML file.
  ---------------------------
  Contract:
  * the JSON document is "sicnu.doctor-report/1": inputs[] (one entry per
    batch item), findings[] (flattened path/check/severity/message[/detail]),
    summary counters and generatedAt (epoch milliseconds)
  * the HTML document is a static template — every dynamic string (path,
    check, severity, message, detail) passes the same escape, so doctor or
    dataset text can never inject markup (GOAL autonomy default #2)
  * pure rendering: nothing here touches the filesystem
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_DATA_DOCTOR_REPORT_RENDER_H
#define SICNU_GEOSPATIAL_DATA_DOCTOR_REPORT_RENDER_H

#include "geospatial/doctor/data_doctor_batch.h"

#include <json/json.h>

#include <string>
#include <vector>

namespace sicnu::geo
{

/// "sicnu.doctor-report/1" wire document (see header contract).
Json::Value renderDoctorReportJson( const std::vector<DoctorBatchItem> &items );

/// Standalone HTML report over the same data; finding/dataset text is always
/// escaped (see header contract).
std::string renderDoctorReportHtml( const std::vector<DoctorBatchItem> &items );

/// HTML rendering from an already-built "sicnu.doctor-report/1" document
/// (the CLI `report` subcommand's input form). Dynamic text goes through the
/// same escape as the struct-based overload; a document without the expected
/// members renders as an empty honest shell, never as raw JSON.
std::string renderDoctorReportHtmlFromDoc( const Json::Value &reportDoc );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_DATA_DOCTOR_REPORT_RENDER_H
