// retention_records.h — audit records for generated-output retention
// evaluations (Outputs management track, GOAL 05 / WP-E). Schema
// `sicnu.retention-record/1`; persisted through the workspace governance
// audit trail (WorkspaceService::audit, GovernanceStore::appendAudit) so
// retention has ONE audited store — no second persistence layer.
//
// Timestamp convention: `evaluatedAtMs` is epoch milliseconds. JSON writes
// it as a double (JSON numbers beyond 2^53 are lossy for int64 writers; ms
// precision fits comfortably) and reads it back to qint64 — one helper
// round-trips both directions so no caller hand-converts.
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace sicnu::workspace
{

class WorkspaceService;

struct RetentionRecord
{
    inline static const QString kSchema = QStringLiteral( "sicnu.retention-record/1" );

    /// Epoch milliseconds (see the header note on the double convention).
    qint64 evaluatedAtMs = 0;
    /// true when the plan was informational only (nothing applied).
    bool dryRun = true;
    /// Which surface produced the evaluation ("preferences", "cli", …).
    QString actor;
    int kept = 0;
    int archived = 0;
    int purged = 0;
    int markedOrphaned = 0;
    long long totalBytes = 0;
    /// Files whose deletion failed during an applied run — surfaced, never
    /// hidden (the evaluation continues; the failure is audited).
    QStringList failed;

    /// Serializes with evaluatedAtMs as a JSON double.
    QJsonObject toJson() const;

    /// Parses and validates the schema marker; std::nullopt on a foreign
    /// schema or malformed document.
    static std::optional<RetentionRecord> fromJson( const QJsonObject &json );

    /// Appends one record to the workspace audit trail (actor
    /// "retention", action "outputs.retention", entity "asset"/"*"). Returns
    /// false when the service is unavailable or the audit write failed.
    static bool append( WorkspaceService &service, const RetentionRecord &record );

    /// Reads the most recent retention records from the audit trail
    /// (newest first, bounded by @p limit). Records with a foreign schema in
    /// the detail object are skipped.
    static QList<RetentionRecord> tail( WorkspaceService &service, int limit = 20 );
};

} // namespace sicnu::workspace
