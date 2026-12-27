// src/data/output_commit_seam.h — the output-commit contract the operator
// layer programs against (arch-debt-layer2).
//
// Before this header, src/operators included the concrete committer header
// (processing/framework/output_committer.h) to declare commit parameters —
// an operators -> processing include, the direction WP C exists to end. The
// contract's vocabulary (AssetKind, PersistencePolicy, AssetId,
// DerivationRecord, Result) is data-module vocabulary, so the declarations
// live here, at the layer every consumer already depends on; the concrete
// QObject implementation stays in processing
// (sicnu::OutputCommitter, which implements this seam). Names keep their
// historical namespace (sicnu, not sicnu::data) so existing call sites do
// not churn.
#pragma once

#include <QString>

#include "data/asset_types.h"
#include "data/data_result.h"
#include "data/derivation_record.h"

namespace sicnu
{

/// Request describing one algorithm output to commit transactionally.
struct AlgorithmOutputRequest
{
  /// Kind of output. Selects the validation provider (raster vs vector).
  sicnu::data::AssetKind kind = sicnu::data::AssetKind::Raster;
  /// Path the algorithm wrote its result to. Consumed (moved) on success.
  QString tempPath;
  /// Final, stable path the output is published to. Must be on the same
  /// filesystem as `tempPath` for an atomic rename.
  QString stablePath;
  /// Persistence policy for the registered Data Asset. Defaults to
  /// `SessionTemporary` — algorithm outputs survive the session but are not
  /// written into the `.qgz` project until explicitly promoted.
  sicnu::data::PersistencePolicy persistence = sicnu::data::PersistencePolicy::SessionTemporary;
  /// When true, the committer emits `displayRequested` once the asset is
  /// registered. Defaults to false: display is opt-in, never automatic.
  bool autoLoad = false;
  /// Provenance attached to the registered asset. `outputAssetId` is stamped
  /// by the committer with the freshly-registered Asset ID.
  sicnu::data::DerivationRecord derivation;
};

using CommitResult = sicnu::data::Result<sicnu::data::AssetId>;

/// Transactional commit seam for algorithm outputs, performed as a distinct
/// step after an algorithm reports success. Operators and the chunked-run
/// framework depend on this abstract shape only; the concrete
/// processing-side committer (sicnu::OutputCommitter, a QObject emitting
/// displayRequested/outputCommitted) is injected by the host or task
/// assembly. See processing/framework/output_committer.h for the behavioral
/// contract (validation, atomic publish, registration, provenance,
/// fail-closed semantics).
class OutputCommitSeam
{
  public:
    virtual ~OutputCommitSeam() = default;

    /// Commits `request` transactionally. On failure returns structured
    /// diagnostics and leaves the catalog and stable path untouched.
    virtual CommitResult commit( const AlgorithmOutputRequest &request ) = 0;

    /// Reconciles an artifact that is ALREADY published at `stablePath` with
    /// the catalog (same contract as the concrete committer's
    /// reconcilePublished: dedup by source key, refresh-on-drift,
    /// fail-closed on kind change).
    virtual CommitResult reconcilePublished( const AlgorithmOutputRequest &request ) = 0;

    /// Discards a temporary output from a failed or cancelled task. Removes
    /// `tempPath` if present. Registers nothing and publishes nothing.
    virtual void discardTemporary( const QString &tempPath ) = 0;
};

} // namespace sicnu
