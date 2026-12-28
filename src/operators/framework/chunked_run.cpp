// chunked_run.cpp — see chunked_run.h for the adoption-kit contract.
#include "chunked_run.h"

#include "chunk_error_bridge.h"
#include "rs_operator_error.h"

#include "geospatial/io/finalize_manifest.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "runtime/chunk/memory_planner.h"
#include "runtime/exec/execution_governor.h"

#include "platform/portable.h"
#include "processing/framework/output_committer.h"
#include <QFile>
#include <QFileInfo>

#include <json/json.h>
#include <json/writer.h>

#include <filesystem>
#include <stdexcept>
#include <utility>

namespace sicnu::operators
{

using namespace sicnu::runtime::chunk;

namespace
{

std::uint64_t hashBytes( const std::string &s )
{
    return tileCheckpointInputIdentity( s );
}

/// Deterministic identity inputs: the operator's stable id + its canonical
/// parameter JSON (adapters keep params canonical; kernel-version changes
/// belong IN the params so implementations drift the identity).
std::uint64_t operatorIdentityOf( const std::string &operatorId )
{
    return hashBytes( "op:" + operatorId );
}

std::uint64_t inputIdentityOf( const Json::Value &canonicalParams )
{
    Json::FastWriter writer; // fixed formatting: same value ⇒ same bytes
    return hashBytes( writer.write( canonicalParams ) );
}

/// R31-T01 WP04: the finalize manifest is the platform's content-identity
/// sidecar — the same one `io:verify_dataset` gates on. A chunked-run
/// artifact that CARRIES one must keep a truthful one across a republish:
/// the manifest the published-claim probe verifies has to describe the
/// bytes that now stand at the stable path, otherwise every later marker
/// hit would demote forever on a stale declaration. An artifact with no
/// manifest keeps none (a first publication fabricates no provenance).
/// A manifest that cannot be re-derived fails the run closed: publishing
/// bytes under a manifest that declares different bytes would let a later
/// marker hit serve them as current.
void refreshFinalizeManifestIfPresent( const QString &stablePath,
                                       sicnu::data::AssetKind kind )
{
    const std::string mainPath = stablePath.toStdString();
    if ( !QFile::exists(
           QString::fromStdString( sicnu::geo::io::finalizeManifestPath( mainPath ) ) ) )
        return;

    sicnu::geo::io::FinalizeManifestFields fields;
    fields.producer = "chunked_run";
    try
    {
        if ( kind == sicnu::data::AssetKind::Vector )
        {
            fields.driver = sicnu::geo::inspectVector( mainPath ).driver;
        }
        else
        {
            const sicnu::geo::RasterMetadata meta = sicnu::geo::inspectRaster( mainPath );
            fields.driver = meta.driver;
            fields.width = meta.width;
            fields.height = meta.height;
            fields.bandCount = meta.bandCount;
            fields.dtype = meta.bands.empty() ? std::string() : meta.bands.front().dtype;
            fields.crsAuthid = meta.crs.authid;
        }
        sicnu::geo::io::writeFinalizeManifest(
            mainPath, sicnu::geo::io::buildFinalizeManifest( mainPath, fields ) );
    }
    catch ( const std::exception &error )
    {
        throw RSOperatorError(
            ErrorCode::FileNotWritable,
            std::string( "published output manifest cannot be refreshed: " )
                + error.what() );
    }
}

/// R31-T01 WP04: framework-level proof that a PUBLISHED-marker hit still
/// stands for current bytes. Existence + non-empty is the floor for
/// artifacts that carry no finalize manifest (legacy outputs predate the
/// sidecar); when one IS carried, the independent integrity gate decides —
/// a replaced artifact (same path, different bytes) demotes the hit to a
/// rebuild instead of serving stale bytes as a zero-work success.
bool publishedOutputProvesCurrent( const QString &stablePath, std::string &reason )
{
    QFileInfo info( stablePath );
    if ( !info.exists() || !info.isFile() )
    {
        reason = "declared output is missing: " + stablePath.toStdString();
        return false;
    }
    if ( info.size() <= 0 )
    {
        reason = "declared output is empty: " + stablePath.toStdString();
        return false;
    }
    if ( QFile::exists(
           QString::fromStdString( sicnu::geo::io::finalizeManifestPath(
               stablePath.toStdString() ) ) ) )
    {
        const sicnu::geo::io::ManifestVerifyReport report =
            sicnu::geo::io::verifyDataset( stablePath.toStdString() );
        if ( !report.verified )
        {
            reason = "published output fails its finalize manifest: "
                     + stablePath.toStdString();
            for ( const sicnu::geo::io::ManifestIssue &issue : report.issues )
                reason += " [" + issue.code + "]";
            return false;
        }
    }
    return true;
}

TileRunSpec makeSpec( const std::string &operatorId, const Json::Value &canonicalParams,
                      const TileRunPartition &partition, TileRunDeterminism determinism )
{
    TileRunSpec spec;
    spec.identity.operatorIdentity = operatorIdentityOf( operatorId );
    spec.identity.inputIdentity = inputIdentityOf( canonicalParams );
    spec.identity.partitionDigest = tileRunPartitionDigest( partition );
    spec.partition = partition;
    spec.determinism = determinism;
    return spec;
}

/// Hard RAM admission gate. Returns the queue capacity the run must use:
/// the requested one when the plan admits it, the planner's RECOMMENDED
/// capacity when the plan is ReduceConcurrency (a reduced plan admitted at
/// the requested capacity would execute above the run's own budget — the
/// exact failure the gate exists to prevent), and throws AdmissionRefused
/// (→ ResourceBudgetExceeded through the chunk error bridge) on Refuse.
/// The Spill rung stays unreachable here by design: this adoption kit's
/// gate is RAM-only and request.allowSpill is deliberately left unset —
/// external-memory operators opt in through the governor directly.
std::uint32_t admitThroughGovernor( const ChunkedRunOptions &options,
                                    const TileRunPartition &partition,
                                    std::uint32_t queueCapacity )
{
    if ( options.ramBudgetBytes == 0 )
        return queueCapacity;
    // Pure planning (no filesystem side effects): the planner IS the gate;
    // the governor object exists for hosts that also need its enforced
    // scratch/write budgets, not for this decision.
    TileMemoryRequest request;
    request.tileWidth = static_cast<std::uint32_t>( partition.tileWidth );
    request.tileHeight = static_cast<std::uint32_t>( partition.tileHeight );
    request.haloPixels = static_cast<std::uint32_t>( partition.halo );
    request.bands = static_cast<std::uint32_t>( partition.bands );
    request.stageCount = 0;
    request.requestedQueueCapacity = queueCapacity;
    request.budgetBytes = options.ramBudgetBytes;
    const TileMemoryPlan plan = planTileMemory( request );
    if ( plan.action == TileMemoryPlan::Action::Refuse )
        throw sicnu::runtime::exec::AdmissionRefused( plan.reason );
    if ( plan.action == TileMemoryPlan::Action::ReduceConcurrency
         && plan.recommendedQueueCapacity > 0
         && plan.recommendedQueueCapacity < queueCapacity )
        return plan.recommendedQueueCapacity;
    return queueCapacity;
}

ChunkedRunResult runResumable( const TileRunSpec &spec, RSOperatorContext &context,
                               const ChunkTileKernel &kernel,
                               const std::function<void( const TilePayload & )> &sink,
                               const ChunkedRunOptions &options )
{
    // GCC 16 rejects a ?: mixing filesystem::path and std::string operands —
    // type both arms explicitly. Decode UTF-8 through pathFromUtf8/pathToUtf8
    // so non-ASCII Windows paths survive round-trips (#2938).
    std::filesystem::path workDir = context.workDir().empty()
                                        ? std::filesystem::temp_directory_path()
                                        : sicnu::portable::pathFromUtf8( context.workDir() );
    const std::string scratchRoot =
        options.scratchRoot.empty() ? sicnu::portable::pathToUtf8( workDir ) : options.scratchRoot;
    const std::string stateBase =
        options.resumeStateBase.empty()
            ? sicnu::portable::pathToUtf8(
                  workDir / sicnu::portable::pathFromUtf8( "chunked-" + tileRunIdentityKey( spec.identity ) ) )
            : options.resumeStateBase;

    ResumableTileRun::Config cfg;
    cfg.scratchRoot = scratchRoot;
    cfg.statePath = stateBase;
    cfg.checkpointIntervalTiles = options.checkpointIntervalTiles;

    ResumableTileRun run( spec, cfg );

    TileRunCancelSource cancel;
    cancel.flag = context.cancelFlag();
    cancel.predicate = [&context] { return context.isCancelled(); };

    std::uint64_t done = 0;
    const std::uint64_t total = spec.partition.totalTiles();

    std::optional<QString> publishedAssetId;
    bool commitFailed = false;
    bool commitSucceeded = false;

    // Shared by the commit (publish callback) and the cache-hit reconcile
    // below: one place decides what the committer is asked for.
    const auto buildCommitRequest = [&options]() {
        sicnu::AlgorithmOutputRequest req;
        req.kind = options.commitSpec->kind;
        req.tempPath = options.commitSpec->tempPath;
        req.stablePath = options.commitSpec->stablePath;
        req.persistence = options.commitSpec->persistence;
        req.autoLoad = options.commitSpec->autoLoad;
        req.derivation = options.commitSpec->derivation;
        return req;
    };

    ResumableTileRun::Callbacks cb;
    // R8 published-claim verification: the marker alone must not green-light
    // a run whose declared artifact no longer exists. The operator's own
    // callback (content identity) wins; otherwise a commitSpec run falls
    // back to the generic stable-path probe (exists + non-empty, plus the
    // finalize-manifest integrity gate when the artifact carries one — see
    // publishedOutputProvesCurrent). A publish-only run declares no artifact
    // path the kit can name — the marker stays truth there unless the
    // operator supplies the callback.
    cb.publishedOutputValid = options.verifyPublishedOutput;
    if ( !cb.publishedOutputValid && options.commitSpec )
    {
        const QString stablePath = options.commitSpec->stablePath;
        cb.publishedOutputValid = [stablePath]( std::string &reason ) {
            return publishedOutputProvesCurrent( stablePath, reason );
        };
    }
    cb.compute = [&kernel]( const TileSpec &tileSpec ) {
        std::vector<float> buffer = kernel( tileSpec );
        auto owned = std::make_shared<std::vector<float>>( std::move( buffer ) );
        return TilePayload{ tileSpec, std::move( owned ) };
    };
    cb.consume = [&]( const TilePayload &payload ) {
        sink( payload );
        ++done;
        context.reportProgress( static_cast<double>( done ) / static_cast<double>( total ),
                                "chunked run" );
    };
    cb.publish = [&]() {
        if ( options.publish )
        {
            options.publish();
        }
        if ( options.commitSpec )
        {
            const auto commitResult =
                options.commitSpec->committer->commit( buildCommitRequest() );
            if ( !commitResult )
            {
                commitFailed = true;
                const QString diag = commitResult.diagnostics().isEmpty()
                    ? QStringLiteral( "OutputCommitter commit failed" )
                    : commitResult.diagnostics().first().message;
                throw RSOperatorError( ErrorCode::FileNotWritable, diag.toStdString() );
            }
            publishedAssetId = commitResult.value().toString();
            // EN-08-F08 (same contract as runPipelineMode below): once the
            // commit has published and registered the asset, the temporary is
            // no longer an uncommitted artifact. A failure AFTER this point
            // (the finalize-manifest refresh) must fail the run closed but
            // must never send it down the pre-commit abandon/discard path and
            // misreport the published asset as failed.
            commitSucceeded = true;
            // R31-T01 WP04: the publish above replaced the bytes at the
            // stable path. When that artifact carries a finalize manifest,
            // re-derive it from the standing bytes so the next marker hit
            // verifies against what is actually on disk (fail-closed: a
            // manifest declaring other bytes must never outlive them).
            refreshFinalizeManifestIfPresent( options.commitSpec->stablePath,
                                              options.commitSpec->kind );
        }
    };

    ChunkedRunResult result;
    runWithChunkErrorTranslation( [&] {
        try
        {
            const auto runResult = run.execute( cancel, cb );
            result.totalTiles = runResult.totalTiles;
            result.tilesComputed = runResult.tilesComputed;
            result.tilesReused = runResult.tilesReused;
            result.alreadyPublished = runResult.alreadyPublished;
            if ( publishedAssetId )
                result.publishedAssetId = *publishedAssetId;
            // R30-T04 WP04: a PUBLISHED-marker hit returns before the
            // publish callback ever ran, so THIS run committed nothing and
            // holds no asset reference — correct file, incomplete delivery
            // state. Reconcile the already-published artifact with the
            // catalog: an existing registration resolves to its Asset ID
            // (same catalog), a fresh/lost registration is restored from
            // the standing file (new catalog after restart). Reconcile
            // failure is a commit-class failure: the artifact stands, but
            // the caller must not read the hit as a delivered output.
            if ( runResult.alreadyPublished && options.commitSpec
                 && result.publishedAssetId.isEmpty() )
            {
                const auto reconcileResult =
                    options.commitSpec->committer->reconcilePublished(
                        buildCommitRequest() );
                if ( !reconcileResult )
                {
                    commitFailed = true;
                    const QString diag = reconcileResult.diagnostics().isEmpty()
                        ? QStringLiteral( "OutputCommitter reconcile failed" )
                        : reconcileResult.diagnostics().first().message;
                    throw RSOperatorError( ErrorCode::FileNotWritable,
                                           diag.toStdString() );
                }
                result.publishedAssetId = reconcileResult.value().toString();
            }
        }
        catch ( const sicnu::runtime::chunk::ChunkCancelled & )
        {
            // Cooperative cancellation: leave journal and committed tiles intact for resume.
            throw;
        }
        catch ( const RSOperatorError &e )
        {
            if ( e.code() == ErrorCode::Cancelled )
            {
                // Cooperative cancellation: leave journal and committed tiles intact for resume.
                throw;
            }
            if ( commitFailed || commitSucceeded )
            {
                // Commit failure: leave scratch and temp in place for
                // diagnosis. EN-08-F08: a post-commit failure (finalize-manifest
                // refresh) fails the run closed, but the published asset stands
                // — sweeping scratch/discard here would treat it like a
                // never-committed run.
                throw;
            }
            // Abnormal non-resumable failure: sweep scratch and discard temporary outputs.
            run.abandon();
            if ( options.commitSpec && options.commitSpec->committer )
            {
                options.commitSpec->committer->discardTemporary( options.commitSpec->tempPath );
            }
            throw;
        }
        catch ( ... )
        {
            if ( cancel.cancelled() )
            {
                // Cooperative cancellation: leave journal and committed tiles intact for resume.
                throw;
            }
            if ( commitFailed || commitSucceeded )
            {
                // Same commit/post-commit contract as the RSOperatorError path.
                throw;
            }
            // Abnormal non-resumable failure: sweep scratch and discard temporary outputs.
            run.abandon();
            if ( options.commitSpec && options.commitSpec->committer )
            {
                options.commitSpec->committer->discardTemporary( options.commitSpec->tempPath );
            }
            throw;
        }
        // Success-path scratch cleanup runs OUTSIDE the try: a concurrent
        // run momentarily holding the state lock (#1766) must not convert a
        // published, marker-written run into abandon() + temp discard.
        // Leftover scratch is inert (the sweep / next run cleans it).
        if ( options.cleanupScratchOnSuccess )
        {
            try
            {
                run.cleanupAfterPublish();
            }
            catch ( const sicnu::runtime::chunk::ChunkRunLockHeld & )
            {
                // best-effort cleanup only — see comment above
            }
        }
        return 0;
    } );
    return result;
}

ChunkedRunResult runPipelineMode( const TileRunSpec &spec, RSOperatorContext &context,
                                  const ChunkTileKernel &kernel,
                                  const std::function<void( const TilePayload & )> &sink,
                                  const ChunkedRunOptions &options,
                                  std::uint32_t queueCapacity )
{
    const ChunkCancelBridge bridge( context );
    const std::uint64_t total = spec.partition.totalTiles();

    // Cancellation bridges BOTH context shapes: the pipeline polls the
    // context's own flag when one exists, and the bodies poll
    // throwIfCancelled() so callback-based contexts stop at the same
    // between-tiles granularity (same pattern as fused_chain).
    auto producer = [&kernel, &spec, &bridge, total,
                     next = std::uint64_t { 0 }]( TilePayload &out ) mutable {
        bridge.throwIfCancelled();
        if ( next >= total )
            return false;
        const TileSpec tileSpec = tileSpecAt( spec.partition, next++ );
        auto buffer = std::make_shared<std::vector<float>>( kernel( tileSpec ) );
        out = TilePayload{ tileSpec, std::move( buffer ) };
        return true;
    };

    ChunkPipeline::Config cfg;
    cfg.queueCapacity = queueCapacity;
    ChunkPipeline pipeline( producer, {}, [&bridge, &sink]( TilePayload &&p ) {
        bridge.throwIfCancelled();
        sink( p );
        return true;
    }, cfg );
    bridge.wire( pipeline );

    pipeline.setProgressCallback( [&context]( double fraction ) {
        context.reportProgress( fraction, "chunked run" );
    } );

    std::optional<QString> publishedAssetId;
    bool commitFailed = false;
    bool commitSucceeded = false;

    try
    {
        runWithChunkErrorTranslation( [&pipeline] {
            pipeline.run();
            return 0;
        } );

        if ( options.publish )
        {
            options.publish();
        }
        if ( options.commitSpec )
        {
            sicnu::AlgorithmOutputRequest req;
            req.kind = options.commitSpec->kind;
            req.tempPath = options.commitSpec->tempPath;
            req.stablePath = options.commitSpec->stablePath;
            req.persistence = options.commitSpec->persistence;
            req.autoLoad = options.commitSpec->autoLoad;
            req.derivation = options.commitSpec->derivation;

            const auto commitResult = options.commitSpec->committer->commit( req );
            if ( !commitResult )
            {
                commitFailed = true;
                const QString diag = commitResult.diagnostics().isEmpty()
                    ? QStringLiteral( "OutputCommitter commit failed" )
                    : commitResult.diagnostics().first().message;
                throw RSOperatorError( ErrorCode::FileNotWritable, diag.toStdString() );
            }
            publishedAssetId = commitResult.value().toString();
            // The commit publishes and registers the output before the manifest
            // continuity refresh below. Once this point is reached the temporary
            // is no longer an uncommitted artifact: a refresh failure must not
            // send the run down the pre-commit discard path and misreport the
            // published asset as failed.
            commitSucceeded = true;
            refreshFinalizeManifestIfPresent( options.commitSpec->stablePath,
                                              options.commitSpec->kind );
        }
    }
    catch ( ... )
    {
        if ( !commitFailed && !commitSucceeded && options.commitSpec && options.commitSpec->committer )
        {
            options.commitSpec->committer->discardTemporary( options.commitSpec->tempPath );
        }
        throw;
    }

    ChunkedRunResult result;
    result.totalTiles = total;
    result.tilesComputed = total;
    if ( publishedAssetId )
        result.publishedAssetId = *publishedAssetId;
    return result;
}

} // namespace

ChunkedRunResult runChunkedOperator(
    const std::string &operatorId, const Json::Value &canonicalParams,
    RSOperatorContext &context, const TileRunPartition &partition,
    TileRunDeterminism determinism, const ChunkTileKernel &kernel,
    const std::function<void( const TilePayload & )> &sink, const ChunkedRunOptions &options )
{
    if ( operatorId.empty() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "chunked run: operatorId is required" );
    if ( !kernel || !sink )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "chunked run: kernel and sink are required" );

    if ( options.commitSpec )
    {
        if ( !options.commitSpec->committer )
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "chunked run: OutputCommitter is null in ChunkedOutputCommitSpec" );
        if ( options.commitSpec->tempPath.trimmed().isEmpty() || options.commitSpec->stablePath.trimmed().isEmpty() )
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "chunked run: tempPath and stablePath must not be empty in ChunkedOutputCommitSpec" );
    }

    const TileRunSpec spec = makeSpec( operatorId, canonicalParams, partition, determinism );

    // Hard admission first (fail before any work): AdmissionRefused maps to
    // ResourceBudgetExceeded through the chunk error bridge below. The gate
    // also returns the queue capacity the planner recommends when the budget
    // only fits a reduced shape — the pipeline runs at THAT capacity, never
    // above the run's own budget (R15-C C11/C12 F1).
    std::uint32_t effectiveQueueCapacity = options.pipelineQueueCapacity;
    runWithChunkErrorTranslation( [&] {
        effectiveQueueCapacity = admitThroughGovernor(
            options, partition,
            options.mode == ChunkedRunOptions::Mode::Pipeline
                ? options.pipelineQueueCapacity
                : 1 );
        return 0;
    } );

    if ( options.mode == ChunkedRunOptions::Mode::Pipeline )
        return runPipelineMode( spec, context, kernel, sink, options, effectiveQueueCapacity );
    return runResumable( spec, context, kernel, sink, options );
}

namespace
{

/// jsoncpp 1.9.6 has no Value::typeName(); name the received shape for the
/// typed parameter errors below.
const char *jsonTypeName( const Json::Value &value )
{
    switch ( value.type() )
    {
        case Json::nullValue: return "null";
        case Json::intValue:
        case Json::uintValue: return "integer";
        case Json::realValue: return "number";
        case Json::stringValue: return "string";
        case Json::booleanValue: return "boolean";
        case Json::arrayValue: return "array";
        case Json::objectValue: return "object";
    }
    return "unknown";
}

} // namespace

bool parseChunkedModeValue( const Json::Value &value, const char *paramName,
                            ChunkedRunOptions::Mode *mode )
{
    if ( value.isNull() )
        return false;
    if ( value.isBool() )
    {
        // Bool form normalizes explicitly (R10-A/PR-5): true = resumable
        // (the crash-safe default), false = keep the default — a bool is
        // never silently stringified into a non-matching pseudo-enum.
        if ( value.asBool() )
            *mode = ChunkedRunOptions::Mode::Resumable;
        return true;
    }
    if ( value.isString() )
    {
        const std::string m = value.asString();
        if ( m == "pipeline" )
        {
            *mode = ChunkedRunOptions::Mode::Pipeline;
            return true;
        }
        if ( m == "resumable" )
        {
            *mode = ChunkedRunOptions::Mode::Resumable;
            return true;
        }
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               std::string( paramName )
                                   + " must be \"pipeline\" or \"resumable\" (or a bool); got "
                                     "string \""
                                   + m + "\"" );
    }
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           std::string( paramName )
                               + " must be \"pipeline\" or \"resumable\" (or a bool); got "
                                 "a non-string "
                           + jsonTypeName( value ) + " value" );
}

} // namespace sicnu::operators
