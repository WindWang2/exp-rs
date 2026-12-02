/***************************************************************************
  geospatial/doctor/data_doctor_internal.h — internal seam between the doctor
  core and the batch API. NOT part of the installed surface: it exists so the
  Qt-free batch runner can thread cancellation and a per-file budget through
  runDoctor's existing phase boundaries without changing the public runDoctor
  contract for CLI / operator callers.
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_DATA_DOCTOR_INTERNAL_H
#define SICNU_GEOSPATIAL_DATA_DOCTOR_INTERNAL_H

#include "geospatial/doctor/data_doctor.h"

#include <chrono>
#include <functional>

namespace sicnu::geo
{

struct DoctorRunControl
{
    std::function<bool()> cancelled;                  ///< polled at phase boundaries
    std::chrono::steady_clock::time_point deadline;   ///< epoch == no budget
    bool wasCancelled = false;
    bool deadlineExceeded = false;

    /// True when the run should stop at this phase boundary; records which
    /// condition fired so the caller can report the state honestly.
    bool shouldStop()
    {
      if ( cancelled && cancelled() )
      {
        wasCancelled = true;
        return true;
      }
      if ( deadline != std::chrono::steady_clock::time_point{} &&
           std::chrono::steady_clock::now() >= deadline )
      {
        deadlineExceeded = true;
        return true;
      }
      return false;
    }
};

/// runDoctor body with an optional control seam (nullptr == uncontrolled,
/// identical to runDoctor). Aborts at the next phase boundary by returning
/// the findings accumulated so far (counts + remediation still finalized).
DoctorReport runDoctorImpl( const std::string &path, const InspectOptions &options, DoctorRunControl *control );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_DATA_DOCTOR_INTERNAL_H
