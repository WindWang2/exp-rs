// src/agent/spatial_tools/mission_value_types.h — Pure QtCore mission value types (L4)
// Extracted from app/workbench/{object_identity,mission_context,mission_runtime_store}.h
// so L4 agent spatial tools depend only on L4 value types without reaching up into L5 app_shell.
#pragma once

#include "app/workbench/mission_stage.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace sicnu::app
{

inline constexpr const char *kMissionTimelineMetadataKey = "mission_timeline";

/// Kind of a selectable workbench object. Token strings are the stable wire
/// form used by the agent context projection (`workbench:context`).
enum class ObjectKind
{
    None,
    Layer,
    Asset,
    Result,
    Dataset,
    ExperimentRun,
    Model,
    WorkflowRun,
};

struct WorkbenchObjectRef
{
    ObjectKind kind = ObjectKind::None;
    QString id;          ///< authoritative id in the owning store (empty = null)
    QString displayName; ///< best-effort projection (may be empty)

    bool isNull() const { return kind == ObjectKind::None || id.isEmpty(); }
    bool operator==( const WorkbenchObjectRef & ) const = default;
};

/// Spatial AOI without geometry engine handles — WKT + CRS + optional asset.
struct SpatialContext
{
    QString aoiWkt;
    QString crs;           ///< e.g. "EPSG:4326"
    QString aoiAssetId;    ///< optional catalog asset carrying the AOI
    double xmin = 0.0;
    double ymin = 0.0;
    double xmax = 0.0;
    double ymax = 0.0;
    bool hasExtent = false;

    bool operator==( const SpatialContext & ) const = default;
};

/// Temporal window / active acquisition — ids and ISO-8601 only.
struct TemporalContext
{
    QString startIso;
    QString endIso;
    QString collectionId;
    QString activeAcquisitionId;
    QString activeResultId; ///< phenology / change result id when selected

    bool operator==( const TemporalContext & ) const = default;
};

/// Map view projection (no canvas pointer).
struct MapViewContext
{
    QString crs;
    double xmin = 0.0;
    double ymin = 0.0;
    double xmax = 0.0;
    double ymax = 0.0;
    double scale = 0.0;
    bool hasExtent = false;

    bool operator==( const MapViewContext & ) const = default;
};

/// Selection projection stored by id (mirrors SelectionContextSnapshot lists).
struct MissionSelection
{
    QString workbenchId;
    WorkbenchObjectRef primary;
    QStringList layerIds;
    QStringList assetIds;
    QStringList resultIds;
    QStringList datasetIds;
    QStringList experimentIds;
    QStringList modelIds;
    QStringList workflowRunIds;

    bool operator==( const MissionSelection & ) const = default;
};

/// Active visual / compiler workflow document handle (not the AST body).
struct ActiveWorkflowRef
{
    QString workflowId;
    QString name;
    QString schemaVersion; ///< "1.0" (IR1) | "2.0"/"2.1" (IR2) | "engine2" | empty
    QString fingerprint;   ///< content hash when known
    QString runner; ///< "workflow_run_coordinator" | "pipeline_run_coordinator" | ""

    bool isNull() const { return workflowId.isEmpty(); }
    bool operator==( const ActiveWorkflowRef & ) const = default;
};

struct MissionContext
{
    QString missionId;
    QString missionName;
    QString projectRef; ///< project file path or stable project id string
    QString notes;

    SpatialContext spatial;
    TemporalContext temporal;
    MapViewContext map;
    MissionSelection selection;
    ActiveWorkflowRef activeWorkflow;

    QVector<WorkbenchObjectRef> datasets;
    QVector<WorkbenchObjectRef> assets;
    QVector<WorkbenchObjectRef> layers;
    QVector<WorkbenchObjectRef> results;
    QVector<WorkbenchObjectRef> models;
    QVector<WorkbenchObjectRef> workflowRuns;
    QVector<WorkbenchObjectRef> experiments;
    QVector<WorkbenchObjectRef> artifacts;
    QVector<WorkbenchObjectRef> cartographyProducts;
    QVector<WorkbenchObjectRef> agentDecisions;

    QJsonObject metadata;

    bool isNull() const { return missionId.isEmpty() && projectRef.isEmpty(); }

    bool operator==( const MissionContext & ) const = default;
};

/// Loaded mission runtime. Pure value type; the caller owns mutation.
struct MissionRuntimeState
{
    MissionContext context;
    MissionTimeline timeline;

    bool authorityLoaded = false;       ///< an authority document existed and decoded
    bool timelineMigrated = false;      ///< timeline adopted from the legacy 12.0 sidecar
    bool recoveredFromLastGood = false; ///< authority recovered from the last-good snapshot
    bool authorityCorrupt = false;      ///< authority existed but decoded nowhere (poisoned)
    QStringList notices;                ///< machine codes (migration, recovery)
    QStringList problems;               ///< machine codes for refused/degraded channels
};

} // namespace sicnu::app
