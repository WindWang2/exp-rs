// chunked_run.h — the chunked-operator adoption kit (Execution Runtime
// Convergence 11.0, WP-G).
//
// ONE entry point that gives an existing or new operator the whole execution
// substrate without hand-rolling another tile loop:
//
//   auto result = runChunkedOperator( name(), canonicalParamsJson, context,
//                                      partition, kernel, sink, options );
//
// What the kit provides by construction (previously per-operator hand-rolled
// or missing — see docs/execution/ADOPTION_GUIDE.md):
//   - TileRun identity from the operator id + canonical params (partition
//     digest included) — resume/publication gates are correct by construction;
//   - bounded streaming via ChunkPipeline (queue-capped) OR crash-safe
//     resumable execution via ResumableTileRun (journal + checkpoint +
//     exactly-once publication marker);
//   - cancellation bridged from RSOperatorContext (flag AND callback) at
//     between-tiles granularity; progress bridged to context.reportProgress;
//   - typed error envelope: the chunk family maps onto RSOperatorError codes
//     (Cancelled / CorruptArtifactData / ResourceBudgetExceeded / ...);
//   - optional hard RAM admission through the ExecutionGovernor.
//
// Old APIs are untouched: this is purely additive. Domain operators adopt it
// incrementally (this track ships a synthetic reference adopter in
// tests/test_chunk_adoption_11.cpp, NOT a new builtin operator).
#pragma once

#include "rs_operator_context.h"
#include "runtime/chunk/chunk_pipeline.h"
#include "runtime/chunk/resumable_tile_run.h"
#include "runtime/chunk/tile_run_contract.h"

#include "data/asset_types.h"
#include "data/derivation_record.h"

#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Json
{
class Value;
}

namespace sicnu
{
class OutputCommitSeam;
}

namespace sicnu::operators
{

/// Computes ONE tile's buffer: receives the tile spec (geometry incl. halo);
/// returns exactly spec.bufferElementCount() floats (halo included).
using ChunkTileKernel = std::function<std::vector<float>( const sicnu::runtime::chunk::TileSpec & )>;

/// Transactional output publication specification bridging ChunkedRun to the output-commit seam (sicnu::OutputCommitter implements it).
struct ChunkedOutputCommitSpec
{
    sicnu::OutputCommitSeam *committer = nullptr;
    QString tempPath;
    QString stablePath;
    sicnu::data::AssetKind kind = sicnu::data::AssetKind::Raster;
    sicnu::data::PersistencePolicy persistence = sicnu::data::PersistencePolicy::SessionTemporary;
    bool autoLoad = false;
    sicnu::data::DerivationRecord derivation;
};

struct ChunkedRunOptions
{
    /// Execution mode: resumable sequential (default; crash-safe, O(1 tile)
    /// memory) or bounded pipeline (streaming throughput; no resume).
    enum class Mode
    {
        Resumable,
        Pipeline
    };
    Mode mode = Mode::Resumable;

    /// Durable-state base path for resume mode. Empty → context.workDir() +
    /// "/chunked-" + run identity key. SHOULD live next to the final output
    /// (not inside a swept scratch root).
    std::string resumeStateBase;
    /// Scratch root for resumable tile files. Empty → context.workDir().
    std::string scratchRoot;
    std::uint64_t checkpointIntervalTiles = 64;
    /// Pipeline mode: per-queue capacity bound.
    std::uint32_t pipelineQueueCapacity = 2;
    /// Hard RAM admission (bytes; 0 = skip admission). Refusal surfaces as
    /// RSOperatorError(ResourceBudgetExceeded) BEFORE any tile runs.
    std::uint64_t ramBudgetBytes = 0;
    /// Optional final publication callback (resumable mode): called once all
    /// tiles were sinked; must be atomic-rebuildable (.part → rename).
    std::function<void()> publish;

    /// Optional proof callback (resumable mode, R8): when the PUBLISHED
    /// marker hits, decide whether the declared output is still current.
    /// Return false + reason to demote the hit to a rebuild. Empty → the
    /// kit's default: a commitSpec run verifies its stablePath exists, is
    /// non-empty, and — when the artifact carries a finalize manifest —
    /// passes that manifest's independent integrity gate (digest + shape);
    /// a publish-only run (no commitSpec) has no declared artifact path, so
    /// the marker stays truth (R5) — supply this callback there to make the
    /// claim verifiable.
    std::function<bool( std::string &reason )> verifyPublishedOutput;

    /// Optional output-commit seam bridge (sicnu::OutputCommitter) for transactional atomic publish-then-swap
    /// and DataManager asset registration.
    std::optional<ChunkedOutputCommitSpec> commitSpec;

    /// Sweep scratch tile directory (<scratchRoot>/rt-<identityKey>) on successful completion.
    /// The .published marker remains intact for exactly-once bypass. Defaults to true.
    bool cleanupScratchOnSuccess = true;
};

/// Parses one chunked-execution mode parameter value (R10-A/PR-5).
///
/// Accepted shapes: "pipeline"/"resumable" strings, or a bool (true
/// normalizes to resumable — the crash-safe default; false leaves @p mode
/// at its current/default value). A JSON null counts as unset. Every other
/// shape throws RSOperatorError(InvalidParameter) naming @p paramName and
/// the received value/type — mode switches are reproducibility-relevant and
/// must never silently fall back to the default mode.
///
/// @return true when the value was recognized (applied or normalized),
///         false when unset (absent/null — caller leaves the default).
bool parseChunkedModeValue( const Json::Value &value, const char *paramName,
                            ChunkedRunOptions::Mode *mode );

struct ChunkedRunResult
{
    std::uint64_t totalTiles = 0;
    std::uint64_t tilesComputed = 0;
    std::uint64_t tilesReused = 0; ///< verified disk attach (resumable mode)
    bool alreadyPublished = false; ///< PUBLISHED marker hit: zero kernel work
    QString publishedAssetId;      ///< DataManager AssetId string on commit
};

using ChunkedRunSummary = ChunkedRunResult;

/// Runs the chunked computation. @p sink receives every tile exactly once
/// per execution, in index order (from verified disk on resume). Throws
/// RSOperatorError on failure/cancellation; ChunkedRunResult on success.
ChunkedRunResult runChunkedOperator(
    const std::string &operatorId, const Json::Value &canonicalParams,
    RSOperatorContext &context, const sicnu::runtime::chunk::TileRunPartition &partition,
    sicnu::runtime::chunk::TileRunDeterminism determinism,
    const ChunkTileKernel &kernel,
    const std::function<void( const sicnu::runtime::chunk::TilePayload & )> &sink,
    const ChunkedRunOptions &options = {} );

} // namespace sicnu::operators
