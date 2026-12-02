// retention_records.cpp — see retention_records.h for the contract.
#include "retention_records.h"

#include "governance_store.h"
#include "workspace_service.h"

#include <QJsonArray>

#include <QtMath>

namespace sicnu::workspace
{

namespace
{
// Epoch ms fits a double exactly well below 2^53; the double convention
// keeps every JSON writer (Qt and non-Qt) lossless on the ms value.
double msToDouble( qint64 ms )
{
    return static_cast<double>( ms );
}

qint64 doubleToMs( double value )
{
    if ( !qIsFinite( value ) || value < 0.0 )
        return 0;
    return static_cast<qint64>( value );
}
} // namespace

QJsonObject RetentionRecord::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema" ), kSchema );
    json.insert( QStringLiteral( "evaluatedAt" ), msToDouble( evaluatedAtMs ) );
    json.insert( QStringLiteral( "dryRun" ), dryRun );
    json.insert( QStringLiteral( "actor" ), actor );
    json.insert( QStringLiteral( "kept" ), kept );
    json.insert( QStringLiteral( "archived" ), archived );
    json.insert( QStringLiteral( "purged" ), purged );
    json.insert( QStringLiteral( "markedOrphaned" ), markedOrphaned );
    json.insert( QStringLiteral( "totalBytes" ), static_cast<double>( totalBytes ) );
    QJsonArray failedArray;
    for ( const QString &entry : failed )
        failedArray.append( entry );
    json.insert( QStringLiteral( "failed" ), failedArray );
    return json;
}

std::optional<RetentionRecord> RetentionRecord::fromJson( const QJsonObject &json )
{
    if ( json.value( QStringLiteral( "schema" ) ).toString() != kSchema )
        return std::nullopt;
    if ( !json.contains( QStringLiteral( "evaluatedAt" ) ) )
        return std::nullopt;
    RetentionRecord record;
    record.evaluatedAtMs = doubleToMs( json.value( QStringLiteral( "evaluatedAt" ) ).toDouble() );
    record.dryRun = json.value( QStringLiteral( "dryRun" ) ).toBool( true );
    record.actor = json.value( QStringLiteral( "actor" ) ).toString();
    record.kept = json.value( QStringLiteral( "kept" ) ).toInt( 0 );
    record.archived = json.value( QStringLiteral( "archived" ) ).toInt( 0 );
    record.purged = json.value( QStringLiteral( "purged" ) ).toInt( 0 );
    record.markedOrphaned = json.value( QStringLiteral( "markedOrphaned" ) ).toInt( 0 );
    record.totalBytes = doubleToMs( json.value( QStringLiteral( "totalBytes" ) ).toDouble() );
    const QJsonArray failedArray = json.value( QStringLiteral( "failed" ) ).toArray();
    for ( const QJsonValue &entry : failedArray )
        record.failed.append( entry.toString() );
    return record;
}

bool RetentionRecord::append( WorkspaceService &service, const RetentionRecord &record )
{
    if ( !service.isStoreOpen() )
        return false;
    return service.audit( QStringLiteral( "retention" ), QStringLiteral( "outputs.retention" ),
                          QStringLiteral( "asset" ), QStringLiteral( "*retention-eval*" ),
                          record.toJson() );
}

QList<RetentionRecord> RetentionRecord::tail( WorkspaceService &service, int limit )
{
    QList<RetentionRecord> out;
    if ( !service.isStoreOpen() )
        return out;
    // The audit tail is bounded; walk the newest entries and pick the
    // retention-shaped ones until the limit fills.
    const QVector<GovernanceStore::AuditEntry> entries = service.auditTail( limit * 8 );
    for ( const GovernanceStore::AuditEntry &entry : entries )
    {
        if ( entry.action != QStringLiteral( "outputs.retention" ) )
            continue;
        const auto parsed = RetentionRecord::fromJson( entry.detail );
        if ( parsed )
            out.push_back( *parsed );
        if ( out.size() >= limit )
            break;
    }
    return out;
}

} // namespace sicnu::workspace
