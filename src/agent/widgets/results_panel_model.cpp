// results_panel_model.cpp — see results_panel_model.h for the contract.
#include "results_panel_model.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QMap>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace sicnu::agent
{

namespace
{

QString humanBytes( qint64 bytes )
{
    if ( bytes < 0 )
        return QStringLiteral( "-" );
    if ( bytes < 1024 )
        return QStringLiteral( "%1 B" ).arg( bytes );
    if ( bytes < 1024 * 1024 )
        return QStringLiteral( "%1 KiB" ).arg( bytes / 1024.0, 0, 'f', 1 );
    if ( bytes < 1024LL * 1024 * 1024 )
        return QStringLiteral( "%1 MiB" ).arg( bytes / ( 1024.0 * 1024 ), 0, 'f', 1 );
    return QStringLiteral( "%1 GiB" ).arg( bytes / ( 1024.0 * 1024 * 1024 ), 0, 'f', 2 );
}

bool matchesFilter( const sicnu::outputs::OutputRecord &record, const QString &text, const QString &state )
{
    if ( !state.isEmpty() && sicnu::outputs::outputStateToString( record.state ) != state.toStdString() )
        return false;
    if ( text.isEmpty() )
        return true;
    const QString haystack = QStringLiteral( "%1\n%2\n%3\n%4" )
                                 .arg( QString::fromStdString( record.displayName ),
                                       QString::fromStdString( record.path ),
                                       QString::fromStdString( record.executionId ),
                                       QString::fromStdString( record.assetId ) );
    return haystack.contains( text, Qt::CaseInsensitive );
}

} // namespace

ResultsPanelModel::ResultsPanelModel( QObject *parent )
    : QAbstractItemModel( parent )
{
}

ResultsPanelModel::~ResultsPanelModel() = default;

void ResultsPanelModel::setRecords( QVector<sicnu::outputs::OutputRecord> records )
{
    m_records = std::move( records );
    rebuild();
}

void ResultsPanelModel::applyFilter( const QString &text, const QString &state )
{
    m_filterText = text;
    m_filterState = state;
    rebuild();
}

void ResultsPanelModel::rebuild()
{
    beginResetModel();
    m_groups.clear();
    // Group by execution; groups order most-recent-run first (same ordering
    // contract as OutputCatalog: completedAtMs desc), outputs within a group
    // keep the snapshot's order.
    QMap<QString, int> groupIndexByExecution;
    QVector<long long> latestMs;
    for ( const sicnu::outputs::OutputRecord &record : m_records )
    {
        if ( !matchesFilter( record, m_filterText, m_filterState ) )
            continue;
        const QString executionId = QString::fromStdString( record.executionId );
        int index = groupIndexByExecution.value( executionId, -1 );
        if ( index < 0 )
        {
            Group fresh;
            fresh.executionId = executionId;
            m_groups.push_back( fresh );
            index = m_groups.size() - 1;
            groupIndexByExecution.insert( executionId, index );
            latestMs.push_back( record.completedAtMs );
        }
        m_groups[index].outputs.push_back( record );
        latestMs[index] = qMax( latestMs[index], record.completedAtMs );
    }
    // Stable sort the groups by their most recent output, newest first
    // (permutation of indices — stable_sort keeps first-sighting order on
    // timestamp ties).
    QVector<int> order;
    order.reserve( m_groups.size() );
    for ( int i = 0; i < m_groups.size(); ++i )
        order.push_back( i );
    std::stable_sort( order.begin(), order.end(),
                      [&latestMs]( int a, int b )
                      { return latestMs[a] > latestMs[b]; } );
    QVector<Group> sorted;
    sorted.reserve( m_groups.size() );
    for ( int i : order )
        sorted.push_back( std::move( m_groups[i] ) );
    m_groups = std::move( sorted );
    endResetModel();
}

int ResultsPanelModel::rowCount( const QModelIndex &parent ) const
{
    if ( parent.column() > 0 )
        return 0;
    if ( !parent.isValid() )
        return m_groups.size();
    return groupFor( parent ) ? m_groups[parent.row()].outputs.size() : 0;
}

int ResultsPanelModel::columnCount( const QModelIndex & ) const
{
    return ColumnCount;
}

const ResultsPanelModel::Group *ResultsPanelModel::groupFor( const QModelIndex &index ) const
{
    if ( !index.isValid() || index.internalPointer() != nullptr )
        return nullptr;
    if ( index.row() < 0 || index.row() >= m_groups.size() )
        return nullptr;
    return &m_groups[index.row()];
}

const sicnu::outputs::OutputRecord *ResultsPanelModel::recordFor( const QModelIndex &index ) const
{
    if ( !index.isValid() || index.internalPointer() == nullptr )
        return nullptr;
    const QModelIndex parentIndex = parent( index );
    const Group *group = groupFor( parentIndex );
    if ( !group || index.row() < 0 || index.row() >= group->outputs.size() )
        return nullptr;
    return &group->outputs[index.row()];
}

QModelIndex ResultsPanelModel::index( int row, int column, const QModelIndex &parent ) const
{
    if ( row < 0 || column < 0 || column >= ColumnCount )
        return {};
    if ( !parent.isValid() )
    {
        if ( row >= m_groups.size() )
            return {};
        return createIndex( row, column, nullptr );
    }
    const Group *group = groupFor( parent );
    if ( !group || row >= group->outputs.size() )
        return {};
    // Internal pointer encodes the group row so recordFor can locate it even
    // after intermediate resets.
    return createIndex( row, column,
                        const_cast<Group *>( &m_groups[parent.row()] ) );
}

QModelIndex ResultsPanelModel::parent( const QModelIndex &child ) const
{
    if ( !child.isValid() || child.internalPointer() == nullptr )
        return {};
    const auto *group = static_cast<const Group *>( child.internalPointer() );
    const int row = static_cast<int>( group - m_groups.constData() );
    if ( row < 0 || row >= m_groups.size() )
        return {};
    return createIndex( row, 0, nullptr );
}

Qt::ItemFlags ResultsPanelModel::flags( const QModelIndex &index ) const
{
    Qt::ItemFlags base = QAbstractItemModel::flags( index );
    base |= Qt::ItemIsSelectable | Qt::ItemIsEnabled;
    // Phase-2 (WP D): artifact rows drag out (run groups do not).
    if ( recordFor( index ) )
        base |= Qt::ItemIsDragEnabled;
    return base;
}

QStringList ResultsPanelModel::mimeTypes() const
{
    return { QString::fromLatin1( kOutputRecordsMimeType ), QStringLiteral( "text/uri-list" ) };
}

QMimeData *ResultsPanelModel::mimeData( const QModelIndexList &indexes ) const
{
    // One record per dragged artifact row (group rows carry no record), and
    // no duplicates when several columns of a row ride the selection.
    QJsonArray records;
    QList<QUrl> urls;
    QSet<QString> seen;
    for ( const QModelIndex &index : indexes )
    {
        const sicnu::outputs::OutputRecord *record = recordFor( index );
        if ( !record )
            continue;
        const QString identity = QString::fromStdString( record->executionId + "/" + record->assetId );
        if ( seen.contains( identity ) )
            continue;
        seen.insert( identity );
        QJsonObject entry;
        entry.insert( QStringLiteral( "executionId" ), QString::fromStdString( record->executionId ) );
        entry.insert( QStringLiteral( "assetId" ), QString::fromStdString( record->assetId ) );
        entry.insert( QStringLiteral( "path" ), QString::fromStdString( record->path ) );
        entry.insert( QStringLiteral( "displayName" ), QString::fromStdString( record->displayName ) );
        records.append( entry );
        urls.append( QUrl::fromLocalFile( QString::fromStdString( record->path ) ) );
    }
    if ( records.isEmpty() )
        return nullptr;
    auto *mime = new QMimeData();
    mime->setData( QString::fromLatin1( kOutputRecordsMimeType ),
                   QJsonDocument( records ).toJson( QJsonDocument::Compact ) );
    mime->setUrls( urls );
    return mime;
}

QVariant ResultsPanelModel::data( const QModelIndex &index, int role ) const
{
    if ( !index.isValid() )
        return {};

    if ( const sicnu::outputs::OutputRecord *record = recordFor( index ) )
    {
        switch ( role )
        {
            case Qt::DisplayRole:
                switch ( index.column() )
                {
                    case ColumnName:
                        return QString::fromStdString( record->displayName );
                    case ColumnExecution:
                        return QString::fromStdString( record->executionId );
                    case ColumnState:
                    {
                        const QString state = QString::fromStdString(
                            sicnu::outputs::outputStateToString( record->state ) );
                        if ( record->state == sicnu::outputs::OutputState::Orphaned )
                            return QStringLiteral( "%1 (%2)" ).arg(
                                state, tr( "file missing" ) );
                        return state;
                    }
                    case ColumnSize:
                        return humanBytes( record->sizeBytes );
                    case ColumnTime:
                        return QDateTime::fromMSecsSinceEpoch( record->completedAtMs )
                            .toString( QStringLiteral( "yyyy-MM-dd HH:mm" ) );
                    default:
                        return {};
                }
            case Qt::ToolTipRole:
                return QString::fromStdString( record->path );
            case AssetIdRole:
                return QString::fromStdString( record->assetId );
            case ExecutionIdRole:
                return QString::fromStdString( record->executionId );
            case PathRole:
                return QString::fromStdString( record->path );
            case StateRole:
                return QString::fromStdString( sicnu::outputs::outputStateToString( record->state ) );
            case LineageReferencedRole:
                return record->lineageReferenced;
            default:
                return {};
        }
    }

    if ( const Group *group = groupFor( index ) )
    {
        if ( role == Qt::DisplayRole && index.column() == ColumnName )
            return QStringLiteral( "%1 · %2 %3" )
                .arg( group->executionId )
                .arg( group->outputs.size() )
                .arg( tr( "outputs" ) );
        if ( role == ExecutionIdRole )
            return group->executionId;
    }
    return {};
}

QVariant ResultsPanelModel::headerData( int section, Qt::Orientation orientation, int role ) const
{
    if ( orientation != Qt::Horizontal || role != Qt::DisplayRole )
        return {};
    switch ( section )
    {
        case ColumnName:
            return tr( "Name" );
        case ColumnExecution:
            return tr( "Execution" );
        case ColumnState:
            return tr( "State" );
        case ColumnSize:
            return tr( "Size" );
        case ColumnTime:
            return tr( "Completed" );
        default:
            return {};
    }
}

} // namespace sicnu::agent
