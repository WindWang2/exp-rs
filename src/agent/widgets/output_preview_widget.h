// output_preview_widget.h — Dock outputs panel preview (Outputs management
// phase-2, GOAL 05 二期 / WP-D). Raster artifacts render a ≤512 px thumbnail
// generated OFF the GUI thread (GDAL downsampled read; ≤2 s/file budget on
// the worker); JSON/report/text artifacts render a bounded read-only PLAIN
// text view (never rich text/HTML — the file content has no rendering or
// injection surface); other kinds show a placeholder. Records are taken by
// value: the async thumbnail must never borrow the panel's record storage
// (review rule: no bare pointers across async paths).
#pragma once

#include <QWidget>

#include "processing/framework/output_catalog.h"

#include <atomic>
#include <memory>

class QLabel;
class QPlainTextEdit;

namespace sicnu::agent
{

class OutputPreviewWidget : public QWidget
{
  Q_OBJECT

  public:
    explicit OutputPreviewWidget( QWidget *parent = nullptr );
    ~OutputPreviewWidget() override;

    /// Shows `record`. Raster kinds generate a thumbnail asynchronously;
    /// text-like kinds render immediately; everything else shows a
    /// placeholder. A stale async result (selection moved on) is dropped.
    void setRecord( sicnu::outputs::OutputRecord record );

    /// Clears back to the "no selection" placeholder.
    void clear();

    /// True when the record kind/ext routes to the thumbnail renderer.
    static bool isRasterPreview( const sicnu::outputs::OutputRecord &record );
    /// True when the record kind/ext routes to the text renderer.
    static bool isTextPreview( const sicnu::outputs::OutputRecord &record );

    // ── Test seams ───────────────────────────────────────────────────────
    QPixmap thumbnailForTest() const;
    QString textContentForTest() const;
    QString placeholderTextForTest() const;

    /// Thumbnail edge limit (GOAL default 4: ≤ 512 px).
    static constexpr int kThumbnailMaxEdge = 512;
    /// Text preview read bound (plain-text render, no unbounded load).
    static constexpr long long kMaxPreviewTextBytes = 256 * 1024;

  private:
    void applyThumbnail( const QImage &image );
    void applyText( const QString &text );
    void applyPlaceholder( const QString &reason );

    QLabel *m_imageLabel = nullptr;
    QPlainTextEdit *m_textEdit = nullptr;
    QLabel *m_placeholder = nullptr;
    QLabel *m_caption = nullptr;
    /// Bumped on every setRecord; async results compare-and-drop.
    std::shared_ptr<std::atomic<int>> m_generation = std::make_shared<std::atomic<int>>( 0 );
};

} // namespace sicnu::agent
