/***************************************************************************
 * ribbon_controller.cpp  —  ArcGIS Pro–style RS product ribbon
 ***************************************************************************/
#include "ribbon_controller.h"

#include "app/design_tokens.h"
#include "main_window.h"
#include "workflow/pipeline_editor_dock.h"
#include "workbench/command_registry.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QDockWidget>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QSettings>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QPointer>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <qgsmapcanvas.h>
#include <qgsmaplayer.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterrenderer.h>
#include <qgsbrightnesscontrastfilter.h>
#include <qgsmultibandcolorrenderer.h>
#include <qgssinglebandgrayrenderer.h>

namespace {

using SicnuUi::Tokens::spacing;
using SicnuUi::Tokens::toolbarRowHeight;

struct RibbonMetrics
{
  int iconSize;
  int largeBtnHeight;
  int largeBtnMinWidth;
  int titleHeight;
  int pageHeight;
};

RibbonMetrics computeRibbonMetrics( const QFontMetrics &fm )
{
  using namespace SicnuUi::Tokens;
  const int icon = qBound( kIconRibbonMin, fm.height() * 2, kIconRibbonMax );
  const int toolHeight = icon + fm.lineSpacing() * 2 + spacing( 3 );
  const int titleHeight = qMax( 16, fm.height() + spacing( 1 ) );
  return { icon, toolHeight, qMax( 64, fm.height() * 4 ), titleHeight,
           toolHeight + titleHeight + spacing( 4 ) + spacing( 1 ) };
}

QIcon ribbonIcon( const char *alias )
{
  return QIcon( QStringLiteral( ":/icons/" ) + QLatin1String( alias ) );
}

void sizeRibbonButton( QToolButton &button, const QFontMetrics &fm )
{
  const bool large = button.property( "ribbonLarge" ).toBool();
  if ( !large && !button.property( "ribbonCompact" ).toBool() )
    return;
  button.ensurePolished();
  if ( large )
  {
    const RibbonMetrics metrics = computeRibbonMetrics( fm );
    button.setIconSize( QSize( metrics.iconSize, metrics.iconSize ) );
    button.setFixedHeight( metrics.largeBtnHeight );
    button.setMinimumWidth( metrics.largeBtnMinWidth );
  }
  else
  {
    using namespace SicnuUi::Tokens;
    const int icon = qBound( kIconInline, fm.height(), kIconToolbar );
    const int row = toolbarRowHeight( fm );
    button.setIconSize( QSize( icon, icon ) );
    button.setMinimumSize( row, row );
  }
}

void polishRibbonButton( QToolButton &button, bool large )
{
  button.setObjectName( large ? QStringLiteral( "rsRibbonLargeBtn" ) : QStringLiteral( "rsRibbonQatBtn" ) );
  button.setProperty( large ? "ribbonLarge" : "ribbonCompact", true );
  button.setToolButtonStyle( large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonIconOnly );
  button.setAutoRaise( true );
  button.setFocusPolicy( Qt::StrongFocus );
  button.setCursor( Qt::PointingHandCursor );
  sizeRibbonButton( button, button.fontMetrics() );
}

QToolButton *makeGroupButton( QHBoxLayout &layout, bool large )
{
  auto *button = new QToolButton( layout.parentWidget() );
  polishRibbonButton( *button, large );
  layout.insertWidget( layout.count() - 1, button, 0, Qt::AlignVCenter );
  return button;
}

QWidget *makeRibbonSeparator( QWidget *parent, const QString &name )
{
  auto *line = new QWidget( parent );
  line->setObjectName( name );
  line->setAttribute( Qt::WA_StyledBackground );
  line->setFixedWidth( 1 );
  return line;
}

void polishTabButton( QPushButton *btn )
{
  if ( !btn )
    return;
  btn->setCheckable( true );
  btn->setFlat( true );
  btn->setFocusPolicy( Qt::StrongFocus );
  btn->setCursor( Qt::PointingHandCursor );
  const QFontMetrics fm = btn->fontMetrics();
  btn->setMinimumHeight( toolbarRowHeight( fm ) );
  const int textW = btn->text().isEmpty() ? fm.horizontalAdvance( QObject::tr("Label") ) : fm.horizontalAdvance( btn->text() );
  btn->setMinimumWidth( qMax( 56, textW + 20 ) );
  btn->setObjectName( QStringLiteral( "rsRibbonTabButton" ) );
}

} // namespace

RibbonController::RibbonController( QgisDesktopWindow *window, QObject *parent )
  : QObject( parent )
  , m_window( window )
{
}

void RibbonController::installChromeContextMenu( QWidget *widget )
{
  if ( !widget || !m_window )
    return;
  widget->setContextMenuPolicy( Qt::CustomContextMenu );
  // Disconnect prior hook if re-installed (idempotent for nested installs).
  disconnect( widget, &QWidget::customContextMenuRequested, this, nullptr );
  connect( widget, &QWidget::customContextMenuRequested, this,
           [this, widget]( const QPoint &pos ) {
             QMenu *menu = m_window->createPopupMenu();
             if ( !menu )
               return;
             menu->setAttribute( Qt::WA_DeleteOnClose );
             menu->popup( widget->mapToGlobal( pos ) );
           } );
}

QgsRasterLayer *RibbonController::currentRasterLayer() const
{
  if ( !m_window || !m_window->mapCanvas() )
    return nullptr;
  // The CURRENT layer only (R16-D T07 WP-4): the old fallback returned the
  // first canvas raster whenever the selection was not a raster, so band
  // combos and brightness/contrast sliders silently mutated — and repainted
  // — a layer the user had not selected. With no current raster the combos
  // and sliders are disabled by sync() instead.
  return qobject_cast<QgsRasterLayer *>( m_window->mapCanvas()->currentLayer() );
}

QWidget *RibbonController::makeTabPage()
{
  // Scrollable page so groups never crush into a right-side blob
  auto *scroll = new QScrollArea;
  scroll->setObjectName( QStringLiteral( "rsRibbonPageScroll" ) );
  scroll->setWidgetResizable( true );
  scroll->setFrameShape( QFrame::NoFrame );
  scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAsNeeded );
  scroll->setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
  
  const RibbonMetrics rm = computeRibbonMetrics( scroll->fontMetrics() );
  scroll->setMinimumHeight( rm.pageHeight );
  scroll->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );

  auto *page = new QWidget;
  page->setObjectName( QStringLiteral( "rsRibbonPage" ) );
  auto *layout = new QHBoxLayout( page );
  layout->setContentsMargins( spacing( 2 ), spacing( 1 ), spacing( 2 ), spacing( 1 ) );
  layout->setSpacing( 0 );
  layout->addStretch( 1 );
  scroll->setWidget( page );
  // store page layout pointer via dynamic property for addGroup
  scroll->setProperty( "pageWidget", QVariant::fromValue<QWidget *>( page ) );
  return scroll;
}

static QHBoxLayout *pageLayoutOf( QWidget *scrollOrPage )
{
  if ( !scrollOrPage )
    return nullptr;
  if ( auto *sa = qobject_cast<QScrollArea *>( scrollOrPage ) )
  {
    if ( QWidget *page = sa->widget() )
      return qobject_cast<QHBoxLayout *>( page->layout() );
  }
  return qobject_cast<QHBoxLayout *>( scrollOrPage->layout() );
}

RibbonController::GroupHost RibbonController::addGroup( QHBoxLayout *pageLayout, const QString &title )
{
  GroupHost g;
  if ( !pageLayout )
    return g;

  auto *group = new QWidget( pageLayout->parentWidget() );
  group->setObjectName( QStringLiteral( "rsRibbonGroup" ) );
  auto *vl = new QVBoxLayout( group );
  vl->setContentsMargins( spacing( 1 ), 0, spacing( 1 ), 0 );
  vl->setSpacing( spacing( 1 ) );

  auto *toolsRow = new QWidget( group );
  auto *toolsLay = new QHBoxLayout( toolsRow );
  toolsLay->setContentsMargins( 0, 0, 0, 0 );
  toolsLay->setSpacing( spacing( 1 ) );
  toolsLay->addStretch( 1 );
  vl->addWidget( toolsRow, 1 );

  auto *titleLbl = new QLabel( title, group );
  titleLbl->setObjectName( QStringLiteral( "rsRibbonGroupTitle" ) );
  titleLbl->setAlignment( Qt::AlignHCenter | Qt::AlignVCenter );
  vl->addWidget( titleLbl );

  pageLayout->insertWidget( pageLayout->count() - 1, group );

  g.widget = group;
  g.toolsLayout = toolsLay;
  return g;
}

void RibbonController::addGroupSeparator( QHBoxLayout *pageLayout )
{
  if ( !pageLayout )
    return;
  auto *line = makeRibbonSeparator( pageLayout->parentWidget(), QStringLiteral( "rsRibbonGroupSep" ) );
  pageLayout->insertWidget( pageLayout->count() - 1, line );
}

QToolButton *RibbonController::addToolButton( GroupHost &group,
                                              const QString &text,
                                              const char *iconAlias,
                                              const QString &tooltip,
                                              bool large )
{
  if ( !group.toolsLayout )
    return nullptr;

  auto *btn = makeGroupButton( *group.toolsLayout, large );
  btn->setText( text );
  btn->setIcon( ribbonIcon( iconAlias ) );
  btn->setAccessibleName( text );
  if ( !tooltip.isEmpty() )
  {
    btn->setToolTip( tooltip );
    btn->setStatusTip( tooltip );
    btn->setAccessibleDescription( tooltip );
  }
  return btn;
}

QToolButton *RibbonController::addCommandButton( GroupHost &group,
                                                 const QString &commandId,
                                                 bool large )
{
  if ( !group.toolsLayout || !m_window || !m_window->commandRegistry() )
    return nullptr;
  QAction *action = m_window->commandRegistry()->action( commandId );
  if ( !action )
    return nullptr;

  auto *btn = makeGroupButton( *group.toolsLayout, large );
  btn->setText( action->text() );
  btn->setIcon( action->icon() );
  btn->setObjectName( QStringLiteral( "cmdBtn_%1" ).arg( commandId ) );
  btn->setAccessibleName( action->text() );
  btn->setCheckable( action->isCheckable() );

  // One-way projection: enabled/checked/text follow the registry action
  // (which itself follows the SelectionContext). Disabled buttons explain
  // themselves through the registry's unavailability reason.
  const QPointer<QToolButton> weakBtn( btn );
  // UI-10-F03: capture the command id instead of re-decoding it from
  // objectName().mid(4) — the prefix is "cmdBtn_" (7 chars), so mid(4) fed a
  // corrupted id to unavailabilityReason and the lookup always missed,
  // disabling the "disabled buttons explain themselves" contract.
  auto syncFromAction = [weakBtn, action, commandId, this] {
    QToolButton *button = weakBtn;
    if ( !button )
      return;
    button->setText( action->text() );
    button->setIcon( action->icon() );
    button->setEnabled( action->isEnabled() );
    button->setChecked( action->isChecked() );
    QString tip = action->toolTip();
    const QString reason = m_window->commandRegistry()->unavailabilityReason( commandId );
    if ( !action->isEnabled() && !reason.isEmpty() )
      tip += QStringLiteral( "\n⚠ %1" ).arg( reason );
    button->setToolTip( tip );
    button->setStatusTip( tip );
    // F20 accessibility: the disabled reason must not live in the tooltip
    // alone — expose it as the button's accessible description too.
    button->setAccessibleDescription(
        action->isEnabled() ? QString() : reason );
  };
  syncFromAction();
  // The controller is the lifetime context: using the button as receiver left
  // these lambdas callable after the controller (or registry action) had gone
  // away if chrome teardown order changed. QPointer guards the other endpoint.
  connect( action, &QAction::changed, this, syncFromAction );
  const QPointer<QAction> weakAction( action );
  connect( btn, &QToolButton::clicked, this, [weakAction] {
    if ( weakAction && weakAction->isEnabled() )
      weakAction->trigger();
  } );

  return btn;
}

QToolButton *RibbonController::addActionButton( GroupHost &group,
                                                QAction *action,
                                                bool large )
{
  if ( !group.toolsLayout || !action )
    return nullptr;

  auto *btn = makeGroupButton( *group.toolsLayout, large );
  btn->setText( action->text() );
  btn->setIcon( action->icon() );
  btn->setCheckable( action->isCheckable() );
  btn->setAccessibleName( action->text() );

  auto syncFromAction = [btn, action] {
    btn->setText( action->text() );
    btn->setIcon( action->icon() );
    btn->setEnabled( action->isEnabled() );
    btn->setChecked( action->isChecked() );
    btn->setToolTip( action->toolTip() );
    btn->setStatusTip( action->statusTip() );
    // Keep a meaningful description in BOTH states (R16-D T07 WP-2): the
    // old form cleared it when enabled and, when disabled, published the
    // static usage tooltip as if it were the unavailability reason. Actions
    // that carry an explicit sicnu/unavailableReason put it in their tooltip
    // already, so the tooltip is the honest description either way.
    btn->setAccessibleDescription( action->toolTip() );
  };
  syncFromAction();
  connect( action, &QAction::changed, btn, syncFromAction );
  connect( btn, &QToolButton::clicked, action, &QAction::trigger );

  return btn;
}

QSlider *RibbonController::addSlider( GroupHost &group,
                                      const QString &title,
                                      int minVal,
                                      int maxVal,
                                      int value,
                                      const QString &tooltip,
                                      const QString &suffix )
{
  if ( !group.toolsLayout )
    return nullptr;

  auto *box = new QWidget( group.widget );
  box->setObjectName( QStringLiteral( "rsRibbonSliderBox" ) );
  box->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Preferred );
  box->setMinimumWidth( 128 );
  box->setMaximumWidth( 168 );
  auto *vl = new QVBoxLayout( box );
  vl->setContentsMargins( 4, 2, 4, 2 );
  vl->setSpacing( 2 );

  auto *header = new QHBoxLayout();
  header->setContentsMargins( 0, 0, 0, 0 );
  auto *titleLbl = new QLabel( title, box );
  titleLbl->setObjectName( QStringLiteral( "rsRibbonSliderTitle" ) );
  auto *valueLbl = new QLabel( box );
  valueLbl->setObjectName( QStringLiteral( "rsRibbonSliderValue" ) );
  valueLbl->setMinimumWidth( 36 );
  valueLbl->setAlignment( Qt::AlignRight | Qt::AlignVCenter );
  header->addWidget( titleLbl );
  header->addStretch( 1 );
  header->addWidget( valueLbl );
  vl->addLayout( header );

  auto *slider = new QSlider( Qt::Horizontal, box );
  slider->setObjectName( QStringLiteral( "rsRibbonSlider" ) );
  slider->setRange( minVal, maxVal );
  slider->setValue( value );
  slider->setMinimumHeight( 18 );
  slider->setFocusPolicy( Qt::StrongFocus );
  if ( !tooltip.isEmpty() )
    slider->setToolTip( tooltip );
  vl->addWidget( slider );
  vl->addStretch( 1 );

  auto updateValue = [valueLbl, suffix]( int v ) {
    valueLbl->setText( suffix.isEmpty() ? QString::number( v )
                                        : tr( "%1%2" ).arg( v ).arg( suffix ) );
  };
  updateValue( value );
  connect( slider, &QSlider::valueChanged, box, updateValue );

  group.toolsLayout->insertWidget( group.toolsLayout->count() - 1, box );
  return slider;
}

QComboBox *RibbonController::addComboBox( GroupHost &group,
                                          const QString &title,
                                          const QString &tooltip,
                                          int minWidth )
{
  if ( !group.toolsLayout )
    return nullptr;

  auto *box = new QWidget( group.widget );
  box->setObjectName( QStringLiteral( "rsRibbonComboBox" ) );
  box->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Preferred );
  box->setMinimumWidth( minWidth );
  box->setMaximumWidth( qMax( minWidth + 40, 140 ) );
  auto *vl = new QVBoxLayout( box );
  vl->setContentsMargins( 4, 2, 4, 2 );
  vl->setSpacing( 2 );

  auto *titleLbl = new QLabel( title, box );
  titleLbl->setObjectName( QStringLiteral( "rsRibbonComboTitle" ) );
  titleLbl->setAlignment( Qt::AlignLeft | Qt::AlignVCenter );
  vl->addWidget( titleLbl );

  auto *combo = new QComboBox( box );
  combo->setObjectName( QStringLiteral( "rsRibbonCombo" ) );
  combo->setMinimumHeight( 24 );
  combo->setSizeAdjustPolicy( QComboBox::AdjustToMinimumContentsLengthWithIcon );
  combo->setMinimumContentsLength( 4 );
  combo->setFocusPolicy( Qt::StrongFocus );
  if ( !tooltip.isEmpty() )
  {
    combo->setToolTip( tooltip );
    box->setToolTip( tooltip );
  }
  vl->addWidget( combo );
  vl->addStretch( 1 );

  group.toolsLayout->insertWidget( group.toolsLayout->count() - 1, box );
  return combo;
}

void RibbonController::fillBandItems( QComboBox *combo, int bandCount, int selectedBand )
{
  if ( !combo )
    return;
  const QSignalBlocker blocker( combo );
  combo->clear();
  if ( bandCount < 1 )
  {
    combo->addItem( tr( "—" ), 0 );
    combo->setEnabled( false );
    return;
  }
  combo->setEnabled( true );
  for ( int b = 1; b <= bandCount; ++b )
    combo->addItem( tr( "Band %1" ).arg( b ), b );
  const int idx = combo->findData( selectedBand );
  combo->setCurrentIndex( idx >= 0 ? idx : 0 );
}

void RibbonController::syncBandCombos()
{
  if ( m_bandComboUpdating )
    return;
  m_bandComboUpdating = true;

  QgsRasterLayer *layer = currentRasterLayer();
  const int n = ( layer && layer->isValid() ) ? layer->bandCount() : 0;

  int red = 1, green = 2, blue = 3, gray = 1;
  bool isGray = false;
  if ( layer && layer->isValid() )
  {
    if ( auto *g = dynamic_cast<QgsSingleBandGrayRenderer *>( layer->renderer() ) )
    {
      isGray = true;
      gray = g->inputBand();
    }
    else if ( auto *rgb = dynamic_cast<QgsMultiBandColorRenderer *>( layer->renderer() ) )
    {
      red = rgb->redBand();
      green = rgb->greenBand();
      blue = rgb->blueBand();
    }
    else if ( n >= 3 )
    {
      red = 1;
      green = 2;
      blue = 3;
    }
    else
    {
      isGray = true;
      gray = 1;
    }
  }

  if ( m_renderModeCombo )
  {
    const QSignalBlocker blocker( m_renderModeCombo );
    m_renderModeCombo->setEnabled( n > 0 );
    // 0 = RGB, 1 = Gray
    const int want = isGray || n < 3 ? 1 : 0;
    if ( m_renderModeCombo->currentData().toInt() != want )
    {
      const int idx = m_renderModeCombo->findData( want );
      if ( idx >= 0 )
        m_renderModeCombo->setCurrentIndex( idx );
    }
  }

  fillBandItems( m_redBandCombo, n, red );
  fillBandItems( m_greenBandCombo, n, green );
  fillBandItems( m_blueBandCombo, n, blue );
  fillBandItems( m_grayBandCombo, n, gray );

  const bool rgbMode = m_renderModeCombo
                       && m_renderModeCombo->currentData().toInt() == 0
                       && n >= 3;
  if ( m_redBandCombo )
    m_redBandCombo->setEnabled( rgbMode );
  if ( m_greenBandCombo )
    m_greenBandCombo->setEnabled( rgbMode );
  if ( m_blueBandCombo )
    m_blueBandCombo->setEnabled( rgbMode );
  if ( m_grayBandCombo )
    m_grayBandCombo->setEnabled( n > 0 && !rgbMode );

  syncDisplayAdjustSliders( layer );

  m_bandComboUpdating = false;
}

void RibbonController::syncDisplayAdjustSliders( QgsRasterLayer *layer )
{
  const bool ok = layer && layer->isValid() && layer->brightnessFilter();
  if ( m_brightnessSlider )
  {
    m_brightnessSlider->setEnabled( ok );
    m_brightnessSlider->setValue( ok ? layer->brightnessFilter()->brightness() : 0 );
  }
  if ( m_contrastSlider )
  {
    m_contrastSlider->setEnabled( ok );
    m_contrastSlider->setValue( ok ? layer->brightnessFilter()->contrast() : 0 );
  }
}

void RibbonController::applyRenderModeFromCombo()
{
  if ( m_bandComboUpdating || !m_renderModeCombo )
    return;
  QgsRasterLayer *layer = currentRasterLayer();
  if ( !layer || !layer->isValid() || !layer->dataProvider() )
    return;

  const int mode = m_renderModeCombo->currentData().toInt(); // 0 RGB, 1 Gray
  const int n = layer->bandCount();
  if ( mode == 0 && n >= 3 )
  {
    int r = m_redBandCombo ? m_redBandCombo->currentData().toInt() : 1;
    int g = m_greenBandCombo ? m_greenBandCombo->currentData().toInt() : 2;
    int b = m_blueBandCombo ? m_blueBandCombo->currentData().toInt() : 3;
    if ( r < 1 ) r = 1;
    if ( g < 1 ) g = qMin( 2, n );
    if ( b < 1 ) b = qMin( 3, n );

    if ( auto *existingRgb = dynamic_cast<QgsMultiBandColorRenderer *>( layer->renderer() ) )
    {
      existingRgb->setRedBand( r );
      existingRgb->setGreenBand( g );
      existingRgb->setBlueBand( b );
    }
    else
    {
      auto *renderer = new QgsMultiBandColorRenderer( layer->dataProvider(), r, g, b );
      layer->setRenderer( renderer );
      layer->setDefaultContrastEnhancement();
    }
  }
  else
  {
    int gray = m_grayBandCombo ? m_grayBandCombo->currentData().toInt() : 1;
    if ( gray < 1 ) gray = 1;
    if ( gray > n ) gray = n;

    if ( auto *existingGray = dynamic_cast<QgsSingleBandGrayRenderer *>( layer->renderer() ) )
    {
      existingGray->setGrayBand( gray );
    }
    else
    {
      auto *renderer = new QgsSingleBandGrayRenderer( layer->dataProvider(), gray );
      layer->setRenderer( renderer );
      layer->setDefaultContrastEnhancement();
    }
  }
  layer->triggerRepaint();
  syncBandCombos();
}

void RibbonController::applyBandCompositionFromCombos()
{
  if ( m_bandComboUpdating )
    return;
  QgsRasterLayer *layer = currentRasterLayer();
  if ( !layer || !layer->isValid() || !layer->dataProvider() )
    return;

  const int n = layer->bandCount();
  const bool wantRgb = m_renderModeCombo
                       && m_renderModeCombo->currentData().toInt() == 0
                       && n >= 3;

  if ( wantRgb )
  {
    int r = m_redBandCombo ? m_redBandCombo->currentData().toInt() : 1;
    int g = m_greenBandCombo ? m_greenBandCombo->currentData().toInt() : 2;
    int b = m_blueBandCombo ? m_blueBandCombo->currentData().toInt() : 3;
    r = qBound( 1, r, n );
    g = qBound( 1, g, n );
    b = qBound( 1, b, n );

    if ( auto *existingRgb = dynamic_cast<QgsMultiBandColorRenderer *>( layer->renderer() ) )
    {
      existingRgb->setRedBand( r );
      existingRgb->setGreenBand( g );
      existingRgb->setBlueBand( b );
    }
    else
    {
      layer->setRenderer( new QgsMultiBandColorRenderer( layer->dataProvider(), r, g, b ) );
      layer->setDefaultContrastEnhancement();
    }
  }
  else
  {
    int gray = m_grayBandCombo ? m_grayBandCombo->currentData().toInt() : 1;
    gray = qBound( 1, gray, n );

    if ( auto *existingGray = dynamic_cast<QgsSingleBandGrayRenderer *>( layer->renderer() ) )
    {
      existingGray->setGrayBand( gray );
    }
    else
    {
      layer->setRenderer( new QgsSingleBandGrayRenderer( layer->dataProvider(), gray ) );
      layer->setDefaultContrastEnhancement();
    }
  }
  layer->triggerRepaint();
}

void RibbonController::wireBandComboSignals()
{
  auto onBand = [this]( int ) {
    applyBandCompositionFromCombos();
  };
  if ( m_renderModeCombo )
    connect( m_renderModeCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ),
             this, [this]( int ) { applyRenderModeFromCombo(); } );
  if ( m_redBandCombo )
    connect( m_redBandCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ), this, onBand );
  if ( m_greenBandCombo )
    connect( m_greenBandCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ), this, onBand );
  if ( m_blueBandCombo )
    connect( m_blueBandCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ), this, onBand );
  if ( m_grayBandCombo )
    connect( m_grayBandCombo, QOverload<int>::of( &QComboBox::currentIndexChanged ), this, onBand );

  if ( m_window && m_window->mapCanvas() )
  {
    connect( m_window->mapCanvas(), &QgsMapCanvas::currentLayerChanged,
             this, [this]( QgsMapLayer * ) { syncBandCombos(); } );
    connect( m_window->mapCanvas(), &QgsMapCanvas::layersChanged,
             this, &RibbonController::syncBandCombos );
  }
}

QWidget *RibbonController::createRibbonBar()
{
  auto *bar = new QWidget;
  bar->setObjectName( QStringLiteral( "rsRibbonBar" ) );
  bar->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );

  auto *root = new QVBoxLayout( bar );
  root->setContentsMargins( 0, 0, 0, 0 );
  root->setSpacing( 0 );

  // ── 1. Tab strip (QAT buttons inlined at left) ─────────────────────────
  auto *tabRow = new QWidget( bar );
  tabRow->setObjectName( QStringLiteral( "rsRibbonTabRow" ) );
  auto *tabLay = new QHBoxLayout( tabRow );
  tabLay->setContentsMargins( spacing( 1 ), 0, spacing( 1 ), 0 );
  tabLay->setSpacing( spacing( 1 ) );

  // Application menu — leftmost chrome button (ArcGIS Pro "Project" / Office
  // "File" position). The menubar stays hidden in ribbon-only chrome, so the
  // full menu tree is projected here as submenus; this keeps every menu-only
  // capability (product import, CRS presets, batch, help, window toggles)
  // reachable and gives the command palette a mouse path.
  auto *appMenuBtn = new QToolButton( tabRow );
  polishRibbonButton( *appMenuBtn, false );
  appMenuBtn->setObjectName( QStringLiteral( "rsRibbonSystemMenu" ) );
  appMenuBtn->setText( tr( "Menu" ) );
  appMenuBtn->setToolButtonStyle( Qt::ToolButtonTextOnly );
  appMenuBtn->setPopupMode( QToolButton::InstantPopup );
  appMenuBtn->setToolTip( tr( "Application menu — all menus, panels and commands" ) );
  appMenuBtn->setStatusTip( appMenuBtn->toolTip() );
  appMenuBtn->setAccessibleName( tr( "Application Menu" ) );
  {
    auto *appMenu = new QMenu( appMenuBtn );
    appMenu->setToolTipsVisible( true );
    appMenuBtn->setMenu( appMenu );
    // Rebuild on every open: late-registered menus (Plugins, plugin schema
    // surfaces) join the projection without a second wiring pass.
    connect( appMenu, &QMenu::aboutToShow, this, [this, appMenu]() {
      appMenu->clear();
      if ( !m_window )
        return;
      // Command palette first — the keyboard-first surface also gets a
      // discoverable mouse path here.
      QAction *paletteAction =
          m_window->commandRegistry()
              ? m_window->commandRegistry()->action( QStringLiteral( "app.commandPalette" ) )
              : nullptr;
      if ( paletteAction )
      {
        appMenu->addAction( paletteAction );
        appMenu->addSeparator();
      }
      for ( QAction *a : m_window->appMenuBar()->actions() )
      {
        if ( a == paletteAction )
          continue; // already pinned at the top
        if ( a->isSeparator() )
          appMenu->addSeparator();
        else if ( a->menu() )
          appMenu->addMenu( a->menu() );
        else
          appMenu->addAction( a );
      }
    } );
  }
  tabLay->addWidget( appMenuBtn );

  // Quick Access buttons (新建, 打开, 保存, 偏好设置) on the left
  auto addQatBtn = [&]( const char *icon, const QString &tip, auto slot ) {
    auto *btn = new QToolButton( tabRow );
    polishRibbonButton( *btn, false );
    btn->setIcon( ribbonIcon( icon ) );
    btn->setToolTip( tip );
    btn->setStatusTip( tip );
    btn->setAccessibleName( tip );
    connect( btn, &QToolButton::clicked, m_window, slot );
    tabLay->addWidget( btn );
    return btn;
  };

  addQatBtn( "new_project", tr( "New Project" ), &QgisDesktopWindow::newProject );
  addQatBtn( "o_en", tr( "Open Project" ), &QgisDesktopWindow::openProject );
  addQatBtn( "s_ve", tr( "Save Project" ), &QgisDesktopWindow::saveProject );

  auto *sep = makeRibbonSeparator( tabRow, QStringLiteral( "rsRibbonQatSep" ) );
  sep->setFixedHeight( 16 );
  tabLay->addWidget( sep );

  addQatBtn( "settings", tr( "Preferences" ), &QgisDesktopWindow::options );

  auto *qatTabSep = makeRibbonSeparator( tabRow, QStringLiteral( "rsRibbonQatSep" ) );
  qatTabSep->setFixedHeight( 16 );
  tabLay->addWidget( qatTabSep );

  auto *stack = new QStackedWidget( bar );
  stack->setObjectName( QStringLiteral( "rsRibbonStack" ) );
  stack->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );

  auto *tabGroup = new QButtonGroup( bar );
  tabGroup->setExclusive( true );

  QPushButton *mapTabButton = nullptr;
  auto addTab = [&]( const QString &title, QWidget *page, const QString &tip = QString() ) -> QPushButton * {
    auto *tabBtn = new QPushButton( title, tabRow );
    polishTabButton( tabBtn );
    tabBtn->installEventFilter( this );
    if ( !tip.isEmpty() )
    {
      tabBtn->setToolTip( tip );
      tabBtn->setStatusTip( tip );
    }
    const int index = stack->addWidget( page );
    tabGroup->addButton( tabBtn, index );
    tabLay->addWidget( tabBtn );
    connect( tabBtn, &QPushButton::clicked, this, [this, stack, index]() {
      stack->setCurrentIndex( index );
      if ( m_ribbonCollapsed )
        setRibbonCollapsed( false );
    } );
    return tabBtn;
  };

  // ── 工程 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto g = addGroup( pl, tr( "Project" ) );
    if ( auto *btn = addToolButton( g, tr( "New" ), "new_project", tr( "New Empty Project" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::newProject );
    if ( auto *btn = addToolButton( g, tr( "Open" ), "o_en", tr( "Open Project File" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openProject );
    if ( auto *btn = addToolButton( g, tr( "Save" ), "s_ve", tr( "Save Project" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::saveProject );
    addGroupSeparator( pl );
    auto g2 = addGroup( pl, tr( "Data Entry" ) );
    if ( auto *btn = addToolButton( g2, tr( "Import" ), "i_ort", tr( "Import Layer" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::importLayer );
    if ( auto *btn = addToolButton( g2, tr( "Example" ), "r_ster", tr( "Load Teaching Sample Data" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::loadSampleData );
    addTab( tr( "Project" ), pageW, tr( "Project - Project file operations (new/open/save, import, preferences)" ) );
  }

  // ── 编辑（通用：撤销 / 剪贴板 / 选择，非矢量数字化）──────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );

    auto history = addGroup( pl, tr( "History" ) );
    if ( auto *btn = addToolButton( history, tr( "Undo" ), "undo",
                                    tr( "Undo (Ctrl+Z)" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::undo );
    if ( auto *btn = addToolButton( history, tr( "Redo" ), "redo",
                                    tr( "Redo (Ctrl+Y)" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::redo );

    addGroupSeparator( pl );
    auto clip = addGroup( pl, tr( "Clipboard" ) );
    // R19-03: Cut/Paste ride the editingAction() session gate like the
    // digitizing buttons below (plain-button fallback only when the menu
    // action does not exist yet). Copy stays ungated: copying a selection
    // from a read-only layer is legitimate.
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionCutFeatures" ) ) : nullptr )
      addActionButton( clip, a );
    else if ( auto *btn = addToolButton( clip, tr( "Cut" ), "cut_fill", tr( "Cut Selected Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::cutFeatures );
    if ( auto *btn = addToolButton( clip, tr( "Copy" ), "copy", tr( "Copy Selected Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::copyFeatures );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionPasteFeatures" ) ) : nullptr )
      addActionButton( clip, a );
    else if ( auto *btn = addToolButton( clip, tr( "Paste" ), "paste", tr( "Paste Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::pasteFeatures );

    addGroupSeparator( pl );
    auto sel = addGroup( pl, tr( "Select" ) );
    if ( auto *btn = addToolButton( sel, tr( "Select All" ), "select", tr( "Select All Features of the Current Layer" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::selectAll );
    if ( auto *btn = addToolButton( sel, tr( "Select" ), "mActionSelectRectangle",
                                    tr( "Select Features by Rectangle" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::selectFeatures );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionDeleteSelectedFeatures" ) ) : nullptr )
      addActionButton( sel, a );
    else if ( auto *btn = addToolButton( sel, tr( "Delete" ), "mActionDeleteSelectedFeatures",
                                         tr( "Delete Selected Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::deleteSelectedFeatures );
    if ( auto *btn = addToolButton( sel, tr( "Attribute Table" ), "t_ble", tr( "Open Attribute Table" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openAttributeTable );

    addTab( tr( "Edit" ), pageW, tr( "Edit - Feature Editing and Digitizing Tools" ) );
  }

  // ── 矢量编辑（数字化 / 几何修改 — 与「编辑」剪贴板分离）────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );

    auto manage = addGroup( pl, tr( "Session" ) );
    if ( !addCommandButton( manage, QStringLiteral( "layer.toggleEditing" ) ) )
    {
      if ( auto *btn = addToolButton( manage, tr( "Start Editing" ), "mActionToggleEditing",
                                      tr( "Toggle the vector layer editing session" ) ) )
        connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::toggleEditing );
    }
    if ( !addCommandButton( manage, QStringLiteral( "layer.saveEdits" ) ) )
    {
      if ( auto *btn = addToolButton( manage, tr( "Save Edits" ), "mActionSaveEdits",
                                      tr( "Save Vector Edits to Data Source" ) ) )
        connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::saveEdits );
    }

    addGroupSeparator( pl );
    auto capture = addGroup( pl, tr( "Features" ) );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionSelectRectangle" ) ) : nullptr )
      addActionButton( capture, a );
    else if ( auto *btn = addToolButton( capture, tr( "Select" ), "mActionSelectRectangle",
                                         tr( "Select Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::selectFeatures );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionCapturePoint" ) ) : nullptr )
      addActionButton( capture, a );
    else if ( auto *btn = addToolButton( capture, tr( "Add" ), "mActionCapturePoint",
                                         tr( "Add Feature" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::addFeature );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionVertexTool" ) ) : nullptr )
      addActionButton( capture, a );
    else if ( auto *btn = addToolButton( capture, tr( "Node" ), "mActionVertexTool",
                                         tr( "Node Tool" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::vertexTool );

    addGroupSeparator( pl );
    auto reshape = addGroup( pl, tr( "Modify" ) );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionMoveFeature" ) ) : nullptr )
      addActionButton( reshape, a );
    else if ( auto *btn = addToolButton( reshape, tr( "Move" ), "mActionMoveFeature",
                                         tr( "Move Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::moveFeature );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionRotateFeature" ) ) : nullptr )
      addActionButton( reshape, a );
    else if ( auto *btn = addToolButton( reshape, tr( "Rotate" ), "mActionRotateFeature",
                                         tr( "Rotate Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::rotateFeature );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionReshape" ) ) : nullptr )
      addActionButton( reshape, a );
    else if ( auto *btn = addToolButton( reshape, tr( "Reshape" ), "mActionReshape",
                                         tr( "Reshape" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::reshapeGeometry );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionSplitFeatures" ) ) : nullptr )
      addActionButton( reshape, a );
    else if ( auto *btn = addToolButton( reshape, tr( "Split Features" ), "mActionSplitFeatures",
                                         tr( "Split Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::splitFeatures );

    addGroupSeparator( pl );
    auto advanced = addGroup( pl, tr( "Advanced" ) );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionOffsetCurve" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Offset" ), "mActionOffsetCurve",
                                         tr( "Offset Curve" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::offsetCurve );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionSimplify" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Simplify" ), "mActionSimplify",
                                         tr( "Simplify Features" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::simplifyFeature );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionReverseLine" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Reverse" ), "mActionReverseLine",
                                         tr( "Reverse Line" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::reverseLine );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionAddRing" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Add Ring" ), "mActionAddRing",
                                         tr( "Add Ring" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::addRing );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionFillRing" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Fill Ring" ), "mActionFillRing",
                                         tr( "Fill Ring" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::fillRing );
    if ( auto *a = m_window ? m_window->editingAction( QStringLiteral( "mActionDeletePart" ) ) : nullptr )
      addActionButton( advanced, a );
    else if ( auto *btn = addToolButton( advanced, tr( "Delete Part" ), "mActionDeletePart",
                                         tr( "Delete Part" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::deletePart );

    addTab( tr( "Vector Editing" ), pageW, tr( "Vector Editing - Vector Data Processing and Geometry Operations" ) );
  }

  // ── 地图（导航 + 查询 + 波段合成下拉 + 外观）────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );

    auto nav = addGroup( pl, tr( "Navigation" ) );
    // Workbench 5.0: 地图 tab buttons are CommandRegistry projections —
    // enablement follows the selection context, handlers stay single.
    addCommandButton( nav, QStringLiteral( "map.pan" ) );
    addCommandButton( nav, QStringLiteral( "map.zoomIn" ) );
    addCommandButton( nav, QStringLiteral( "map.zoomOut" ) );
    addCommandButton( nav, QStringLiteral( "map.zoomFull" ) );
    addCommandButton( nav, QStringLiteral( "map.refresh" ) );

    addGroupSeparator( pl );
    auto inquiry = addGroup( pl, tr( "Query" ) );
    addCommandButton( inquiry, QStringLiteral( "map.identify" ) );
    addCommandButton( inquiry, QStringLiteral( "map.measureDistance" ) );
    addCommandButton( inquiry, QStringLiteral( "map.measureArea" ) );

    addGroupSeparator( pl );
    // 波段合成：下拉选择（模式 / R G B / 灰度）
    auto bands = addGroup( pl, tr( "Band Composition" ) );
    m_renderModeCombo = addComboBox( bands, tr( "Mode" ),
                                     tr( "RGB true color or single-band grayscale display" ), 96 );
    if ( m_renderModeCombo )
    {
      m_renderModeCombo->addItem( tr( "RGB true color" ), 0 );
      m_renderModeCombo->addItem( tr( "Grayscale" ), 1 );
    }
    m_redBandCombo = addComboBox( bands, tr( "Red R" ), tr( "Band used by the red channel" ), 80 );
    m_greenBandCombo = addComboBox( bands, tr( "Green G" ), tr( "Band used by the green channel" ), 80 );
    m_blueBandCombo = addComboBox( bands, tr( "Blue B" ), tr( "Band used by the blue channel" ), 80 );
    m_grayBandCombo = addComboBox( bands, tr( "Grayscale" ), tr( "Band used for grayscale display" ), 80 );

    addGroupSeparator( pl );
    // 不透明度在底部状态栏（唯一入口），此处只留属性入口
    auto look = addGroup( pl, tr( "Appearance" ) );
    addCommandButton( look, QStringLiteral( "layer.properties" ) );

    mapTabButton = addTab( tr( "Map" ), pageW, tr( "Map - View Navigation, Layer Management and Identify Tools" ) );
  }

  // ── 数据 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto catalog = addGroup( pl, tr( "Data Catalog" ) );
    if ( auto *btn = addToolButton( catalog, tr( "Data Management" ), "d_t_b_se",
                                    tr( "Open the Data Asset Catalog (Data Manager)" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::showDataManagerPanel );
    addGroupSeparator( pl );
    auto layer = addGroup( pl, tr( "Add Layer" ) );
    if ( auto *btn = addToolButton( layer, tr( "Raster" ), "r_ster", tr( "Add Raster Layer" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::addRasterLayer );
    if ( auto *btn = addToolButton( layer, tr( "Vector" ), "vector", tr( "Add Vector Layer" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::addVectorLayer );
    if ( auto *btn = addToolButton( layer, tr( "STAC" ), "s_tellite", tr( "STAC Catalog Search" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::browseStacCatalog );
    addGroupSeparator( pl );
    auto reg = addGroup( pl, tr( "Registration" ) );
    if ( auto *btn = addToolButton( reg, tr( "Image Registration" ), "geocorrection", tr( "Image to Image" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openGeorefImageToImage );
    if ( auto *btn = addToolButton( reg, tr( "On-Map Registration" ), "geocorrection", tr( "Image to Map" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openGeorefImageToMap );
    addTab( tr( "Data" ), pageW, tr( "Data - Data Asset Catalog and Data Management" ) );
  }

  // ── 预处理 ─────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto prep = addGroup( pl, tr( "Preprocessing" ) );
    if ( auto *btn = addToolButton( prep, tr( "Atmospheric Correction" ), "at_os_corr", tr( "Atmospheric / Radiometric Correction" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.atmospheric_correction" ) );
      } );
    if ( auto *btn = addToolButton( prep, tr( "Image Fusion" ), "p_nsh_r_en", tr( "Panchromatic + multispectral fusion" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.image_fusion" ) );
      } );
    if ( auto *btn = addToolButton( prep, tr( "Mosaic" ), "mos_ic", tr( "Multi-Scene Mosaic" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.mosaic" ) );
      } );
    if ( auto *btn = addToolButton( prep, tr( "Speckle Filtering" ), "sar_process", tr( "SAR Speckle Filtering" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openSpeckleFilterDialog );
    addTab( tr( "Preprocessing" ), pageW, tr( "Preprocessing - Radiometric/Atmospheric Correction, Registration, Fusion, Clipping" ) );
  }

  // ── 增强 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto adj = addGroup( pl, tr( "Display Adjustment" ) );
    if ( QSlider *brightness = addSlider( adj, tr( "Brightness" ), -100, 100, 0,
                                          tr( "Current raster display brightness (double-click to reset)" ) ) )
    {
      m_brightnessSlider = brightness;
      brightness->installEventFilter( this );
      connect( brightness, &QSlider::valueChanged, m_window, [this]( int v ) {
        if ( auto *layer = currentRasterLayer() )
        {
          if ( auto *filter = layer->brightnessFilter() )
          {
            if ( filter->brightness() == v )
              return;
            filter->setBrightness( v );
            layer->triggerRepaint();
          }
        }
      } );
    }
    if ( QSlider *contrast = addSlider( adj, tr( "Contrast" ), -100, 100, 0,
                                        tr( "Current raster display contrast (double-click to reset)" ) ) )
    {
      m_contrastSlider = contrast;
      contrast->installEventFilter( this );
      connect( contrast, &QSlider::valueChanged, m_window, [this]( int v ) {
        if ( auto *layer = currentRasterLayer() )
        {
          if ( auto *filter = layer->brightnessFilter() )
          {
            if ( filter->contrast() == v )
              return;
            filter->setContrast( v );
            layer->triggerRepaint();
          }
        }
      } );
    }
    addGroupSeparator( pl );
    auto tools = addGroup( pl, tr( "Stretch and Filtering" ) );
    if ( auto *btn = addToolButton( tools, tr( "Display Stretch" ), "enh_nce",
                                    tr( "Changes display contrast only; no file is written" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openDisplayStretchPanel );
    if ( auto *btn = addToolButton( tools, tr( "Write Contrast" ), "enh_nce",
                                    tr( "Stretch and Export GeoTIFF" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openContrastStretchDialog );
    if ( auto *btn = addToolButton( tools, tr( "Spatial Filtering" ), "destri_ing", tr( "Smoothing / Sharpening" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openSpatialFilterDialog );
    if ( auto *btn = addToolButton( tools, tr( "Enhancement Panel" ), "enh_nce", tr( "Combined Image Enhancement Panel" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openImageEnhancementPanel );
    addTab( tr( "Enhancement" ), pageW, tr( "Enhancement - Image Enhancement, Stretch, Filtering, Band Math" ) );
  }

  // ── 分析 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto spectral = addGroup( pl, tr( "Spectrum" ) );
    if ( auto *btn = addToolButton( spectral, tr( "Spectral Indices" ), "veget_tion_index",
                                    tr( "NDVI / EVI, etc." ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.spectral_index" ) );
      } );
    if ( auto *btn = addToolButton( spectral, tr( "Band Math" ), "b_nd_m_th", tr( "Band Expression" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.band_math" ) );
      } );
    if ( auto *btn = addToolButton( spectral, tr( "Principal Component" ), "pca", tr( "PCA" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.pca" ) );
      } );
    addGroupSeparator( pl );
    auto spatial = addGroup( pl, tr( "Spatial Analysis" ) );
    if ( auto *btn = addToolButton( spatial, tr( "Change Detection" ), "ch_nge_detect", tr( "Two-Date Change" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.change_detection" ) );
      } );
    if ( auto *btn = addToolButton( spatial, tr( "Terrain" ), "dem", tr( "Slope / Aspect" ) ) )
      connect( btn, &QToolButton::clicked, this, [this]() {
        emit openWorkflowTool( QStringLiteral( "tool.rs.terrain_analysis" ) );
      } );
    addTab( tr( "Analysis" ), pageW, tr( "Analysis - Spectral Indices, Change Detection, Terrain, Classification" ) );
  }

  // ── 分类 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto cls = addGroup( pl, tr( "Classification" ) );
    if ( auto *btn = addToolButton( cls, tr( "Supervised Classification" ), "su_ervised", tr( "Pixel-Level Supervised Classification" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openClassificationWindow );
    if ( auto *btn = addToolButton( cls, tr( "Object Classification" ), "seg_ent_tion", tr( "Object-Based (OBIA)" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::openObiaWindow );
    addTab( tr( "Classification" ), pageW, tr( "Classification - Supervised/Unsupervised and Accuracy Assessment" ) );
  }

  // ── 制图 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto map = addGroup( pl, tr( "Outputs" ) );
    if ( auto *btn = addToolButton( map, tr( "Print Layout" ), "print_l_yout", tr( "New Print Layout" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::newLayout );
    if ( auto *btn = addToolButton( map, tr( "Swipe Comparison" ), "l_yer_st_ck", tr( "Swipe Comparison Layer" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::toggleSwipeTool );
    addGroupSeparator( pl );
    // The Cartography Workbench entry lived only in the 窗口 menu and the
    // command palette — its own ribbon tab never reached it. The workbench
    // and the compose → check → fix → export chain project through the
    // CommandRegistry (single handler + availability reasons follow the
    // selection context, matching the 地图 tab pattern).
    auto workbench = addGroup( pl, tr( "Workbench" ) );
    addCommandButton( workbench, QStringLiteral( "workbench.cartography" ) );
    addGroupSeparator( pl );
    auto chain = addGroup( pl, tr( "Map Draft" ) );
    addCommandButton( chain, QStringLiteral( "cartography.compose" ) );
    addCommandButton( chain, QStringLiteral( "cartography.preflight" ) );
    addCommandButton( chain, QStringLiteral( "cartography.repair" ) );
    addCommandButton( chain, QStringLiteral( "cartography.export" ) );
    addTab( tr( "Cartography" ), pageW, tr( "Cartography - Layout Design and Map Output" ) );
  }

  // ── 任务 ───────────────────────────────────────────────────────────────
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pl = pageLayoutOf( pageW );
    auto jobs = addGroup( pl, tr( "Jobs" ) );
    if ( auto *btn = addToolButton( jobs, tr( "Task Center" ), "b_tch_queue",
                                    tr( "Queue, Progress and Log" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        // Sole product task list: bottom RsJobPanel.
        if ( auto *dock = m_window->findChild<QDockWidget *>( QStringLiteral( "rsJobPanelDock" ) ) )
        {
          dock->show();
          dock->raise();
        }
      } );
    }
    if ( auto *btn = addToolButton( jobs, tr( "Processing History" ), "log_viewer", tr( "Processing History" ) ) )
    {
      // R25-D: same surface as the 处理 menu and the palette — the unified
      // ProcessingHistoryPanel (TaskCenter + workflow runs). The old slot
      // opened QGIS's LocalProfile history dialog, a registry this product's
      // tasks never write to.
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::showUnifiedProcessingHistory );
    }
    if ( auto *btn = addToolButton( jobs, tr( "Toolbox" ), "model_builder", tr( "Processing Toolbox" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::showProcessingToolbox );
    addGroupSeparator( pl );
    auto assist = addGroup( pl, tr( "Assistant" ) );
    if ( auto *btn = addToolButton( assist, tr( "AI Copilot" ), "dee_le_rning",
                                    tr( "AI Copilot — describe a remote-sensing task in natural language" ) ) )
      connect( btn, &QToolButton::clicked, m_window, &QgisDesktopWindow::showAgentCopilot );
    addTab( tr( "Tasks" ), pageW, tr( "Tasks - Task Center, Processing History and Batch" ) );
  }

  // --- TAB: 流程 (Workflow Editor & Execution) ---
  {
    QWidget *pageW = makeTabPage();
    QHBoxLayout *pLayout = pageLayoutOf( pageW );

    GroupHost editGrp = addGroup( pLayout, tr( "Pipeline Editing" ) );
    if ( auto *btn = addToolButton( editGrp, tr( "New Pipeline" ), "file_new", tr( "New empty workflow canvas" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        if ( auto *dock = m_window->findChild<QDockWidget *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          dock->show();
          dock->raise();
        }
      } );
    }
    if ( auto *btn = addToolButton( editGrp, tr( "Open Pipeline" ), "file_open", tr( "Open Workflow JSON Definition" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        if ( auto *dock = m_window->findChild<sicnu::workflow::gui::PipelineEditorDock *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          dock->show();
          dock->raise();
          dock->onOpenClicked();
        }
        else if ( auto *generic = m_window->findChild<QDockWidget *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          generic->show();
          generic->raise();
        }
      } );
    }
    if ( auto *btn = addToolButton( editGrp, tr( "Pipeline Editor" ), "model_builder", tr( "Show/hide the workflow graphical editor" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        if ( auto *dock = m_window->findChild<QDockWidget *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          dock->setVisible( !dock->isVisible() );
          if ( dock->isVisible() )
            dock->raise();
        }
      } );
    }

    GroupHost execGrp = addGroup( pLayout, tr( "Pipeline Control" ) );
    if ( auto *btn = addToolButton( execGrp, tr( "Run Full Pipeline" ), "task_run", tr( "Runs the whole pipeline in DAG topological order" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        if ( auto *dock = m_window->findChild<sicnu::workflow::gui::PipelineEditorDock *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          dock->show();
          dock->raise();
          emit dock->runFullWorkflowRequested();
        }
      } );
    }
    if ( auto *btn = addToolButton( execGrp, tr( "Stop Run" ), "task_cancel", tr( "Stop the currently running workflow" ) ) )
    {
      connect( btn, &QToolButton::clicked, m_window, [this]() {
        if ( auto *dock = m_window->findChild<sicnu::workflow::gui::PipelineEditorDock *>( QStringLiteral( "rsPipelineEditorDock" ) ) )
        {
          emit dock->stopWorkflowRequested();
        }
      } );
    }

    addTab( tr( "Pipeline" ), pageW, tr( "Pipeline - Workflow Editor and Model Building" ) );
  }

  tabLay->addStretch( 1 );

  auto *brand = new QLabel( tr( "SICNU GEO RS" ), tabRow );
  brand->setObjectName( QStringLiteral( "rsRibbonQatBrand" ) );
  tabLay->addWidget( brand );

  auto *helpBtn = new QToolButton( tabRow );
  polishRibbonButton( *helpBtn, false );
  helpBtn->setText( tr( "?" ) );
  helpBtn->setToolTip( tr( "Help content (opens the help document)" ) );
  helpBtn->setStatusTip( tr( "Open Help Document" ) );
  helpBtn->setAccessibleName( helpBtn->statusTip() );
  helpBtn->setWhatsThis( tr( "Help content (opens the help document). Press Shift+F1 and click any widget to see its explanation." ) );
  helpBtn->setToolButtonStyle( Qt::ToolButtonTextOnly );
  connect( helpBtn, &QToolButton::clicked, m_window, &QgisDesktopWindow::helpContents );
  tabLay->addWidget( helpBtn );

  auto *collapseBtn = new QToolButton( tabRow );
  polishRibbonButton( *collapseBtn, false );
  collapseBtn->setObjectName( QStringLiteral( "rsRibbonCollapseBtn" ) );
  collapseBtn->setArrowType( Qt::UpArrow );
  collapseBtn->setToolTip( tr( "Collapse Ribbon (Ctrl+F1)" ) );
  collapseBtn->setAccessibleName( collapseBtn->toolTip() );
  collapseBtn->setShortcut( QKeySequence( Qt::CTRL | Qt::Key_F1 ) );
  tabLay->addWidget( collapseBtn );

  m_ribbonBar = bar;
  m_stack = stack;
  m_collapseBtn = collapseBtn;
  m_ribbonCollapsed = false;

  connect( collapseBtn, &QToolButton::clicked, this, &RibbonController::toggleRibbonCollapse );

  root->addWidget( tabRow );
  root->addWidget( stack );

  // Default: Map — ArcGIS Pro opens on the map page. Resolve the index from
  // the button created above rather than coupling this selection to the
  // insertion order of every other ribbon tab.
  const int mapTabIndex = mapTabButton ? tabGroup->id( mapTabButton ) : -1;
  if ( mapTabIndex >= 0 )
  {
    stack->setCurrentIndex( mapTabIndex );
    mapTabButton->setChecked( true );
  }

  wireBandComboSignals();
  syncBandCombos();

  // QGIS-style: right-click ribbon to toggle panels / toolbars.
  installChromeContextMenu( bar );
  installChromeContextMenu( tabRow );
  installChromeContextMenu( stack );
  if ( QWidget *qat = bar->findChild<QWidget *>( QStringLiteral( "rsRibbonQat" ) ) )
    installChromeContextMenu( qat );
  // Nested scroll pages / empty group areas
  const auto scrolls = bar->findChildren<QScrollArea *>();
  for ( QScrollArea *s : scrolls )
  {
    installChromeContextMenu( s );
    if ( s->widget() )
      installChromeContextMenu( s->widget() );
  }

  m_ribbonBar->installEventFilter( this );
  updateFontMetrics();
  return bar;
}

void RibbonController::updateFontMetrics()
{
  if ( !m_ribbonBar || !m_stack )
    return;

  const QFontMetrics fontMetrics = m_ribbonBar->fontMetrics();
  const RibbonMetrics rm = computeRibbonMetrics( fontMetrics );
  m_stack->setMinimumHeight( rm.pageHeight );
  for ( QScrollArea *page : m_ribbonBar->findChildren<QScrollArea *>() )
    page->setMinimumHeight( rm.pageHeight );
  for ( QLabel *title : m_ribbonBar->findChildren<QLabel *>( QStringLiteral( "rsRibbonGroupTitle" ) ) )
    title->setFixedHeight( rm.titleHeight );
  for ( QToolButton *button : m_ribbonBar->findChildren<QToolButton *>() )
    sizeRibbonButton( *button, fontMetrics );
  for ( QPushButton *tab : m_ribbonBar->findChildren<QPushButton *>( QStringLiteral( "rsRibbonTabButton" ) ) )
    polishTabButton( tab );
  for ( QWidget *box : m_ribbonBar->findChildren<QWidget *>() )
  {
    if ( box->objectName() == QLatin1String( "rsRibbonComboBox" )
         || box->objectName() == QLatin1String( "rsRibbonSliderBox" ) )
      box->setMinimumHeight( rm.largeBtnHeight );
  }
  int tabHeight = toolbarRowHeight( fontMetrics );
  if ( QWidget *tabRow = m_ribbonBar->findChild<QWidget *>( QStringLiteral( "rsRibbonTabRow" ) ) )
  {
    tabHeight = qMax( tabHeight, tabRow->minimumSizeHint().height() );
    tabRow->setMinimumHeight( tabHeight );
  }
  m_ribbonBar->setFixedHeight( tabHeight + ( m_ribbonCollapsed ? 0 : rm.pageHeight ) );
  m_ribbonBar->updateGeometry();
}

void RibbonController::setRibbonCollapsed( bool collapsed )
{
  if ( m_ribbonCollapsed == collapsed )
    return;
  m_ribbonCollapsed = collapsed;
  if ( m_stack )
    m_stack->setVisible( !collapsed );
  updateFontMetrics();
  if ( m_collapseBtn )
  {
    m_collapseBtn->setArrowType( collapsed ? Qt::DownArrow : Qt::UpArrow );
    m_collapseBtn->setToolTip( collapsed ? tr( "Expand Ribbon (Ctrl+F1)" ) : tr( "Collapse Ribbon (Ctrl+F1)" ) );
    m_collapseBtn->setAccessibleName( m_collapseBtn->toolTip() );
  }
  // Persist alongside the dock-layout state (restored in setupRibbonAndTaskPanel).
  QSettings settings;
  settings.setValue( QStringLiteral( "ribbon/collapsed" ), collapsed );
  emit ribbonCollapsedChanged( collapsed );
}

bool RibbonController::eventFilter( QObject *watched, QEvent *event )
{
  // One loadThemeQss() call delivers several FontChange events (Qt 6.12:
  // three for a uiScale change, two for a same-size theme switch), so
  // coalesce the burst into a single recompute instead of a full
  // findChildren() pass per event. ApplicationFontChange is included for
  // widgets carrying an explicit font / QSS font-size, which never receive
  // FontChange at all (#1817 follow-up).
  if ( watched == m_ribbonBar && event
       && ( event->type() == QEvent::FontChange
            || event->type() == QEvent::ApplicationFontChange ) )
  {
    if ( !m_metricsTimer )
    {
      m_metricsTimer = new QTimer( this );
      m_metricsTimer->setSingleShot( true );
      m_metricsTimer->setInterval( 0 );
      connect( m_metricsTimer, &QTimer::timeout, this, [this] {
        updateFontMetrics();
        emit ribbonMetricsChanged();
      } );
    }
    m_metricsTimer->start();
  }
  if ( event && event->type() == QEvent::MouseButtonDblClick )
  {
    if ( watched == m_brightnessSlider || watched == m_contrastSlider )
    {
      static_cast<QSlider *>( watched )->setValue( 0 );
      return true;
    }
    if ( qobject_cast<QPushButton *>( watched ) )
    {
      toggleRibbonCollapse();
      return true;
    }
  }
  return QObject::eventFilter( watched, event );
}
