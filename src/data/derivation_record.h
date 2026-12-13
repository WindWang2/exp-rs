#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <optional>

#include "asset_types.h"
#include "collection_types.h"
#include "data_result.h"

namespace sicnu::data
{

/// One algorithm input as recorded for provenance: the Data Asset identity and
/// the exact revision that was read, plus band references and the value domain
/// where applicable. It is a plain value with no live handles.
struct DerivationInput
{
  AssetId assetId;
  AssetRevision revision;
  QStringList bandReferences;
  QString valueDomain;

  friend bool operator==( const DerivationInput &, const DerivationInput & ) = default;
};

/// True when @a key is platform output vocabulary — the same vocabulary
/// TaskCenter's findOutputPathInParams uses to LOCATE a destination: keys
/// containing "output" or "result" case-insensitively. Whatever such a key
/// carries is a destination, not a source (#726: the fingerprint parameter
/// filter and the fingerprint input collector share this ONE vocabulary
/// instead of re-deriving it per call site).
bool isOutputVocabularyKey( const QString &key );

/// Input-side counterpart of TaskCenter's findOutputPathInParams (#698):
/// collects parameter values that are existing file paths across ALL parameter
/// keys — real inputs also ride under names like "before"/"after", "pan"/"ms"
/// or "postfire", so keying the scan on "input"-like names silently dropped
/// those lineage edges (#718). The run's own destination is excluded twice:
/// values under "output"/"result"-like keys (TaskCenter's own output-key
/// vocabulary — "resultRaster", "modelOut"-style spellings ride there too)
/// never count as inputs, AND the caller's known output path(s) are excluded
/// by value, so a re-run over an existing output can never record the output
/// as its own source regardless of which key carried it. Placeholder
/// references that STILL start with '$' after substitution are collected as
/// unresolved input references (#727) — they cannot resolve to an asset, so
/// they surface in unresolvedPaths instead of vanishing from provenance.
/// Non-path strings are ignored — only paths that exist on disk as files at
/// commit time can be resolved into lineage records. String, string-list and
/// variant-list values are all considered.
/// ONE implementation shared by the tool-call dispatcher and the CLI pipeline
/// runner.
QStringList findInputPathsInParams( const QVariantMap &params,
                                    const QStringList &excludePaths = QStringList() );

/// Resolved input lineage for one run: paths that map to a registered asset
/// become DerivationInput records (asset id + the revision that was present);
/// anything else is kept in unresolvedPaths so provenance reports it instead
/// of dropping it silently. Matching is canonical (symlink-resolving): a
/// parameter path spelled through a symlink resolves to the registered asset
/// exactly as the asset's canonicalized source (#698 review, #718).
struct InputLineage
{
  QVector<DerivationInput> inputs;
  QStringList unresolvedPaths;
  std::optional<CollectionId> collectionId;
  quint64 collectionRevision = 0;
};

InputLineage resolveInputLineage( class DataManager *dataManager, const QStringList &paths );

/// Parameter-aware input lineage resolution: resolves standard file paths,
/// plus temporal collections (`collection` UUID or descriptor path) and
/// inline scenes (`scenes` array) into authoritative `DerivationInput`
/// records, preserving collection identity and scene-level revisions.
InputLineage resolveInputLineageForParams( class DataManager *dataManager,
                                          const QVariantMap &params,
                                          const QStringList &excludePaths = QStringList() );

/// Structured, serializable record describing how a derived Data Asset was
/// produced: algorithm ID and version, a snapshot of the parameters, the input
/// Asset IDs with their revisions, the output Asset ID, and execution
/// information (task reference, software version, completion timestamp).
///
/// It is a plain value with no live handles and no credentials — sensitive
/// authentication material is excluded by construction; only the non-secret
/// `authConfigId` reference may appear, consistent with the Data Asset
/// descriptor rules.
struct DerivationRecord
{
  QString algorithmId;
  QString algorithmVersion;
  /// Snapshot of the algorithm parameters. JSON-native by type, so it
  /// serializes losslessly by construction. It carries algorithm inputs only
  /// (band indices, thresholds, output options) — never credential material;
  /// remote access is represented solely by `authConfigId` below.
  QJsonObject parameters;
  QVector<DerivationInput> inputs;
  /// Input paths the run parameters referenced that could NOT be resolved to
  /// registered Data Assets when the record was built (not yet registered,
  /// mis-spelled, or produced mid-pipeline). Diagnostics-only (#698): the raw
  /// reference is preserved here instead of being dropped silently — the
  /// lineage graph records what resolved, and this records what did not.
  QStringList unresolvedInputPaths;
  AssetId outputAssetId;
  QString taskReference;
  QString softwareVersion;
  QDateTime completedAtUtc;
  /// Hex execution fingerprint of the producing execution, when the caller
  /// computed one (#726 revision-convergence contract): re-publishing an
  /// artifact whose producing execution is unchanged (same fingerprint) is a
  /// silent registration reuse — no revision bump — while a different
  /// fingerprint (or a changed structure snapshot) still advances the
  /// revision. Empty for direct imports without a fingerprint.
  QString executionFingerprint;
  /// Non-secret authentication configuration reference for the execution
  /// context (e.g. the auth config used to reach remote inputs). Never a
  /// password, token, or other credential material.
  QString authConfigId;
  QString workflowId;
  QString workflowRunId;
  QString stepId;
  /// Authoritative workspace temporal collection identity when the run consumed
  /// a registered TemporalCollectionRecord.
  std::optional<CollectionId> collectionId;
  quint64 collectionRevision = 0;
  /// Set to true when the result was served from the ExecutionResultCache
  /// rather than newly computed.
  bool cacheHit = false;

  QJsonObject toJson() const;

  /// Parses a record from JSON. Returns a `derivation.invalid` diagnostic when
  /// an Asset ID string is present but not a valid Asset ID.
  static Result<DerivationRecord> fromJson( const QJsonObject &json );

  friend bool operator==( const DerivationRecord &, const DerivationRecord & ) = default;
};

/// Builds a DerivationRecord for a completed algorithm task: algorithm id,
/// parameter snapshot, task reference, and completion timestamp. The output
/// Asset ID is stamped by DataManager::attachDerivationRecord. Shared by the
/// CLI pipeline runner and TaskCenter-backed committers so every produced
/// asset records the same provenance shape. When the caller resolved the run's
/// input paths against the catalog, the resolved lineage rides in `inputs`
/// and anything unresolvable in `unresolvedInputPaths` (#698).
inline DerivationRecord makeTaskDerivation( const QString &algorithmId,
                                            const QJsonObject &parameters,
                                            const QString &taskReference,
                                            QVector<DerivationInput> inputs = {},
                                            const QStringList &unresolvedInputPaths = {},
                                            std::optional<CollectionId> collectionId = std::nullopt,
                                            quint64 collectionRevision = 0,
                                            bool cacheHit = false )
{
  DerivationRecord record;
  record.algorithmId = algorithmId;
  // No per-operator version exists in AlgorithmDescriptor / the registries
  // yet; stamp the platform algorithm version so exported provenance stops
  // carrying an empty field (#698), matching the synchronous
  // asset_index_pipeline commit path.
  record.algorithmVersion = QStringLiteral( "1.0" );
  record.parameters = parameters;
  record.inputs = std::move( inputs );
  record.unresolvedInputPaths = unresolvedInputPaths;
  record.taskReference = taskReference;
  record.softwareVersion = QStringLiteral( "SICNU GEO RS 1.0" );
  record.completedAtUtc = QDateTime::currentDateTimeUtc();
  record.collectionId = collectionId;
  record.collectionRevision = collectionRevision;
  record.cacheHit = cacheHit;
  return record;
}

/// Builds a DerivationRecord for a workflow run step execution. Like
/// makeTaskDerivation, the caller may stamp the resolved input lineage (#698).
inline DerivationRecord makeWorkflowDerivation( const QString &algorithmId,
                                                const QJsonObject &parameters,
                                                const QString &workflowId,
                                                const QString &workflowRunId,
                                                const QString &stepId,
                                                const QString &taskReference = QString(),
                                                QVector<DerivationInput> inputs = {},
                                                const QStringList &unresolvedInputPaths = {},
                                                std::optional<CollectionId> collectionId = std::nullopt,
                                                quint64 collectionRevision = 0,
                                                bool cacheHit = false )
{
  DerivationRecord record;
  record.algorithmId = algorithmId;
  record.algorithmVersion = QStringLiteral( "1.0" );
  record.parameters = parameters;
  record.workflowId = workflowId;
  record.workflowRunId = workflowRunId;
  record.stepId = stepId;
  record.taskReference = taskReference;
  record.softwareVersion = QStringLiteral( "SICNU GEO RS 1.0" );
  record.inputs = std::move( inputs );
  record.unresolvedInputPaths = unresolvedInputPaths;
  record.completedAtUtc = QDateTime::currentDateTimeUtc();
  record.collectionId = collectionId;
  record.collectionRevision = collectionRevision;
  record.cacheHit = cacheHit;
  return record;
}

} // namespace sicnu::data
