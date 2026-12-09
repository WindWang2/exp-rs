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
//   metrics.json       protocol + metrics
//   provenance.json    lineage slice around the run
//   README.md          human-readable cover
//   checksums.txt      SHA-256 of every bundle file
//
// Payload bytes are NOT copied by default (stable refs + digests); the
// portable mode copies capped bytes, mirroring the workspace bundle's
// policy. Export never writes secrets: the environment passes the denylist
// again before serialization. Schema v1 has no workflow.json member: when
// the executable is a workflow, its submitted definition is pinned as the
// canonical parameters inside run_config.json rather than duplicated under
// a second, unspecified layout.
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
    // #1458: no portableMaxBytes here on purpose. Portable is refused below,
    // so a cap field could never be honored and only advertised a capability
    // this exporter does not have (the field used to sit here unused).
    // The capped-payload implementation lives in data/governance/repro_bundle.h,
    // which honours its own portableMaxBytes for the bundles it writes.
    /// Software revision of the EXPORTING build (stamped into software.json).
    QString currentSoftwareRevision;
};

struct ReproductionBundleReport
{
    /// True when the bundle directory, including checksums.txt, was
    /// completely published. Non-fatal evidence degradations (for example an
    /// unresolved optional dataset manifest copy or a truncated lineage
    /// feed) are disclosed in warnings without clearing ok.
    bool ok = false;
    QString bundlePath;
    /// Total files materialized in the bundle directory, including
    /// manifest.json and checksums.txt once publication completes.
    int fileCount = 0;
    /// Hard export failures. Nonempty implies ok=false and no complete
    /// integrity root was published (possibly because no file could be
    /// written at all).
    QStringList errors;
    /// Consumer-facing messages. For backward compatibility this remains a
    /// superset: on failure it includes the error text; on success it carries
    /// only non-fatal degradation disclosures.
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

  private:
    const ExperimentStore &m_experimentStore;
    const dataset::DatasetStore &m_datasetStore;
};

} // namespace sicnu::experiment
