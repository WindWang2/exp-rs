// src/agent/layout_tools/layout_service.cpp
#include "layout_service.h"

#include <qgsapplication.h>
#include <qgslayout.h>
#include <qgslayoutaligner.h>
#include <qgslayoutexporter.h>
#include <qgslayoutitem.h>
#include <qgslayoutitemchart.h>
#include <qgslayoutitemlabel.h>
#include <qgslayoutitemlegend.h>
#include <qgslayoutitemmap.h>
#include <qgslayoutitempage.h>
#include <qgslayoutitempicture.h>
#include <qgslayoutitempolygon.h>
#include <qgslayoutitempolyline.h>
#include <qgslayoutitemregistry.h>
#include <qgslayoutitemscalebar.h>
#include <qgslayoutitemshape.h>
#include <qgslayoutmanager.h>
#include <qgslayoutpagecollection.h>
#include <qgslayoutpoint.h>
#include <qgslayoutsize.h>
#include <qgslayoutundostack.h>
#include <qgsmaplayer.h>
#include <qgsprintlayout.h>
#include <qgsproject.h>
#include <qgsprojectviewsettings.h>
#include <qgsreadwritecontext.h>
#include <qgsrectangle.h>
#include <qgsscalebarrendererregistry.h>
#include <qgslinesymbol.h>

#include <QDomDocument>
#include <QFile>
#include <QFont>
#include <QPolygonF>
#include <QSet>

#include <algorithm>
#include <exception>
#include <functional>

using namespace std::string_literals;

namespace {

// Mirrors the raster export preflight in the GUI designer
// (qgslayoutdesignerdialog.cpp): RGBA buffer plus one full-size copy for the
// encoder stage, with hard limits protecting QImage's int-based dimensions.
constexpr double kMaxImageEdgePixels = 30000.0;

QgsLayoutItemMap *referenceMapFor( QgsLayout *layout )
{
  return layout ? layout->referenceMap() : nullptr;
}

// QgsLayout only exposes the template layoutItems(QList<T*>&); this wrapper
// returns all non-page items (pages are items too and must not appear in
// agent listings).
QList<QgsLayoutItem *> contentItems( QgsLayout *layout )
{
  QList<QgsLayoutItem *> all;
  layout->layoutItems( all );
  QList<QgsLayoutItem *> content;
  content.reserve( all.size() );
  for ( QgsLayoutItem *item : all )
  {
    if ( item->type() != QgsLayoutItemRegistry::LayoutPage )
      content.append( item );
  }
  return content;
}

struct PageSizeDef
{
  const char *name;
  double widthMm;
  double heightMm;
};

// ISO A series + US Letter, portrait dimensions in mm.
const PageSizeDef kPageSizes[] = {
  { "A5", 148.0, 210.0 },   { "A4", 210.0, 297.0 },  { "A3", 297.0, 420.0 },
  { "A2", 420.0, 594.0 },   { "A1", 594.0, 841.0 },  { "A0", 841.0, 1189.0 },
  { "Letter", 215.9, 279.4 },
};

bool lookupPageSize( const QString &name, double *w, double *h )
{
  for ( const auto &def : kPageSizes )
  {
    if ( name.compare( QString::fromLatin1( def.name ), Qt::CaseInsensitive ) == 0 )
    {
      *w = def.widthMm;
      *h = def.heightMm;
      return true;
    }
  }
  return false;
}

QString normalizedType( const QString &type )
{
  QString t = type.toLower().trimmed();
  t.remove( QLatin1Char( '_' ) );
  t.remove( QLatin1Char( '-' ) );
  t.remove( QLatin1Char( ' ' ) );
  return t;
}

double toMm( const Json::Value &v, double fallback )
{
  return ( v.isNumeric() && v.asDouble() >= 0 ) ? v.asDouble() : fallback;
}

std::string colorToString( const QColor &c )
{
  return c.name().toStdString();
}

QColor jsonToColor( const Json::Value &v )
{
  if ( !v.isString() )
    return QColor();
  const QString name = QString::fromStdString( v.asString() ).trimmed();
  if ( !QColor::isValidColor( name ) )
    return QColor();
  return QColor( name );
}

} // namespace

namespace sicnu::agent::layout_tools {

LayoutService &LayoutService::instance()
{
  static LayoutService service;
  return service;
}

bool LayoutService::loadProject( const QString &path, QString *error )
{
  QgsProject *project = QgsProject::instance();
  project->removeAllMapLayers();
  if ( !project->read( path ) )
  {
    // A failed read may have partially populated state; leave a consistent
    // (empty) project rather than a mix of old and new.
    project->layoutManager()->clear();
    project->removeAllMapLayers();
    if ( error )
      *error = QStringLiteral( "Cannot read project file: %1" ).arg( path );
    return false;
  }
  return true;
}

bool LayoutService::saveProject( const QString &path, QString *error )
{
  if ( !QgsProject::instance()->write( path ) )
  {
    if ( error )
      *error = QStringLiteral( "Cannot write project file: %1" ).arg( path );
    return false;
  }
  return true;
}

QStringList LayoutService::layoutNames() const
{
  QStringList names;
  const QList<QgsMasterLayoutInterface *> layouts = QgsProject::instance()->layoutManager()->layouts();
  names.reserve( layouts.size() );
  for ( QgsMasterLayoutInterface *ml : layouts )
    names << ml->name();
  return names;
}

QgsPrintLayout *LayoutService::createLayout( const QString &name, const QString &pageSize, bool landscape,
                                             QString *error )
{
  if ( name.trimmed().isEmpty() )
  {
    if ( error )
      *error = QStringLiteral( "Layout name must not be empty" );
    return nullptr;
  }
  if ( findLayout( name ) )
  {
    if ( error )
      *error = QStringLiteral( "Layout already exists: %1" ).arg( name );
    return nullptr;
  }

  auto *layout = new QgsPrintLayout( QgsProject::instance() );
  layout->initializeDefaults();

  double w = 210.0, h = 297.0;
  if ( !lookupPageSize( pageSize, &w, &h ) )
  {
    if ( error )
      *error = QStringLiteral( "Unknown page size '%1' (expected A0-A5 or Letter)" ).arg( pageSize );
    delete layout;
    return nullptr;
  }
  if ( landscape )
    std::swap( w, h );

  if ( QgsLayoutItemPage *page = layout->pageCollection()->pages().value( 0 ) )
    page->setPageSize( QgsLayoutSize( w, h ) );

  layout->setName( name );
  QgsProject::instance()->layoutManager()->addLayout( layout );
  return layout;
}

QgsPrintLayout *LayoutService::findLayout( const QString &name ) const
{
  const QList<QgsPrintLayout *> layouts = QgsProject::instance()->layoutManager()->printLayouts();
  for ( QgsPrintLayout *ml : layouts )
  {
    if ( ml->name() == name )
      return ml;
  }
  return nullptr;
}

bool LayoutService::deleteLayout( const QString &name, QString *error )
{
  QgsPrintLayout *layout = findLayout( name );
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "No layout named '%1'" ).arg( name );
    return false;
  }
  QgsProject::instance()->layoutManager()->removeLayout( layout );
  return true;
}

QString LayoutService::itemTypeToString( QgsLayoutItem *item )
{
  if ( !item )
    return QString();
  switch ( item->type() )
  {
    case QgsLayoutItemRegistry::LayoutMap:
      return QStringLiteral( "map" );
    case QgsLayoutItemRegistry::LayoutLabel:
      return QStringLiteral( "label" );
    case QgsLayoutItemRegistry::LayoutLegend:
      return QStringLiteral( "legend" );
    case QgsLayoutItemRegistry::LayoutScaleBar:
      return QStringLiteral( "scalebar" );
    case QgsLayoutItemRegistry::LayoutPicture:
    {
      // North arrows are pictures synced to a linked map; the resource path
      // points at a north-arrow SVG.
      auto *picture = qobject_cast<QgsLayoutItemPicture *>( item );
      if ( picture && picture->linkedMap() &&
           picture->picturePath().contains( QStringLiteral( "north_arrows" ) ) )
        return QStringLiteral( "northarrow" );
      return QStringLiteral( "picture" );
    }
    case QgsLayoutItemRegistry::LayoutShape:
    {
      auto *shape = qobject_cast<QgsLayoutItemShape *>( item );
      if ( shape )
      {
        switch ( shape->shapeType() )
        {
          case QgsLayoutItemShape::Ellipse:
            return QStringLiteral( "ellipse" );
          case QgsLayoutItemShape::Triangle:
            return QStringLiteral( "triangle" );
          case QgsLayoutItemShape::Rectangle:
            return QStringLiteral( "shape" );
        }
      }
      return QStringLiteral( "shape" );
    }
    case QgsLayoutItemRegistry::LayoutChart:
      return QStringLiteral( "chart" );
    case QgsLayoutItemRegistry::LayoutPolyline:
      return QStringLiteral( "line" );
    case QgsLayoutItemRegistry::LayoutPage:
      return QStringLiteral( "page" );
    default:
      return QStringLiteral( "item" );
  }
}

Json::Value LayoutService::listItemInfos( QgsLayout *layout ) const
{
  Json::Value items( Json::arrayValue );
  if ( !layout )
    return items;
  const QList<QgsLayoutItem *> layoutItems = contentItems( layout );
  for ( QgsLayoutItem *item : layoutItems )
  {
    Json::Value info( Json::objectValue );
    info["id"] = item->uuid().toStdString();
    info["name"] = item->id().toStdString();
    info["type"] = itemTypeToString( item ).toStdString();
    info["page"] = item->page();
    info["x"] = std::round( item->positionWithUnits().x() * 100 ) / 100;
    info["y"] = std::round( item->positionWithUnits().y() * 100 ) / 100;
    info["width"] = std::round( item->sizeWithUnits().width() * 100 ) / 100;
    info["height"] = std::round( item->sizeWithUnits().height() * 100 ) / 100;
    items.append( info );
  }
  return items;
}

QgsLayoutItem *LayoutService::findItem( QgsLayout *layout, const QString &idOrUuid ) const
{
  if ( !layout || idOrUuid.isEmpty() )
    return nullptr;
  const QList<QgsLayoutItem *> items = contentItems( layout );
  for ( QgsLayoutItem *item : items )
  {
    if ( item->uuid() == idOrUuid )
      return item;
  }
  for ( QgsLayoutItem *item : items )
  {
    if ( item->id() == idOrUuid )
      return item;
  }
  // Lenient fallback; uuids and exact ids always win over this pass.
  for ( QgsLayoutItem *item : items )
  {
    if ( item->id().compare( idOrUuid, Qt::CaseInsensitive ) == 0 )
      return item;
  }
  return nullptr;
}

Json::Value LayoutService::itemProperties( QgsLayoutItem *item ) const
{
  Json::Value p( Json::objectValue );
  if ( !item )
    return p;

  p["id"] = item->uuid().toStdString();
  p["name"] = item->id().toStdString();
  p["type"] = itemTypeToString( item ).toStdString();
  p["page"] = item->page();
  p["x"] = item->positionWithUnits().x();
  p["y"] = item->positionWithUnits().y();
  p["width"] = item->sizeWithUnits().width();
  p["height"] = item->sizeWithUnits().height();
  p["rotation"] = item->itemRotation();
  p["opacity"] = item->itemOpacity() * 100.0;
  p["visible"] = item->isVisible();
  p["locked"] = item->isLocked();
  p["z"] = item->zValue();
  p["exclude_from_exports"] = item->excludeFromExports();
  p["frame_enabled"] = item->frameEnabled();
  p["frame_color"] = colorToString( item->frameStrokeColor() );
  p["frame_width"] = item->frameStrokeWidth().length();
  p["background_enabled"] = item->hasBackground();
  p["background_color"] = colorToString( item->backgroundColor() );

  if ( auto *label = qobject_cast<QgsLayoutItemLabel *>( item ) )
  {
    const QFont font = label->font();
    p["text"] = label->text().toStdString();
    p["font_family"] = font.family().toStdString();
    p["font_size"] = font.pointSizeF();
    p["bold"] = font.bold();
    p["italic"] = font.italic();
    p["color"] = colorToString( label->fontColor() );
  }
  else if ( auto *map = qobject_cast<QgsLayoutItemMap *>( item ) )
  {
    p["map_rotation"] = map->mapRotation();
    p["scale"] = map->scale();
    const QgsRectangle extent = map->extent();
    Json::Value ext( Json::arrayValue );
    ext.append( extent.xMinimum() );
    ext.append( extent.yMinimum() );
    ext.append( extent.xMaximum() );
    ext.append( extent.yMaximum() );
    p["extent"] = ext;
    Json::Value layers( Json::arrayValue );
    const QList<QgsMapLayer *> mapLayers = map->layers();
    for ( QgsMapLayer *layer : mapLayers )
      layers.append( layer->name().toStdString() );
    p["layers"] = layers;
    p["follow_visibility_preset"] = map->followVisibilityPreset();
    if ( map->followVisibilityPreset() )
      p["visibility_preset"] = map->followVisibilityPresetName().toStdString();
  }
  else if ( auto *legend = qobject_cast<QgsLayoutItemLegend *>( item ) )
  {
    p["title"] = legend->title().toStdString();
    if ( QgsLayoutItemMap *linked = legend->linkedMap() )
      p["linked_map"] = linked->id().toStdString();
  }
  else if ( auto *scaleBar = qobject_cast<QgsLayoutItemScaleBar *>( item ) )
  {
    p["style"] = scaleBar->style().toStdString();
    p["unit_label"] = scaleBar->unitLabel().toStdString();
    p["units_per_segment"] = scaleBar->unitsPerSegment();
    if ( QgsLayoutItemMap *linked = scaleBar->linkedMap() )
      p["linked_map"] = linked->id().toStdString();
  }
  else if ( auto *picture = qobject_cast<QgsLayoutItemPicture *>( item ) )
  {
    p["path"] = picture->picturePath().toStdString();
    p["north_mode"] = !picture->linkedMap()
                          ? "default"
                          : ( picture->northMode() == QgsLayoutItemPicture::TrueNorth ? "true" : "grid" );
    if ( QgsLayoutItemMap *linked = picture->linkedMap() )
      p["linked_map"] = linked->id().toStdString();
  }
  else if ( auto *shape = qobject_cast<QgsLayoutItemShape *>( item ) )
  {
    switch ( shape->shapeType() )
    {
      case QgsLayoutItemShape::Rectangle:
        p["shape_type"] = "rectangle";
        break;
      case QgsLayoutItemShape::Ellipse:
        p["shape_type"] = "ellipse";
        break;
      case QgsLayoutItemShape::Triangle:
        p["shape_type"] = "triangle";
        break;
    }
  }
  return p;
}

QgsLayoutItem *LayoutService::addItem( QgsLayout *layout, const QString &type, const Json::Value &props,
                                       QString *error )
{
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "Null layout" );
    return nullptr;
  }

  const QString t = normalizedType( type );
  QgsLayoutItem *item = nullptr;

  if ( t == QStringLiteral( "map" ) )
  {
    item = new QgsLayoutItemMap( layout );
  }
  else if ( t == QStringLiteral( "label" ) || t == QStringLiteral( "title" ) )
  {
    item = new QgsLayoutItemLabel( layout );
  }
  else if ( t == QStringLiteral( "legend" ) )
  {
    item = new QgsLayoutItemLegend( layout );
  }
  else if ( t == QStringLiteral( "scalebar" ) )
  {
    item = new QgsLayoutItemScaleBar( layout );
  }
  else if ( t == QStringLiteral( "northarrow" ) )
  {
    item = new QgsLayoutItemPicture( layout );
  }
  else if ( t == QStringLiteral( "picture" ) || t == QStringLiteral( "image" ) )
  {
    item = new QgsLayoutItemPicture( layout );
  }
  else if ( t == QStringLiteral( "shape" ) || t == QStringLiteral( "rectangle" ) ||
            t == QStringLiteral( "ellipse" ) || t == QStringLiteral( "triangle" ) )
  {
    item = new QgsLayoutItemShape( layout );
  }
  else if ( t == QStringLiteral( "line" ) || t == QStringLiteral( "polyline" ) )
  {
    // Platform 8.0: first-class connector/relationship graphics — the
    // QGIS-native polyline primitive (locator connectors, callout legs).
    item = new QgsLayoutItemPolyline( layout );
  }
  else if ( t == QStringLiteral( "chart" ) )
  {
    item = QgsLayoutItemChart::create( layout );
  }
  else
  {
    if ( error )
      *error = QStringLiteral( "Unsupported item type '%1'" ).arg( type );
    return nullptr;
  }

  // Sensible defaults before the caller-provided properties are applied.
  const double defaultW = ( t == QStringLiteral( "map" ) )       ? 200.0
                          : ( t == QStringLiteral( "label" ) || t == QStringLiteral( "title" ) ) ? 120.0
                          : ( t == QStringLiteral( "legend" ) )   ? 60.0
                          : ( t == QStringLiteral( "scalebar" ) ) ? 50.0
                          : ( t == QStringLiteral( "chart" ) )    ? 80.0
                                                                  : 30.0;
  const double defaultH = ( t == QStringLiteral( "map" ) )       ? 150.0
                          : ( t == QStringLiteral( "label" ) || t == QStringLiteral( "title" ) ) ? 12.0
                          : ( t == QStringLiteral( "legend" ) )   ? 50.0
                          : ( t == QStringLiteral( "scalebar" ) ) ? 6.0
                          : ( t == QStringLiteral( "chart" ) )    ? 60.0
                                                                  : 30.0;
  const double defaultX = props.isMember( "x" ) ? toMm( props["x"], 10.0 ) : 10.0;
  const double defaultY = props.isMember( "y" ) ? toMm( props["y"], 10.0 ) : 10.0;
  item->attemptSetSceneRect( QRectF( defaultX, defaultY, defaultW, defaultH ) );

  if ( t == QStringLiteral( "northarrow" ) )
  {
    auto *picture = qobject_cast<QgsLayoutItemPicture *>( item );
    picture->setPicturePath( QStringLiteral( ":/images/north_arrows/default.svg" ) );
    picture->setNorthMode( QgsLayoutItemPicture::GridNorth );
    if ( QgsLayoutItemMap *map = referenceMapFor( layout ) )
      picture->setLinkedMap( map );
  }
  else if ( t == QStringLiteral( "legend" ) )
  {
    auto *legend = qobject_cast<QgsLayoutItemLegend *>( item );
    if ( QgsLayoutItemMap *map = referenceMapFor( layout ) )
      legend->setLinkedMap( map );
    legend->setTitle( QObject::tr( "Legend" ) );
  }
  else if ( t == QStringLiteral( "scalebar" ) )
  {
    auto *scaleBar = qobject_cast<QgsLayoutItemScaleBar *>( item );
    if ( QgsLayoutItemMap *map = referenceMapFor( layout ) )
      scaleBar->setLinkedMap( map );
    scaleBar->applyDefaultSettings();
  }
  else if ( t == QStringLiteral( "label" ) || t == QStringLiteral( "title" ) )
  {
    auto *label = qobject_cast<QgsLayoutItemLabel *>( item );
    label->setText( t == QStringLiteral( "title" ) ? QObject::tr( "Map title" )
                                                   : QObject::tr( "Text" ) );
    if ( t == QStringLiteral( "title" ) )
    {
      QFont font = label->font();
      font.setPointSizeF( 18.0 );
      font.setBold( true );
      label->setFont( font );
    }
  }
  else if ( t == QStringLiteral( "shape" ) || t == QStringLiteral( "rectangle" ) ||
            t == QStringLiteral( "ellipse" ) || t == QStringLiteral( "triangle" ) )
  {
    auto *shape = qobject_cast<QgsLayoutItemShape *>( item );
    shape->setShapeType( t == QStringLiteral( "ellipse" )   ? QgsLayoutItemShape::Ellipse
                         : t == QStringLiteral( "triangle" ) ? QgsLayoutItemShape::Triangle
                                                             : QgsLayoutItemShape::Rectangle );
  }
  else if ( t == QStringLiteral( "line" ) || t == QStringLiteral( "polyline" ) )
  {
    // Points arrive in page millimeters (scene coordinates). QgsLayoutNodesItem
    // stores nodes in item-local coordinates and re-derives its rect through
    // mapToScene of the CURRENT position — so park the item at the scene
    // origin, place it at the polygon's bounding box, and hand setNodes the
    // local nodes. Deterministic page geometry, no position contamination.
    auto *line = qobject_cast<QgsLayoutItemPolyline *>( item );
    QPolygonF nodes;
    if ( props.isMember( "points" ) && props["points"].isArray() )
    {
      for ( const auto &point : props["points"] )
      {
        if ( point.isArray() && point.size() == 2 && point[0].isNumeric() && point[1].isNumeric() )
          nodes << QPointF( toMm( point[0], 0.0 ), toMm( point[1], 0.0 ) );
      }
    }
    if ( nodes.size() >= 2 )
    {
      const QRectF bounds = nodes.boundingRect();
      QPolygonF local( nodes );
      local.translate( -bounds.left(), -bounds.top() );
      line->attemptSetSceneRect( QRectF( bounds.left(), bounds.top(), bounds.width(), bounds.height() ) );
      line->setNodes( local );
    }
    QVariantMap symbol;
    symbol[QStringLiteral( "color" )] = QStringLiteral( "#333333" );
    symbol[QStringLiteral( "width" )] = QStringLiteral( "0.4" );
    symbol[QStringLiteral( "width_unit" )] = QStringLiteral( "MM" );
    if ( props.isMember( "color" ) && props["color"].isString() )
      symbol[QStringLiteral( "color" )] = QString::fromStdString( props["color"].asString() );
    if ( props.isMember( "width_mm" ) && props["width_mm"].isNumeric() )
      symbol[QStringLiteral( "width" )] = QString::number( props["width_mm"].asDouble() );
    if ( props.isMember( "line_style" ) && props["line_style"].isString() &&
         props["line_style"].asString() == "dash" )
      symbol[QStringLiteral( "line_style" )] = QStringLiteral( "dash" );
    line->setSymbol( QgsLineSymbol::createSimple( symbol ).release() );
    // Marker modes default to NoMarker — connectors are plain lines unless a
    // caller later configures arrow heads through layout tools.
  }

  layout->addLayoutItem( item );

  // A scale-only map needs a concrete extent first: setScale() early-returns
  // while the scale is still 0 (uninitialized extent).
  if ( qobject_cast<QgsLayoutItemMap *>( item ) && props.isMember( "scale" ) &&
       !props.isMember( "extent" ) && !QgsProject::instance()->mapLayers().empty() )
  {
    qobject_cast<QgsLayoutItemMap *>( item )->zoomToExtent(
        QgsProject::instance()->viewSettings()->fullExtent() );
  }

  // Apply caller properties through the shared property layer so type
  // specific values (text, extent, style...) are honored too.
  if ( !props.isNull() && props.isObject() && !props.empty() )
  {
    QStringList ignored;
    applyItemProperties( item, props, nullptr, &ignored, nullptr );
  }

  if ( QgsLayoutItemMap *map = qobject_cast<QgsLayoutItemMap *>( item ) )
  {
    // Prefer the project's full extent when the caller did not specify one.
    if ( !props.isMember( "extent" ) && !props.isMember( "scale" ) && !QgsProject::instance()->mapLayers().empty() )
    {
      const QgsRectangle projectExt = QgsProject::instance()->viewSettings()->fullExtent();
      if ( !projectExt.isEmpty() && projectExt.width() > 0.0 && projectExt.height() > 0.0 )
        map->zoomToExtent( projectExt );
    }

    const QgsRectangle currentExt = map->extent();
    if ( currentExt.isEmpty() || currentExt.width() <= 0.0 || currentExt.height() <= 0.0 ||
         !std::isfinite( currentExt.width() ) || !std::isfinite( currentExt.height() ) )
    {
      map->zoomToExtent( QgsRectangle( 0.0, 0.0, 100.0, 100.0 ) );
    }
    map->invalidateCache();
  }
  return item;
}

bool LayoutService::removeItem( QgsLayout *layout, const QString &idOrUuid, QString *error )
{
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "Null layout" );
    return false;
  }
  QgsLayoutItem *item = findItem( layout, idOrUuid );
  if ( !item )
  {
    if ( error )
      *error = QStringLiteral( "No item '%1' in layout" ).arg( idOrUuid );
    return false;
  }
  layout->removeLayoutItem( item );
  return true;
}

bool LayoutService::applyItemProperties( QgsLayoutItem *item, const Json::Value &props, QStringList *applied,
                                         QStringList *ignored, QString *error )
{
  if ( !item || !item->layout() )
  {
    if ( error )
      *error = QStringLiteral( "Null item" );
    return false;
  }

  QgsLayoutUndoStack *undoStack = item->layout()->undoStack();

  // Begin a macro so one agent property edit = one undo step. jsoncpp is
  // compiled with exceptions and only the top-level `properties` object is
  // validated upstream, so one wrong-typed value (e.g. {"x": "42.5"}) makes a
  // mutator below throw Json::LogicError. The values are applied inside a
  // try block: an exception escaping between beginMacro()/endMacro() would
  // leave the undo stack inside this open macro for the layout's lifetime,
  // silently swallowing every later GUI/agent edit.
  undoStack->beginMacro( QStringLiteral( "Set Item Properties" ) );

  bool ok = false;
  try
  {
    ok = applyItemPropertiesValues( item, props, applied, ignored );
  }
  catch ( const std::exception &e )
  {
    // A mutator that throws between its beginCommand()/endCommand() pair
    // (e.g. "name") leaves an open command — discard it so the next
    // endCommand() cannot pair the wrong before/after states, then let the
    // endMacro() below close the macro cleanly.
    undoStack->cancelCommand();
    if ( error )
      *error = QStringLiteral( "Invalid property value: %1" ).arg( QString::fromUtf8( e.what() ) );
  }

  undoStack->endMacro();

  if ( ok )
    item->update();
  return ok;
}

bool LayoutService::applyItemPropertiesValues( QgsLayoutItem *item, const Json::Value &props,
                                               QStringList *applied, QStringList *ignored )
{
  QgsLayout *layout = item->layout();
  QgsLayoutUndoStack *undoStack = layout->undoStack();
  const auto members = props.getMemberNames();

  // Mutators return whether the value was actually applied; failures (bad
  // arity, unresolvable references) land in *ignored instead of *applied.
  // Successfully handled keys are tracked internally whether or not the
  // caller asked for the `applied` out-list — the "unhandled keys" receipt
  // below must never depend on which optional out-parameters were passed.
  QSet<QString> handledKeys;
  const auto setProp = [&]( const std::string &key, const std::function<bool()> &mutator ) {
    if ( !props.isMember( key ) )
      return;
    if ( mutator() )
    {
      handledKeys.insert( QString::fromStdString( key ) );
      if ( applied )
        applied->append( QString::fromStdString( key ) );
    }
  };

  // --- common properties: identical setters + undo ids as the GUI panel ---
  setProp( "name", [&]() {
    // R1-P2-1: asString() on an array/object value throws Json::LogicError
    // (the same half-applied failure shape the boolean keys had) — a
    // wrong-typed key is ignored instead.
    if ( !props["name"].isString() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Item Id" ), QgsLayoutItem::UndoSetId );
    item->setId( QString::fromStdString( props["name"].asString() ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "x", [&]() {
    if ( !props["x"].isNumeric() || !std::isfinite( props["x"].asDouble() ) )
      return false;
    const double y = props.isMember( "y" ) && props["y"].isNumeric() && std::isfinite( props["y"].asDouble() )
                       ? props["y"].asDouble()
                       : item->positionWithUnits().y();
    undoStack->beginCommand( item, QStringLiteral( "Move Item" ), QgsLayoutItem::UndoIncrementalMove );
    item->attemptMove( QgsLayoutPoint( props["x"].asDouble(), y ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "y", [&]() {
    if ( !props["y"].isNumeric() || !std::isfinite( props["y"].asDouble() ) )
      return false;
    const double x = props.isMember( "x" ) && props["x"].isNumeric() && std::isfinite( props["x"].asDouble() )
                       ? props["x"].asDouble()
                       : item->positionWithUnits().x();
    undoStack->beginCommand( item, QStringLiteral( "Move Item" ), QgsLayoutItem::UndoIncrementalMove );
    item->attemptMove( QgsLayoutPoint( x, props["y"].asDouble() ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "width", [&]() {
    if ( !props["width"].isNumeric() || !std::isfinite( props["width"].asDouble() ) || props["width"].asDouble() <= 0 )
      return false;
    const double h = props.isMember( "height" ) && props["height"].isNumeric() &&
                     std::isfinite( props["height"].asDouble() ) && props["height"].asDouble() > 0
                       ? props["height"].asDouble()
                       : item->sizeWithUnits().height();
    undoStack->beginCommand( item, QStringLiteral( "Resize Item" ), QgsLayoutItem::UndoIncrementalResize );
    item->attemptResize( QgsLayoutSize( props["width"].asDouble(), h ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "height", [&]() {
    if ( !props["height"].isNumeric() || !std::isfinite( props["height"].asDouble() ) || props["height"].asDouble() <= 0 )
      return false;
    const double w = props.isMember( "width" ) && props["width"].isNumeric() &&
                     std::isfinite( props["width"].asDouble() ) && props["width"].asDouble() > 0
                       ? props["width"].asDouble()
                       : item->sizeWithUnits().width();
    undoStack->beginCommand( item, QStringLiteral( "Resize Item" ), QgsLayoutItem::UndoIncrementalResize );
    item->attemptResize( QgsLayoutSize( w, props["height"].asDouble() ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "rotation", [&]() {
    if ( !props["rotation"].isNumeric() || !std::isfinite( props["rotation"].asDouble() ) )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Rotate" ), QgsLayoutItem::UndoRotation );
    item->setItemRotation( props["rotation"].asDouble(), true );
    undoStack->endCommand();
    return true;
  } );
  setProp( "opacity", [&]() {
    if ( !props["opacity"].isNumeric() || !std::isfinite( props["opacity"].asDouble() ) )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Opacity" ), QgsLayoutItem::UndoOpacity );
    item->setItemOpacity( std::clamp( props["opacity"].asDouble(), 0.0, 100.0 ) / 100.0 );
    undoStack->endCommand();
    return true;
  } );
  setProp( "visible", [&]() {
    // R21-D: asBool() on a non-boolean JSON value throws (jsoncpp is built
    // with exceptions) mid-apply — the call returned ok=false with earlier
    // keys already applied, a partially-mutated item. The contract is
    // "unknown/invalid keys are reported through applied/ignored", so a
    // wrong-typed key is IGNORED, never a half-applied failure.
    if ( !props["visible"].isBool() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Visibility" ) );
    item->setVisibility( props["visible"].asBool() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "locked", [&]() {
    if ( !props["locked"].isBool() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Locked" ) );
    item->setLocked( props["locked"].asBool() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "z", [&]() {
    if ( !props["z"].isNumeric() || !std::isfinite( props["z"].asDouble() ) )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Z Value" ) );
    item->setZValue( props["z"].asDouble() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "exclude_from_exports", [&]() {
    if ( !props["exclude_from_exports"].isBool() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Export Exclusion" ) );
    item->setExcludeFromExports( props["exclude_from_exports"].asBool() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "frame_enabled", [&]() {
    if ( !props["frame_enabled"].isBool() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Toggle Frame" ) );
    item->setFrameEnabled( props["frame_enabled"].asBool() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "frame_color", [&]() {
    if ( !props["frame_color"].isString() )
      return false;
    if ( !QColor::isValidColor( QString::fromStdString( props["frame_color"].asString() ) ) )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Frame Color" ), QgsLayoutItem::UndoStrokeColor );
    item->setFrameStrokeColor( jsonToColor( props["frame_color"] ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "frame_width", [&]() {
    if ( !props["frame_width"].isNumeric() || !std::isfinite( props["frame_width"].asDouble() ) || props["frame_width"].asDouble() < 0 )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Frame Width" ), QgsLayoutItem::UndoStrokeWidth );
    item->setFrameStrokeWidth( QgsLayoutMeasurement( props["frame_width"].asDouble() ) );
    undoStack->endCommand();
    return true;
  } );
  setProp( "background_enabled", [&]() {
    if ( !props["background_enabled"].isBool() )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Toggle Background" ) );
    item->setBackgroundEnabled( props["background_enabled"].asBool() );
    undoStack->endCommand();
    return true;
  } );
  setProp( "background_color", [&]() {
    if ( !props["background_color"].isString() )
      return false;
    if ( !QColor::isValidColor( QString::fromStdString( props["background_color"].asString() ) ) )
      return false;
    undoStack->beginCommand( item, QStringLiteral( "Change Background Color" ), QgsLayoutItem::UndoBackgroundColor );
    item->setBackgroundEnabled( true );
    item->setBackgroundColor( jsonToColor( props["background_color"] ) );
    undoStack->endCommand();
    return true;
  } );

  // --- type specific properties -------------------------------------------
  if ( auto *label = qobject_cast<QgsLayoutItemLabel *>( item ) )
  {
    setProp( "text", [&]() {
      if ( !props["text"].isString() )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Label Text" ) );
      label->setText( QString::fromStdString( props["text"].asString() ) );
      undoStack->endCommand();
      return true;
    } );
    setProp( "font_size", [&]() {
      // NaN fails both comparisons below, so finiteness is explicit (the
      // x/y/width/height pattern from #1503; CARTO-7).
      if ( !props["font_size"].isNumeric() )
        return false;
      const double sizePt = props["font_size"].asDouble();
      if ( !std::isfinite( sizePt ) || sizePt <= 0 || sizePt > 1000 )
        return false;
      QFont font = label->font();
      font.setPointSizeF( sizePt );
      undoStack->beginCommand( item, QStringLiteral( "Change Font Size" ) );
      label->setFont( font );
      undoStack->endCommand();
      return true;
    } );
    setProp( "bold", [&]() {
      // Same wrong-type guard as visible/locked above (R21-D): a non-bool
      // value is ignored, not a throwing half-apply.
      if ( !props["bold"].isBool() )
        return false;
      QFont font = label->font();
      font.setBold( props["bold"].asBool() );
      undoStack->beginCommand( item, QStringLiteral( "Change Font Weight" ) );
      label->setFont( font );
      undoStack->endCommand();
      return true;
    } );
    setProp( "italic", [&]() {
      if ( !props["italic"].isBool() )
        return false;
      QFont font = label->font();
      font.setItalic( props["italic"].asBool() );
      undoStack->beginCommand( item, QStringLiteral( "Change Font Style" ) );
      label->setFont( font );
      undoStack->endCommand();
      return true;
    } );
    setProp( "color", [&]() {
      if ( !props["color"].isString() )
        return false;
      if ( !QColor::isValidColor( QString::fromStdString( props["color"].asString() ) ) )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Font Color" ) );
      label->setFontColor( jsonToColor( props["color"] ) );
      undoStack->endCommand();
      return true;
    } );
  }
  else if ( auto *map = qobject_cast<QgsLayoutItemMap *>( item ) )
  {
    setProp( "map_rotation", [&]() {
      if ( !props["map_rotation"].isNumeric() || !std::isfinite( props["map_rotation"].asDouble() ) )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Map Rotation" ), QgsLayoutItem::UndoMapRotation );
      map->setMapRotation( props["map_rotation"].asDouble() );
      undoStack->endCommand();
      return true;
    } );
    setProp( "scale", [&]() {
      if ( !props["scale"].isNumeric() || !std::isfinite( props["scale"].asDouble() ) || props["scale"].asDouble() <= 0 )
        return false;
      // QgsLayoutItemMap::setScale() silently early-returns when the map has
      // no valid extent yet (it returns void, so the caller cannot tell) —
      // the receipt would claim "applied" while the scale never changed.
      const QgsRectangle currentExtent = map->extent();
      if ( !currentExtent.isFinite() || currentExtent.isEmpty() ||
           currentExtent.width() <= 0.0 || currentExtent.height() <= 0.0 )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "scale: map has no valid extent yet" ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Map Scale" ) );
      map->setScale( props["scale"].asDouble() );
      undoStack->endCommand();
      return true;
    } );
    setProp( "extent", [&]() {
      const Json::Value &ext = props["extent"];
      if ( !ext.isArray() || ext.size() != 4 ||
           !ext[0].isNumeric() || !ext[1].isNumeric() || !ext[2].isNumeric() || !ext[3].isNumeric() ||
           !std::isfinite( ext[0].asDouble() ) || !std::isfinite( ext[1].asDouble() ) ||
           !std::isfinite( ext[2].asDouble() ) || !std::isfinite( ext[3].asDouble() ) ||
           ext[0].asDouble() >= ext[2].asDouble() || ext[1].asDouble() >= ext[3].asDouble() )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "extent (expected [xmin,ymin,xmax,ymax] with min<max)" ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Map Extent" ) );
      map->zoomToExtent( QgsRectangle( ext[0].asDouble(), ext[1].asDouble(), ext[2].asDouble(),
                                       ext[3].asDouble() ) );
      undoStack->endCommand();
      return true;
    } );
    setProp( "layers", [&]() {
      QList<QgsMapLayer *> layers;
      QStringList missing;
      const auto &store = QgsProject::instance()->layerStore();
      for ( const Json::Value &v : props["layers"] )
      {
        // R2-P2-2: an array/object element would throw mid-apply (the same
        // half-applied failure the scalar keys had) — skip it into the
        // missing list so the whole set is reported, none silently.
        if ( !v.isString() )
        {
          missing.append( QStringLiteral( "<non-string entry>" ) );
          continue;
        }
        const QString ref = QString::fromStdString( v.asString() );
        const QList<QgsMapLayer *> matches = store->mapLayersByName( ref );
        if ( !matches.isEmpty() )
          layers.append( matches.first() );
        else if ( QgsMapLayer *byId = store->mapLayer( ref ) )
          layers.append( byId );
        else
          missing.append( ref );
      }
      // CARTO-5: every unresolvable ref is reported individually — when
      // some refs resolved, the missing ones used to be dropped silently
      // and the map rendered a different composition than declared.
      if ( ignored && !missing.isEmpty() )
        for ( const QString &ref : missing )
          ignored->append( QStringLiteral( "layers: '%1' (not found in project)" ).arg( ref ) );
      if ( layers.isEmpty() )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "layers (none resolved: %1)" ).arg( missing.join( ',' ) ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Map Layers" ) );
      map->setLayers( layers );
      undoStack->endCommand();
      return true;
    } );
  }
  else if ( auto *legend = qobject_cast<QgsLayoutItemLegend *>( item ) )
  {
    setProp( "title", [&]() {
      if ( !props["title"].isString() )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Legend Title" ) );
      legend->setTitle( QString::fromStdString( props["title"].asString() ) );
      undoStack->endCommand();
      return true;
    } );
    setProp( "linked_map", [&]() {
      if ( !props["linked_map"].isString() )
        return false;
      const QString ref = QString::fromStdString( props["linked_map"].asString() );
      QgsLayoutItemMap *map = qobject_cast<QgsLayoutItemMap *>( findItem( layout, ref ) );
      if ( !map )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "linked_map: %1 (not found)" ).arg( ref ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Link Legend to Map" ) );
      legend->setLinkedMap( map );
      undoStack->endCommand();
      return true;
    } );
  }
  else if ( auto *scaleBar = qobject_cast<QgsLayoutItemScaleBar *>( item ) )
  {
    setProp( "style", [&]() {
      if ( !props["style"].isString() )
        return false;
      const QString style = QString::fromStdString( props["style"].asString() );
      const QStringList sorted = QgsApplication::scaleBarRendererRegistry()->sortedRendererList();
      QString matched;
      QString styleNormalized = style;
      styleNormalized.remove( ' ' ).replace( '_', ' ' );
      for ( const QString &candidate : sorted )
      {
        QString candidateNormalized = candidate;
        candidateNormalized.remove( ' ' );
        if ( candidate.compare( style, Qt::CaseInsensitive ) == 0 ||
             candidateNormalized.compare( styleNormalized, Qt::CaseInsensitive ) == 0 )
        {
          matched = candidate;
          break;
        }
      }
      if ( matched.isEmpty() )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "style: %1 (unknown; valid: %2)" )
                               .arg( style, sorted.join( ", " ) ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Scale Bar Style" ) );
      scaleBar->setStyle( matched );
      scaleBar->update();
      undoStack->endCommand();
      return true;
    } );
    setProp( "unit_label", [&]() {
      if ( !props["unit_label"].isString() )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Scale Bar Unit Label" ) );
      scaleBar->setUnitLabel( QString::fromStdString( props["unit_label"].asString() ) );
      scaleBar->update();
      undoStack->endCommand();
      return true;
    } );
    setProp( "unit", [&]() {
      // CARTO-3: the QGIS distance unit the segment numbers are computed
      // in. unit_label only relabels; without the unit a "km" bar shows
      // meter (or degree) values. Vocabulary kept in sync with
      // mapspec.cpp's isKnownScaleBarUnit and the compiler's mapping.
      if ( !props["unit"].isString() )
        return false;
      const QString unit = QString::fromStdString( props["unit"].asString() ).toLower();
      Qgis::DistanceUnit distanceUnit = Qgis::DistanceUnit::Unknown;
      bool valid = true;
      if ( unit == QStringLiteral( "m" ) || unit == QStringLiteral( "meter" ) ||
           unit == QStringLiteral( "meters" ) )
        distanceUnit = Qgis::DistanceUnit::Meters;
      else if ( unit == QStringLiteral( "km" ) || unit == QStringLiteral( "kilometer" ) ||
                unit == QStringLiteral( "kilometers" ) )
        distanceUnit = Qgis::DistanceUnit::Kilometers;
      else if ( unit == QStringLiteral( "mi" ) || unit == QStringLiteral( "mile" ) ||
                unit == QStringLiteral( "miles" ) )
        distanceUnit = Qgis::DistanceUnit::Miles;
      else if ( unit == QStringLiteral( "ft" ) || unit == QStringLiteral( "foot" ) ||
                unit == QStringLiteral( "feet" ) )
        distanceUnit = Qgis::DistanceUnit::Feet;
      else if ( unit == QStringLiteral( "nm" ) )
        distanceUnit = Qgis::DistanceUnit::NauticalMiles;
      else if ( unit == QStringLiteral( "deg" ) || unit == QStringLiteral( "degree" ) ||
                unit == QStringLiteral( "degrees" ) )
        distanceUnit = Qgis::DistanceUnit::Degrees;
      else
        valid = false;
      if ( !valid )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "unit: %1 (unknown; valid: m|km|mi|ft|nm|deg)" )
                             .arg( unit ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Scale Bar Units" ) );
      scaleBar->setUnits( distanceUnit );
      scaleBar->update();
      undoStack->endCommand();
      return true;
    } );
    setProp( "units_per_segment", [&]() {
      // NaN fails the <= 0 comparison; finiteness is explicit (CARTO-7).
      if ( !props["units_per_segment"].isNumeric() )
        return false;
      const double perSegment = props["units_per_segment"].asDouble();
      if ( !std::isfinite( perSegment ) || perSegment <= 0 )
        return false;
      undoStack->beginCommand( item, QStringLiteral( "Change Scale Bar Segments" ) );
      scaleBar->setUnitsPerSegment( perSegment );
      scaleBar->update();
      undoStack->endCommand();
      return true;
    } );
    setProp( "linked_map", [&]() {
      if ( !props["linked_map"].isString() )
        return false;
      const QString ref = QString::fromStdString( props["linked_map"].asString() );
      QgsLayoutItemMap *map = qobject_cast<QgsLayoutItemMap *>( findItem( layout, ref ) );
      if ( !map )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "linked_map: %1 (not found)" ).arg( ref ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Link Scale Bar to Map" ) );
      scaleBar->setLinkedMap( map );
      scaleBar->update();
      undoStack->endCommand();
      return true;
    } );
  }
  else if ( auto *picture = qobject_cast<QgsLayoutItemPicture *>( item ) )
  {
    setProp( "path", [&]() {
      if ( !props["path"].isString() )
        return false;
      const QString path = QString::fromStdString( props["path"].asString() );
      if ( !path.startsWith( QLatin1String( ":/" ) ) && !QFile::exists( path ) )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "path: %1 (not found)" ).arg( path ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change Picture Path" ) );
      picture->setPicturePath( path );
      undoStack->endCommand();
      return true;
    } );
    setProp( "north_mode", [&]() {
      if ( !props["north_mode"].isString() )
        return false;
      const QString mode = QString::fromStdString( props["north_mode"].asString() ).toLower();
      if ( mode != QStringLiteral( "grid" ) && mode != QStringLiteral( "true" ) &&
           mode != QStringLiteral( "default" ) )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "north_mode: %1 (grid|true|default)" ).arg( mode ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Change North Mode" ) );
      if ( mode == QStringLiteral( "default" ) )
      {
        // No map sync: a picture without a linked map keeps its own rotation.
        picture->setLinkedMap( nullptr );
      }
      else
      {
        picture->setNorthMode( mode == QStringLiteral( "true" ) ? QgsLayoutItemPicture::TrueNorth
                                                                : QgsLayoutItemPicture::GridNorth );
      }
      undoStack->endCommand();
      return true;
    } );
    setProp( "linked_map", [&]() {
      if ( !props["linked_map"].isString() )
        return false;
      const QString ref = QString::fromStdString( props["linked_map"].asString() );
      QgsLayoutItemMap *map = qobject_cast<QgsLayoutItemMap *>( findItem( layout, ref ) );
      if ( !map )
      {
        if ( ignored )
          ignored->append( QStringLiteral( "linked_map: %1 (not found)" ).arg( ref ) );
        return false;
      }
      undoStack->beginCommand( item, QStringLiteral( "Link North Arrow to Map" ) );
      picture->setLinkedMap( map );
      undoStack->endCommand();
      return true;
    } );
  }

  // Report keys that were not applied — unknown names, or valid names that
  // do not apply to this item type (e.g. "text" on a map).
  static const char *kKnown[] = { "name",  "x",     "y",     "width", "height",  "rotation", "opacity",
                                  "visible", "locked", "z",    "exclude_from_exports", "frame_enabled",
                                  "frame_color", "frame_width", "background_enabled", "background_color",
                                  "text", "font_size", "bold", "italic", "color", "map_rotation", "scale", "extent",
                                  "layers", "title", "linked_map", "style", "unit_label", "units_per_segment",
                                  "unit", "path", "north_mode" };
  for ( const std::string &key : members )
  {
    const QString qKey = QString::fromStdString( key );
    if ( handledKeys.contains( qKey ) )
      continue;
    if ( ignored )
    {
      // Dedup against mutator-emitted messages ("key (reason)" / "key: reason"):
      // a raw startsWith() match treats keys that are prefixes of each other
      // as duplicates, silently dropping the second key's diagnostic.
      bool alreadyIgnored = false;
      for ( const QString &ig : *ignored )
      {
        if ( ig == qKey ||
             ( ig.startsWith( qKey ) && ig.size() > qKey.size() &&
               ( ig.at( qKey.size() ) == QLatin1Char( ' ' ) ||
                 ig.at( qKey.size() ) == QLatin1Char( ':' ) ||
                 ig.at( qKey.size() ) == QLatin1Char( '(' ) ) ) )
        {
          alreadyIgnored = true;
          break;
        }
      }
      if ( !alreadyIgnored )
      {
        const bool known = std::find( std::begin( kKnown ), std::end( kKnown ), key ) != std::end( kKnown );
        ignored->append( known ? qKey + QStringLiteral( " (not applicable to this item type or invalid value)" )
                               : qKey + QStringLiteral( " (unknown property)" ) );
      }
    }
  }

  return true;
}

bool LayoutService::alignItems( QgsLayout *layout, const QStringList &ids, const QString &alignment,
                                QString *error )
{
  QList<QgsLayoutItem *> items;
  for ( const QString &id : ids )
  {
    QgsLayoutItem *item = findItem( layout, id );
    if ( !item )
    {
      if ( error )
        *error = QStringLiteral( "No item '%1'" ).arg( id );
      return false;
    }
    items.append( item );
  }
  if ( items.size() < 2 )
  {
    if ( error )
      *error = QStringLiteral( "Alignment needs at least 2 items" );
    return false;
  }

  QgsLayoutAligner::Alignment a;
  if ( alignment == QStringLiteral( "left" ) )
    a = QgsLayoutAligner::AlignLeft;
  else if ( alignment == QStringLiteral( "hcenter" ) )
    a = QgsLayoutAligner::AlignHCenter;
  else if ( alignment == QStringLiteral( "right" ) )
    a = QgsLayoutAligner::AlignRight;
  else if ( alignment == QStringLiteral( "top" ) )
    a = QgsLayoutAligner::AlignTop;
  else if ( alignment == QStringLiteral( "vcenter" ) )
    a = QgsLayoutAligner::AlignVCenter;
  else if ( alignment == QStringLiteral( "bottom" ) )
    a = QgsLayoutAligner::AlignBottom;
  else
  {
    if ( error )
      *error = QStringLiteral( "Unknown alignment '%1' (left|hcenter|right|top|vcenter|bottom)" ).arg( alignment );
    return false;
  }

  QgsLayoutAligner::alignItems( layout, items, a );
  return true;
}

bool LayoutService::distributeItems( QgsLayout *layout, const QStringList &ids, const QString &distribution,
                                     QString *error )
{
  QList<QgsLayoutItem *> items;
  for ( const QString &id : ids )
  {
    QgsLayoutItem *item = findItem( layout, id );
    if ( !item )
    {
      if ( error )
        *error = QStringLiteral( "No item '%1'" ).arg( id );
      return false;
    }
    items.append( item );
  }
  if ( items.size() < 3 )
  {
    if ( error )
      *error = QStringLiteral( "Distribution needs at least 3 items" );
    return false;
  }

  QgsLayoutAligner::Distribution d;
  if ( distribution == QStringLiteral( "left" ) )
    d = QgsLayoutAligner::DistributeLeft;
  else if ( distribution == QStringLiteral( "hcenter" ) )
    d = QgsLayoutAligner::DistributeHCenter;
  else if ( distribution == QStringLiteral( "hspace" ) )
    d = QgsLayoutAligner::DistributeHSpace;
  else if ( distribution == QStringLiteral( "right" ) )
    d = QgsLayoutAligner::DistributeRight;
  else if ( distribution == QStringLiteral( "top" ) )
    d = QgsLayoutAligner::DistributeTop;
  else if ( distribution == QStringLiteral( "vcenter" ) )
    d = QgsLayoutAligner::DistributeVCenter;
  else if ( distribution == QStringLiteral( "vspace" ) )
    d = QgsLayoutAligner::DistributeVSpace;
  else if ( distribution == QStringLiteral( "bottom" ) )
    d = QgsLayoutAligner::DistributeBottom;
  else
  {
    if ( error )
      *error = QStringLiteral(
                   "Unknown distribution '%1' (left|hcenter|hspace|right|top|vcenter|vspace|bottom)" )
                   .arg( distribution );
    return false;
  }

  QgsLayoutAligner::distributeItems( layout, items, d );
  return true;
}

bool LayoutService::saveTemplate( QgsLayout *layout, const QString &path, QString *error )
{
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "Null layout" );
    return false;
  }
  QgsReadWriteContext context;
  if ( !layout->saveAsTemplate( path, context ) )
  {
    if ( error )
      *error = QStringLiteral( "Failed to write template: %1" ).arg( path );
    return false;
  }
  return true;
}

QgsPrintLayout *LayoutService::loadTemplate( const QString &name, const QString &path, QString *error )
{
  if ( findLayout( name ) )
  {
    if ( error )
      *error = QStringLiteral( "Layout already exists: %1" ).arg( name );
    return nullptr;
  }

  QFile file( path );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    if ( error )
      *error = QStringLiteral( "Cannot read template file: %1" ).arg( path );
    return nullptr;
  }
  QDomDocument doc;
  if ( !doc.setContent( &file ) )
  {
    if ( error )
      *error = QStringLiteral( "Invalid template file: %1" ).arg( path );
    return nullptr;
  }

  auto *layout = new QgsPrintLayout( QgsProject::instance() );
  layout->initializeDefaults();
  QgsReadWriteContext context;
  bool ok = false;
  layout->loadFromTemplate( doc, context, /*clearExisting=*/true, &ok );
  if ( !ok )
  {
    if ( error )
      *error = QStringLiteral( "Failed to load template: %1" ).arg( path );
    delete layout;
    return nullptr;
  }
  layout->setName( name );
  QgsProject::instance()->layoutManager()->addLayout( layout );
  return layout;
}

bool LayoutService::exportLayout( QgsLayout *layout, const QString &path, const QString &format, double dpi,
                                  qint64 maxBytes, QString *error, QStringList *deliveredFiles )
{
  if ( deliveredFiles )
    deliveredFiles->clear();
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "Null layout" );
    return false;
  }
  if ( layout->pageCollection()->pageCount() == 0 )
  {
    if ( error )
      *error = QStringLiteral( "Layout has no pages" );
    return false;
  }
  // R18-D: NaN-safe form (the negated range, mirroring export.cpp/produce).
  // `dpi <= 0 || dpi > 1200` waved NaN through both comparisons into
  // NaN-sized raster math downstream.
  // R20-04: the lower bound matches the governed cartography export chain
  // (export.cpp/produce.cpp pin [72, 1200]) — the same QGIS export engine
  // must not accept a sub-delivery dpi on one agent seam and refuse it on
  // the other.
  if ( !( dpi >= 72.0 && dpi <= 1200.0 ) )
  {
    if ( error )
      *error = QStringLiteral( "DPI must be between 72 and 1200" );
    return false;
  }

  const QString fmt = format.toLower().trimmed();
  const bool isPdf = fmt == QStringLiteral( "pdf" );
  const bool isSvg = fmt == QStringLiteral( "svg" );
  const bool isRaster = !isPdf && !isSvg;
  if ( isRaster && fmt != QStringLiteral( "png" ) && fmt != QStringLiteral( "jpg" ) &&
       fmt != QStringLiteral( "jpeg" ) )
  {
    if ( error )
      *error = QStringLiteral( "Unsupported format '%1' (png|jpg|pdf|svg)" ).arg( format );
    return false;
  }

  if ( isRaster )
  {
    // Same preflight as the GUI: RGBA + one encoder copy, hard pixel edges.
    // Use the largest page so multi-page layouts cannot slip past the guard.
    double maxW = 0.0, maxH = 0.0;
    const QList<QgsLayoutItemPage *> pages = layout->pageCollection()->pages();
    for ( const QgsLayoutItemPage *page : pages )
    {
      maxW = std::max( maxW, page->pageSize().width() );
      maxH = std::max( maxH, page->pageSize().height() );
    }
    const double wPx = maxW / 25.4 * dpi;
    const double hPx = maxH / 25.4 * dpi;
    const qint64 bytes = static_cast<qint64>( wPx ) * static_cast<qint64>( hPx ) * 4 * 2;
    if ( wPx > kMaxImageEdgePixels || hPx > kMaxImageEdgePixels )
    {
      if ( error )
        *error = QStringLiteral( "Export would be %1x%2 px (edge limit %3 px); reduce the DPI" )
                     .arg( qRound( wPx ) )
                     .arg( qRound( hPx ) )
                     .arg( qRound( kMaxImageEdgePixels ) );
      return false;
    }
    if ( maxBytes > 0 && bytes > maxBytes )
    {
      if ( error )
        *error = QStringLiteral( "Export would need ~%1 MB (limit %2 MB); reduce the DPI" )
                     .arg( bytes / 1024.0 / 1024.0, 0, 'f', 1 )
                     .arg( maxBytes / 1024.0 / 1024.0, 0, 'f', 1 );
      return false;
    }
  }

  // R1-P2-3: the stale-sibling cleanup moved AFTER a successful export.
  // Doing it before destroyed the user's previous delivery whenever the
  // exporter failed (pages 2..N deleted, nothing new written). Now the
  // cleanup only runs when this run's delivery is confirmed, and it only
  // removes siblings PAST the freshly written set — the pages this run
  // produced are never touched, and a failure leaves the previous
  // delivery intact.
  QgsLayoutExporter exporter( layout );
  QgsLayoutExporter::ExportResult result = QgsLayoutExporter::Success;
  if ( isPdf )
  {
    QgsLayoutExporter::PdfExportSettings settings;
    settings.dpi = dpi;
    result = exporter.exportToPdf( path, settings );
  }
  else if ( isSvg )
  {
    QgsLayoutExporter::SvgExportSettings settings;
    settings.dpi = dpi;
    result = exporter.exportToSvg( path, settings );
  }
  else
  {
    QgsLayoutExporter::ImageExportSettings settings;
    settings.dpi = dpi;
    result = exporter.exportToImage( path, settings );
  }

  if ( result != QgsLayoutExporter::Success )
  {
    if ( error )
      *error = QStringLiteral( "Export failed: %1" ).arg( exporter.errorMessage() );
    return false;
  }

  // R1-P2-3 / R2-P3-3: clean the deterministic page siblings PAST this
  // delivery — a layout that shrank must not leave the larger version's
  // pages behind, and a failed export must not destroy the previous
  // delivery (this runs only after Success). Deliberately NOT coupled to
  // whether the caller asked for the delivery list: the cleanup is a
  // property of the write itself, so every caller gets the same directory
  // hygiene. The bounded window stops a huge historical page count from
  // turning this into a directory flood.
  if ( isRaster )
  {
    const int pageCount = layout->pageCollection()->pageCount();
    constexpr int kStaleSiblingSlack = 16;
    const QFileInfo info( path );
    for ( int page = pageCount; page < pageCount + kStaleSiblingSlack; ++page )
    {
      const QString stale = info.dir().filePath(
        info.completeBaseName() + QStringLiteral( "_" ) + QString::number( page + 1 ) +
        QStringLiteral( "." ) + info.suffix() );
      if ( QFile::exists( stale ) )
        QFile::remove( stale );
    }
  }

  if ( deliveredFiles )
  {
    // R21-D: the delivery set THIS run produced — the primary path plus the
    // raster page siblings the exporter just wrote. Existence here means
    // "written by this run" because stale siblings past the delivery are
    // removed above, after the export is confirmed.
    const QFileInfo info( path );
    deliveredFiles->append( path );
    if ( isRaster )
    {
      const int pageCount = layout->pageCollection()->pageCount();
      for ( int page = 1; page < pageCount; ++page )
      {
        const QString candidate = info.dir().filePath(
          info.completeBaseName() + QStringLiteral( "_" ) + QString::number( page + 1 ) +
          QStringLiteral( "." ) + info.suffix() );
        if ( QFile::exists( candidate ) )
          deliveredFiles->append( candidate );
      }
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// Auto layout
// ---------------------------------------------------------------------------

Json::Value LayoutService::autoArrange( QgsLayout *layout, bool apply, QString *error )
{
  Json::Value out( Json::objectValue );
  if ( !layout )
  {
    if ( error )
      *error = QStringLiteral( "Null layout" );
    return out;
  }
  if ( layout->pageCollection()->pageCount() == 0 )
  {
    if ( error )
      *error = QStringLiteral( "Layout has no pages" );
    return out;
  }

  const QgsLayoutSize pageSize = layout->pageCollection()->pages().constFirst()->pageSize();
  const double pageW = std::max( 40.0, pageSize.width() );
  const double pageH = std::max( 40.0, pageSize.height() );
  const double margin = std::clamp( qMin( pageW, pageH ) / 25.0, 4.0, 10.0 );

  // Component regions of the classic thematic composition (mm, page coords).
  // The bottom band stacks scale bar above the source note so the two never
  // overlap on small pages (A5 and below).
  const double titleH = 14.0;
  const double mapX = margin;
  const double mapY = margin + titleH;
  const double legendW = std::clamp( pageW * 0.18, 25.0, 60.0 );
  const double mapW = std::max( 20.0, pageW - margin * 2 - legendW - 4.0 );
  const double mapH = std::max( 20.0, pageH - mapY - margin - 10.0 );
  const double bottomBandY = mapY + mapH + 3.0;

  const auto findAutoItem = [layout]( const QString &id ) -> QgsLayoutItem * {
    const QList<QgsLayoutItem *> items = contentItems( layout );
    for ( QgsLayoutItem *item : items )
    {
      if ( item->id() == id )
        return item;
    }
    return nullptr;
  };

  // Moving an existing auto-managed item is undoable, like every other edit.
  const auto moveItem = [layout]( QgsLayoutItem *item, const QRectF &rect ) {
    layout->undoStack()->beginCommand( item, QStringLiteral( "Auto Arrange Item" ),
                                       QgsLayoutItem::UndoIncrementalMove );
    item->attemptSetSceneRect( rect );
    layout->undoStack()->endCommand();
  };

  const struct
  {
      QString id;
      QRectF rect;
  } componentRects[] = {
    { QStringLiteral( "auto:title" ), QRectF( margin, qMax( 2.0, margin / 2.0 ), pageW - margin * 2, titleH ) },
    { QStringLiteral( "auto:legend" ), QRectF( pageW - margin - legendW, mapY, legendW, mapH * 0.6 ) },
    { QStringLiteral( "auto:scalebar" ), QRectF( margin, bottomBandY, qMin( 60.0, mapW / 2 ), 4.0 ) },
    { QStringLiteral( "auto:northarrow" ), QRectF( mapX + mapW - 12.0, mapY + 2.0, 10.0, 10.0 ) },
    { QStringLiteral( "auto:source" ), QRectF( margin, bottomBandY + 6.0, pageW / 2, 4.0 ) },
  };

  Json::Value arranged( Json::arrayValue );
  const auto writeGeometry = []( Json::Value &info, QgsLayoutItem *item ) {
    info["x"] = std::round( item->positionWithUnits().x() * 10 ) / 10;
    info["y"] = std::round( item->positionWithUnits().y() * 10 ) / 10;
    info["width"] = std::round( item->sizeWithUnits().width() * 10 ) / 10;
    info["height"] = std::round( item->sizeWithUnits().height() * 10 ) / 10;
  };
  const auto record = [&arranged, &writeGeometry]( QgsLayoutItem *item, bool created ) {
    Json::Value info( Json::objectValue );
    info["id"] = item->id().toStdString();
    info["created"] = created;
    writeGeometry( info, item );
    arranged.append( info );
  };

  // Dry-run (suggest) must not mutate: report proposed regions only.
  if ( !apply )
  {
    Json::Value proposed( Json::arrayValue );
    for ( const auto &component : componentRects )
    {
      Json::Value info( Json::objectValue );
      info["id"] = component.id.toStdString();
      info["exists"] = findAutoItem( component.id ) != nullptr;
      info["x"] = component.rect.x();
      info["y"] = component.rect.y();
      info["width"] = component.rect.width();
      info["height"] = component.rect.height();
      proposed.append( info );
    }
    if ( !layout->referenceMap() )
    {
      Json::Value info( Json::objectValue );
      info["id"] = "auto:map";
      info["exists"] = false;
      info["x"] = mapX;
      info["y"] = mapY;
      info["width"] = mapW;
      info["height"] = mapH;
      proposed.append( info );
    }
    if ( QgsPrintLayout *printLayout = qobject_cast<QgsPrintLayout *>( layout ) )
      out["layout"] = printLayout->name().toStdString();
    out["applied"] = false;
    out["components"] = proposed;
    return out;
  }

  // The map anchors everything; reuse the reference map when present.
  QgsLayoutItemMap *map = layout->referenceMap();
  const bool createdMap = !map;
  if ( !map )
  {
    map = new QgsLayoutItemMap( layout );
    map->setId( QStringLiteral( "auto:map" ) );
    map->attemptSetSceneRect( QRectF( mapX, mapY, mapW, mapH ) );
    if ( !QgsProject::instance()->mapLayers().empty() )
    {
      const QgsRectangle projectExt = QgsProject::instance()->viewSettings()->fullExtent();
      if ( !projectExt.isEmpty() && projectExt.width() > 0.0 && projectExt.height() > 0.0 )
        map->zoomToExtent( projectExt );
    }
    const QgsRectangle currentExt = map->extent();
    if ( currentExt.isEmpty() || currentExt.width() <= 0.0 || currentExt.height() <= 0.0 ||
         !std::isfinite( currentExt.width() ) || !std::isfinite( currentExt.height() ) )
    {
      map->zoomToExtent( QgsRectangle( 0.0, 0.0, 100.0, 100.0 ) );
    }
    layout->addLayoutItem( map );  // pushes its own undo command
    record( map, createdMap );
  }
  else if ( map->id() == QLatin1String( "auto:map" ) )
  {
    moveItem( map, QRectF( mapX, mapY, mapW, mapH ) );
    record( map, false );
  }

  const auto createItem = [this, layout, &map]( const QString &id ) -> QgsLayoutItem * {
    Q_UNUSED( this );
    if ( id == QLatin1String( "auto:title" ) )
    {
      auto *label = new QgsLayoutItemLabel( layout );
      label->setText( QObject::tr( "Map title" ) );
      QFont font = label->font();
      font.setPointSizeF( 18.0 );
      font.setBold( true );
      label->setFont( font );
      label->setHAlign( Qt::AlignHCenter );
      return label;
    }
    if ( id == QLatin1String( "auto:legend" ) )
    {
      auto *legend = new QgsLayoutItemLegend( layout );
      legend->setTitle( QObject::tr( "Legend" ) );
      legend->setLinkedMap( map );
      return legend;
    }
    if ( id == QLatin1String( "auto:scalebar" ) )
    {
      auto *bar = new QgsLayoutItemScaleBar( layout );
      bar->setLinkedMap( map );
      bar->applyDefaultSettings();
      return bar;
    }
    if ( id == QLatin1String( "auto:northarrow" ) )
    {
      auto *picture = new QgsLayoutItemPicture( layout );
      picture->setPicturePath( QStringLiteral( ":/images/north_arrows/default.svg" ) );
      picture->setNorthMode( QgsLayoutItemPicture::GridNorth );
      picture->setLinkedMap( map );
      return picture;
    }
    if ( id == QLatin1String( "auto:source" ) )
    {
      auto *label = new QgsLayoutItemLabel( layout );
      label->setText( QObject::tr( "Data source:" ) );
      QFont font = label->font();
      font.setPointSizeF( 7.0 );
      label->setFont( font );
      return label;
    }
    return nullptr;
  };

  for ( const auto &component : componentRects )
  {
    QgsLayoutItem *item = findAutoItem( component.id );
    const bool created = !item;
    if ( !item )
    {
      item = createItem( component.id );
      if ( !item )
        continue;
      item->setId( component.id );
      item->attemptSetSceneRect( component.rect );
      layout->addLayoutItem( item );
      record( item, created );
    }
    else
    {
      moveItem( item, component.rect );
      record( item, created );
    }
  }

  // Size the legend to its content last, then refresh the geometry in the
  // entry the loop above already recorded. Recording the legend a second
  // time would double-count it in the "N new component(s)" summary and
  // mis-report created=false for a just-created legend.
  if ( QgsLayoutItem *legendItem = findAutoItem( QStringLiteral( "auto:legend" ) ) )
  {
    if ( auto *legend = qobject_cast<QgsLayoutItemLegend *>( legendItem ) )
      legend->adjustBoxSize();
    for ( Json::ArrayIndex i = 0; i < arranged.size(); ++i )
    {
      if ( arranged[i]["id"].asString() == legendItem->id().toStdString() )
        writeGeometry( arranged[i], legendItem );
    }
  }

  if ( QgsPrintLayout *printLayout = qobject_cast<QgsPrintLayout *>( layout ) )
    out["layout"] = printLayout->name().toStdString();
  out["applied"] = true;
  out["components"] = arranged;
  return out;
}

} // namespace sicnu::agent::layout_tools
