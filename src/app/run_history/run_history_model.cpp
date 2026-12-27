/***************************************************************************
  app/run_history/run_history_model.cpp — see run_history_model.h.
 ***************************************************************************/

#include "app/run_history/run_history_model.h"

#include <QDateTime>

namespace sicnu::app
{

RunHistoryModel::RunHistoryModel( QObject *parent )
    : QAbstractTableModel( parent )
{
}

void RunHistoryModel::setRecords( const QVector<sicnu::run_history::RunRecord> &records )
{
    beginResetModel();
    m_records = records;
    if ( m_records.size() > kMaxRows )
        m_records.resize( kMaxRows ); // defensive: the store caps at 10,000
    endResetModel();
}

const sicnu::run_history::RunRecord *RunHistoryModel::recordAtRow( int row ) const
{
    if ( row < 0 || row >= m_records.size() )
        return nullptr;
    return &m_records[row];
}

QString RunHistoryModel::identityAtRow( int row ) const
{
    const sicnu::run_history::RunRecord *record = recordAtRow( row );
    return record ? QString::fromStdString( record->executionId ) : QString();
}

int RunHistoryModel::rowForIdentity( const QString &executionId ) const
{
    for ( int row = 0; row < m_records.size(); ++row )
        if ( QString::fromStdString( m_records[row].executionId ) == executionId )
            return row;
    return -1;
}

QStringList RunHistoryModel::distinctAlgorithms() const
{
    QStringList algorithms;
    for ( const sicnu::run_history::RunRecord &record : m_records )
    {
        const QString id = QString::fromStdString( record.algorithmId );
        if ( !id.isEmpty() && !algorithms.contains( id ) )
            algorithms.append( id );
    }
    algorithms.sort();
    return algorithms;
}

int RunHistoryModel::rowCount( const QModelIndex &parent ) const
{
    return parent.isValid() ? 0 : m_records.size();
}

int RunHistoryModel::columnCount( const QModelIndex &parent ) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant RunHistoryModel::data( const QModelIndex &index, int role ) const
{
    if ( !index.isValid() || index.row() >= m_records.size()
         || index.column() < 0 || index.column() >= ColumnCount )
        return QVariant();
    const sicnu::run_history::RunRecord &record = m_records[index.row()];

    if ( role == Qt::ToolTipRole )
    {
        return QStringLiteral( "%1 · %2\n%3" )
            .arg( QString::fromStdString( record.executionId ),
                  QString::fromStdString( record.algorithmId ),
                  QString::fromStdString( record.status ) );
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
        default:
            return QVariant();
    }
}

// Keep tr() fully qualified for the same moc/lupdate runtime-context contract
// documented in run_history_dialog.cpp.
QVariant RunHistoryModel::headerData( int section, Qt::Orientation orientation, int role ) const
{
    if ( orientation != Qt::Horizontal || role != Qt::DisplayRole )
        return QVariant();
    switch ( section )
    {
        case Algorithm:
            return sicnu::app::RunHistoryModel::tr( "Algorithm" );
        case Status:
            return sicnu::app::RunHistoryModel::tr( "Status" );
        case Surface:
            return sicnu::app::RunHistoryModel::tr( "Source" );
        case Finished:
            return sicnu::app::RunHistoryModel::tr( "Finished" );
        case Duration:
            return sicnu::app::RunHistoryModel::tr( "Duration" );
        case Outputs:
            return sicnu::app::RunHistoryModel::tr( "Outputs" );
        case Pinned:
            return sicnu::app::RunHistoryModel::tr( "Pinned" );
        default:
            return QVariant();
    }
}

} // namespace sicnu::app
