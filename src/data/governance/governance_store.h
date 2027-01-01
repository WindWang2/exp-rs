// governance_store.h — persistent workspace governance store (Platform 3.0).
//
// Single SQLite database (WAL) next to the project file that indexes and
// governs every first-class project entity: asset enrichment mirror, datasets,
// results (+ lifecycle), workflow-run index, experiments, queryable lineage
// edges, smart collections, exports, path mappings and the audit log.
//
// Design contracts:
//   - DataManager stays the runtime asset authority; the assets table here is
//     a durable mirror + governance enrichment (fingerprints, sensor, ...).
//   - interactive queries are paged and bounded (kMaxPageSize, like
//     WorkspaceCatalog); the explicitly documented export/reconciliation
//     scans below are caller-limited and use limit<=0 for a complete
//     materialization (project save / ghost reconciliation own that cost);
//   - bulk mutations batch into single transactions (ingest 100k in batches);
//   - schema_version'd with forward tolerance: a NEWER schema opens read-only;
//   - thread-affine like DataManager (one connection, guarded by a mutex, so
//     off-thread pipeline batches may marshal through the same object).
#pragma once

#include "governance_types.h"

#include <QPair>
#include <QSet>
#include <QReadWriteLock>
#include <QString>
#include <QVector>

#include <memory>
#include <optional>

namespace sicnu::workspace
{

/// Governance enrichment row for one asset. Identity/structure fields mirror
/// sicnu::data::CatalogAsset so the mirror upsert is a single call.
struct GovernedAsset
{
    QString assetId;
    QString sourceKey;
    QString canonicalSource;
    QString kind;                 ///< raster|vector|remote_map|virtual_raster
    QString state;                ///< DataManager AssetState (string form)
    QString persistence;          ///< project|session|task
    QString displayName;
    QString parentCollectionId;
    qint64 acquisitionMs = 0;
    quint64 revision = 1;
    QJsonObject metadata;
    QStringList aliases;

    // --- governance enrichment ---
    QString contentFingerprint;   ///< content digest (empty = not computed)
    qint64 sizeBytes = -1;        ///< -1 = unknown
    qint64 mtimeMs = 0;
    qint64 verifiedMs = 0;        ///< last integrity verification stamp (0 = never)
    QString format;               ///< GDAL/OGR driver short name
    QString crs;
    qint64 bandCount = -1;
    QString bandRoles;            ///< comma-joined semantic roles
    QString sensor;
    QString modality;             ///< optical|sar|dem|...
    QString availability;         ///< fresh|stale|unverified
    QStringList tags;             ///< governance tags (entity_kind='asset')
    qint64 createdAtMs = 0;
    qint64 updatedAtMs = 0;
};

class GovernanceStore
{
  public:
    static constexpr qint64 kMaxPageSize = 500;

    GovernanceStore() = default;
    ~GovernanceStore();
    GovernanceStore( const GovernanceStore & ) = delete;
    GovernanceStore &operator=( const GovernanceStore & ) = delete;

    /// Opens (creating if needed) the store. Forward tolerance: a newer
    /// schema_version opens READ-ONLY (writes fail with store.read_only).
    bool open( const QString &dbPath, QString *errorOut = nullptr );
    void close();
    bool isOpen() const
    {
        QReadLocker lifecycleGuard( &m_lifecycle );
        return m_impl != nullptr;
    }
    bool isReadOnly() const;
    QString schemaVersion() const;
    /// True when the last query iteration or statement step ended in an error
    /// (prevents mid-scan silent drops, PR #1481 Thread #14 / DB-01).
    bool stepFailed() const;
    /// Path the store was opened with (remembered independently of the
    /// writable gov_meta table so read-only stores report it too).
    QString storePath() const
    {
        QReadLocker lifecycleGuard( &m_lifecycle );
        return m_storePath;
    }
    /// Folds the WAL into the main DB file (PRAGMA wal_checkpoint(TRUNCATE))
    /// so the DB file alone is safe to copy (backup/snapshot contract).
    /// Returns false when the store is closed or the checkpoint could not be
    /// completed — callers must then refuse to copy the DB alone.
    bool checkpointForBackup();

    // --- assets -------------------------------------------------------------
    Result<void> upsertAsset( const GovernedAsset &asset );
    Result<void> upsertAssets( const QVector<GovernedAsset> &assets );  // one transaction
    /// What still references an asset (12.0): dataset memberships, result
    /// inputs, run outputs and downstream lineage edges. Bounded by
    /// @p limit; the evidence `removeAsset` refuses on.
    struct AssetReference
    {
        QString kind;      ///< "dataset_member"|"result_input"|"run_output"|"lineage_downstream"
        QString entityId;  ///< dataset / result / run / downstream asset id
        QString detail;    ///< role or edge context for humans
    };
    /// Bounded per relationship family (up to 4 × @p limit rows total).
    QVector<AssetReference> collectAssetReferences( const QString &assetId,
                                                    qint64 limit = 1000 ) const;
    /// Removal policy (12.0): an asset still referenced by a dataset
    /// membership, result input, run output or downstream lineage edge is
    /// NEVER removed silently. Refuse (the default) fails with
    /// `store.asset_referenced`; the caller resolves the references first.
    /// Cascade keeps the legacy single-transaction relationship cleanup for
    /// the one caller that mirrors an already-decided authority (the
    /// WorkspaceService slot propagating a DataManager removal).
    enum class RemoveAssetPolicy
    {
        Refuse,
        Cascade,
    };
    Result<void> removeAsset( const QString &assetId,
                              RemoveAssetPolicy policy = RemoveAssetPolicy::Refuse );
    std::optional<GovernedAsset> assetById( const QString &assetId ) const;
    std::optional<GovernedAsset> assetByPath( const QString &path ) const;  // alias lookup
    /// Assets whose stored fingerprint equals @p digest (relink lookup).
    QVector<GovernedAsset> assetsByFingerprint( const QString &digest, qint64 limit = 32 ) const;
    QVector<GovernedAsset> allAssets( qint64 limit = -1 ) const;  // bounded callers only
    /// Lightweight id scan for ghost reconciliation (no hydration).
    /// limit<=0 is the complete caller-bounded export/reconciliation scan.
    QVector<QString> assetIds( qint64 limit = -1 ) const;
    qint64 assetCount() const;
    /// Real COUNT(*) totals for every entity family (issue #758-3: summary
    /// counts derived from page-bounded listings clamped at the page size).
    struct EntityCounts
    {
        qint64 assets = 0;
        qint64 datasets = 0;
        qint64 results = 0;
        qint64 runs = 0;
        qint64 experiments = 0;
        qint64 smartCollections = 0;
        qint64 exports = 0;
        qint64 orphanResults = 0;
    };
    EntityCounts entityCounts() const;

    // --- tags (any entity kind) ---------------------------------------------
    Result<void> setTags( const QString &entityKind, const QString &entityId, const QStringList &tags );
    Result<void> addTag( const QString &entityKind, const QString &entityId, const QString &tag );
    QStringList tagsOf( const QString &entityKind, const QString &entityId ) const;
    /// Every tag row (entityKind, entityId, tag) — project save serialization.
    struct TagRow
    {
        QString entityKind;
        QString entityId;
        QString tag;
    };
    /// limit<=0 is the complete project-save serialization scan.
    QVector<TagRow> allTags( qint64 limit = -1 ) const;
    /// Bulk tag inside one transaction; returns number of rows touched.
    Result<qint64> bulkTag( const QVector<QString> &entityIds, const QString &entityKind, const QString &tag );

    // --- datasets -----------------------------------------------------------
    Result<void> upsertDataset( const DatasetRecord &dataset );
    Result<void> removeDataset( const QString &datasetId );
    std::optional<DatasetRecord> datasetById( const QString &datasetId ) const;
    /// limit<=0 = unbounded — reserved for the project-save serialization
    /// path; every interactive caller must keep the kMaxPageSize bound.
    QVector<DatasetRecord> datasets( qint64 limit = kMaxPageSize ) const;

    // --- results ------------------------------------------------------------
    Result<void> upsertResult( const ResultRecord &result );
    Result<void> removeResult( const QString &resultId );
    std::optional<ResultRecord> resultById( const QString &resultId ) const;
    QVector<ResultRecord> results( qint64 limit = kMaxPageSize ) const;
    /// Results consuming @p assetId as an input (impact analysis seed).
    QVector<ResultRecord> resultsDependingOnAsset( const QString &assetId ) const;
    /// Results consuming ANY of @p assetIds (single join; impact analysis).
    QVector<ResultRecord> resultsDependingOnAssets( const QStringList &assetIds ) const;
    /// Results without any live producing run/artifact anchor (orphans).
    /// limit<=0 is the complete validation/cleanup scan.
    QVector<ResultRecord> orphanResults( qint64 limit = -1 ) const;

    // --- runs ---------------------------------------------------------------
    Result<void> upsertRun( const RunRecord &run );
    std::optional<RunRecord> runById( const QString &runId ) const;
    QVector<RunRecord> runs( qint64 limit = kMaxPageSize ) const;
    /// Checked single link (issue #758-1): reports failure instead of dropping
    /// the provenance anchor silently.
    Result<void> linkRunOutput( const QString &runId, const QString &assetId );
    /// Batched run->output links (one transaction; bulk mirror path).
    Result<void> addRunOutputs( const QVector<QPair<QString, QString>> &pairs );

    // --- experiments --------------------------------------------------------
    Result<void> upsertExperiment( const ExperimentRecord &experiment );
    Result<void> removeExperiment( const QString &experimentId );
    std::optional<ExperimentRecord> experimentById( const QString &experimentId ) const;
    QVector<ExperimentRecord> experiments( qint64 limit = kMaxPageSize ) const;

    // --- lineage edges ------------------------------------------------------
    struct LineageEdge
    {
        QString outputAssetId;
        QString inputAssetId;
        quint64 inputRevision = 0;
        QString operatorId;
        QString runId;
        QString stepId;
        QString fingerprint;
    };
    /// one transaction; @p replaceOutgoing first drops the named outputs'
    /// existing outgoing edges (re-derivation reconciliation).
    Result<void> addLineageEdges( const QVector<LineageEdge> &edges, bool replaceOutgoing = false );
    /// Transitive upstream (inputs) of @p assetId, breadth-ordered, cycle-safe.
    QVector<QVariantMap> lineageUpstream( const QString &assetId, int maxDepth = 25 ) const;
    /// Transitive downstream (outputs depending on @p assetId).
    QVector<QVariantMap> lineageDownstream( const QString &assetId, int maxDepth = 25 ) const;
    /// Direct edges only (graph export / bundle provenance). Interactive
    /// callers stay bounded by default; pass limit<=0 only for a complete
    /// export/provenance serialization scan.
    QVector<LineageEdge> directEdges( const QString &assetId, bool outgoing,
                                      qint64 limit = kMaxPageSize ) const;

    // --- smart collections --------------------------------------------------
    Result<void> upsertSmartCollection( const SmartCollectionRecord &collection );
    Result<void> removeSmartCollection( const QString &collectionId );
    std::optional<SmartCollectionRecord> smartCollectionById( const QString &collectionId ) const;
    QVector<SmartCollectionRecord> smartCollections() const;

    // --- exports / mappings -------------------------------------------------
    Result<void> upsertExport( const ExportRecord &record );
    QVector<ExportRecord> exports( qint64 limit = kMaxPageSize ) const;
    Result<void> upsertPathMapping( const PathMapping &mapping );
    /// limit<=0 is the complete project-save serialization scan.
    QVector<PathMapping> pathMappings( qint64 limit = -1 ) const;

    // --- unified query (faceted, paged) --------------------------------------
    WorkspacePage query( const WorkspaceQuery &query, const QString &facetField = QString() ) const;

    // --- audit log ----------------------------------------------------------
    struct AuditEntry
    {
        qint64 seq = 0;
        qint64 tsMs = 0;
        QString actor;
        QString action;
        QString entityKind;
        QString entityId;
        QJsonObject detail;
    };
    Result<void> appendAudit( const QString &actor, const QString &action,
                              const QString &entityKind, const QString &entityId,
                              const QJsonObject &detail = {} );
    QVector<AuditEntry> auditTail( qint64 limit = 100 ) const;

    // --- meta ---------------------------------------------------------------
    void setMeta( const QString &key, const QString &value );
    QString meta( const QString &key ) const;
    /// Explicit integrity probe: runs PRAGMA quick_check and reports the result
    /// through GovernanceDiagnostics instead of throwing.
    GovernanceDiagnostic integrityCheck() const;
    /// Wipes all rows (schema retained) — used by rebuild-from-DOM recovery.
    Result<void> clearAll();
    /// Clears the DOCUMENT-owned governed entities (datasets, results, runs,
    /// experiments, smart collections, exports, mappings, tags) while keeping
    /// the derived asset mirror and lineage edges — the authoritative restore
    /// path for v3 reads (review P2-10: stale local rows must not resurrect
    /// entities deleted elsewhere).
    Result<void> clearDocumentEntities();
    /// Removes existing OUTGOING lineage edges of one output (re-derivation
    /// reconciliation, review P2-21: superseded edges must not accumulate).
    Result<void> clearOutgoingLineage( const QString &outputAssetId );

    /// One write transaction around a document restore (UI3-01-F02).
    /// Write methods called on this thread while it is open join the
    /// transaction with savepoints; their own commit does not hit disk.
    /// Destroying the batch without commit() rolls every joined write back,
    /// so a failed restore cannot leave the document tables empty.
    class RestoreBatch
    {
      public:
        explicit RestoreBatch( GovernanceStore &store );
        ~RestoreBatch();
        RestoreBatch( const RestoreBatch & ) = delete;
        RestoreBatch &operator=( const RestoreBatch & ) = delete;

        bool began() const;
        bool commit();
        void rollback();

      private:
        struct State;
        std::unique_ptr<State> m_state;
    };

  private:
    friend class WorkspaceService;
    /// Atomically replace the destination with the live index or a private
    /// staged store. Failed backups leave existing destination data intact.
    bool openSnapshot( const QString &dbPath, const GovernanceStore &source );
    struct Impl;
    // R15-B (#1449): lifecycle lock OUTSIDE the Impl. Every member call holds
    // it shared for its whole duration; open()/close() hold it exclusive, so
    // close() waits for in-flight calls and no call can observe a deleted
    // Impl (its mutex included) or a half-closed connection. Recursive: a
    // member may call another member on the same thread. Calling close() or
    // open() from INSIDE a member call on the same thread is not supported.
    mutable QReadWriteLock m_lifecycle{ QReadWriteLock::Recursive };
    Impl *m_impl = nullptr;
    QString m_storePath;
};

} // namespace sicnu::workspace
