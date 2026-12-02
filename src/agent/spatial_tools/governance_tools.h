// governance_tools.h — Workspace Governance 3.0 agent surfaces (Platform 3.0
// Phase T). Bounded, structured, paginated tools over the WorkspaceService:
//
//   project:summary    project:search     project:health
//   asset:inspect      asset:validate     asset:relink
//   asset:list_outputs asset:export       asset:discard
//   collection:query   lineage:upstream   lineage:downstream
//   result:inspect     run:compare
//
// No tool ever materializes the whole workspace: every listing is paged
// (limit clamped 1..100) and every diagnostic list is capped.
#pragma once

#include <QVector>

namespace sicnu::data
{
class DataManager;
}

namespace sicnu::workspace
{
class WorkspaceService;
}

namespace sicnu::outputs
{
struct OutputRecord;
}

namespace sicnu::agent::spatial_tools
{

/// Registers all governance tools in the SpatialToolRegistry (idempotent).
void registerGovernanceTools();

/// Collects the generated-outputs snapshot from the authoritative stores:
/// one `OutputRecord` per governed asset that carries algorithm provenance,
/// merged from the governance mirror row (path/size/mtime/format/state
/// vocabulary) and the DataManager provenance record (taskReference →
/// Execution Id wire form, completion time). `lineageReferenced` is true
/// when downstream lineage references the asset. Shared by asset:list_outputs
/// / asset:export / asset:discard, the MCP resources branch, the Dock outputs
/// panel and the CLI outputs commands. Either pointer may be null (an empty
/// snapshot is returned) — callers surface their own unavailability.
/// `truncatedOut` (optional) is set true when the governance mirror held at
/// least the scan cap, so callers can disclose a bounded view instead of
/// silently hiding assets past the cap.
QVector<sicnu::outputs::OutputRecord> collectOutputRecords( const sicnu::data::DataManager *dataManager,
                                                            const sicnu::workspace::WorkspaceService *workspace,
                                                            bool *truncatedOut = nullptr );

/// Marks `lineageReferenced` for every record from downstream lineage. Only
/// call on bounded sets (≤ ~500) — one lineage query per record. Used by
/// asset:discard (whole-refusal on any referenced record) and the Dock panel
/// (disables the discard action per artifact).
void applyLineageReferences( QVector<sicnu::outputs::OutputRecord> &records,
                             const sicnu::workspace::WorkspaceService *workspace );

/// Zips one exported directory (as produced by output_export — directory +
/// manifest.json) into `zipPath` using the QGIS-bundled zip writer (the
/// Qt-side adapter: output_export itself stays Qt-free and only produces a
/// directory). The zip is built at a unique temp path and only then moved
/// onto `zipPath` — a failed zip never destroys a previous deliverable, and
/// a stale target that cannot be removed is refused instead of appended to.
/// Returns false with `error` set on failure.
bool zipExportedDirectory( const QString &dir, const QString &zipPath, QString *error );

} // namespace sicnu::agent::spatial_tools
