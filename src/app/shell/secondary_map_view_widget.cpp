#include "shell/secondary_map_view_widget.h"

#include "design_tokens.h"

#include <qgslayertree.h>
#include <qgslayertreemodel.h>
#include <qgslayertreeview.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayerstore.h>
#include <qgsmaptoolpan.h>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{

class MapCanvasThemeSync final : public QObject
{
  public:
    explicit MapCanvasThemeSync( QgsMapCanvas *canvas )
      : QObject( canvas )
      , m_canvas( canvas )
    {
      if ( m_canvas )
        m_canvas->installEventFilter( this );
      apply();
    }

  protected:
    bool eventFilter( QObject *watched, QEvent *event ) override
    {
      if ( event
           && ( event->type() == QEvent::ApplicationPaletteChange
                || event->type() == QEvent::StyleChange ) )
        apply();
      return QObject::eventFilter( watched, event );
    }

  private:
    void apply()
    {
      if ( !m_canvas )
        return;
      const bool dark = SicnuUi::Tokens::themeIsDark( nullptr );
      m_canvas->setCanvasColor( dark ? SicnuUi::Tokens::Dark::canvas
                                     : SicnuUi::Tokens::Light::canvas );
    }

    QgsMapCanvas *m_canvas = nullptr;
};

} // namespace

SecondaryMapViewWidget::SecondaryMapViewWidget( QWidget *parent )
  : QWidget( parent )
{
  setObjectName( QStringLiteral( "rsSecondaryMapView" ) );

  auto *root = new QVBoxLayout( this );
  root->setContentsMargins( 0, 0, 0, 0 );
  root->setSpacing( 0 );

  // Header chrome
  auto *header = new QWidget( this );
  header->setObjectName( QStringLiteral( "rsSecondaryMapViewHeader" ) );
  auto *headerLay = new QHBoxLayout( header );
  headerLay->setContentsMargins( 8, 2, 4, 2 );
  headerLay->setSpacing( 4 );

  m_titleLabel = new QLabel( tr( "Second View" ), header );
  m_titleLabel->setObjectName( QStringLiteral( "rsSecondaryMapViewTitle" ) );
  headerLay->addWidget( m_titleLabel, 1 );

  m_activateBtn = new QToolButton( header );
  m_activateBtn->setText( tr( "Active" ) );
  m_activateBtn->setCheckable( true );
  m_activateBtn->setToolTip( tr( "Route open / show operations to this view" ) );
  connect( m_activateBtn, &QToolButton::clicked, this, &SecondaryMapViewWidget::activateRequested );
  headerLay->addWidget( m_activateBtn );

  m_syncBtn = new QToolButton( header );
  m_syncBtn->setText( tr( "Sync Main View" ) );
  m_syncBtn->setToolTip( tr( "Clone the main view's display layers into this view (rendered independently)" ) );
  connect( m_syncBtn, &QToolButton::clicked, this, &SecondaryMapViewWidget::syncFromMainRequested );
  headerLay->addWidget( m_syncBtn );

  m_closeBtn = new QToolButton( header );
  m_closeBtn->setText( tr( "Close" ) );
  m_closeBtn->setToolTip( tr( "Close the second view and release its display lease" ) );
  connect( m_closeBtn, &QToolButton::clicked, this, &SecondaryMapViewWidget::closeRequested );
  headerLay->addWidget( m_closeBtn );

  root->addWidget( header );

  // Body: layer list | canvas
  auto *body = new QSplitter( Qt::Horizontal, this );
  body->setObjectName( QStringLiteral( "rsSecondaryMapViewBody" ) );

  m_layerTree = std::make_unique<QgsLayerTree>();
  m_layerTreeModel = new QgsLayerTreeModel( m_layerTree.get(), this );
  m_layerTreeModel->setFlag( QgsLayerTreeModel::ShowLegend, false );
  m_layerTreeView = new QgsLayerTreeView( body );
  m_layerTreeView->setModel( m_layerTreeModel );
  body->addWidget( m_layerTreeView );

  m_layerStore = new QgsMapLayerStore( this );
  m_canvas = new QgsMapCanvas( body );
  m_canvas->setObjectName( QStringLiteral( "rsSecondaryMapCanvas" ) );
  new MapCanvasThemeSync( m_canvas );
  m_canvas->enableAntiAliasing( true );
  m_canvas->setParallelRenderingEnabled( true );
  body->addWidget( m_canvas );
  body->setStretchFactor( 0, 0 );
  body->setStretchFactor( 1, 1 );
  body->setSizes( { 180, 520 } );

  root->addWidget( body, 1 );

  m_panTool = new QgsMapToolPan( m_canvas );
  m_canvas->setMapTool( m_panTool );

  setActiveHighlight( false );
}

SecondaryMapViewWidget::~SecondaryMapViewWidget()
{
  // QObject children are destroyed only after C++ members. If the layer tree
  // model were left for QObject teardown, m_layerTree (a member unique_ptr)
  // would already be gone and the model would hold a dangling root. Destroy
  // the view first so neither it nor its proxy can observe the model
  // disappearing, then destroy the model while the tree is still alive.
  delete m_layerTreeView;
  m_layerTreeView = nullptr;
  delete m_layerTreeModel;
  m_layerTreeModel = nullptr;
}

sicnu::display::DisplayViewSpec SecondaryMapViewWidget::viewSpec() const
{
  return sicnu::display::DisplayViewSpec{
      m_canvas, m_layerTree.get(), m_layerStore };
}

void SecondaryMapViewWidget::setViewId( sicnu::display::DisplayViewId id )
{
  m_viewId = id;
}

void SecondaryMapViewWidget::setActiveHighlight( bool active )
{
  if ( m_activateBtn )
    m_activateBtn->setChecked( active );
  if ( m_titleLabel )
  {
    m_titleLabel->setText( active ? tr( "Second View (active)" ) : tr( "Second View" ) );
  }
  auto *header = findChild<QWidget *>( QStringLiteral( "rsSecondaryMapViewHeader" ) );
  if ( header )
  {
    header->setProperty( "active", active );
    header->style()->unpolish( header );
    header->style()->polish( header );
  }
}

void SecondaryMapViewWidget::mousePressEvent( QMouseEvent *event )
{
  if ( event->button() == Qt::LeftButton )
    emit activateRequested();
  QWidget::mousePressEvent( event );
}
