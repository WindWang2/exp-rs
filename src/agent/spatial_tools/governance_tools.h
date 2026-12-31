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

#include <functional>
#include <optional>

#include "agent/spatial_tools/spatial_tool.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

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

/// asset:export split execution (background-export track). The copilot host
/// runs the tool in three stages so a large delivery never occupies the GUI
/// thread: (1) prepareAssetExportStage on the MAIN thread — the exact
/// validation + snapshot prefix of AssetExportTool::execute() (service
/// availability, destPath, catalog records, archive ledger, selection,
/// destination overlap, destination-exists) producing a value-only plan;
/// (2) runAssetExportStage on a WORKER — pure-filesystem packaging into a
/// tool-owned staging destination (export kernel → optional zip of the
/// staged tree → optional verification of the staged tree); it touches NO
/// QWidget / QgsProject / DataManager / WorkspaceService; (3)
/// commitAssetExportStage on the MAIN thread — publish by rename + envelope
/// finalization. The inline AssetExportTool::execute() composes the same
/// three stages on one thread, so both paths produce identical envelopes
/// and error codes.
struct AssetExportStage
{
    /// Snapshot values — the only main-thread-derived state that crosses the
    /// thread boundary; everything is copied, nothing points into live
    /// workspace objects.
    std::vector<sicnu::outputs::OutputRecord> records;
    sicnu::outputs::ArchiveLedger archiveLedger; ///< used when haveArchiveLedger
    bool haveArchiveLedger = false;
    std::string destPath; ///< requested destination, verbatim utf-8 input
    QString destPathQt;   ///< same path in QString (envelope field / zip default)
    bool wantZip = false;
    std::string zipPath;   ///< final zip path (destPath + ".zip" by default)
    bool verify = false;
    /// Tool-owned staging destination the export kernel fills (sibling of
    /// destPath, same filesystem so the commit rename is atomic). Renamed
    /// onto destPath by the commit stage; removed on cancel/failure.
    std::string stagingDestPath;
    /// Zip is built here over the staged tree, then renamed onto zipPath.
    std::string stagingZipPath;
};

/// Worker-side packaging outcome (values only).
struct AssetExportOutcome
{
    SpatialToolResult result;   ///< envelope as the inline path assembles it (staged paths pre-commit)
    bool cancelled = false;     ///< shouldStop fired: staging removed, destination untouched
    bool kernelOk = false;      ///< kernel produced Success/Partial (publishable staged tree)
    std::string stagedManifest; ///< manifest.json inside the staging destination
    std::string stagedZip;      ///< zip over the staged tree (when requested and built)
};

/// Stage 1 (main thread). Returns std::nullopt on any typed refusal, with
/// *inlineResult carrying the exact inline-path failure.
std::optional<AssetExportStage> prepareAssetExportStage( const Json::Value &input,
                                                         SpatialToolResult *inlineResult );

/// Stage 2 (worker thread). @p shouldStop cooperatively cancels; a cancelled
/// run removes the staging tree and returns .cancelled set (the destination
/// was never touched). Worker exceptions propagate to the caller's future.
AssetExportOutcome runAssetExportStage( const AssetExportStage &stage,
                                        const std::function<bool()> &shouldStop = {} );

/// Stage 3 (main thread): rename the staged tree/zip onto the requested
/// destination and repoint manifestPath/zipPath in the envelope. Publish
/// races map to the kernel's fail-closed envelopes; the staging destination
/// is removed on failure.
SpatialToolResult commitAssetExportStage( const AssetExportStage &stage,
                                          const AssetExportOutcome &outcome );

/// Best-effort removal of the stage's staging tree and staging zip. Called
/// when a packaged outcome is dropped without reaching the commit stage
/// (cancel landing in the host-drop window, worker exception) so no
/// `.exp-rs-copilot-*` residue survives.
void abandonAssetExportStaging( const AssetExportStage &stage );

} // namespace sicnu::agent::spatial_tools
