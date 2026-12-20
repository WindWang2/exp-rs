/***************************************************************************
  app/run_history/run_history_delegate.cpp — see run_history_delegate.h.
 ***************************************************************************/

#include "app/run_history/run_history_delegate.h"

#include "app/design_tokens.h"
#include "app/run_history/run_history_model.h"

#include <QPainter>

namespace sicnu::app
{

RunHistoryDelegate::RunHistoryDelegate( QObject *parent )
    : QStyledItemDelegate( parent )
{
}

QColor RunHistoryDelegate::statusColor( const QString &status, bool dark )
{
    if ( status == QLatin1String( "completed" ) )
        return SicnuUi::Tokens::statusOk( dark );
    if ( status == QLatin1String( "failed" ) )
        return SicnuUi::Tokens::statusError( dark );
    if ( status == QLatin1String( "canceled" ) )
        return SicnuUi::Tokens::statusCancelling( dark );
    return SicnuUi::Tokens::statusIdle( dark );
}

void RunHistoryDelegate::paint( QPainter *painter, const QStyleOptionViewItem &option,
                                const QModelIndex &index ) const
{
    const QString status = index.siblingAtColumn( RunHistoryModel::Status )
                               .data( Qt::DisplayRole )
                               .toString();

    if ( index.column() == RunHistoryModel::Status )
    {
        // Status dot + truthful text (§5 task/status UX contract: the nine
        // TaskStatus states render once, from Tokens::status* colors).
        painter->save();
        painter->setRenderHint( QPainter::Antialiasing, true );
        const bool dark = SicnuUi::Tokens::themeIsDark( option.widget );
        const QColor color = statusColor( status, dark );

        if ( option.state & QStyle::State_Selected )
            painter->fillRect( option.rect, option.palette.highlight() );

        QPainter::RenderHints hints = painter->renderHints();
        painter->setRenderHints( QPainter::Antialiasing );
        painter->setBrush( color );
        painter->setPen( Qt::NoPen );
        const int rowHeight = option.rect.height();
        painter->drawEllipse( option.rect.adjusted( 6, rowHeight / 2 - 4, -rowHeight + 8, -rowHeight / 2 + 4 ) );
        painter->setRenderHints( hints );

        painter->setPen( option.palette.color( QPalette::Text ) );
        painter->drawText( option.rect.adjusted( rowHeight, 0, -4, 0 ),
                           Qt::AlignVCenter | Qt::AlignLeft, status );
        painter->restore();
        return;
    }

    if ( index.column() == RunHistoryModel::Pinned )
    {
        const bool pinned = index.data( Qt::DisplayRole ).toBool();
        painter->save();
        if ( option.state & QStyle::State_Selected )
            painter->fillRect( option.rect, option.palette.highlight() );
        painter->setPen( pinned
                             ? SicnuUi::Tokens::themeIsDark( option.widget )
                                   ? SicnuUi::Tokens::Dark::warn
                                   : SicnuUi::Tokens::Light::warn
                             : option.palette.color( QPalette::Disabled, QPalette::Text ) );
        painter->drawText( option.rect, Qt::AlignCenter, pinned ? tr( "★" ) : QStringLiteral( "—" ) );
        painter->restore();
        return;
    }

    QStyledItemDelegate::paint( painter, option, index );
}

} // namespace sicnu::app
