// src/agent/cartography/chart_registry.cpp
#include "chart_registry.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <qgsbarchartplot.h>
#include <qgslayoutitemchart.h>
#include <qgslinechartplot.h>
#include <qgsplot.h>
#include <qgsproject.h>
#include <qgsvectorlayer.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace sicnu::agent::cartography {

namespace {

const char *const kChartKinds[] = { "bar", "line", "pie", "histogram", "area", "scatter",
                                    "stacked_bar", "matrix", "metric", "grouped_bar",
                                    "table", "summary_table", "topn_table", "sparkline",
                                    "accuracy_summary" };

bool isKnownKind( const std::string &kind )
{
  for ( const char *k : kChartKinds )
    if ( kind == k )
      return true;
  return false;
}

/// R32-T06 WP05 (#2084): human-readable JSON type, so a rejected shape says
/// *what* arrived instead of only that it was wrong.
const char *jsonTypeName( const Json::Value &value )
{
  switch ( value.type() )
  {
    case Json::nullValue: return "null";
    case Json::intValue: return "integer";
    case Json::uintValue: return "unsigned integer";
    case Json::realValue: return "number";
    case Json::stringValue: return "string";
    case Json::booleanValue: return "boolean";
    case Json::arrayValue: return "array";
    case Json::objectValue: return "object";
    default: return "unknown";
  }
}

/// R32-T06 WP05 (#2084): one always-an-object view of `style`.
///
/// The render helpers read style members with isMember()/get(), which jsoncpp
/// only permits on objects (null is tolerated as "absent"). A string/number/
/// bool/array style used to pass validateChartSpec — its palette block was
/// gated on style already being an object — and then threw Json::LogicError
/// from inside the painter, i.e. out of the tool boundary. Returning a shared
/// empty object keeps every render path total; the user-facing diagnosis stays
/// with validateChartSpec().
const Json::Value &styleOf( const Json::Value &chart )
{
  static const Json::Value kNoStyle( Json::objectValue );
  if ( !chart.isObject() || !chart.isMember( "style" ) )
    return kNoStyle;
  const Json::Value &style = chart["style"];
  return style.isObject() ? style : kNoStyle;
}

const QColor kPalette[] = {
  QColor( 0x4c, 0x78, 0xa8 ), QColor( 0xf2, 0x8e, 0x2b ), QColor( 0xe1, 0x57, 0x59 ),
  QColor( 0x76, 0xb7, 0xb2 ), QColor( 0x59, 0xa1, 0x4f ), QColor( 0xed, 0xc9, 0x48 ),
  QColor( 0xaf, 0x7b, 0xa1 ), QColor( 0xff, 0x9d, 0xa7 ), QColor( 0x9c, 0x75, 0x5f ),
  QColor( 0xb0, 0xb0, 0xb0 ),
};

QColor paletteColor( const Json::Value &style, int index )
{
  if ( style.isObject() && style.isMember( "palette" ) && style["palette"].isArray() &&
       index < static_cast<int>( style["palette"].size() ) &&
       style["palette"][index].isString() &&
       QColor::isValidColor( QString::fromStdString( style["palette"][index].asString() ) ) )
  {
    return QColor( QString::fromStdString( style["palette"][index].asString() ) );
  }
  return kPalette[index % ( sizeof( kPalette ) / sizeof( kPalette[0] ) )];
}

std::vector<std::pair<QString, double>> inlineData( const Json::Value &chart, bool *ok )
{
  std::vector<std::pair<QString, double>> points;
  const Json::Value &binding = chart["binding"];
  if ( !binding.isObject() || !binding.isMember( "data" ) || !binding["data"].isArray() )
  {
    *ok = false;
    return points;
  }
  for ( const auto &entry : binding["data"] )
  {
    if ( !entry.isObject() )
      continue;
    // jsoncpp's asString() throws on non-string values: type-guard the
    // label before reading it (a numeric label falls back to empty).
    const std::string rawLabel = entry.isMember( "label" ) && entry["label"].isString()
                                   ? entry["label"].asString()
                                   : std::string();
    const QString label = QString::fromStdString( rawLabel );
    const double value = entry.isMember( "value" ) && entry["value"].isNumeric()
                           ? entry["value"].asDouble()
                           : entry.isMember( "y" ) && entry["y"].isNumeric() ? entry["y"].asDouble()
                                                                             : 0.0;
    points.emplace_back( label, value );
  }
  *ok = true;
  return points;
}

QColor styleTextColor( const Json::Value &style )
{
  if ( style.isObject() && style.isMember( "text_color" ) && style["text_color"].isString() )
  {
    const QString hex = QString::fromStdString( style["text_color"].asString() );
    if ( QColor::isValidColor( hex ) )
      return QColor( hex );
  }
  return QColor( 0x20, 0x20, 0x20 );
}

/// swarm-review AG-M-3: signed value → y mapping for the cartesian chart
/// kinds. The old renderer folded every value through std::fabs, so negative
/// data (NDVI, dNBR, change magnitudes) silently rendered on the positive
/// side. Values now position by their SIGNED value against an axis that spans
/// [minValue, maxValue] with the zero baseline inside whenever the data
/// crosses zero.
double valueToY( const QRectF &plotRect, double minValue, double maxValue, double value )
{
  const double span = maxValue - minValue;
  return plotRect.bottom() - plotRect.height() * ( value - minValue ) / span;
}

void drawAxes( QPainter &painter, const QRectF &plotRect, double minValue, double maxValue,
               bool showGrid = true, const QColor &textColor = QColor( 0x20, 0x20, 0x20 ) )
{
  painter.setPen( QPen( QColor( 0x90, 0x90, 0x90 ), 1 ) );
  painter.drawLine( plotRect.bottomLeft(), plotRect.bottomRight() );
  painter.drawLine( plotRect.bottomLeft(), plotRect.topLeft() );
  // swarm-review AG-M-3: a data range that crosses zero gets a visible zero
  // baseline so the negative half of the plot is readable.
  if ( minValue < 0.0 && maxValue > 0.0 )
  {
    const double zeroY = valueToY( plotRect, minValue, maxValue, 0.0 );
    painter.drawLine( QPointF( plotRect.left(), zeroY ), QPointF( plotRect.right(), zeroY ) );
  }
  if ( !showGrid )
    return;
  const double span = maxValue - minValue;
  painter.setPen( textColor );
  for ( int tick = 0; tick <= 4; ++tick )
  {
    const double value = minValue + span * tick / 4.0;
    const double y = plotRect.bottom() - plotRect.height() * tick / 4.0;
    painter.drawLine( QPointF( plotRect.left(), y ), QPointF( plotRect.left() - 4, y ) );
    painter.drawText( QRectF( 0, y - 8, plotRect.left() - 8, 16 ), Qt::AlignRight | Qt::AlignVCenter,
                      QString::number( value, 'g', 3 ) );
  }
}

/// Derives the accuracy-summary metric rows from a square confusion matrix
/// binding (rows = reference, columns = predicted): overall accuracy, kappa,
/// then per-class precision/recall in label order. Pure; empty result with
/// *error on malformed input.
std::vector<std::pair<QString, double>> deriveAccuracyRows( const Json::Value &binding,
                                                            QString *error )
{
  const Json::Value &matrix = binding.get( "matrix", Json::Value() );
  if ( !matrix.isObject() || !matrix.isMember( "labels" ) || !matrix["labels"].isArray() ||
       !matrix.isMember( "rows" ) || !matrix["rows"].isArray() || matrix["rows"].empty() ||
       matrix["rows"].size() != matrix["labels"].size() )
  {
    if ( error )
      *error = QStringLiteral(
        "accuracy_summary needs a square binding.matrix {labels: [n], rows: [n][n]}" );
    return {};
  }
  const int n = static_cast<int>( matrix["labels"].size() );
  if ( n > 64 )
  {
    if ( error )
      *error = QStringLiteral( "accuracy_summary capped at 64 classes" );
    return {};
  }
  for ( const auto &label : matrix["labels"] )
  {
    if ( !label.isString() )
    {
      if ( error )
        *error = QStringLiteral( "accuracy_summary matrix labels must be strings" );
      return {};
    }
  }
  double rowSums[64] = { 0.0 };
  double colSums[64] = { 0.0 };
  double trace = 0.0;
  double total = 0.0;
  for ( int r = 0; r < n; ++r )
  {
    const Json::Value &row = matrix["rows"][r];
    if ( !row.isArray() || static_cast<int>( row.size() ) != n )
    {
      if ( error )
        *error = QStringLiteral( "accuracy_summary matrix rows must be n×n numeric" );
      return {};
    }
    for ( int c = 0; c < n; ++c )
    {
      if ( !row[c].isNumeric() )
      {
        if ( error )
          *error = QStringLiteral( "accuracy_summary matrix cells must be numeric" );
        return {};
      }
      const double value = row[c].asDouble();
      rowSums[r] += value;
      colSums[c] += value;
      total += value;
      if ( r == c )
        trace += value;
    }
  }
  if ( total <= 0 )
  {
    if ( error )
      *error = QStringLiteral( "accuracy_summary matrix totals must be positive" );
    return {};
  }
  const double po = trace / total;
  double pe = 0.0;
  for ( int i = 0; i < n; ++i )
    pe += ( rowSums[i] * colSums[i] ) / ( total * total );
  // pe == 1 is the degenerate single-margin case (0/0 in Cohen's formula).
  // Keep the repo-wide accuracy-assessment convention: a perfect matrix
  // reports kappa 1 rather than random-level 0.
  const double kappa = po >= 1.0 - 1e-12 ? 1.0
                                          : pe < 1.0 ? ( po - pe ) / ( 1.0 - pe ) : 0.0;

  std::vector<std::pair<QString, double>> rows;
  rows.emplace_back( QStringLiteral( "Overall accuracy" ), po );
  rows.emplace_back( QStringLiteral( "Kappa" ), kappa );
  for ( int i = 0; i < n; ++i )
  {
    const QString label = QString::fromStdString( matrix["labels"][i].asString() );
    const double precision = colSums[i] > 0 ? matrix["rows"][i][i].asDouble() / colSums[i] : 0.0;
    const double recall = rowSums[i] > 0 ? matrix["rows"][i][i].asDouble() / rowSums[i] : 0.0;
    rows.emplace_back( QStringLiteral( "P " ) + label, precision );
    rows.emplace_back( QStringLiteral( "R " ) + label, recall );
  }
  return rows;
}

/// Shared two-value scale for the painter renderer.
bool renderInlineChart( const Json::Value &chart, QPainter &painter, const QSizeF &size,
                        QString *error )
{
  // R32-T06 WP05 (#2084): one shared, always-an-object view of `style`.
  // Every read below used to key off chart["style"] directly, which jsoncpp
  // permits only for objects; a non-object style therefore threw from inside
  // the painter. styleOf() collapses absent/null/illegal to an empty object,
  // so rendering stays total even when a caller skips validateChartSpec().
  const Json::Value &style = styleOf( chart );
  const std::string kind =
    ( chart.isMember( "kind" ) && chart["kind"].isString() ? chart["kind"].asString()
                                                           : std::string( "bar" ) );
  // jsoncpp's get() returns the actual member when present — type-guard
  // before asString() or a numeric title throws out of the render path.
  const QString title = QString::fromStdString(
    chart.isMember( "title" ) && chart["title"].isString() ? chart["title"].asString()
                                                           : std::string() );
  const QColor textColor = styleTextColor( style );
  bool showGrid = true;
  if ( style.isMember( "show_grid" ) &&
       style["show_grid"].isBool() )
    showGrid = style["show_grid"].asBool();

  QFont font = painter.font();
  int fontPt = 10;
  if ( style.isMember( "font_pt" ) &&
       style["font_pt"].isInt() )
    fontPt = std::clamp( style["font_pt"].asInt(), 6, 36 );
  font.setPointSizeF( fontPt );
  painter.setFont( font );

  bool dataOk = false;
  const std::vector<std::pair<QString, double>> points = inlineData( chart, &dataOk );
  // matrix/metric branches validate their own binding shapes below; the
  // generic two-value scale (points) only gates the remaining kinds.
  const bool genericKind = kind != "matrix" && kind != "metric" && kind != "accuracy_summary";
  if ( !dataOk || points.empty() )
  {
    if ( genericKind )
    {
      if ( error )
        *error = QStringLiteral( "inline chart needs binding.data with at least one entry" );
      return false;
    }
  }

  // --- matrix charts: labeled value grid (confusion/change matrices) -------
  if ( kind == "matrix" )
  {
    const Json::Value &binding = chart["binding"];
    const Json::Value &matrix = binding.get( "matrix", Json::Value() );
    if ( !matrix.isObject() || !matrix.isMember( "labels" ) || !matrix["labels"].isArray() ||
         !matrix.isMember( "rows" ) || !matrix["rows"].isArray() || matrix["rows"].empty() ||
         matrix["rows"].size() != matrix["labels"].size() )
    {
      if ( error )
        *error = QStringLiteral( "matrix chart needs binding.matrix {labels: [n], rows: [n][n]}" );
      return false;
    }
    const int n = static_cast<int>( matrix["labels"].size() );
    if ( n > 24 )
    {
      if ( error )
        *error = QStringLiteral( "matrix chart capped at 24 classes" );
      return false;
    }
    double maxCell = 0.0;
    for ( const auto &row : matrix["rows"] )
    {
      if ( !row.isArray() || static_cast<int>( row.size() ) != n )
      {
        if ( error )
          *error = QStringLiteral( "matrix rows must be n×n numeric" );
        return false;
      }
      for ( const auto &cell : row )
        if ( cell.isNumeric() )
          maxCell = std::max( maxCell, cell.asDouble() );
    }
    const Json::Value &emphasis = style.get( "diagonal_emphasis", Json::Value() );
    const bool diagonalEmphasis = emphasis.isBool() ? emphasis.asBool() : false;
    const qreal labelW = painter.fontMetrics().horizontalAdvance( QStringLiteral( "8888" ) ) + 12;
    const qreal headerH = painter.fontMetrics().height() + 6;
    const qreal cellW = ( size.width() - labelW - 8 ) / n;
    const qreal cellH = ( size.height() - headerH - 26 ) / n;
    // Matrix cell fill: light→dark ramp over style.palette (token-driven).
    QColor rampFrom( 0xed, 0xf2, 0xf9 );
    QColor rampTo( 0x21, 0x71, 0xb5 );
    if ( style.isMember( "palette" ) &&
         style["palette"].isArray() && style["palette"].size() >= 2 &&
         style["palette"][0].isString() &&
         style["palette"][style["palette"].size() - 1].isString() )
    {
      const QString fromHex =
        QString::fromStdString( style["palette"][0].asString() );
      const QString toHex = QString::fromStdString(
        style["palette"][style["palette"].size() - 1].asString() );
      if ( QColor::isValidColor( fromHex ) && QColor::isValidColor( toHex ) )
      {
        rampFrom = QColor( fromHex );
        rampTo = QColor( toHex );
      }
    }
    painter.setPen( textColor );
    for ( int c = 0; c < n; ++c )
    {
      const QString lbl = matrix["labels"][c].isString()
                            ? QString::fromStdString( matrix["labels"][c].asString() )
                            : QString::number( c );
      painter.drawText( QRectF( labelW + c * cellW, 24, cellW, headerH ), Qt::AlignCenter, lbl );
    }
    for ( int r = 0; r < n; ++r )
    {
      const QString lbl = matrix["labels"][r].isString()
                            ? QString::fromStdString( matrix["labels"][r].asString() )
                            : QString::number( r );
      painter.drawText( QRectF( 4, 24 + headerH + r * cellH, labelW - 8, cellH ),
                        Qt::AlignVCenter | Qt::AlignRight, lbl );
      for ( int c = 0; c < n; ++c )
      {
        const Json::Value &cell = matrix["rows"][r][c];
        const double value = cell.isNumeric() ? cell.asDouble() : 0.0;
        const double t = maxCell > 0 ? value / maxCell : 0.0;
        QColor fill = rampFrom;
        if ( !( diagonalEmphasis && r == c ) )
        {
          fill.setRedF( rampFrom.redF() + ( rampTo.redF() - rampFrom.redF() ) * t );
          fill.setGreenF( rampFrom.greenF() + ( rampTo.greenF() - rampFrom.greenF() ) * t );
          fill.setBlueF( rampFrom.blueF() + ( rampTo.blueF() - rampFrom.blueF() ) * t );
        }
        else
        {
          fill = rampTo;
        }
        painter.fillRect( QRectF( labelW + c * cellW, 24 + headerH + r * cellH, cellW, cellH ),
                          fill );
        painter.setPen( t > 0.5 ? Qt::white : textColor );
        painter.drawText( QRectF( labelW + c * cellW, 24 + headerH + r * cellH, cellW, cellH ),
                          Qt::AlignCenter, QString::number( value, 'g', 3 ) );
      }
    }
    if ( !title.isEmpty() )
    {
      painter.setPen( textColor );
      painter.drawText( QRectF( 0, 4, size.width(), 20 ), Qt::AlignCenter, title );
    }
    return true;
  }

  // --- metric cards: big-value strips (OA / Kappa / F1) ---------------------
  if ( kind == "metric" )
  {
    bool metricsOk = false;
    const std::vector<std::pair<QString, double>> metrics = inlineData( chart, &metricsOk );
    if ( !metricsOk || metrics.empty() )
    {
      if ( error )
        *error = QStringLiteral( "metric chart needs binding.data with at least one entry" );
      return false;
    }
    double valueScale = 2.0;
    if ( style.isMember( "value_font_scale" ) &&
         style["value_font_scale"].isNumeric() )
      valueScale = std::clamp( style["value_font_scale"].asDouble(), 1.0, 4.0 );
    const int n = static_cast<int>( metrics.size() );
    const qreal cardW = size.width() / n;
    QFont valueFont = font;
    valueFont.setPointSizeF( std::clamp( fontPt * valueScale, 8.0, 72.0 ) );
    for ( int i = 0; i < n; ++i )
    {
      const QRectF card( i * cardW + 4, 26, cardW - 8, size.height() - 46 );
      painter.setPen( QPen( paletteColor( style, i ), 2 ) );
      painter.drawRect( card );
      painter.setFont( valueFont );
      painter.setPen( textColor );
      painter.drawText( card.adjusted( 0, card.height() * 0.15, 0, 0 ), Qt::AlignHCenter,
                        QString::number( metrics[i].second, 'g', 4 ) );
      painter.setFont( font );
      painter.drawText( QRectF( card.left(), card.bottom() + 4, card.width(), 16 ),
                        Qt::AlignHCenter, metrics[i].first );
    }
    if ( !title.isEmpty() )
    {
      painter.setPen( textColor );
      painter.drawText( QRectF( 0, 4, size.width(), 20 ), Qt::AlignCenter, title );
    }
    return true;
  }

  // --- accuracy summary: confusion matrix -> deterministic metric table ----
  if ( kind == "accuracy_summary" )
  {
    QString deriveError;
    const std::vector<std::pair<QString, double>> rows =
      deriveAccuracyRows( chart["binding"], &deriveError );
    if ( rows.empty() )
    {
      if ( error )
        *error = deriveError;
      return false;
    }
    // Paint with the plain table path (kind "table": NO n/mean/sum header —
    // aggregating accuracies would be meaningless), presenting the derived
    // rows as the binding data (validation already ran on the original).
    Json::Value tableChart = chart;
    tableChart["kind"] = "table";
    tableChart["binding"]["data"] = Json::Value( Json::arrayValue );
    for ( const auto &row : rows )
    {
      Json::Value entry( Json::objectValue );
      entry["label"] = row.first.toStdString();
      entry["value"] = row.second;
      tableChart["binding"]["data"].append( entry );
    }
    return renderInlineChart( tableChart, painter, size, error );
  }

  // --- table family: label/value tables with deterministic caps (5.0) -------
  if ( kind == "table" || kind == "summary_table" || kind == "topn_table" )
  {
    if ( !dataOk || points.empty() )
    {
      if ( error )
        *error = QStringLiteral( "table charts need binding.data with at least one entry" );
      return false;
    }
    // Caps: 64 rendered rows; overflows keep a deterministic trailing
    // "+N more" row so nothing disappears silently. topn sorts descending
    // before the cap.
    constexpr int kMaxTableRows = 64;
    std::vector<std::pair<QString, double>> rows = points;
    rows.erase( std::remove_if( rows.begin(), rows.end(),
                                []( const auto &row ) { return !std::isfinite( row.second ); } ),
                rows.end() );
    if ( rows.empty() )
    {
      if ( error )
        *error = QStringLiteral( "table charts need at least one finite value" );
      return false;
    }
    int topN = 10;
    if ( kind == "topn_table" )
    {
      if ( style.isMember( "top_n" ) &&
           style["top_n"].isInt() )
        topN = std::clamp( style["top_n"].asInt(), 1, kMaxTableRows );
      std::stable_sort( rows.begin(), rows.end(),
                        []( const auto &a, const auto &b ) { return a.second > b.second; } );
      if ( static_cast<int>( rows.size() ) > topN )
        rows.resize( topN );
    }
    // Every kind honors the 64-row render budget; the overflow row reports
    // what was left out (review fix: plain tables silently dropped rows).
    if ( static_cast<int>( rows.size() ) > kMaxTableRows )
      rows.resize( kMaxTableRows );
    const int hidden =
      static_cast<int>( points.size() ) - static_cast<int>( rows.size() );
    const bool withSummary = kind == "summary_table";
    const QString labelHeader =
      style.isMember( "label_column" ) &&
          style["label_column"].isString()
        ? QString::fromStdString( style["label_column"].asString() )
        : QStringLiteral( "Class" );
    const QString valueHeader =
      style.isMember( "value_column" ) &&
          style["value_column"].isString()
        ? QString::fromStdString( style["value_column"].asString() )
        : QStringLiteral( "Value" );

    qreal y = 24;
    const qreal rowH = painter.fontMetrics().height() + 4;
    const qreal labelW = ( size.width() - 8 ) * 0.62;
    const qreal valueW = ( size.width() - 8 ) * 0.38;
    auto drawRow = [ & ]( const QString &label, const QString &value, bool header,
                          bool zebra ) {
      if ( header )
      {
        painter.setPen( textColor );
        painter.drawText( QRectF( 4, y, labelW, rowH ), Qt::AlignLeft | Qt::AlignVCenter, label );
        painter.drawText( QRectF( 4 + labelW, y, valueW, rowH ),
                          Qt::AlignRight | Qt::AlignVCenter, value );
        y += rowH + 1;
        painter.setPen( QPen( QColor( 0x90, 0x90, 0x90 ), 1 ) );
        painter.drawLine( QPointF( 4, y ), QPointF( size.width() - 4, y ) );
        return;
      }
      if ( zebra )
        painter.fillRect( QRectF( 4, y, size.width() - 8, rowH ), QColor( 0xf2, 0xf4, 0xf7 ) );
      painter.setPen( textColor );
      // Long/CJK labels elide deterministically at the column width.
      painter.drawText( QRectF( 4, y, labelW, rowH ), Qt::AlignLeft | Qt::AlignVCenter,
                        painter.fontMetrics().elidedText( label, Qt::ElideRight,
                                                          static_cast<int>( labelW - 8 ) ) );
      painter.drawText( QRectF( 4 + labelW, y, valueW, rowH ),
                        Qt::AlignRight | Qt::AlignVCenter, value );
      y += rowH;
    };

    drawRow( labelHeader, valueHeader, true, false );
    if ( withSummary )
    {
      double sum = 0.0;
      double minV = rows.front().second;
      double maxV = rows.front().second;
      for ( const auto &row : rows )
      {
        sum += row.second;
        minV = std::min( minV, row.second );
        maxV = std::max( maxV, row.second );
      }
      const double mean = sum / rows.size();
      drawRow( QStringLiteral( "n / mean" ),
               QStringLiteral( "%1 / %2" ).arg( rows.size() ).arg( mean, 0, 'g', 4 ), false, true );
      drawRow( QStringLiteral( "sum / min–max" ),
               QStringLiteral( "%1 / %2–%3" ).arg( sum, 0, 'g', 4 ).arg( minV, 0, 'g', 4 ).arg( maxV, 0, 'g', 4 ),
               false, false );
    }
    int rendered = 0;
    for ( const auto &row : rows )
    {
      if ( rendered >= kMaxTableRows )
        break;
      drawRow( QString::number( rendered + 1 ) + QLatin1String( ". " ) + row.first,
               QString::number( row.second, 'g', 6 ), false, rendered % 2 == 0 );
      ++rendered;
    }
    if ( hidden > 0 )
      drawRow( QStringLiteral( "… + %1 more" ).arg( hidden ), QString(), false, false );
    if ( !title.isEmpty() )
    {
      painter.setPen( textColor );
      painter.drawText( QRectF( 0, 4, size.width(), 20 ), Qt::AlignCenter, title );
    }
    return true;
  }

  // --- sparkline: axes-free compact trend with baseline ---------------------
  if ( kind == "sparkline" )
  {
    if ( !dataOk || points.size() < 2 )
    {
      if ( error )
        *error = QStringLiteral( "sparkline needs binding.data with at least two entries" );
      return false;
    }
    double minV = std::numeric_limits<double>::infinity();
    double maxV = -std::numeric_limits<double>::infinity();
    for ( const auto &point : points )
    {
      if ( !std::isfinite( point.second ) )
        continue;
      minV = std::min( minV, point.second );
      maxV = std::max( maxV, point.second );
    }
    if ( !std::isfinite( minV ) )
    {
      if ( error )
        *error = QStringLiteral( "sparkline needs at least one finite value" );
      return false;
    }
    if ( maxV - minV < 1e-12 )
      maxV = minV + 1.0;
    const QRectF area( 6.0, 26.0, size.width() - 12.0, size.height() - 38.0 );
    painter.setRenderHint( QPainter::Antialiasing, true );
    QPainterPath path;
    bool started = false;
    for ( int i = 0; i < static_cast<int>( points.size() ); ++i )
    {
      if ( !std::isfinite( points[i].second ) )
        continue;
      const double x = area.left() + area.width() * i / std::max<qreal>( 1, points.size() - 1 );
      const double t = ( points[i].second - minV ) / ( maxV - minV );
      const double y = area.bottom() - area.height() * t;
      if ( !started )
      {
        path.moveTo( x, y );
        started = true;
      }
      else
      {
        path.lineTo( x, y );
      }
    }
    painter.setPen( QPen( paletteColor( style, 0 ), 2 ) );
    painter.drawPath( path );
    painter.setPen( QPen( QColor( 0xbb, 0xbb, 0xbb ), 1, Qt::DashLine ) );
    painter.drawLine( QPointF( area.left(), area.bottom() ), QPointF( area.right(), area.bottom() ) );
    if ( !title.isEmpty() )
    {
      painter.setPen( textColor );
      painter.drawText( QRectF( 0, 4, size.width(), 20 ), Qt::AlignCenter, title );
    }
    return true;
  }

  // --- grouped bars: real side-by-side segments per label (5.0) -------------
  if ( kind == "grouped_bar" )
  {
    const Json::Value &data = chart.isMember( "binding" ) && chart["binding"].isMember( "data" )
                                ? chart["binding"]["data"]
                                : Json::Value::nullSingleton();
    if ( !data.isArray() || data.empty() )
    {
      if ( error )
        *error = QStringLiteral( "grouped_bar needs binding.data entries" );
      return false;
    }
    // Series legend = distinct part labels in first-seen order.
    QStringList seriesLabels;
    // swarm-review AG-M-3: signed range (min <= 0 <= max); fabs used to fold
    // negative parts onto the positive side.
    double minPart = 0.0;
    double maxPart = 0.0;
    for ( const auto &entry : data )
    {
      if ( !entry.isObject() || !entry.isMember( "parts" ) || !entry["parts"].isArray() )
      {
        if ( error )
          *error = QStringLiteral( "grouped_bar entries need parts arrays" );
        return false;
      }
      for ( const auto &part : entry["parts"] )
      {
        if ( !part.isObject() )
          continue;
        const double value = part.isMember( "value" ) && part["value"].isNumeric()
                               ? part["value"].asDouble()
                               : 0.0;
        if ( std::isfinite( value ) )
        {
          minPart = std::min( minPart, value );
          maxPart = std::max( maxPart, value );
        }
        const QString label = QString::fromStdString(
          part.isMember( "label" ) && part["label"].isString() ? part["label"].asString()
                                                               : std::string() );
        if ( !label.isEmpty() && !seriesLabels.contains( label ) )
          seriesLabels << label;
      }
    }
    if ( maxPart == minPart )
      maxPart = minPart + 1.0;

    QRectF plotRect( 44.0, 44.0, size.width() - 54.0, size.height() - 66.0 );
    drawAxes( painter, plotRect, minPart, maxPart, showGrid, textColor );
    const int groups = static_cast<int>( data.size() );
    const double groupWidth = plotRect.width() / std::max( 1, groups );
    const int series = static_cast<int>( std::max<qsizetype>( 1, seriesLabels.size() ) );
    const double barWidth = std::max( 2.0, groupWidth / series - 2.0 );
    for ( int g = 0; g < groups; ++g )
    {
      const Json::Value &entry = data[g];
      int s = 0;
      for ( const auto &part : entry.get( "parts", Json::Value() ) )
      {
        if ( !part.isObject() )
          continue;
        const double value = part.isMember( "value" ) && part["value"].isNumeric()
                               ? part["value"].asDouble()
                               : 0.0;
        // swarm-review AG-M-3: position by the signed value — negative parts
        // hang below the zero baseline instead of mirroring upward.
        const double zeroY = valueToY( plotRect, minPart, maxPart, 0.0 );
        const double valueY = valueToY( plotRect, minPart, maxPart, value );
        const double x = plotRect.left() + g * groupWidth + s * ( barWidth + 2.0 );
        painter.setBrush( paletteColor( style, s ) );
        painter.setPen( Qt::NoPen );
        painter.drawRect( QRectF( x, std::min( zeroY, valueY ), barWidth,
                                  std::abs( valueY - zeroY ) ) );
        ++s;
      }
      const QString label = QString::fromStdString( entry.get( "label", "" ).asString() );
      if ( !label.isEmpty() && groupWidth > 12 )
      {
        painter.setPen( textColor );
        painter.drawText( QRectF( plotRect.left() + g * groupWidth, plotRect.bottom() + 4, groupWidth, 18 ),
                          Qt::AlignCenter,
                          painter.fontMetrics().elidedText( label, Qt::ElideMiddle,
                                                            groupWidth - 2 ) );
      }
    }
    // Compact series legend across the top.
    if ( !seriesLabels.isEmpty() )
    {
      qreal legendX = 44.0;
      for ( int s = 0; s < seriesLabels.size(); ++s )
      {
        painter.fillRect( QRectF( legendX, 30, 8, 8 ), paletteColor( style, s ) );
        painter.setPen( textColor );
        painter.drawText( QRectF( legendX + 11, 24, 90, 18 ), Qt::AlignLeft | Qt::AlignVCenter,
                          painter.fontMetrics().elidedText( seriesLabels[s], Qt::ElideRight, 90 ) );
        legendX += 108;
        if ( legendX > size.width() - 60 )
          break;
      }
    }
    if ( !title.isEmpty() )
    {
      painter.setPen( textColor );
      painter.drawText( QRectF( 0, 4, size.width(), 20 ), Qt::AlignCenter, title );
    }
    return true;
  }

  if ( points.empty() ) // re-check for the generic kinds (matrix/metric returned above)
  {
    if ( error )
      *error = QStringLiteral( "inline chart needs binding.data with at least one entry" );
    return false;
  }

  // swarm-review AG-M-3: signed range — min <= 0 <= max, so an axis that
  // crosses zero keeps both halves and every position is computed from the
  // signed value. (The old magnitude-only scale made negative data render as
  // its absolute value.)
  double minValue = 0.0;
  double maxValue = 0.0;
  for ( int i = 0; i < static_cast<int>( points.size() ); ++i )
  {
    double magnitude = points[i].second;
    // Stacked entries scale by the extent of their parts in each direction.
    if ( kind == "stacked_bar" && chart.isMember( "binding" ) &&
         chart["binding"].isMember( "data" ) && chart["binding"]["data"].isArray() &&
         i < static_cast<int>( chart["binding"]["data"].size() ) )
    {
      const Json::Value &entry = chart["binding"]["data"][i];
      if ( entry.isObject() && entry.isMember( "parts" ) && entry["parts"].isArray() )
      {
        double positive = 0.0;
        double negative = 0.0;
        for ( const auto &part : entry["parts"] )
          if ( part.isObject() && part.isMember( "value" ) && part["value"].isNumeric() )
          {
            const double partValue = part["value"].asDouble();
            if ( partValue >= 0.0 )
              positive += partValue;
            else
              negative += partValue;
          }
        maxValue = std::max( maxValue, positive );
        minValue = std::min( minValue, negative );
        continue;
      }
    }
    maxValue = std::max( maxValue, magnitude );
    minValue = std::min( minValue, magnitude );
  }
  if ( maxValue == minValue )
    maxValue = 1.0;

  // A justified secondary axis reserves a right margin for its tick labels
  // (validation guarantees justification + line/scatter + array shape).
  const bool hasSecondaryAxis =
    ( kind == "line" || kind == "scatter" ) && chart.isMember( "axes" ) &&
    chart["axes"].isObject() && chart["axes"].isMember( "secondary" ) &&
    chart["axes"]["secondary"].isObject();
  const double rightMargin = hasSecondaryAxis ? 104.0 : 10.0;
  QRectF plotRect( 44.0, 30.0, size.width() - 44.0 - rightMargin, size.height() - 56.0 );

  if ( kind == "pie" )
  {
    double startAngle = 90.0 * 16;
    const double total = std::accumulate( points.begin(), points.end(), 0.0,
                                          []( double acc, const auto &p ) { return acc + p.second; } );
    if ( total <= 0 )
    {
      if ( error )
        *error = QStringLiteral( "pie chart needs positive values" );
      return false;
    }
    for ( int i = 0; i < static_cast<int>( points.size() ); ++i )
    {
      const double span = 360.0 * 16 * points[i].second / total;
      painter.setBrush( paletteColor( style, i ) );
      painter.setPen( Qt::white );
      painter.drawPie( plotRect, static_cast<int>( startAngle ), static_cast<int>( -span ) );
      startAngle -= span;
    }
  }
  else if ( kind == "bar" || kind == "histogram" || kind == "stacked_bar" )
  {
    drawAxes( painter, plotRect, minValue, maxValue, showGrid, textColor );
    // swarm-review AG-M-3: the zero baseline of the signed scale; negative
    // bars hang below it.
    const double zeroY = valueToY( plotRect, minValue, maxValue, 0.0 );
    const int n = static_cast<int>( points.size() );
    const double barWidth = plotRect.width() / std::max( 1, n );
    for ( int i = 0; i < n; ++i )
    {
      if ( kind == "stacked_bar" )
      {
        // Entries may carry {label, parts: [{label, value}]}; plain
        // {label, value} renders as a single segment.
        const Json::Value &entry =
          chart["binding"].isMember( "data" ) && chart["binding"]["data"].isArray() &&
              i < static_cast<Json::Value::ArrayIndex>( chart["binding"]["data"].size() ) &&
              chart["binding"]["data"][i].isObject()
            ? chart["binding"]["data"][i]
            : Json::Value::nullSingleton();
        const Json::Value &parts =
          entry.isObject() && entry.isMember( "parts" ) && entry["parts"].isArray()
            ? entry["parts"]
            : Json::Value();
        // Positive parts stack up from the zero baseline, negative parts
        // stack down from it (AG-M-3: fabs used to stack everything upward).
        double positiveCursor = zeroY;
        double negativeCursor = zeroY;
        if ( parts.isArray() && !parts.empty() )
        {
          int segment = 0;
          for ( const auto &part : parts )
          {
            const double value =
              part.isObject() && part.isMember( "value" ) && part["value"].isNumeric()
                ? part["value"].asDouble()
                : 0.0;
            const double h = plotRect.height() * std::fabs( value ) / ( maxValue - minValue );
            painter.setBrush( paletteColor( style, segment ) );
            painter.setPen( Qt::NoPen );
            if ( value >= 0.0 )
            {
              painter.drawRect(
                QRectF( plotRect.left() + i * barWidth + 1, positiveCursor - h,
                        std::max( 2.0, barWidth - 2.0 ), h ) );
              positiveCursor -= h;
            }
            else
            {
              painter.drawRect(
                QRectF( plotRect.left() + i * barWidth + 1, negativeCursor,
                        std::max( 2.0, barWidth - 2.0 ), h ) );
              negativeCursor += h;
            }
            ++segment;
          }
        }
        else
        {
          const double valueY = valueToY( plotRect, minValue, maxValue, points[i].second );
          painter.setBrush( paletteColor( style, i ) );
          painter.setPen( Qt::NoPen );
          painter.drawRect( QRectF( plotRect.left() + i * barWidth + 1, std::min( zeroY, valueY ),
                                    std::max( 2.0, barWidth - 2.0 ),
                                    std::abs( valueY - zeroY ) ) );
        }
      }
      else
      {
        const double valueY = valueToY( plotRect, minValue, maxValue, points[i].second );
        const QRectF bar( plotRect.left() + i * barWidth + 1, std::min( zeroY, valueY ),
                          std::max( 2.0, barWidth - 2.0 ), std::abs( valueY - zeroY ) );
        painter.setBrush( paletteColor( style, i ) );
        painter.setPen( Qt::NoPen );
        painter.drawRect( bar );
      }
      if ( !points[i].first.isEmpty() && barWidth > 12 )
      {
        painter.setPen( textColor );
        painter.drawText( QRectF( plotRect.left() + i * barWidth, plotRect.bottom() + 4, barWidth, 18 ),
                          Qt::AlignCenter,
                          painter.fontMetrics().elidedText( points[i].first, Qt::ElideMiddle,
                                                            barWidth - 2 ) );
      }
    }
  }
  else // line / area / scatter
  {
    drawAxes( painter, plotRect, minValue, maxValue, showGrid, textColor );
    const int n = static_cast<int>( points.size() );
    const double stepX = n > 1 ? plotRect.width() / ( n - 1 ) : 0.0;
    QPainterPath path;
    for ( int i = 0; i < n; ++i )
    {
      const double x = plotRect.left() + i * stepX;
      const double y = valueToY( plotRect, minValue, maxValue, points[i].second );
      if ( i == 0 )
        path.moveTo( x, y );
      else
        path.lineTo( x, y );
    }
    painter.setRenderHint( QPainter::Antialiasing, true );
    if ( kind == "area" )
    {
      QPainterPath filled = path;
      filled.lineTo( plotRect.right(), plotRect.bottom() );
      filled.lineTo( plotRect.left(), plotRect.bottom() );
      painter.fillPath( filled, paletteColor( style, 0 ) );
    }
    painter.setPen( QPen( paletteColor( style, 0 ), 2 ) );
    if ( kind == "scatter" )
    {
      for ( int i = 0; i < n; ++i )
      {
        const double x = plotRect.left() + i * stepX;
        const double y = valueToY( plotRect, minValue, maxValue, points[i].second );
        painter.drawEllipse( QPointF( x, y ), 3, 3 );
      }
    }
    else
    {
      painter.drawPath( path );
    }
  }

  // Platform 7.0 dual-axis overlay (validation guarantees a justification
  // exists and the kind is line/scatter): the secondary series maps to the
  // right edge with its own scale and right-side tick labels.
  if ( kind == "line" || kind == "scatter" )
  {
    const Json::Value &axes = chart.get( "axes", Json::Value() );
    if ( axes.isObject() && axes.isMember( "secondary" ) && axes["secondary"].isObject() )
    {
      const Json::Value &secondary = axes["secondary"];
      const Json::Value &data = secondary.get( "data", Json::Value() );
      if ( data.isArray() && !data.empty() && data.size() != points.size() )
      {
        // Validation rejects length mismatches; this defensive branch keeps
        // the renderer honest if it is ever called unvalidated.
        if ( error )
          *error = QStringLiteral( "axes.secondary.data must have one value per series point" );
        return false;
      }
      if ( data.isArray() && !data.empty() )
      {
        // swarm-review AG-M-3: the secondary axis gets the same signed scale
        // as the primary one.
        double secondaryMin = 0.0;
        double secondaryMax = 0.0;
        std::vector<double> values;
        for ( const auto &entry : data )
        {
          const double value =
            entry.isObject() && entry.isMember( "value" ) && entry["value"].isNumeric()
              ? entry["value"].asDouble()
              : 0.0;
          values.push_back( value );
          secondaryMin = std::min( secondaryMin, value );
          secondaryMax = std::max( secondaryMax, value );
        }
        if ( secondaryMax == secondaryMin )
          secondaryMax = 1.0;
        const double secondarySpan = secondaryMax - secondaryMin;
        // Right-side axis: 5 ticks, labels in the right margin.
        painter.setPen( textColor );
        for ( int t = 0; t <= 4; ++t )
        {
          const double value = secondaryMin + secondarySpan * t / 4.0;
          const double y = plotRect.bottom() - plotRect.height() * t / 4.0;
          painter.drawLine( QPointF( plotRect.right(), y ), QPointF( plotRect.right() + 4, y ) );
          painter.drawText( QRectF( plotRect.right() + 6, y - 8, 44, 16 ),
                            Qt::AlignLeft | Qt::AlignVCenter,
                            QString::number( value, 'g', 3 ) );
        }
        // Secondary series as a dashed line over the primary x positions.
        const int n = static_cast<int>( points.size() );
        const double stepX = n > 1 ? plotRect.width() / ( n - 1 ) : 0.0;
        QPen secondaryPen( paletteColor( style, 1 ), 2, Qt::DashLine );
        painter.setPen( secondaryPen );
        QPainterPath secondaryPath;
        for ( int i = 0; i < n; ++i )
        {
          const double x = plotRect.left() + i * stepX;
          const double y =
            plotRect.bottom() - plotRect.height() * ( values[i] - secondaryMin ) / secondarySpan;
          if ( i == 0 )
            secondaryPath.moveTo( x, y );
          else
            secondaryPath.lineTo( x, y );
        }
        painter.drawPath( secondaryPath );
      }
    }
  }

  if ( !title.isEmpty() )
  {
    painter.setPen( textColor );
    painter.drawText( QRectF( 0, 4, size.width(), 24 ), Qt::AlignCenter, title );
  }
  return true;
}

} // namespace

std::vector<std::pair<QString, double>> deriveAccuracySummaryRows( const Json::Value &binding,
                                                                   QString *error )
{
  return deriveAccuracyRows( binding, error );
}

std::vector<std::string> validateChartSpec( const Json::Value &chart )
{
  std::vector<std::string> problems;
  if ( !chart.isObject() )
  {
    problems.push_back( "chart must be an object" );
    return problems;
  }
  const std::string kind = chart.isMember( "kind" ) && chart["kind"].isString()
                             ? chart["kind"].asString()
                             : "";
  if ( !isKnownKind( kind ) )
    problems.push_back(
      "kind must be one of bar|line|pie|histogram|area|scatter|stacked_bar|matrix|metric|"
      "grouped_bar|table|summary_table|topn_table|sparkline|accuracy_summary" );
  // r24-c R1-2: title is optional but, when present, must be a string —
  // summaries are projected via asString() (workspace_state), and a numeric
  // or structured title accepted here would degrade every later capture.
  if ( chart.isMember( "title" ) && !chart["title"].isString() )
    problems.push_back( "title, when present, must be a string" );
  // R32-T06 WP05 (#2084): `style` is read through isMember()/get() by the
  // renderer, so a non-object style must be refused here rather than allowed
  // to throw from the paint path. An explicit null stays legal: it means
  // "no style", which is how an absent style behaves.
  if ( chart.isMember( "style" ) && !chart["style"].isNull() &&
       !chart["style"].isObject() )
    problems.push_back( std::string( "style, when present, must be an object (got " ) +
                        jsonTypeName( chart["style"] ) + ")" );
  if ( !chart.isMember( "binding" ) || !chart["binding"].isObject() )
  {
    problems.push_back( "chart needs a binding object" );
    return problems;
  }
  const Json::Value &binding = chart["binding"];
  const std::string mode = binding.isMember( "mode" ) && binding["mode"].isString()
                             ? binding["mode"].asString()
                             : "inline";
  if ( mode != "inline" && mode != "vector_expression" )
    problems.push_back( "binding.mode must be inline|vector_expression" );
  if ( mode == "inline" && ( kind == "matrix" || kind == "accuracy_summary" ) )
  {
    const Json::Value &matrix = binding.get( "matrix", Json::Value() );
    if ( !matrix.isObject() || !matrix.isMember( "labels" ) || !matrix["labels"].isArray() ||
         !matrix.isMember( "rows" ) || !matrix["rows"].isArray() )
      problems.push_back( kind == "accuracy_summary"
                            ? "accuracy_summary charts need binding.matrix {labels, rows} "
                              "(square confusion matrix)"
                            : "matrix charts need binding.matrix {labels, rows}" );
    else
    {
      const int n = static_cast<int>( matrix["labels"].size() );
      if ( matrix["rows"].empty() || static_cast<int>( matrix["rows"].size() ) != n )
        problems.push_back( kind == "accuracy_summary"
                              ? "accuracy_summary needs a square confusion matrix "
                                "(rows = reference, columns = predicted)"
                              : "matrix charts need a square matrix (rows == labels)" );
      const int cap = kind == "accuracy_summary" ? 31 : 24;
      if ( n > cap )
        problems.push_back( kind + " capped at " + std::to_string( cap ) +
                            ( kind == "accuracy_summary" ? " classes so the metric table fits its 64-row budget"
                                                         : " classes/labels" ) );
      int labelIndex = 0;
      for ( const auto &label : matrix["labels"] )
      {
        if ( !label.isString() )
          problems.push_back( kind + " labels[" + std::to_string( labelIndex ) +
                              "] must be a string" );
        ++labelIndex;
      }
      int rowIndex = 0;
      for ( const auto &row : matrix["rows"] )
      {
        if ( !row.isArray() || static_cast<int>( row.size() ) != n )
        {
          problems.push_back( kind + " matrix rows must all carry n entries" );
          break;
        }
        int cellIndex = 0;
        for ( const auto &cell : row )
        {
          if ( !cell.isNumeric() || !std::isfinite( cell.asDouble() ) )
            problems.push_back( kind + " matrix rows must be numeric finite values "
                                "(row " + std::to_string( rowIndex ) + ", cell " +
                                std::to_string( cellIndex ) + ")" );
          ++cellIndex;
        }
        ++rowIndex;
      }
    }
  }
  if ( kind == "accuracy_summary" && mode != "inline" )
    problems.push_back( "accuracy_summary derives from inline data only "
                        "(no vector_expression binding)" );

  // Platform 7.0 dual-axis policy: a secondary axis is accepted ONLY with an
  // explicit semantic justification — otherwise validation rejects it (no
  // silent single-axis downgrade, no unjustified dual axes).
  if ( chart.isMember( "axes" ) )
  {
    const Json::Value &axes = chart["axes"];
    if ( !axes.isObject() )
      problems.push_back( "axes must be an object" );
    else if ( axes.isMember( "secondary" ) )
    {
      const Json::Value &secondary = axes["secondary"];
      if ( !secondary.isObject() )
        problems.push_back( "axes.secondary must be an object" );
      else
      {
        const bool justified = secondary.isMember( "justification" ) &&
                               secondary["justification"].isString() &&
                               !secondary["justification"].asString().empty();
        if ( !justified )
          problems.push_back( "dual axis requires axes.secondary.justification stating the "
                              "semantic reason (different units/scale); without it the chart "
                              "is rejected" );
        if ( kind != "line" && kind != "scatter" )
          problems.push_back( "dual axis is only defined for line/scatter charts" );
        if ( secondary.isMember( "data" ) && !secondary["data"].isArray() )
        {
          problems.push_back( "axes.secondary.data must be an array of {label, value}" );
        }
        else if ( secondary.isMember( "data" ) )
        {
          const Json::Value &secondaryData = secondary["data"];
          const Json::Value &primaryData = binding.get( "data", Json::Value() );
          if ( primaryData.isArray() && secondaryData.size() != primaryData.size() )
            problems.push_back( "axes.secondary.data must have one value per series point" );
        }
      }
    }
  }
  // Standalone check (the 7.0 axes block above broke the historical
  // else-if chain): matrix-family kinds validate their own binding shape.
  if ( mode == "inline" && kind != "matrix" && kind != "accuracy_summary" )
  {
    if ( !binding.isMember( "data" ) || !binding["data"].isArray() || binding["data"].empty() )
      problems.push_back( "inline binding needs non-empty data array" );
    else if ( binding["data"].size() > 256 )
      problems.push_back( "inline binding capped at 256 data points" );
    else
    {
      // R16-D T08 WP-1: jsoncpp's asString() throws on non-string labels —
      // type-guard at validation so the render path never sees them raw.
      int dataIndex = 0;
      for ( const auto &entry : binding["data"] )
      {
        const std::string where = "binding.data[" + std::to_string( dataIndex ) + "]";
        if ( !entry.isObject() )
        {
          problems.push_back( where + " must be an object" );
        }
        else
        {
          if ( entry.isMember( "label" ) && !entry["label"].isString() )
            problems.push_back( where + " label must be a string" );
          // F-S-agent-cartography-02-03 (#2163): a missing/non-numeric value
          // used to be coerced to 0.0 and NaN/Inf reached the painter (pie's
          // double→int cast is UB). Every point must carry one finite number;
          // the parts-based bars declare their numbers per part instead.
          if ( entry.isMember( "value" ) || entry.isMember( "y" ) )
          {
            const Json::Value &value = entry.isMember( "value" ) ? entry["value"] : entry["y"];
            if ( !value.isNumeric() || !std::isfinite( value.asDouble() ) )
              problems.push_back( where + " value must be a finite number" );
            // #2312 AG-08-F07: a pie slice is a share of the whole — a negative
            // member passes the total>0 probe yet draws with a reversed angle,
            // overlapping and inverting the other slices.
            else if ( kind == "pie" && value.asDouble() < 0.0 )
              problems.push_back( where + " value must be non-negative for a pie chart" );
          }
          else if ( ( kind == "stacked_bar" || kind == "grouped_bar" ) &&
                    entry.isMember( "parts" ) && entry["parts"].isArray() &&
                    !entry["parts"].empty() )
          {
            int partIndex = 0;
            for ( const auto &part : entry["parts"] )
            {
              if ( !part.isObject() || !part.isMember( "value" ) ||
                   !part["value"].isNumeric() || !std::isfinite( part["value"].asDouble() ) )
                problems.push_back( where + ".parts[" + std::to_string( partIndex ) +
                                    "] value must be a finite number" );
              ++partIndex;
            }
          }
          else
          {
            problems.push_back( where + " needs a finite numeric value or y" );
          }
        }
        ++dataIndex;
      }
    }
  }
  // R16-D T08 WP-1: palette entries feed QColor parsing via asString() —
  // non-string entries must be reported, not thrown.
  if ( chart.isMember( "style" ) && chart["style"].isObject() &&
       chart["style"].isMember( "palette" ) )
  {
    const Json::Value &palette = chart["style"]["palette"];
    if ( !palette.isArray() )
      problems.push_back( "style.palette must be an array of color strings" );
    else
    {
      int colorIndex = 0;
      for ( const auto &entry : palette )
      {
        if ( !entry.isString() )
          problems.push_back( "style.palette[" + std::to_string( colorIndex ) +
                              "] must be a color string" );
        ++colorIndex;
      }
    }
  }
  if ( mode == "vector_expression" )
  {
    if ( !binding.isMember( "layer" ) || !binding["layer"].isString() )
      problems.push_back( "vector_expression binding needs 'layer'" );
    if ( !binding.isMember( "y_expression" ) || !binding["y_expression"].isString() )
      problems.push_back( "vector_expression binding needs 'y_expression'" );
  }
  return problems;
}

ChartRegistry &ChartRegistry::instance()
{
  static ChartRegistry registry;
  return registry;
}

QString ChartRegistry::createChart( Json::Value spec, QString *error )
{
  if ( !spec.isObject() )
    spec = Json::Value( Json::objectValue );
  // Idempotent id assignment (chart-N).
  const auto problems = validateChartSpec( spec );
  if ( !problems.empty() )
  {
    if ( error )
      *error = QString::fromStdString( problems.front() );
    return QString();
  }
  QMutexLocker lock( &mMutex );
  // Monotonic ids (r24-c R1-4): a deleted chart's id is never handed to a
  // different chart, so WorkspaceEntityRegistry's natural key stays a stable
  // referent for the lifetime of the process. mCharts.size()+1 alone would
  // reuse "chart-3" for an unrelated chart after the tail was deleted.
  int ordinal = qMax( mNextOrdinal, mCharts.size() + 1 );
  const QString prefix = QStringLiteral( "chart-" );
  while ( mCharts.contains( prefix + QString::number( ordinal ) ) )
    ++ordinal;
  mNextOrdinal = ordinal + 1;
  const QString id = prefix + QString::number( ordinal );
  spec["id"] = id.toStdString();
  mCharts.insert( id, spec );
  return id;
}

bool ChartRegistry::updateChart( const QString &id, const Json::Value &patch, QString *error )
{
  QMutexLocker lock( &mMutex );
  auto it = mCharts.find( id );
  if ( it == mCharts.end() )
  {
    if ( error )
      *error = QStringLiteral( "unknown chart '%1'" ).arg( id );
    return false;
  }
  if ( !patch.isObject() )
    return true;
  Json::Value updated = it.value();
  for ( const auto &key : patch.getMemberNames() )
  {
    if ( key == "id" )
      continue;
    updated[key] = patch[key];
  }
  const auto problems = validateChartSpec( updated );
  if ( !problems.empty() )
  {
    if ( error )
      *error = QString::fromStdString( problems.front() );
    return false;
  }
  it.value() = updated;
  return true;
}

bool ChartRegistry::removeChart( const QString &id )
{
  QMutexLocker lock( &mMutex );
  return mCharts.remove( id ) > 0;
}

Json::Value ChartRegistry::find( const QString &id ) const
{
  QMutexLocker lock( &mMutex );
  return mCharts.value( id, Json::Value() );
}

Json::Value ChartRegistry::listCharts() const
{
  QMutexLocker lock( &mMutex );
  Json::Value charts( Json::arrayValue );
  for ( auto it = mCharts.constBegin(); it != mCharts.constEnd(); ++it )
    charts.append( it.value() );
  return charts;
}

Json::Value ChartRegistry::listChartSummaries( int max, int *totalAvailable ) const
{
  QMutexLocker lock( &mMutex );
  Json::Value summaries( Json::arrayValue );
  int emitted = 0;
  int total = 0;
  for ( auto it = mCharts.constBegin(); it != mCharts.constEnd(); ++it )
  {
    if ( emitted < max )
    {
      Json::Value s( Json::objectValue );
      const Json::Value &spec = it.value();
      // Type guards (r24-c R1-2): the summary must tolerate specs that
      // predate strict validation — it never throws, it degrades to "".
      s["id"] = spec.isMember( "id" ) && spec["id"].isString() ? spec["id"].asString() : std::string();
      s["kind"] = spec.isMember( "kind" ) && spec["kind"].isString() ? spec["kind"].asString() : std::string();
      s["title"] = spec.isMember( "title" ) && spec["title"].isString() ? spec["title"].asString() : std::string();
      summaries.append( s );
      ++emitted;
    }
    ++total;
  }
  if ( totalAvailable )
    *totalAvailable = total;
  return summaries;
}

void ChartRegistry::clear()
{
  QMutexLocker lock( &mMutex );
  mCharts.clear();
  // clear() is a full reset (tests rely on "empty registry behaves like
  // new"); the monotonic counter must restart with it.
  mNextOrdinal = 1;
}

bool renderChartToFile( const Json::Value &chart, const QString &path, QString *error )
{
  const auto problems = validateChartSpec( chart );
  if ( !problems.empty() )
  {
    if ( error )
      *error = QString::fromStdString( problems.front() );
    return false;
  }
  int width = 480;
  int height = 320;
  if ( chart.isMember( "width_px" ) && chart["width_px"].isInt() )
    width = std::clamp( chart["width_px"].asInt(), 64, 4096 );
  if ( chart.isMember( "height_px" ) && chart["height_px"].isInt() )
    height = std::clamp( chart["height_px"].asInt(), 64, 4096 );

  QImage image( width, height, QImage::Format_ARGB32_Premultiplied );
  image.fill( Qt::white );
  QPainter painter( &image );
  painter.setRenderHint( QPainter::Antialiasing, true );
  const bool ok = renderInlineChart( chart, painter, QSizeF( width, height ), error );
  painter.end();
  if ( !ok )
    return false;
  if ( !image.save( path, "PNG" ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot write chart image: %1" ).arg( path );
    return false;
  }
  return true;
}

bool renderColorbarToFile( const Json::Value &colorbar, const QString &path, QString *error )
{
  // R32-T06 WP05 (#2084): this entry point has no validate step in front of it
  // and immediately reads members through jsoncpp's object-only isMember();
  // a string/array colorbar spec has to be a typed failure, not an exception.
  if ( !colorbar.isObject() )
  {
    if ( error )
      *error = QStringLiteral( "colorbar spec must be an object" );
    return false;
  }
  // Two sources of ramp geometry: an explicit `colors` stop array (hex, 2+,
  // evenly spread across the bar — the token-driven path) or a named built-in
  // two-color ramp so headless runs need no QGIS style DB.
  static const struct
  {
    const char *name;
    QColor from;
    QColor to;
  } kRamps[] = {
    { "viridis", QColor( 0x44, 0x0a, 0x3f ), QColor( 0xfd, 0xe7, 0x25 ) },
    { "sequential", QColor( 0xf7, 0xfb, 0xf5 ), QColor( 0x00, 0x44, 0x1b ) },
    { "heat", QColor( 0xff, 0xff, 0xcc ), QColor( 0x80, 0x00, 0x26 ) },
    { "blue", QColor( 0xf7, 0xfb, 0xff ), QColor( 0x08, 0x30, 0x6b ) },
  };
  const std::string ramp =
    colorbar.isMember( "ramp" ) && colorbar["ramp"].isString() ? colorbar["ramp"].asString()
                                                               : "sequential";
  QColor from = QColor( 0xf7, 0xfb, 0xf5 );
  QColor to = QColor( 0x00, 0x44, 0x1b );
  bool matched = false;
  for ( const auto &candidate : kRamps )
    matched = matched || ( ramp == candidate.name && ( from = candidate.from, to = candidate.to, true ) );

  QList<QColor> stops;
  if ( colorbar.isMember( "colors" ) && colorbar["colors"].isArray() &&
       colorbar["colors"].size() >= 2 )
  {
    for ( const auto &stop : colorbar["colors"] )
    {
      if ( !stop.isString() )
        continue;
      const QString hex = QString::fromStdString( stop.asString() );
      if ( QColor::isValidColor( hex ) )
        stops << QColor( hex );
    }
  }
  if ( stops.size() < 2 )
  {
    // swarm-review AG-M-6: an unknown ramp name used to keep the default
    // green gradient and return success — the delivered colorbar silently
    // contradicted the declared ramp. With no usable explicit stops either,
    // refuse typed instead of substituting a ramp nobody asked for.
    if ( !matched )
    {
      if ( error )
      {
        QStringList known;
        for ( const auto &candidate : kRamps )
          known << QString::fromUtf8( candidate.name );
        *error = QStringLiteral( "unknown colorbar ramp '%1' (known: %2)" )
                   .arg( QString::fromStdString( ramp ), known.join( QLatin1String( ", " ) ) );
      }
      return false;
    }
    stops.clear();
    stops << from << to;
  }

  QColor textColor( 0x60, 0x60, 0x60 );
  if ( colorbar.isMember( "text_color" ) && colorbar["text_color"].isString() )
  {
    const QString hex = QString::fromStdString( colorbar["text_color"].asString() );
    if ( QColor::isValidColor( hex ) )
      textColor = QColor( hex );
  }
  double fontPt = 8.0;
  if ( colorbar.isMember( "font_pt" ) && colorbar["font_pt"].isNumeric() )
    fontPt = std::clamp( colorbar["font_pt"].asDouble(), 4.0, 24.0 );

  const int width = 320;
  const int height = 40;
  QImage image( width, height, QImage::Format_ARGB32_Premultiplied );
  image.fill( Qt::white );
  QPainter painter( &image );
  const QRectF bar( 8, 6, width - 16, height - 26 );
  const double span = 1.0 / static_cast<double>( stops.size() - 1 );
  QLinearGradient gradient( bar.topLeft(), bar.topRight() );
  for ( int i = 0; i < stops.size(); ++i )
    gradient.setColorAt( std::clamp( i * span, 0.0, 1.0 ), stops[i] );
  painter.fillRect( bar, gradient );
  painter.setPen( QColor( 0x60, 0x60, 0x60 ) );
  painter.drawRect( bar );
  QFont font = painter.font();
  font.setPointSizeF( fontPt );
  painter.setFont( font );
  painter.setPen( textColor );
  // jsoncpp's asString() throws on non-string values: a numeric min/max
  // (the natural way to declare a data ramp) must fall back, not crash
  // the compile — validateMapSpec reports the type problem separately.
  const std::string minLabel =
    colorbar.isMember( "min" ) && colorbar["min"].isString() ? colorbar["min"].asString() : "min";
  const std::string maxLabel =
    colorbar.isMember( "max" ) && colorbar["max"].isString() ? colorbar["max"].asString() : "max";
  const std::string scale =
    colorbar.isMember( "scale" ) && colorbar["scale"].isString() ? colorbar["scale"].asString()
                                                                 : "linear";
  if ( scale != "linear" && scale != "log10" )
  {
    if ( error )
      *error = QStringLiteral( "unknown colorbar scale '%1' (known: linear, log10)" )
                 .arg( QString::fromStdString( scale ) );
    return false;
  }
  bool logScale = scale == "log10";
  double logMin = 0.0;
  double logMax = 0.0;
  if ( logScale )
  {
    bool minOk = false;
    bool maxOk = false;
    const double minValue = QString::fromStdString( minLabel ).trimmed().toDouble( &minOk );
    const double maxValue = QString::fromStdString( maxLabel ).trimmed().toDouble( &maxOk );
    if ( !minOk || !maxOk || !std::isfinite( minValue ) || !std::isfinite( maxValue ) ||
         minValue <= 0.0 || maxValue <= minValue )
    {
      if ( error )
        *error = QStringLiteral( "log10 colorbar requires positive numeric min/max labels with max > min" );
      return false;
    }
    logMin = std::log10( minValue );
    logMax = std::log10( maxValue );
  }

  painter.drawText( QRectF( 8, height - 18, width / 2 - 8, 16 ), Qt::AlignLeft,
                    QString::fromStdString( minLabel ) );
  painter.drawText( QRectF( width / 2, height - 18, width / 2 - 8, 16 ), Qt::AlignRight,
                    QString::fromStdString( maxLabel ) );
  if ( logScale )
  {
    painter.save();
    QFont tickFont = painter.font();
    tickFont.setPointSizeF( std::max( 4.0, fontPt - 1.0 ) );
    painter.setFont( tickFont );
    const int firstDecade = static_cast<int>( std::ceil( logMin ) );
    const int lastDecade = static_cast<int>( std::floor( logMax ) );
    for ( int decade = firstDecade; decade <= lastDecade; ++decade )
    {
      const double fraction = ( decade - logMin ) / ( logMax - logMin );
      if ( fraction < 0.0 || fraction > 1.0 )
        continue;
      const double x = bar.left() + fraction * bar.width();
      painter.setPen( QColor( 0x60, 0x60, 0x60 ) );
      painter.drawLine( QPointF( x, bar.bottom() ), QPointF( x, bar.bottom() + 3.0 ) );
      // Endpoint values are already the min/max labels. Interior powers of
      // ten get explicit decade labels; this keeps the strip readable without
      // pretending the linear endpoint labels are a log axis.
      if ( fraction > 0.05 && fraction < 0.95 )
      {
        painter.setPen( textColor );
        painter.drawText( QRectF( x - 18.0, height - 18.0, 36.0, 16.0 ), Qt::AlignHCenter,
                          QStringLiteral( "10^%1" ).arg( decade ) );
      }
    }
    painter.restore();
  }
  painter.end();
  if ( !image.save( path, "PNG" ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot write colorbar image: %1" ).arg( path );
    return false;
  }
  return true;
}

bool bindNativeChart( QgsLayoutItemChart *item, const Json::Value &chart, QString *error )
{
  if ( !item )
  {
    if ( error )
      *error = QStringLiteral( "null chart item" );
    return false;
  }
  if ( !chart.isObject() )
  {
    // R32-T06 WP05 (#2084): `chart["binding"]` below is object-only in jsoncpp,
    // and this entry point deliberately runs without validateChartSpec in front
    // of it, so the shape has to be checked here.
    if ( error )
      *error = QStringLiteral( "chart must be an object" );
    return false;
  }
  static const Json::Value kNoBinding( Json::objectValue );
  const Json::Value &binding = chart.isMember( "binding" ) && chart["binding"].isObject()
                                 ? chart["binding"]
                                 : kNoBinding;
  // F-S-agent-cartography-02-04 (#2163): this entry point is documented for
  // vector_expression bindings, but it used to accept ANY mode/kind — a
  // table/matrix/metric spec was silently bound as a bar chart. Refuse the
  // mismatch here; the compiler turns the false into a typed placeholder.
  const std::string bindingMode =
    binding.isMember( "mode" ) && binding["mode"].isString() ? binding["mode"].asString()
                                                            : std::string();
  if ( bindingMode != "vector_expression" )
  {
    if ( error )
      *error = QStringLiteral( "bindNativeChart needs binding.mode 'vector_expression'" );
    return false;
  }
  // All string reads on user JSON are type-guarded (jsoncpp's get() returns
  // the actual member when present — asString() throws on a numeric value
  // and this path runs without validateChartSpec in front of it).
  const auto guardedString = []( const Json::Value &parent, const char *key,
                                 const char *fallback ) {
    const Json::Value &value = parent.get( key, Json::Value( fallback ) );
    return QString::fromStdString( value.isString() ? value.asString()
                                                    : std::string( fallback ) );
  };
  const QString layerRef = guardedString( binding, "layer", "" );
  QgsMapLayer *layer = nullptr;
  if ( QgsProject *project = QgsProject::instance() )
  {
    const QList<QgsMapLayer *> matches = project->mapLayersByName( layerRef );
    if ( !matches.isEmpty() )
      layer = matches.first();
    else
      layer = project->mapLayer( layerRef );
  }
  QgsVectorLayer *vector = qobject_cast<QgsVectorLayer *>( layer );
  if ( !vector )
  {
    if ( error )
      *error = QStringLiteral( "chart binding layer '%1' not found or not vector" ).arg( layerRef );
    return false;
  }
  item->setSourceLayer( vector );

  const std::string kind =
    ( chart.isMember( "kind" ) && chart["kind"].isString() ? chart["kind"].asString()
                                                           : std::string() );
  // Only the kinds the native Qgs2DPlot family can express are bindable; a
  // missing kind is a mismatch too (it used to default to a bar chart).
  const bool nativeKind = kind == "bar" || kind == "line" || kind == "area" ||
                          kind == "scatter" || kind == "histogram";
  if ( kind == "pie" )
  {
    if ( error )
      *error = QStringLiteral( "pie charts use the inline rendering path" );
    return false;
  }
  if ( !nativeKind )
  {
    if ( error )
      *error = QStringLiteral( "vector_expression charts support bar|line|area|scatter|histogram "
                               "(got '%1')" )
                 .arg( QString::fromStdString( kind ) );
    return false;
  }
  Qgs2DPlot *plot = nullptr;
  if ( kind == "line" || kind == "area" || kind == "scatter" )
    plot = new QgsLineChartPlot();
  else
    plot = new QgsBarChartPlot();
  item->setPlot( plot );

  QgsLayoutItemChart::SeriesDetails series( guardedString( binding, "series_name", "series" ) );
  series.setXExpression( guardedString( binding, "x_expression", "" ) );
  series.setYExpression( guardedString( binding, "y_expression", "" ) );
  if ( binding.isMember( "filter" ) && binding["filter"].isString() )
    series.setFilterExpression( QString::fromStdString( binding["filter"].asString() ) );
  item->setSeriesList( { series } );
  return true;
}

} // namespace sicnu::agent::cartography
