/***************************************************************************
 * mission_task_status.h — MissionTaskStatus lifecycle enum (sunk declaration)
 *
 * Sunk from app/workbench/mission_stage.h by the standing-gates-green track:
 * the selection-snapshot contract consumed by the help layer carries a
 * MissionTaskStatus field, and the help layer (app_help, L3) must see that
 * vocabulary without including an app_shell header. app_help already depends
 * on the Qt-free help module, and the agent module — which compiles
 * mission_stage.cpp and includes mission_stage.h from its own headers —
 * already declares help; app_shell declares help through this same sink.
 * mission_stage.h includes this header and re-exposes the name, so every
 * existing consumer keeps compiling unchanged. Declarations that operate on
 * the status (key/label/round-trip helpers) stay in mission_stage.h next to
 * their definitions.
 ***************************************************************************/
#pragma once

namespace sicnu::app
{

enum class MissionTaskStatus
{
    Pending,   ///< accepted, not started
    Running,   ///< handed to TaskCenter / workflow / pipeline run
    Succeeded, ///< completed and verified
    Failed,    ///< completed with an error; retryable
    Canceled,  ///< stopped by the user; resumable
    Stale      ///< its inputs/outputs no longer resolve (deleted/renamed refs)
};

} // namespace sicnu::app
