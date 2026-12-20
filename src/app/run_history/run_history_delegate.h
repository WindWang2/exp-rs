/***************************************************************************
  app/run_history/run_history_delegate.h — status/pin cell painter (GOAL 04
  WP B). Colors come exclusively from SicnuUi::Tokens (theme parity contract
  — test_theme_selector_parity); the pinned column renders a star for
  pinned records.
 ***************************************************************************/

#ifndef SICNU_APP_RUN_HISTORY_RUN_HISTORY_DELEGATE_H
#define SICNU_APP_RUN_HISTORY_RUN_HISTORY_DELEGATE_H

#include <QStyledItemDelegate>

namespace sicnu::app
{

class RunHistoryDelegate : public QStyledItemDelegate
{
    Q_OBJECT

  public:
    explicit RunHistoryDelegate( QObject *parent = nullptr );

    void paint( QPainter *painter, const QStyleOptionViewItem &option,
                const QModelIndex &index ) const override;

    /// Truthful status → token color (shared by the delegate and tests).
    static QColor statusColor( const QString &status, bool dark );
};

} // namespace sicnu::app

#endif // SICNU_APP_RUN_HISTORY_RUN_HISTORY_DELEGATE_H
