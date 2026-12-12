// reproduction_bundle.h — experiment-scoped reproduction bundles
// (goal §31, ADR 0138).
//
// A bundle is a DIRECTORY capturing everything needed to judge (and where
// possible perform) a replay of one ExperimentRun:
//   manifest.json      bundle schema version + run identity + verdict
//   dataset_refs.json  dataset version pin (id + fingerprint + source refs)
//   split.json         split manifest pin
//   run_config.json    canonical parameters + identity hashes
//   environment.json   allowlisted environment (secret-filtered)
//   software.json      platform/software revisions
//   model_refs.json    model id@version + content digest
//   workflow.json      workflow definition snapshot (when applicable)
//   metrics.json       protocol + metrics
//   provenance.json    lineage slice around the run
//   README.md          human-readable cover
//   checksums.txt      SHA-256 of every bundle file
//
// Payload bytes are NOT copied by default (stable refs + digests); the
// portable mode copies capped bytes, mirroring the workspace bundle's
// policy. Export never writes secrets: the environment passes the denylist
// again before serialization.
#pragma once

#include "experiment_store.h"
#include "lineage.h"

#include <QJsonObject>
#include <QStringList>

#include <functional>

namespace sicnu::dataset
{
class DatasetStore;
}

namespace sicnu::experiment
{

inline constexpr const char *kReproductionBundleSchemaVersion = "1";

/// Shared byte budget for checksums.txt/manifest metadata. The integrity gate
/// rejects an oversized table before parsing ~1M lines; the importer uses the
/// same limit for every metadata read so both layers agree on refusal.
inline constexpr long long kMaxBundleMetadataBytes = 64LL * 1024 * 1024;

/// Documents every bundle consumer requires to be present and verified; the
/// checksum gate additionally covers EVERY file in the bundle directory, so
/// parsed-but-unlisted documents (metrics.json, model_refs.json, …) cannot
/// slip through integrity either.
inline constexpr const char *kRequiredBundleMembers[] = {
    "manifest.json", "run_config.json", "environment.json",
};

/// "Integrity first" gate shared by the exporter's validateBundle and the
/// offline importer: every checksums.txt line must be a well-formed
/// "<sha256>  <name>" entry, every named file must exist and hash-match,
/// every required member must be covered, and every file in the bundle
/// directory must be listed (checksums.txt itself exempt — it cannot list
/// itself). An empty or partially readable checksums.txt is a failure —
/// never a vacuous pass. Appends human-readable reasons and returns false
/// on the first problem.
bool verifyBundleChecksums( const QString &bundleDir, QStringList *reasons );

struct ReproductionBundleOptions
{
    QString outputDir;
    enum class Mode
    {
        Reference, ///< refs + digests only (default)
        Portable,  ///< additionally copy capped payload bytes into data/
    };
    Mode mode = Mode::Reference;
    /// Byte budget for Mode::Portable payload copies into data/ (mirrors
    /// data/governance/repro_bundle.h's 20 GiB cap). When payloads exceed this
    /// cap, the exporter cleans partial data/ files, degrades manifest.mode to
    /// "reference", and records a warning so manifest.json never misrepresents
    /// bundled bytes.
    qint64 portableMaxBytes = 20LL * 1024 * 1024 * 1024;
    /// Optional path boundary predicate for Mode::Portable payload copies.
    /// When set, any candidate file whose canonical path is rejected is
    /// skipped (and a warning is recorded) so sandboxed callers such as MCP
    /// cannot copy files outside their workspace boundary.
    std::function<bool( const QString & )> payloadPathAllowed;
    /// Software revision of the EXPORTING build (stamped into software.json).
    QString currentSoftwareRevision;
};

struct ReproductionBundleReport
{
    bool ok = false;
    QString bundlePath;
    int fileCount = 0;
    int payloadFileCount = 0;
    qint64 copiedBytes = 0;
    bool degradedToReference = false;
    /// Hard export failures. Nonempty implies ok=false and no complete
    /// integrity root was published. Warnings remain the consumer-facing
    /// superset for backward compatibility.
    QStringList errors;
    QStringList warnings;
    QJsonObject toJson() const;
};

/// One numeric metric comparison between an exported bundle and a replayed run.
struct ReplayMetricDiff
{
    QString key;
    double expected = 0.0;
    double actual = 0.0;
    double absDiff = 0.0;
    bool withinTolerance = false;
    QJsonObject toJson() const;
};

/// Result of comparing an exported reproduction bundle's recorded metrics
/// against a replayed run (e.g. on another machine).
struct ReplayComparisonReport
{
    bool ok = false;
    QString bundlePath;
    QString expectedRunId;
    QString actualRunId;
    double tolerance = 1e-6;
    int matchedCount = 0;
    int mismatchedCount = 0;
    QStringList missingKeys;
    QVector<ReplayMetricDiff> diffs;
    QStringList warnings;
    QJsonObject toJson() const;
};

/// External availability checks the experiment module cannot do itself
/// (model catalog, operator registry, workflow store). Every hook answers
/// "is X currently available/valid"; unwired hooks answer BestEffort, never
/// a fake Exact.
struct ReproductionHooks
{
    /// (modelId, modelDigest) → still resolvable with matching digest?
    std::function<bool( const QString &modelId, const QString &modelDigest )> modelAvailable;
    /// operator/workflow id → executable with the current install?
    std::function<bool( const QString &algorithmId )> algorithmAvailable;
    /// workflowId → definition parses against the current engine?
    std::function<bool( const QString &workflowId )> workflowValid;
    /// artifact path → file exists (and size matches when > 0)?
    std::function<bool( const QString &path, qint64 sizeBytes )> artifactAvailable;
};

struct ReproductionValidation
{
    dataset::ReproductionLevel level = dataset::ReproductionLevel::Impossible;
    QStringList reasons;   ///< evidence per check, pass or fail
    QJsonObject toJson() const;
};

class ReproductionBundleExporter
{
  public:
    ReproductionBundleExporter( const ExperimentStore &experimentStore,
                                const dataset::DatasetStore &datasetStore );

    ReproductionBundleReport exportRun( const QString &runId,
                                        const ReproductionBundleOptions &options ) const;

    /// Validates an exported bundle directory (or an in-memory record).
    ReproductionValidation validateBundle( const QString &bundleDir,
                                           const ReproductionHooks &hooks ) const;

    /// Integrity-first numerical comparison between a bundle's recorded
    /// metrics.json and a replayed run in the local ExperimentStore.
    ReplayComparisonReport compareBundleWithRun( const QString &bundleDir,
                                                 const QString &actualRunId,
                                                 double tolerance = 1e-6 ) const;

  private:
    const ExperimentStore &m_experimentStore;
    const dataset::DatasetStore &m_datasetStore;
};

} // namespace sicnu::experiment
