/***************************************************************************
  agent/widgets/lineage_graph_widget.h
  Outputs management phase 4 (WP D) — lineage graph view.
  ---------------------------
  Begin                : 2026-12
  Copyright            : (C) 2026 SICNU GEO RS

  The "输入 → 运行 → 产物 → 下游运行" directed graph for one run. The DATA
  MODEL is a plain value structure built by buildLineageGraphData() from the
  governance store + provenance (offscreen-testable without a widget); the
  widget only paints it (layered columns, palette-neutral — no hard-coded
  colors, so both themes stay correct by construction) and translates clicks
  into nodeActivated().

  Node ceiling (GOAL phase-4 autonomy default 4): 2,000 nodes. Beyond it,
  same-run outputs FOLD into one "+N more" summary node (the foldable class
  per GOAL) and the model discloses the fold in `note`. Inputs and
  downstream runs truncate with a note too when they alone exceed the
  ceiling.
 ***************************************************************************/

#ifndef SICNU_AGENT_WIDGETS_LINEAGE_GRAPH_WIDGET_H
#define SICNU_AGENT_WIDGETS_LINEAGE_GRAPH_WIDGET_H

#include <QWidget>

#include <QVector>

namespace sicnu::data
{
class DataManager;
}
namespace sicnu::workspace
{
class WorkspaceService;
}

namespace sicnu::agent
{

/// Node ceiling (GOAL phase-4 autonomy default 4).
inline constexpr int kMaxLineageNodes = 2000;

struct LineageGraphNode
{
    enum class Kind
    {
        Input,
        Run,
        Output,
        DownstreamRun,
    };
    Kind kind = Kind::Run;
    /// Governed asset id (Input/Output); empty for run nodes.
    QString assetId;
    /// Execution wire form owning the node (Run/DownstreamRun carry their
    /// own; Input/Output carry the producing run).
    QString executionId;
    /// Display label (display name / "task-N" / "+N more").
    QString label;
    /// True for the "+N more" fold summary node.
    bool folded = false;
    int foldedCount = 0;
};

struct LineageGraphEdge
{
    int fromNode = -1;
    int toNode = -1;
};

struct LineageGraphData
{
    QVector<LineageGraphNode> nodes;
    QVector<LineageGraphEdge> edges;
    /// Folding / truncation disclosure ("+42 outputs folded …"); empty when
    /// everything fit.
    QString note;
    int totalOutputs = 0;
    /// The run the graph was built for (wire form); empty when no run
    /// matched.
    QString executionId;
};

/// Builds the lineage graph for `executionId` (or the MOST RECENT run when
/// empty) from the governance mirror + provenance: run → outputs, depth-1
/// upstream assets → inputs, depth-1 downstream assets → their owning runs.
/// Cycle-safe and deduplicated; bounded by kMaxLineageNodes (see header).
LineageGraphData buildLineageGraphData( const sicnu::data::DataManager *dataManager,
                                        const sicnu::workspace::WorkspaceService *workspace,
                                        const QString &executionId,
                                        int maxNodes = kMaxLineageNodes );

/// Layered DAG painting over the model (columns: inputs / run / outputs /
/// downstream runs; bezier edges). A click on a node emits nodeActivated.
class LineageGraphWidget final : public QWidget
{
    Q_OBJECT

  public:
    explicit LineageGraphWidget( QWidget *parent = nullptr );

    /// Replaces the model and repaints.
    void setGraph( const LineageGraphData &data );
    void clear();

    /// Layout: per-node rectangles for the current widget size (exposed for
    /// tests — hit-testing and the paint use the same function).
    QVector<QRect> nodeRects() const;

  signals:
    /// Click-through: Output/Input → assetId; Run/DownstreamRun →
    /// executionId. `kind` mirrors LineageGraphNode::Kind (int for the
    /// queued-connection moc boundary).
    void nodeActivated( int kind, const QString &executionId, const QString &assetId );

  protected:
    void paintEvent( QPaintEvent *event ) override;
    void mousePressEvent( QMouseEvent *event ) override;
    QSize sizeHint() const override;

  private:
    LineageGraphData m_data;
};

} // namespace sicnu::agent

#endif // SICNU_AGENT_WIDGETS_LINEAGE_GRAPH_WIDGET_H
