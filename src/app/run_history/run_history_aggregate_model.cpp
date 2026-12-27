/***************************************************************************
  app/run_history/run_history_aggregate_model.cpp — see run_history_aggregate_model.h.
 ***************************************************************************/

#include "app/run_history/run_history_aggregate_model.h"

#include "app/session/recent_projects.h"
#include "data/governance/workspace_service.h"

#include <QDateTime>
#include <QFileInfo>

#include <algorithm>

namespace sicnu::app
{

RunHistoryAggregateModel::RunHistoryAggregateModel( QObject *parent )
    : QAbstractTableModel( parent )
{
}

void RunHistoryAggregateModel::setAggregates(
    const QVector<sicnu::run_history::AggregateRunRecord> &records )
{
    beginResetModel();
    m_records = records;
    if ( m_records.size() > kMaxRows )
        m_records.resize( kMaxRows ); // defensive: bounded visible rows (§17)
    endResetModel();
}

const sicnu::run_history::AggregateRunRecord *RunHistoryAggregateModel::recordAtRow( int row ) const
{
    if ( row < 0 || row >= m_records.size() )
        return nullptr;
    return &m_records[row];
}

QString RunHistoryAggregateModel::identityAtRow( int row ) const
{
    const sicnu::run_history::AggregateRunRecord *entry = recordAtRow( row );
    return entry ? QString::fromStdString( entry->record.executionId ) : QString();
}

int RunHistoryAggregateModel::rowForIdentity( const QString &executionId ) const
{
    for ( int row = 0; row < m_records.size(); ++row )
        if ( QString::fromStdString( m_records[row].record.executionId ) == executionId )
            return row;
    return -1;
}

QStringList RunHistoryAggregateModel::distinctAlgorithms() const
{
    QStringList algorithms;
    for ( const sicnu::run_history::AggregateRunRecord &entry : m_records )
    {
        const QString id = QString::fromStdString( entry.record.algorithmId );
        if ( !id.isEmpty() && !algorithms.contains( id ) )
            algorithms.append( id );
    }
    algorithms.sort();
    return algorithms;
}

int RunHistoryAggregateModel::rowCount( const QModelIndex &parent ) const
{
    return parent.isValid() ? 0 : m_records.size();
}

int RunHistoryAggregateModel::columnCount( const QModelIndex &parent ) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant RunHistoryAggregateModel::data( const QModelIndex &index, int role ) const
{
    if ( !index.isValid() || index.row() >= m_records.size()
         || index.column() < 0 || index.column() >= ColumnCount )
        return QVariant();
    const sicnu::run_history::RunRecord &record = m_records[index.row()].record;
    const sicnu::run_history::AggregateRunRecord &entry = m_records[index.row()];

    if ( role == Qt::ToolTipRole )
    {
        return QStringLiteral( "%1 · %2\n%3\n%4" )
            .arg( QString::fromStdString( record.executionId ),
                  QString::fromStdString( record.algorithmId ),
                  QString::fromStdString( record.status ),
                  QString::fromStdString( entry.projectPath ) );
    }

    switch ( index.column() )
    {
        case Algorithm:
            return QString::fromStdString( record.algorithmId );
        case Status:
            // Painted by RunHistoryDelegate; the raw status rides DisplayRole
            // so tests and screen readers still see the truthful text.
            return QString::fromStdString( record.status );
        case Surface:
            return QString::fromStdString( sicnu::run_history::runSurfaceName( record.surface ) );
        case Finished:
            return record.finishedAtMs > 0
                       ? QDateTime::fromMSecsSinceEpoch( record.finishedAtMs )
                             .toString( QStringLiteral( "yyyy-MM-dd HH:mm:ss" ) )
                       : QStringLiteral( "—" );
        case Duration:
        {
            if ( record.startedAtMs <= 0 || record.finishedAtMs < record.startedAtMs )
                return QStringLiteral( "—" );
            const qint64 ms = record.finishedAtMs - record.startedAtMs;
            if ( ms < 1000 )
                return QStringLiteral( "%1 ms" ).arg( ms );
            if ( ms < 60000 )
                return QStringLiteral( "%1 s" ).arg( static_cast<double>( ms ) / 1000.0, 0, 'f', 1 );
            return QStringLiteral( "%1 m %2 s" )
                .arg( ms / 60000 )
                .arg( ( ms % 60000 ) / 1000 );
        }
        case Outputs:
            return record.outputCount > 0 ? QVariant( record.outputCount ) : QVariant( QStringLiteral( "—" ) );
        case Pinned:
            return record.pinnedAtMs > 0 ? QVariant( true ) : QVariant( false );
        case Project:
            return QString::fromStdString( entry.projectLabel );
        default:
            return QVariant();
    }
}

// Keep tr() fully qualified for the same moc/lupdate runtime-context contract
// documented in run_history_dialog.cpp.
QVariant RunHistoryAggregateModel::headerData( int section, Qt::Orientation orientation,
                                               int role ) const
{
    if ( orientation != Qt::Horizontal || role != Qt::DisplayRole )
        return QVariant();
    switch ( section )
    {
        case Algorithm:
            return sicnu::app::RunHistoryAggregateModel::tr( "Algorithm" );
        case Status:
            return sicnu::app::RunHistoryAggregateModel::tr( "Status" );
        case Surface:
            return sicnu::app::RunHistoryAggregateModel::tr( "Source" );
        case Finished:
            return sicnu::app::RunHistoryAggregateModel::tr( "Finished" );
        case Duration:
            return sicnu::app::RunHistoryAggregateModel::tr( "Duration" );
        case Outputs:
            return sicnu::app::RunHistoryAggregateModel::tr( "Outputs" );
        case Pinned:
            return sicnu::app::RunHistoryAggregateModel::tr( "Pinned" );
        case Project:
            return sicnu::app::RunHistoryAggregateModel::tr( "Project" );
        default:
            return QVariant();
    }
}

std::vector<sicnu::run_history::AggregateVolume> defaultAggregateVolumes(
    const std::string &sessionDir, const std::string &currentStorePath )
{
    std::vector<sicnu::run_history::AggregateVolume> volumes;
    for ( const sicnu::app::session::RecentProjectEntry &entry :
          sicnu::app::session::RecentProjects::list( sessionDir ) )
    {
        if ( entry.path.empty() )
            continue;
        const QString dbPath = sicnu::workspace::WorkspaceService::defaultStorePathFor(
            QString::fromStdString( entry.path ) );
        if ( dbPath.isEmpty() )
            continue;
        QFileInfo projectInfo( QString::fromStdString( entry.path ) );
        volumes.push_back( { dbPath.toStdString(), entry.path,
                             projectInfo.completeBaseName().toStdString() } );
    }
    // The open workspace rides along even when it is not among the recent
    // entries; dedupe keeps it exactly once.
    const auto samePath = [&]( const sicnu::run_history::AggregateVolume &volume )
    { return volume.dbPath == currentStorePath; };
    if ( !currentStorePath.empty()
         && std::none_of( volumes.begin(), volumes.end(), samePath ) )
    {
        const QString projectPath = QString::fromStdString( currentStorePath );
        volumes.push_back( { currentStorePath, std::string(),
                             QFileInfo( projectPath ).completeBaseName().toStdString() } );
    }
    return volumes;
}

} // namespace sicnu::app
