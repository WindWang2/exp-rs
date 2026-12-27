// src/agent/cartography/registry.cpp
#include "registry.h"

#include "platform/jsonio.h"
#include "../mapspec/mapspec.h"
#include "design_tokens.h"
#include "solution_registry.h"
#include "style_spec.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMutexLocker>

#include <json/reader.h>
#include <json/writer.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace sicnu::agent::cartography {

namespace {

QString defaultComponentsDir()
{
  if ( qEnvironmentVariableIsSet( "SICNU_CARTOGRAPHY_DIR" ) )
  {
    const QString base = qEnvironmentVariable( "SICNU_CARTOGRAPHY_DIR" );
    return base;
  }
  const QString cwdDefault = QDir::current().filePath( QStringLiteral( "data/cartography" ) );
  if ( QDir( cwdDefault ).exists() )
    return cwdDefault;
  // Build-tree / CTest runs execute from <build>/tests where relative
  // data/cartography does not exist; fall back to injected source root.
  const QString srcRoot = qEnvironmentVariable( "SICNU_SOURCE_DIR" );
  if ( !srcRoot.isEmpty() )
  {
    const QString srcData = QDir( srcRoot ).filePath( QStringLiteral( "data/cartography" ) );
    if ( QDir( srcData ).exists() )
      return srcData;
  }
  return cwdDefault;
}

bool parseJsonFile( const QString &path, Json::Value *out, QString *error )
{
  QFile file( path );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    if ( error )
      *error = QStringLiteral( "cannot read %1" ).arg( path );
    return false;
  }
  if ( file.size() > 2 * 1024 * 1024 )
  {
    if ( error )
      *error = QStringLiteral( "%1 exceeds the 2 MiB bound" ).arg( path );
    return false;
  }
  const QByteArray bytes = file.readAll();
  Json::Value parsed;
  std::string parseErrors;
  // #2269: a template directory is read while the dock is constructed.
  // An unpinned reader, or a later asString() on a non-string id, aborts
  // process startup. Depth bombs and oversize files fail this file only.
  if ( !sicnu::jsonio::parseBounded( sicnu::jsonio::bytesOf( bytes.constData(), bytes.size() ),
                                     parsed, &parseErrors, 64, 2 * 1024 * 1024 ) )
  {
    if ( error )
      *error = QStringLiteral( "%1: %2" ).arg( path, QString::fromStdString( parseErrors ) );
    return false;
  }
  if ( out )
    *out = std::move( parsed );
  return true;
}

/// Single category→collection table powering validation (knownCategories)
/// and instantiation (collectionForCategory) so the two can never drift.
struct CategoryInfo
{
    const char *category;
    const char *collection;
};

const CategoryInfo kCategoryInfos[] = {
  { "north-arrow", "north_arrows" }, { "scale-bar", "scale_bars" },
  { "legend", "legends" },           { "color-bar", "colorbars" },
  { "title", "titles" },             { "subtitle", "titles" },
  { "text", "labels" },              { "grid", "grids" },
  { "chart", "charts" },             { "map-frame", "map_frames" },
  { "inset-map", "inset_maps" },     { "annotation", "annotations" },
  { "source-note", "source_notes" }, { "frame", "constraints" },
  { "publication", "labels" },
  { "statistics", "labels" },        { "accuracy", "labels" },
};

QStringList knownCategories()
{
  QStringList categories;
  for ( const auto &info : kCategoryInfos )
    categories << QString::fromLatin1( info.category );
  return categories;
}

/// Shape check for one `variants[]` entry.
void checkVariant( const std::string &id, int index, const Json::Value &variant,
                   std::vector<std::string> &problems )
{
  const std::string where = id + ": variants[" + std::to_string( index ) + "]";
  if ( !variant.isObject() )
  {
    problems.push_back( where + " must be an object" );
    return;
  }
  if ( !variant.isMember( "id" ) || !variant["id"].isString() || variant["id"].asString().empty() )
    problems.push_back( where + " needs a string id" );
  for ( const char *member : { "parameters", "defaults" } )
    if ( variant.isMember( member ) && !variant[member].isObject() )
      problems.push_back( where + "." + member + " must be an object" );
}

/// Descriptor-level validation shared by the loader and registerComponent.
std::vector<std::string> validateComponent( const Json::Value &descriptor,
                                            const QStringList &knownCategories_ )
{
  std::vector<std::string> problems;
  if ( !descriptor.isObject() )
    return { "component must be an object" };
  const std::string id = descriptor.isMember( "id" ) && descriptor["id"].isString()
                           ? descriptor["id"].asString()
                           : "";
  if ( id.empty() )
    problems.push_back( "component needs a string id" );
  if ( !descriptor.isMember( "category" ) || !descriptor["category"].isString() )
    problems.push_back( id + ": needs a string category" );
  else if ( !knownCategories_.contains( QString::fromStdString( descriptor["category"].asString() ) ) )
    problems.push_back( id + ": unknown category '" + descriptor["category"].asString() + "'" );
  if ( descriptor.isMember( "parameters" ) && !descriptor["parameters"].isObject() )
    problems.push_back( id + ": parameters must be an object" );
  if ( descriptor.isMember( "layout_constraints" ) && !descriptor["layout_constraints"].isObject() )
    problems.push_back( id + ": layout_constraints must be an object" );
  // --- schema v2 (Design System 4.0) ---------------------------------------
  if ( descriptor.isMember( "version" ) && !descriptor["version"].isIntegral() )
    problems.push_back( id + ": version must be an integer" );
  if ( descriptor.isMember( "semantic_roles" ) && !descriptor["semantic_roles"].isArray() )
    problems.push_back( id + ": semantic_roles must be an array" );
  if ( descriptor.isMember( "variants" ) )
  {
    if ( !descriptor["variants"].isArray() )
      problems.push_back( id + ": variants must be an array" );
    else
    {
      std::set<std::string> variantIds;
      for ( int index = 0; index < static_cast<int>( descriptor["variants"].size() ); ++index )
      {
        const Json::Value &variant = descriptor["variants"][index];
        checkVariant( id, index, variant, problems );
        if ( variant.isObject() && variant.isMember( "id" ) && variant["id"].isString() &&
             !variantIds.insert( variant["id"].asString() ).second )
          problems.push_back( id + ": duplicate variant id '" + variant["id"].asString() + "'" );
      }
    }
  }
  for ( const char *member : { "defaults", "validation", "compatibility" } )
    if ( descriptor.isMember( member ) && !descriptor[member].isObject() )
      problems.push_back( id + ": " + member + " must be an object" );
  if ( descriptor.isMember( "data_bindings" ) )
  {
    if ( !descriptor["data_bindings"].isArray() )
      problems.push_back( id + ": data_bindings must be an array" );
    else
      for ( const auto &binding : descriptor["data_bindings"] )
        if ( !binding.isObject() || !binding.isMember( "name" ) || !binding["name"].isString() )
          problems.push_back( id + ": every data_binding needs a string name" );
  }
  // Platform 7.0: style token references (dotted token-set paths) power the
  // component-to-token drift check; the shape is closed and bounded here.
  if ( descriptor.isMember( "style_tokens" ) )
  {
    const Json::Value &styleTokens = descriptor["style_tokens"];
    if ( !styleTokens.isArray() )
      problems.push_back( id + ": style_tokens must be an array of dotted token paths" );
    else
    {
      if ( static_cast<int>( styleTokens.size() ) > 24 )
        problems.push_back( id + ": style_tokens capped at 24 entries" );
      int tokenIndex = 0;
      for ( const auto &path : styleTokens )
      {
        const std::string where = id + ": style_tokens[" + std::to_string( tokenIndex++ ) + "]";
        if ( !path.isString() || path.asString().empty() )
          problems.push_back( where + " must be a non-empty dotted token path" );
      }
    }
  }
  // --- Platform 6.0 (Milestone C): bounded composite children ---------------
  if ( descriptor.isMember( "children" ) )
  {
    if ( !descriptor["children"].isArray() )
    {
      problems.push_back( id + ": children must be an array" );
    }
    else
    {
      const Json::Value &children = descriptor["children"];
      if ( static_cast<int>( children.size() ) > kMaxComponentChildren )
        problems.push_back( id + ": children exceed the " +
                            std::to_string( kMaxComponentChildren ) + " entry budget" );
      std::set<std::string> roles;
      int index = 0;
      for ( const auto &child : children )
      {
        const std::string where = id + ": children[" + std::to_string( index++ ) + "]";
        if ( !child.isObject() )
        {
          problems.push_back( where + " must be an object" );
          continue;
        }
        if ( !child.isMember( "role" ) || !child["role"].isString() ||
             child["role"].asString().empty() )
          problems.push_back( where + " needs a non-empty string role" );
        else if ( !roles.insert( child["role"].asString() ).second )
          problems.push_back( id + ": duplicate child role '" + child["role"].asString() + "'" );
        if ( child.isMember( "children" ) )
          problems.push_back( where + " must not nest children (composites are depth-1)" );
        if ( child.isMember( "required" ) && !child["required"].isBool() )
          problems.push_back( where + ".required must be a boolean" );
        for ( const char *member : { "content", "overrides" } )
          if ( child.isMember( member ) && !child[member].isObject() )
            problems.push_back( where + "." + member + " must be an object" );
        for ( const char *member : { "source_component", "description" } )
          if ( child.isMember( member ) && !child[member].isString() )
            problems.push_back( where + "." + member + " must be a string" );
      }
    }
  }
  return problems;
}

/// Minimal embedded safety set (mirrors data/cartography/components/*.json
/// essentials) so headless runs without the data dir still work.
Json::Value embeddedComponents()
{
  Json::Value list( Json::arrayValue );
  Json::Value arrow( Json::objectValue );
  arrow["id"] = "north-arrow/minimal";
  arrow["category"] = "north-arrow";
  arrow["semantic_roles"] = Json::Value( Json::arrayValue );
  arrow["semantic_roles"].append( "north_arrow.primary" );
  arrow["parameters"] = Json::Value( Json::objectValue );
  arrow["parameters"]["size_mm"] = 10;
  list.append( arrow );

  Json::Value scaleBar( Json::objectValue );
  scaleBar["id"] = "scale-bar/single";
  scaleBar["category"] = "scale-bar";
  scaleBar["parameters"] = Json::Value( Json::objectValue );
  scaleBar["parameters"]["style"] = "Single Box";
  scaleBar["parameters"]["units"] = "km";
  list.append( scaleBar );

  Json::Value legend( Json::objectValue );
  legend["id"] = "legend/categorical";
  legend["category"] = "legend";
  legend["parameters"] = Json::Value( Json::objectValue );
  legend["parameters"]["title"] = "图例";
  list.append( legend );
  return list;
}

Json::Value embeddedTemplates()
{
  // One minimal draft; the shipped data/cartography/templates/*.json set is
  // the real catalog when resolvable.
  Json::Value list( Json::arrayValue );
  Json::Value tmpl( Json::objectValue );
  tmpl["id"] = "remote-sensing-result";
  tmpl["description"] = "Generic continuous remote-sensing result.";
  Json::Value slotList( Json::arrayValue );
  const auto appendSlot = [ &slotList ]( const char *role, const char *collection, double x,
                                        double y, double w, double h ) {
    Json::Value s( Json::objectValue );
    s["role"] = role;
    s["accepts"] = collection;
    Json::Value rect( Json::arrayValue );
    rect.append( x );
    rect.append( y );
    rect.append( w );
    rect.append( h );
    s["rect_mm"] = rect;
    slotList.append( s );
  };
  appendSlot( "map.main", "map_frames", 12, 24, 190, 160 );
  appendSlot( "title.main", "titles", 12, 6, 200, 14 );
  appendSlot( "colorbar.primary", "colorbars", 60, 190, 90, 8 );
  appendSlot( "scalebar.primary", "scale_bars", 14, 188, 60, 8 );
  appendSlot( "source.primary", "source_notes", 170, 190, 110, 8 );
  tmpl["required_slots"] = slotList;
  list.append( tmpl );
  return list;
}

} // namespace

std::vector<std::string> validateComponentDescriptor( const Json::Value &descriptor )
{
  return validateComponent( descriptor, knownCategories() );
}

std::string collectionForCategory( const std::string &category )
{
  for ( const auto &info : kCategoryInfos )
    if ( category == info.category )
      return info.collection;
  return std::string();
}

Json::Value resolveComponent( const QString &id, const QString &variant )
{
  ComponentRegistry &registry = ComponentRegistry::instance();
  Json::Value descriptor = registry.find( id );
  if ( descriptor.isNull() || variant.isEmpty() )
    return descriptor;
  if ( !descriptor.isMember( "variants" ) || !descriptor["variants"].isArray() )
    return Json::Value(); // unknown variant
  for ( const auto &candidate : descriptor["variants"] )
  {
    if ( candidate.isObject() && candidate.isMember( "id" ) &&
         candidate["id"].asString() == variant.toStdString() )
    {
      if ( candidate.isMember( "parameters" ) && candidate["parameters"].isObject() )
        descriptor["parameters"] =
          mergeTokenValues( descriptor.get( "parameters", Json::Value( Json::objectValue ) ),
                            candidate["parameters"] );
      if ( candidate.isMember( "defaults" ) && candidate["defaults"].isObject() )
        descriptor["defaults"] =
          mergeTokenValues( descriptor.get( "defaults", Json::Value( Json::objectValue ) ),
                            candidate["defaults"] );
      return descriptor;
    }
  }
  return Json::Value(); // unknown variant
}

bool applyComponentDefaults( Json::Value &item, QString *error )
{
  if ( !item.isObject() || !item.isMember( "source_component" ) )
    return true;
  QString id;
  QString variant;
  const Json::Value &reference = item["source_component"];
  if ( reference.isString() )
  {
    id = QString::fromStdString( reference.asString() );
  }
  else if ( reference.isObject() && reference.isMember( "id" ) && reference["id"].isString() )
  {
    id = QString::fromStdString( reference["id"].asString() );
    if ( reference.isMember( "variant" ) && reference["variant"].isString() )
      variant = QString::fromStdString( reference["variant"].asString() );
  }
  else
  {
    if ( error )
      *error = QStringLiteral( "source_component must be an id string or {id, variant}" );
    return false;
  }
  const Json::Value descriptor = resolveComponent( id, variant );
  if ( descriptor.isNull() )
  {
    if ( error )
      *error = QStringLiteral( "unknown component '%1'%2" )
                 .arg( id, variant.isEmpty() ? QString()
                                             : QStringLiteral( " (variant '%1')" ).arg( variant ) );
    return false;
  }
  // Precedence: item explicit > variant parameters > component defaults.
  // Variant parameters flow through the resolved descriptor's parameters.
  const Json::Value defaults = descriptor.isMember( "defaults" ) && descriptor["defaults"].isObject()
                                 ? mergeTokenValues( descriptor["defaults"],
                                                     descriptor.get( "parameters",
                                                                     Json::Value( Json::objectValue ) ) )
                                 : descriptor.get( "parameters", Json::Value( Json::objectValue ) );
  for ( const auto &key : defaults.getMemberNames() )
  {
    if ( item.isMember( key ) )
      continue; // explicit item fields always win
    item[key] = defaults[key];
  }
  // Platform 6.0 (Milestone C): composite components materialize their
  // bounded `children[]` onto the item. Explicit per-role item children win;
  // component children fill the roles the item does not already declare —
  // the item stays the authority over its own content.
  if ( descriptor.isMember( "children" ) && descriptor["children"].isArray() )
  {
    Json::Value merged( Json::arrayValue );
    std::set<std::string> itemRoles;
    if ( item.isMember( "children" ) && item["children"].isArray() )
    {
      for ( const auto &child : item["children"] )
      {
        if ( child.isObject() && child.isMember( "role" ) && child["role"].isString() )
        {
          itemRoles.insert( child["role"].asString() );
          merged.append( child );
        }
      }
    }
    for ( const auto &child : descriptor["children"] )
    {
      if ( child.isObject() && child.isMember( "role" ) && child["role"].isString() &&
           !itemRoles.count( child["role"].asString() ) )
        merged.append( child );
    }
    item["children"] = merged;
  }
  return true;
}

// ---------------------------------------------------------------------------
// ComponentRegistry
// ---------------------------------------------------------------------------

ComponentRegistry::ComponentRegistry() = default;

ComponentRegistry &ComponentRegistry::instance()
{
  static ComponentRegistry registry;
  return registry;
}

void ComponentRegistry::setDirectory( const QString &dir )
{
  QMutexLocker lock( &mMutex );
  mDirectory = dir;
  mLoaded = false;
}

QString ComponentRegistry::directory() const
{
  QMutexLocker lock( &mMutex );
  return mDirectory;
}

bool loadCartographyDirectory( const QString &dir, Json::Value &out, QStringList *problems )
{
  QDir componentsDir( dir );
  if ( !componentsDir.exists() )
  {
    if ( problems )
      *problems << QStringLiteral( "directory does not exist: %1" ).arg( dir );
    return false;
  }
  const QFileInfoList entries =
    componentsDir.entryInfoList( QStringList() << QStringLiteral( "*.json" ), QDir::Files );
  for ( const QFileInfo &entry : entries )
  {
    Json::Value descriptor;
    QString parseError;
    if ( !parseJsonFile( entry.absoluteFilePath(), &descriptor, &parseError ) )
    {
      // F-S-agent-cartography-05-02 (#2163): a broken file used to be
      // dropped silently, so lint_catalog reported a corrupt template
      // directory as clean. Report per file, like the component loader.
      if ( problems )
        *problems << QStringLiteral( "%1: %2" ).arg( entry.fileName(), parseError );
      continue;
    }
    if ( !descriptor.isObject() || !descriptor.isMember( "id" ) ||
         !descriptor["id"].isString() || descriptor["id"].asString().empty() )
    {
      if ( problems )
        *problems << QStringLiteral( "%1: missing string id" ).arg( entry.fileName() );
      continue;
    }
    out[descriptor["id"].asString()] = descriptor;
  }
  return true;
}

void ComponentRegistry::ensureLoadedLocked() const
{
  if ( mLoaded )
    return;
  mLoaded = true;
  mComponents.clear();
  mLoadProblems.clear();

  QString base = mDirectory;
  if ( base.isEmpty() )
    base = defaultComponentsDir();
  // Directory layout: <base>/components/*.json; tolerate <base> itself.
  QDir dir( base );
  const QString componentsPath =
    dir.exists( QStringLiteral( "components" ) ) ? dir.filePath( QStringLiteral( "components" ) )
                                                 : base;
  Json::Value loaded( Json::objectValue );
  const QFileInfoList entries =
    QDir( componentsPath ).entryInfoList( QStringList() << QStringLiteral( "*.json" ), QDir::Files );
  for ( const QFileInfo &entry : entries )
  {
    Json::Value doc;
    QString parseError;
    if ( !parseJsonFile( entry.absoluteFilePath(), &doc, &parseError ) )
    {
      mLoadProblems << parseError;
      continue;
    }
    const auto problems = validateComponent( doc, knownCategories() );
    if ( doc.isObject() && doc["id"].isString() && problems.empty() )
      mComponents.insert( QString::fromStdString( doc["id"].asString() ), doc );
    else
      mLoadProblems << QString::fromStdString( entry.fileName().toStdString() + ": " +
                                               ( problems.empty() ? "missing id"
                                                                  : problems.front() ) );
  }

  if ( mComponents.isEmpty() )
  {
    const Json::Value fallback = embeddedComponents();
    for ( const auto &component : fallback )
    {
      if ( component.isObject() && component["id"].isString() )
        mComponents.insert( QString::fromStdString( component["id"].asString() ), component );
    }
    return;
  }
}

Json::Value ComponentRegistry::components() const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  Json::Value list( Json::arrayValue );
  for ( auto it = mComponents.constBegin(); it != mComponents.constEnd(); ++it )
    list.append( it.value() );
  return list;
}

Json::Value ComponentRegistry::byCategory( const QString &category ) const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  Json::Value list( Json::arrayValue );
  for ( auto it = mComponents.constBegin(); it != mComponents.constEnd(); ++it )
  {
    if ( category.isEmpty() ||
         ( it.value().isMember( "category" ) &&
           it.value()["category"].asString() == category.toStdString() ) )
      list.append( it.value() );
  }
  return list;
}

Json::Value ComponentRegistry::find( const QString &id ) const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  return mComponents.value( id, Json::Value() );
}

bool ComponentRegistry::registerComponent( Json::Value descriptor, QString *error )
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  const auto problems = validateComponent( descriptor, knownCategories() );
  if ( !problems.empty() )
  {
    if ( error )
      *error = QString::fromStdString( problems.front() );
    return false;
  }
  mComponents.insert( QString::fromStdString( descriptor["id"].asString() ), std::move( descriptor ) );
  return true;
}

QStringList ComponentRegistry::loadProblems() const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  return mLoadProblems;
}

void ComponentRegistry::reload()
{
  QMutexLocker lock( &mMutex );
  mLoaded = false;
}

// ---------------------------------------------------------------------------
// TemplateRegistry
// ---------------------------------------------------------------------------

/// Resolves one template's `extends` chain against the raw descriptor table.
/// Platform 7.0: `extends` may be a string (legacy single parent) or an
/// ordered array of parents (later parents override earlier ones; the child
/// overrides all), `facets` merge (tasks union, scalars child-wins),
/// `variants` merge by variant id, and the resolved descriptor stamps an
/// `inheritance` provenance block. Cycles are diagnosed explicitly.
Json::Value resolveTemplateChain( const Json::Value &raw, const QString &id, QString *problem,
                                  int depth = 0, std::vector<std::string> *path = nullptr );

TemplateRegistry::TemplateRegistry() = default;

TemplateRegistry &TemplateRegistry::instance()
{
  static TemplateRegistry registry;
  return registry;
}

void TemplateRegistry::setDirectory( const QString &dir )
{
  QMutexLocker lock( &mMutex );
  mDirectory = dir;
  mLoaded = false;
}

QString TemplateRegistry::directory() const
{
  QMutexLocker lock( &mMutex );
  return mDirectory;
}

void TemplateRegistry::ensureLoadedLocked() const
{
  if ( mLoaded )
    return;
  mLoaded = true;
  mTemplates.clear();
  mLoadProblems.clear();

  QString base = mDirectory;
  if ( base.isEmpty() )
    base = defaultComponentsDir();
  QDir dir( base );
  const QString templatesPath =
    dir.exists( QStringLiteral( "templates" ) ) ? dir.filePath( QStringLiteral( "templates" ) ) : base;
  Json::Value loaded( Json::objectValue );
  loadCartographyDirectory( templatesPath, loaded, &mLoadProblems );
  if ( loaded.empty() )
  {
    for ( const auto &tmpl : embeddedTemplates() )
      if ( tmpl.isObject() && tmpl["id"].isString() )
        mTemplates.insert( QString::fromStdString( tmpl["id"].asString() ), tmpl );
    return;
  }
  // Resolve `extends` chains deterministically (Design System 4.0): the
  // resolved descriptor merges the parent chain beneath the child.
  for ( const auto &key : loaded.getMemberNames() )
  {
    const QString qkey = QString::fromStdString( key );
    const Json::Value &descriptor = loaded[key];
    if ( descriptor.isMember( "title" ) && !descriptor["title"].isString() )
    {
      mLoadProblems << QStringLiteral( "%1: title must be a string" ).arg( qkey );
      continue;
    }
    QString problem;
    const Json::Value resolved = resolveTemplateChain( loaded, qkey, &problem );
    if ( resolved.isNull() || !problem.isEmpty() )
      mLoadProblems << QStringLiteral( "%1: %2" ).arg( qkey, problem );
    if ( !resolved.isNull() )
    {
      // Platform 6.0: closed facet vocabularies fail loudly at load — a
      // typo'd medium/task would otherwise silently never match in search.
      // The template still loads (facets are advisory knowledge); the
      // problem surfaces through loadProblems() like every other registry.
      for ( const auto &facetProblem : validateTemplateFacets( resolved ) )
        mLoadProblems << QString::fromStdString( facetProblem );
      // Production 11.0: normalize every loaded descriptor to the current
      // governance schema (v1 catalogs migrate at load; problems surface
      // through loadProblems()) and validate the governance surface.
      std::vector<std::string> governanceProblems;
      Json::Value governed =
        upgradeTemplateDescriptor( resolved, &governanceProblems );
      if ( governed.isNull() )
        governed = resolved;
      for ( const auto &governanceProblem : governanceProblems )
        mLoadProblems << QString::fromStdString( governanceProblem );
      for ( const auto &governanceProblem : validateTemplateGovernance( governed ) )
        mLoadProblems << QString::fromStdString( governanceProblem );
      mTemplates.insert( qkey, governed.isNull() ? resolved : governed );
    }
  }
}

/// The declared parent ids of a template: `extends` string (legacy) or
/// ordered array (Platform 7.0). Empty when the template is a root.
std::vector<std::string> templateParentIds( const Json::Value &self, std::string *problem )
{
  std::vector<std::string> parents;
  if ( !self.isMember( "extends" ) )
    return parents;
  const Json::Value &extends = self["extends"];
  if ( extends.isString() )
  {
    if ( !extends.asString().empty() )
      parents.push_back( extends.asString() );
  }
  else if ( extends.isArray() )
  {
    for ( const auto &entry : extends )
    {
      if ( !entry.isString() || entry.asString().empty() )
      {
        if ( problem )
          *problem = "extends array entries must be non-empty strings";
        return {};
      }
      parents.push_back( entry.asString() );
    }
  }
  else
  {
    if ( problem )
      *problem = "extends must be a string or an array of strings";
    return {};
  }
  return parents;
}

/// Platform 7.0 facets merge: `tasks` union (accumulated first, duplicates
/// dropped), scalar facets (medium/purpose) only when the layer declares
/// them. Inheritance must ADD information, not replace it wholesale (the
/// 6.0 wholesale replace was an accepted-P3 defect).
void mergeTemplateFacets( Json::Value &accumulator, const Json::Value &layer )
{
  if ( !layer.isObject() || !layer.isMember( "facets" ) || !layer["facets"].isObject() )
    return;
  if ( !accumulator.isMember( "facets" ) || !accumulator["facets"].isObject() )
    accumulator["facets"] = Json::Value( Json::objectValue );
  Json::Value merged = accumulator["facets"];
  const Json::Value &incoming = layer["facets"];
  if ( incoming.isMember( "tasks" ) && incoming["tasks"].isArray() )
  {
    Json::Value tasks( Json::arrayValue );
    std::set<std::string> seen;
    const Json::Value empty( Json::arrayValue );
    const Json::Value &existing = merged.isMember( "tasks" ) && merged["tasks"].isArray()
                                    ? merged["tasks"]
                                    : empty;
    for ( const auto &task : existing )
      if ( task.isString() && seen.insert( task.asString() ).second )
        tasks.append( task );
    for ( const auto &task : incoming["tasks"] )
      if ( task.isString() && seen.insert( task.asString() ).second )
        tasks.append( task );
    merged["tasks"] = tasks;
  }
  for ( const char *scalar : { "medium", "purpose" } )
    if ( incoming.isMember( scalar ) )
      merged[scalar] = incoming[scalar];
  accumulator["facets"] = merged;
}

/// Platform 7.0 variants merge by variant id: parent variants are inherited,
/// same-id variants merge (layer fields win per field, arrays replace).
void mergeTemplateVariants( Json::Value &accumulator, const Json::Value &layer )
{
  if ( !layer.isObject() || !layer.isMember( "variants" ) || !layer["variants"].isArray() )
    return;
  if ( !accumulator.isMember( "variants" ) || !accumulator["variants"].isArray() )
    accumulator["variants"] = Json::Value( Json::arrayValue );
  for ( const auto &incoming : layer["variants"] )
  {
    if ( !incoming.isObject() || !incoming.isMember( "id" ) || !incoming["id"].isString() )
      continue;
    const std::string vid = incoming["id"].asString();
    Json::Value *existing = nullptr;
    for ( auto &variant : accumulator["variants"] )
      if ( variant.isObject() && variant.isMember( "id" ) && variant["id"].isString() &&
           variant["id"].asString() == vid )
        existing = &variant;
    if ( existing )
      *existing = mergeTokenValues( *existing, incoming );
    else
      accumulator["variants"].append( incoming );
  }
}

/// Records one top-level provenance entry: key -> contributing template ids.
void stampProvenance( Json::Value &merged, const char *key, const std::string &sourceId )
{
  if ( !merged.isMember( "inheritance" ) || !merged["inheritance"].isObject() )
    merged["inheritance"] = Json::Value( Json::objectValue );
  Json::Value inheritance = merged["inheritance"];
  if ( !inheritance.isMember( "sources" ) || !inheritance["sources"].isObject() )
    inheritance["sources"] = Json::Value( Json::objectValue );
  Json::Value sources = inheritance["sources"];
  Json::Value ids = sources.isMember( key ) && sources[key].isArray()
                      ? sources[key]
                      : Json::Value( Json::arrayValue );
  bool present = false;
  for ( const auto &entry : ids )
    present = present || ( entry.isString() && entry.asString() == sourceId );
  if ( !present )
    ids.append( sourceId );
  sources[key] = ids;
  inheritance["sources"] = sources;
  merged["inheritance"] = inheritance;
}

/// Merges one inheritance layer over the accumulator with the documented
/// per-key policy (Platform 7.0): slots by role, list-valued knowledge
/// concatenated with dedupe, style deep-merged, facets/variants merged,
/// everything else replaced by the layer when declared.
void mergeTemplateLayer( Json::Value &accumulator, const Json::Value &layer,
                         const std::string &sourceId )
{
  for ( const auto &key : layer.getMemberNames() )
  {
    if ( key == "extends" || key == "id" || key == "inheritance" )
      continue;
    if ( key == "slots" || key == "required_slots" )
    {
      // Merge by role: inherited slots provide defaults; layer slots with
      // the same role replace them entirely. Mixed-vocabulary chains
      // (v1 required_slots parent, v2 slots child) are normalized.
      const char *baseKey = accumulator.isMember( "slots" ) && accumulator["slots"].isArray()
                              ? "slots"
                              : ( accumulator.isMember( "required_slots" ) &&
                                      accumulator["required_slots"].isArray()
                                    ? "required_slots"
                                    : nullptr );
      const Json::Value &baseSlots =
        baseKey ? accumulator[baseKey] : Json::Value( Json::arrayValue );
      Json::Value combined( Json::arrayValue );
      std::set<std::string> layerRoles;
      for ( const auto &slot : layer[key] )
        if ( slot.isObject() && slot.isMember( "role" ) )
          layerRoles.insert( slot["role"].asString() );
      for ( const auto &slot : baseSlots )
        if ( slot.isObject() && slot.isMember( "role" ) &&
             !layerRoles.count( slot["role"].asString() ) )
          combined.append( slot );
      for ( const auto &slot : layer[key] )
        combined.append( slot );
      accumulator[key] = combined;
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
    else if ( key == "recommended_components" || key == "suitable_tasks" )
    {
      Json::Value combined( Json::arrayValue );
      std::set<std::string> seen;
      const Json::Value &baseList = accumulator.isMember( key ) && accumulator[key].isArray()
                                      ? accumulator[key]
                                      : Json::Value( Json::arrayValue );
      for ( const auto &entry : baseList )
      {
        const std::string identity = entry.isString() ? entry.asString()
                                                      : entry.get( "id", "" ).asString();
        if ( seen.insert( identity ).second )
          combined.append( entry );
      }
      for ( const auto &entry : layer[key] )
      {
        const std::string identity = entry.isString() ? entry.asString()
                                                      : entry.get( "id", "" ).asString();
        if ( seen.insert( identity ).second )
          combined.append( entry );
      }
      accumulator[key] = combined;
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
    else if ( key == "style" )
    {
      accumulator[key] = mergeTokenValues(
        accumulator.get( "style", Json::Value( Json::objectValue ) ),
        layer[key].isObject() ? layer[key] : Json::Value( Json::objectValue ) );
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
    else if ( key == "facets" )
    {
      mergeTemplateFacets( accumulator, layer );
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
    else if ( key == "variants" )
    {
      mergeTemplateVariants( accumulator, layer );
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
    else if ( !accumulator.isMember( key ) || accumulator[key] != layer[key] )
    {
      // Only a layer that actually contributes (adds or changes the value)
      // earns provenance — inherited keys carried by a resolved parent do
      // not count as that parent's contribution.
      accumulator[key] = layer[key];
      stampProvenance( accumulator, key.c_str(), sourceId );
    }
  }
}

Json::Value resolveTemplateChain( const Json::Value &raw, const QString &id, QString *problem,
                                  int depth, std::vector<std::string> *path )
{
  const std::string key = id.toStdString();
  if ( path && std::find( path->begin(), path->end(), key ) != path->end() )
  {
    std::string cycle;
    for ( const std::string &node : *path )
      cycle += ( cycle.empty() ? "" : " -> " ) + node;
    cycle += " -> " + key;
    if ( problem )
      *problem = QStringLiteral( "extends cycle: %1" ).arg( QString::fromStdString( cycle ) );
    return Json::Value();
  }
  if ( depth > 8 )
  {
    if ( problem )
      *problem = QStringLiteral( "extends chain too deep (cycle?)" );
    return Json::Value();
  }
  if ( !raw.isMember( key ) )
  {
    if ( problem )
      *problem = QStringLiteral( "unknown template '%1'" ).arg( id );
    return Json::Value();
  }
  const Json::Value &self = raw[key];
  if ( !self.isObject() )
  {
    if ( problem )
      *problem = QStringLiteral( "template '%1' is not an object" ).arg( id );
    return Json::Value();
  }
  if ( self.isMember( "title" ) && !self["title"].isString() )
  {
    if ( problem )
      *problem = QStringLiteral( "template '%1' title must be a string" ).arg( id );
    return Json::Value();
  }
  std::string parentProblem;
  const std::vector<std::string> parents = templateParentIds( self, &parentProblem );
  if ( !parentProblem.empty() )
  {
    if ( problem )
      *problem = QString::fromStdString( key + ": " + parentProblem );
    return Json::Value();
  }
  if ( parents.empty() )
  {
    // Return an owned copy of the raw-table entry: the merge fold below may
    // mutate the accumulator, and handing out a reference (or an aliased
    // copy) into the raw table would couple resolutions through shared
    // state. Explicit payload copy = independent storage by construction.
    Json::Value copy;
    copy.copyPayload( self );
    return copy;
  }

  std::vector<std::string> localPath;
  if ( path )
    localPath = *path;
  localPath.push_back( key );

  // Fold the parents left-to-right: later parents override earlier ones,
  // the child overrides all. Each parent is itself resolved through its
  // own chain, with cycle detection over the active path.
  Json::Value merged;
  std::vector<std::string> parentsApplied;
  for ( const std::string &parentId : parents )
  {
    if ( parentId == key )
    {
      if ( problem )
        *problem = QStringLiteral( "template '%1' extends itself" ).arg( id );
      return Json::Value();
    }
    const Json::Value parentResolved =
      resolveTemplateChain( raw, QString::fromStdString( parentId ), problem, depth + 1,
                            &localPath );
    if ( parentResolved.isNull() )
      return Json::Value();
    if ( merged.isNull() )
      merged = parentResolved;
    else
      mergeTemplateLayer( merged, parentResolved, parentId );
    parentsApplied.push_back( parentId );
  }

  // The child layer wins over every parent. mergeTemplateLayer skips the
  // `id` key (parents may not change identity), so stamp the resolved
  // descriptor's identity back to the requested template explicitly —
  // otherwise every child would carry its first parent's id (and the
  // extends-self validation would misfire).
  mergeTemplateLayer( merged, self, key );
  merged["id"] = key;
  if ( parentsApplied.size() == 1 )
    merged["extends"] = parentsApplied[0];
  else
  {
    Json::Value parentsArr( Json::arrayValue );
    for ( const std::string &parentId : parentsApplied )
      parentsArr.append( parentId );
    merged["extends"] = parentsArr;
  }
  // Stamp the linearized parents for the gallery + debugging.
  if ( !merged.isMember( "inheritance" ) || !merged["inheritance"].isObject() )
    merged["inheritance"] = Json::Value( Json::objectValue );
  Json::Value inheritance = merged["inheritance"];
  Json::Value parentsArr( Json::arrayValue );
  for ( const std::string &parentId : parentsApplied )
    parentsArr.append( parentId );
  inheritance["parents"] = parentsArr;
  merged["inheritance"] = inheritance;
  return merged;
}

Json::Value TemplateRegistry::templates() const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  Json::Value list( Json::arrayValue );
  for ( auto it = mTemplates.constBegin(); it != mTemplates.constEnd(); ++it )
    list.append( it.value() );
  return list;
}

Json::Value TemplateRegistry::find( const QString &id ) const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  return mTemplates.value( id, Json::Value() );
}

bool TemplateRegistry::registerTemplate( Json::Value descriptor, QString *error )
{
  if ( !descriptor.isObject() || !descriptor.isMember( "id" ) )
  {
    if ( error )
      *error = QStringLiteral( "template needs an id" );
    return false;
  }
  const bool hasSlots = ( descriptor.isMember( "slots" ) && descriptor["slots"].isArray() ) ||
                        ( descriptor.isMember( "required_slots" ) &&
                          descriptor["required_slots"].isArray() );
  if ( !hasSlots )
  {
    if ( error )
      *error = QStringLiteral( "template needs slots (or required_slots)" );
    return false;
  }
  for ( const auto &facetProblem : validateTemplateFacets( descriptor ) )
  {
    if ( error )
      *error = QString::fromStdString( facetProblem );
    return false;
  }
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked(); // a pre-load registration must survive the lazy load
  // Programmatic templates are stored as provided (no extends resolution —
  // only the disk catalog resolves inheritance).
  mTemplates.insert( QString::fromStdString( descriptor["id"].asString() ), std::move( descriptor ) );
  return true;
}

QStringList TemplateRegistry::loadProblems() const
{
  QMutexLocker lock( &mMutex );
  ensureLoadedLocked();
  return mLoadProblems;
}

void TemplateRegistry::reload()
{
  QMutexLocker lock( &mMutex );
  mLoaded = false;
}

// ---------------------------------------------------------------------------
// Platform 6.0 (Milestone D): semantic template taxonomy
// ---------------------------------------------------------------------------

namespace {

const char *const kTemplateTasks[] = {
  "classification", "change", "sar", "vegetation", "agriculture", "water",
  "disaster", "terrain", "time-series", "accuracy", "publication", "uncertainty",
};
const char *const kTemplateMediums[] = { "screen", "a4", "a3", "a0", "report", "atlas" };
const char *const kTemplatePurposes[] = { "exploration", "analysis", "operational",
                                          "scientific", "presentation" };

bool inVocabulary( const char *const *vocabulary, int count, const std::string &value )
{
  for ( int i = 0; i < count; ++i )
    if ( value == vocabulary[i] )
      return true;
  return false;
}

} // namespace

bool isTemplateTask( const std::string &task )
{
  return inVocabulary( kTemplateTasks, 12, task );
}

bool isTemplateMedium( const std::string &medium )
{
  return inVocabulary( kTemplateMediums, 6, medium );
}

bool isTemplatePurpose( const std::string &purpose )
{
  return inVocabulary( kTemplatePurposes, 5, purpose );
}

std::vector<std::string> validateTemplateFacets( const Json::Value &descriptor )
{
  std::vector<std::string> problems;
  if ( !descriptor.isObject() )
    return { "template must be an object" };
  const std::string id = descriptor.isMember( "id" ) && descriptor["id"].isString()
                           ? descriptor["id"].asString()
                           : "";
  if ( descriptor.isMember( "facets" ) )
  {
    const Json::Value &facets = descriptor["facets"];
    if ( !facets.isObject() )
    {
      problems.push_back( id + ": facets must be an object" );
    }
    else
    {
      if ( facets.isMember( "tasks" ) )
      {
        if ( !facets["tasks"].isArray() )
          problems.push_back( id + ": facets.tasks must be an array" );
        else
          for ( const auto &task : facets["tasks"] )
            if ( !task.isString() || !isTemplateTask( task.asString() ) )
              problems.push_back( id + ": unknown task facet '" +
                                  ( task.isString() ? task.asString() : "(non-string)" ) + "'" );
      }
      if ( facets.isMember( "medium" ) &&
           ( !facets["medium"].isString() || !isTemplateMedium( facets["medium"].asString() ) ) )
        problems.push_back( id + ": facets.medium must be one of screen|a4|a3|a0|report|atlas" );
      if ( facets.isMember( "purpose" ) &&
           ( !facets["purpose"].isString() || !isTemplatePurpose( facets["purpose"].asString() ) ) )
        problems.push_back( id + ": facets.purpose must be one of exploration|analysis|"
                                  "operational|scientific|presentation" );
    }
  }
  // Platform 7.0: `extends` may be a string (legacy single parent) or an
  // ordered array of parents. Shape errors fail loudly at load; cycles and
  // unknown parents are diagnosed during chain resolution.
  if ( descriptor.isMember( "extends" ) )
  {
    const Json::Value &extends = descriptor["extends"];
    if ( extends.isString() )
    {
      if ( extends.asString().empty() )
        problems.push_back( id + ": extends must not be empty" );
      else if ( extends.asString() == id )
        problems.push_back( id + ": template extends itself" );
    }
    else if ( extends.isArray() )
    {
      int index = 0;
      for ( const auto &entry : extends )
      {
        const std::string where = id + ": extends[" + std::to_string( index++ ) + "]";
        if ( !entry.isString() || entry.asString().empty() )
          problems.push_back( where + " must be a non-empty string" );
        else if ( entry.asString() == id )
          problems.push_back( where + ": template extends itself" );
      }
    }
    else
      problems.push_back( id + ": extends must be a string or an array of strings" );
  }
  // Controlled parameterized variants: page-size/medium alternatives declared
  // in ONE file instead of near-duplicate copies (Platform 6.0).
  if ( descriptor.isMember( "variants" ) )
  {
    if ( !descriptor["variants"].isArray() )
    {
      problems.push_back( id + ": variants must be an array" );
    }
    else
    {
      std::set<std::string> variantIds;
      int index = 0;
      for ( const auto &variant : descriptor["variants"] )
      {
        const std::string where = id + ": variants[" + std::to_string( index++ ) + "]";
        if ( !variant.isObject() )
        {
          problems.push_back( where + " must be an object" );
          continue;
        }
        if ( !variant.isMember( "id" ) || !variant["id"].isString() ||
             variant["id"].asString().empty() )
          problems.push_back( where + " needs a string id" );
        else if ( !variantIds.insert( variant["id"].asString() ).second )
          problems.push_back( id + ": duplicate variant id '" + variant["id"].asString() + "'" );
        if ( variant.isMember( "page" ) )
        {
          const Json::Value &page = variant["page"];
          if ( !page.isObject() || !page.isMember( "width_mm" ) || !page["width_mm"].isNumeric() ||
               !page.isMember( "height_mm" ) || !page["height_mm"].isNumeric() ||
               page["width_mm"].asDouble() <= 0 || page["height_mm"].asDouble() <= 0 )
            problems.push_back( where + ".page needs positive width_mm/height_mm" );
        }
        if ( variant.isMember( "description" ) && !variant["description"].isString() )
          problems.push_back( where + ".description must be a string" );
      }
    }
  }
  return problems;
}

/// Byte-budget truncation that never slices a multibyte UTF-8 sequence:
/// the budgeted end backs off to the last complete codepoint boundary, so
/// summaries/diffs never carry invalid UTF-8 into tool JSON.
std::string utf8SafeTruncate( const std::string &text, size_t maxBytes )
{
  if ( text.size() <= maxBytes )
    return text;
  size_t end = 0;
  size_t i = 0;
  while ( i < text.size() )
  {
    const unsigned char lead = static_cast<unsigned char>( text[i] );
    const size_t len = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    if ( i + len > maxBytes )
      break;
    i += len;
    end = i;
  }
  return text.substr( 0, end );
}

Json::Value compactTemplateSummary( const Json::Value &descriptor )
{
  Json::Value out( Json::objectValue );
  out["id"] = descriptor.get( "id", "" );
  std::string description = descriptor.isMember( "description" ) && descriptor["description"].isString()
                              ? descriptor["description"].asString()
                              : std::string();
  if ( description.size() > 160 )
    description = utf8SafeTruncate( description, 157 ) + "...";
  out["description"] = description;
  if ( descriptor.isMember( "page" ) && descriptor["page"].isObject() )
  {
    Json::Value page( Json::objectValue );
    page["width_mm"] = descriptor["page"]["width_mm"];
    page["height_mm"] = descriptor["page"]["height_mm"];
    out["page"] = page;
  }
  const Json::Value emptyObject = Json::Value( Json::objectValue );
  const Json::Value &facets = descriptor.isMember( "facets" ) ? descriptor["facets"] : emptyObject;
  if ( facets.isObject() )
  {
    if ( facets.isMember( "tasks" ) )
      out["tasks"] = facets["tasks"];
    if ( facets.isMember( "medium" ) )
      out["medium"] = facets["medium"];
    if ( facets.isMember( "purpose" ) )
      out["purpose"] = facets["purpose"];
  }
  const Json::Value emptyArray = Json::Value( Json::arrayValue );
  const Json::Value &slotList = descriptor.isMember( "slots" ) && descriptor["slots"].isArray()
                                  ? descriptor["slots"]
                                  : ( descriptor.isMember( "required_slots" ) &&
                                          descriptor["required_slots"].isArray()
                                        ? descriptor["required_slots"]
                                        : emptyArray );
  if ( slotList.isArray() )
  {
    Json::Value roles( Json::arrayValue );
    for ( const auto &slot : slotList )
      if ( slot.isObject() && slot.isMember( "role" ) )
        roles.append( slot["role"] );
    out["slot_roles"] = roles;
  }
  return out;
}

Json::Value searchTemplates( const Json::Value &templates, const TemplateQuery &query )
{
  struct Hit
  {
      Json::Value summary;
      int score = 0;
      Json::Value reasons;
  };
  std::vector<Hit> hits;
  const std::string lowerKeyword = [&query]() {
    std::string out = query.keyword;
    std::transform( out.begin(), out.end(), out.begin(),
                    []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
    return out;
  }();

  int total = 0;
  if ( templates.isArray() )
  {
    for ( const auto &tmpl : templates )
    {
      if ( !tmpl.isObject() )
        continue;
      Json::Value reasons( Json::arrayValue );
      int score = 0;
      const Json::Value emptyObject = Json::Value( Json::objectValue );
      const Json::Value &facets = tmpl.isMember( "facets" ) ? tmpl["facets"] : emptyObject;
      const bool hasFacets = facets.isObject() && !facets.empty();

      if ( !query.task.empty() )
      {
        bool matched = false;
        if ( facets.isObject() && facets.isMember( "tasks" ) && facets["tasks"].isArray() )
          for ( const auto &task : facets["tasks"] )
            if ( task.isString() && task.asString() == query.task )
              matched = true;
        // Facets are the deliberately coarse closed taxonomy. `suitable_tasks`
        // is the template-authored detailed vocabulary used by solutions;
        // exact matches there are task hits too, without widening the closed
        // facet vocabulary to every domain-specific noun.
        if ( !matched && tmpl.isMember( "suitable_tasks" ) && tmpl["suitable_tasks"].isArray() )
          for ( const auto &task : tmpl["suitable_tasks"] )
            if ( task.isString() && task.asString() == query.task )
              matched = true;
        if ( !matched )
          continue;
        ++score;
        reasons.append( "task:" + query.task );
      }
      if ( !query.medium.empty() )
      {
        const std::string medium = facets.isObject() && facets.isMember( "medium" ) &&
                                             facets["medium"].isString()
                                       ? facets["medium"].asString()
                                       : std::string();
        if ( medium != query.medium )
          continue;
        ++score;
        reasons.append( "medium:" + query.medium );
      }
      if ( !query.purpose.empty() )
      {
        const std::string purpose = facets.isObject() && facets.isMember( "purpose" ) &&
                                              facets["purpose"].isString()
                                      ? facets["purpose"].asString()
                                      : std::string();
        if ( purpose != query.purpose )
          continue;
        ++score;
        reasons.append( "purpose:" + query.purpose );
      }
      if ( !lowerKeyword.empty() )
      {
        const std::string id = tmpl.get( "id", "" ).asString();
        std::string description = tmpl.isMember( "description" ) && tmpl["description"].isString()
                                    ? tmpl["description"].asString()
                                    : std::string();
        std::transform( description.begin(), description.end(), description.begin(),
                        []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
        std::string lowerId = id;
        std::transform( lowerId.begin(), lowerId.end(), lowerId.begin(),
                        []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
        const size_t inId = lowerId.find( lowerKeyword );
        const size_t inDescription = description.find( lowerKeyword );
        if ( inId == std::string::npos && inDescription == std::string::npos )
          continue;
        ++score;
        reasons.append( inId != std::string::npos ? "keyword:id" : "keyword:description" );
      }

      // Legacy documents without facets never win over facet-complete ones
      // when both match — taxonomy adoption is rewarded, not forced.
      if ( !hasFacets )
        score -= 1;

      Hit hit;
      hit.summary = compactTemplateSummary( tmpl );
      hit.score = score;
      hit.reasons = reasons;
      hits.push_back( std::move( hit ) );
      ++total;
    }
  }

  // Deterministic order: score descending, then id ascending.
  std::stable_sort( hits.begin(), hits.end(),
                    []( const Hit &a, const Hit &b ) {
                      if ( a.score != b.score )
                        return a.score > b.score;
                      return a.summary.get( "id", "" ).asString() <
                             b.summary.get( "id", "" ).asString();
                    } );

  const int pageSize = std::max( 1, std::min( 50, query.pageSize ) );
  const int page = std::max( 0, query.page );
  // page is only clamped at 0; page*pageSize in int overflows once
  // page > INT_MAX/pageSize and would wrap to a negative subscript.
  const std::int64_t begin64 =
    static_cast<std::int64_t>( page ) * static_cast<std::int64_t>( pageSize );
  const std::int64_t hitCount = static_cast<std::int64_t>( hits.size() );
  Json::Value items( Json::arrayValue );
  if ( begin64 >= 0 && begin64 <= hitCount )
  {
    const std::int64_t end64 =
      std::min( hitCount, begin64 + static_cast<std::int64_t>( pageSize ) );
    for ( std::int64_t i = begin64; i < end64; ++i )
    {
      const size_t at = static_cast<size_t>( i );
      Json::Value entry = hits[at].summary;
      Json::Value match( Json::objectValue );
      match["score"] = hits[at].score;
      match["reasons"] = hits[at].reasons;
      entry["match"] = match;
      items.append( entry );
    }
  }
  Json::Value out( Json::objectValue );
  out["items"] = items;
  out["total"] = total;
  out["page"] = page;
  out["page_size"] = pageSize;
  const std::int64_t nextCursor = begin64 + static_cast<std::int64_t>( pageSize );
  const bool hasNext = begin64 >= 0 && begin64 <= hitCount &&
                       nextCursor < static_cast<std::int64_t>( total );
  if ( hasNext )
  {
    const std::int64_t next = static_cast<std::int64_t>( page ) + 1;
    if ( next <= static_cast<std::int64_t>( std::numeric_limits<int>::max() ) )
      out["next_page"] = static_cast<int>( next );
    else
      out["next_page"] = static_cast<Json::Int64>( next );
  }
  else
  {
    out["next_page"] = Json::Value();
  }
  return out;
}

Json::Value TemplateRegistry::search( const TemplateQuery &query ) const
{
  return searchTemplates( templates(), query );
}

// ---------------------------------------------------------------------------
// Catalog index (Design System 4.0): generated machine index behind the
// gallery docs and the docs-drift test.
// ---------------------------------------------------------------------------

Json::Value buildCatalogIndex()
{
  Json::Value out( Json::objectValue );
  out["kind"] = "cartography_catalog_index";
  out["index_version"] = 1;

  Json::Value tokens( Json::arrayValue );
  for ( const auto &set : TokenSetRegistry::instance().tokenSets() )
  {
    Json::Value entry( Json::objectValue );
    entry["id"] = set["id"];
    entry["version"] = set["version"];
    entry["description"] = set["description"];
    if ( set.isMember( "variants" ) && set["variants"].isObject() )
    {
      Json::Value mediums( Json::arrayValue );
      mediums.append( "print" ); // print is always resolvable (base document)
      for ( const auto &medium : set["variants"].getMemberNames() )
        if ( medium != "print" )
          mediums.append( medium );
      entry["mediums"] = mediums;
    }
    tokens.append( entry );
  }
  out["token_sets"] = tokens;

  Json::Value components( Json::arrayValue );
  for ( const auto &descriptor : ComponentRegistry::instance().components() )
  {
    Json::Value entry( Json::objectValue );
    entry["id"] = descriptor["id"];
    entry["version"] = descriptor.get( "version", 1 );
    entry["category"] = descriptor["category"];
    entry["description"] = descriptor["description"];
    if ( descriptor.isMember( "semantic_roles" ) )
      entry["semantic_roles"] = descriptor["semantic_roles"];
    if ( descriptor.isMember( "variants" ) )
    {
      Json::Value variants( Json::arrayValue );
      for ( const auto &variant : descriptor["variants"] )
        variants.append( variant["id"] );
      entry["variants"] = variants;
    }
    if ( descriptor.isMember( "compatibility" ) )
      entry["compatibility"] = descriptor["compatibility"];
    components.append( entry );
  }
  out["components"] = components;

  Json::Value templates( Json::arrayValue );
  for ( const auto &tmpl : TemplateRegistry::instance().templates() )
  {
    Json::Value entry( Json::objectValue );
    entry["id"] = tmpl["id"];
    entry["description"] = tmpl["description"];
    if ( tmpl.isMember( "extends" ) )
      entry["extends"] = tmpl["extends"];
    if ( tmpl.isMember( "product_type" ) )
      entry["product_type"] = tmpl["product_type"];
    if ( tmpl.isMember( "page" ) )
    {
      Json::Value page( Json::objectValue );
      page["width_mm"] = tmpl["page"]["width_mm"];
      page["height_mm"] = tmpl["page"]["height_mm"];
      entry["page"] = page;
    }
    if ( tmpl.isMember( "style" ) && tmpl["style"].isObject() )
      entry["style"] = tmpl["style"];
    if ( tmpl.isMember( "suitable_tasks" ) )
      entry["suitable_tasks"] = tmpl["suitable_tasks"];
    // Platform 6.0: facets ride in the machine index so search consumers can
    // rank without loading every descriptor.
    if ( tmpl.isMember( "facets" ) )
      entry["facets"] = tmpl["facets"];
    const Json::Value &slotList = tmpl.isMember( "slots" ) && tmpl["slots"].isArray()
                                    ? tmpl["slots"]
                                    : tmpl["required_slots"];
    if ( slotList.isArray() )
    {
      Json::Value roles( Json::arrayValue );
      for ( const auto &slot : slotList )
        if ( slot.isObject() && slot.isMember( "role" ) )
          roles.append( slot["role"] );
      entry["slot_roles"] = roles;
    }
    templates.append( entry );
  }
  out["templates"] = templates;

  // Platform 5.0: style specs and solution templates join the machine index
  // so the drift test covers the full knowledge platform.
  Json::Value styles( Json::arrayValue );
  for ( const auto &style : StyleRegistry::instance().styles() )
    styles.append( compactStyleSummary( style ) );
  out["styles"] = styles;

  Json::Value solutions( Json::arrayValue );
  for ( const auto &solution : SolutionRegistry::instance().solutions() )
    solutions.append( compactSolutionSummary( solution ) );
  out["solutions"] = solutions;
  return out;
}

Json::Value diffTemplates( const Json::Value &before, const Json::Value &after )
{
  // Bounded output contract: at most 200 delta entries across all lists;
  // further deltas collapse into the `truncated` flag.
  int budget = 200;

  const auto stringValue = []( const Json::Value &value, size_t maxLength ) {
    std::string text = Json::writeString( Json::StreamWriterBuilder(), value );
    if ( text.size() > maxLength )
      text = utf8SafeTruncate( text, maxLength ) + "...";
    return text;
  };

  Json::Value out( Json::objectValue );

  // --- slots by role ---------------------------------------------------------
  const auto slotsOf = []( const Json::Value &descriptor ) {
    std::map<std::string, Json::Value> roles;
    if ( descriptor.isObject() )
      for ( const char *key : { "slots", "required_slots" } )
        if ( descriptor.isMember( key ) && descriptor[key].isArray() )
          for ( const auto &slot : descriptor[key] )
            if ( slot.isObject() && slot.isMember( "role" ) && slot["role"].isString() )
              roles[slot["role"].asString()] = slot;
    return roles;
  };
  const auto beforeSlots = slotsOf( before );
  const auto afterSlots = slotsOf( after );

  Json::Value added( Json::arrayValue );
  Json::Value removed( Json::arrayValue );
  Json::Value changed( Json::arrayValue );
  for ( const auto &entry : afterSlots )
  {
    if ( budget <= 0 )
      break;
    const auto it = beforeSlots.find( entry.first );
    if ( it == beforeSlots.end() )
    {
      added.append( entry.first );
      --budget;
    }
    else if ( it->second != entry.second )
    {
      Json::Value delta( Json::objectValue );
      delta["role"] = entry.first;
      delta["before"] = stringValue( it->second, 300 );
      delta["after"] = stringValue( entry.second, 300 );
      changed.append( delta );
      --budget;
    }
  }
  for ( const auto &entry : beforeSlots )
  {
    if ( budget <= 0 )
      break;
    if ( afterSlots.count( entry.first ) == 0 )
    {
      removed.append( entry.first );
      --budget;
    }
  }
  out["added_slots"] = added;
  out["removed_slots"] = removed;
  out["changed_slots"] = changed;

  // --- top-level members ------------------------------------------------------
  Json::Value addedKeys( Json::arrayValue );
  Json::Value removedKeys( Json::arrayValue );
  Json::Value changedKeys( Json::arrayValue );
  if ( before.isObject() && after.isObject() )
  {
    for ( const auto &key : after.getMemberNames() )
    {
      if ( budget <= 0 )
        break;
      if ( key == std::string( "id" ) || key == std::string( "inheritance" ) )
        continue; // identity/provenance, not semantics
      if ( key == std::string( "slots" ) || key == std::string( "required_slots" ) )
        continue; // covered above
      if ( !before.isMember( key ) )
      {
        Json::Value delta( Json::objectValue );
        delta["path"] = key;
        delta["after"] = stringValue( after[key], 300 );
        addedKeys.append( delta );
        --budget;
      }
      else if ( before[key] != after[key] )
      {
        Json::Value delta( Json::objectValue );
        delta["path"] = key;
        delta["before"] = stringValue( before[key], 300 );
        delta["after"] = stringValue( after[key], 300 );
        changedKeys.append( delta );
        --budget;
      }
    }
    for ( const auto &key : before.getMemberNames() )
    {
      if ( budget <= 0 )
        break;
      if ( key == std::string( "id" ) || key == std::string( "inheritance" ) ||
           key == std::string( "slots" ) || key == std::string( "required_slots" ) )
        continue;
      if ( !after.isMember( key ) )
      {
        Json::Value delta( Json::objectValue );
        delta["path"] = key;
        delta["before"] = stringValue( before[key], 300 );
        removedKeys.append( delta );
        --budget;
      }
    }
  }
  out["added_keys"] = addedKeys;
  out["removed_keys"] = removedKeys;
  out["changed_keys"] = changedKeys;
  out["truncated"] = budget <= 0;
  return out;
}

//
// Template governance (Cartography Production 11.0).
//

bool isRequiredFurnitureRole( const std::string &role )
{
  static const std::set<std::string> kRoles = { "title",   "legend",     "scale_bar",
                                                "north_arrow", "data_source", "map" };
  return kRoles.count( role ) > 0;
}

/// required_furniture role → the semantic_role prefix it enforces.
std::string requiredFurnitureRolePrefix( const std::string &role )
{
  if ( role == "title" )
    return "title.";
  if ( role == "legend" )
    return "legend.";
  if ( role == "scale_bar" )
    return "scalebar.";
  if ( role == "north_arrow" )
    return "north_arrow.";
  if ( role == "data_source" )
    return "source.";
  if ( role == "map" )
    return "map.";
  return std::string();
}

std::vector<std::string> validateTemplateGovernance( const Json::Value &descriptor )
{
  std::vector<std::string> problems;
  if ( !descriptor.isObject() )
  {
    problems.push_back( "template descriptor must be an object" );
    return problems;
  }
  if ( descriptor.isMember( "descriptor_version" ) &&
       ( !descriptor["descriptor_version"].isInt() ||
         descriptor["descriptor_version"].asInt() < 1 ||
         descriptor["descriptor_version"].asInt() > kTemplateDescriptorVersion ) )
    problems.push_back( "descriptor_version must be 1.." +
                        std::to_string( kTemplateDescriptorVersion ) );
  if ( descriptor.isMember( "deprecated" ) && !descriptor["deprecated"].isBool() )
    problems.push_back( "deprecated must be a boolean" );
  if ( descriptor.isMember( "replaced_by" ) &&
       ( !descriptor["replaced_by"].isString() || descriptor["replaced_by"].asString().empty() ) )
    problems.push_back( "replaced_by must be a non-empty template id" );
  if ( descriptor.isMember( "replaced_by" ) &&
       ( !descriptor.isMember( "deprecated" ) || !descriptor["deprecated"].isBool() ||
         !descriptor["deprecated"].asBool() ) )
    problems.push_back( "replaced_by only makes sense on a deprecated descriptor" );
  if ( descriptor.isMember( "required_furniture" ) )
  {
    const Json::Value &required = descriptor["required_furniture"];
    if ( !required.isArray() )
      problems.push_back( "required_furniture must be an array" );
    else if ( static_cast<int>( required.size() ) > 16 )
      problems.push_back( "required_furniture exceeds the 16-entry budget" );
    else
    {
      std::set<std::string> seen;
      for ( const auto &entry : required )
      {
        if ( !entry.isObject() || !entry.isMember( "role" ) || !entry["role"].isString() )
        {
          problems.push_back( "required_furniture entries need a role string" );
          continue;
        }
        const std::string role = entry["role"].asString();
        if ( !isRequiredFurnitureRole( role ) )
          problems.push_back( "required_furniture role '" + role + "' is outside the "
                              "title|legend|scale_bar|north_arrow|data_source|map vocabulary" );
        else if ( !seen.insert( role ).second )
          problems.push_back( "required_furniture repeats role '" + role + "'" );
        if ( entry.isMember( "label" ) && !entry["label"].isString() )
          problems.push_back( "required_furniture label must be a string" );
      }
    }
  }
  return problems;
}

Json::Value upgradeTemplateDescriptor( const Json::Value &descriptor,
                                       std::vector<std::string> *problems )
{
  const auto fail = [ problems ]( const std::string &message ) {
    if ( problems )
      problems->push_back( message );
    return Json::Value( Json::nullValue );
  };
  if ( !descriptor.isObject() )
    return fail( "template descriptor must be an object" );
  int version = 1;
  if ( descriptor.isMember( "descriptor_version" ) )
  {
    if ( !descriptor["descriptor_version"].isInt() )
      return fail( "descriptor_version must be an integer" );
    version = descriptor["descriptor_version"].asInt();
    if ( version > kTemplateDescriptorVersion )
    {
      // Future descriptor: pass through verbatim — never downgrade.
      if ( problems )
        problems->push_back( "descriptor_version " + std::to_string( version ) +
                             " is newer than supported " +
                             std::to_string( kTemplateDescriptorVersion ) +
                             "; descriptor kept verbatim" );
      return descriptor;
    }
  }
  if ( version >= kTemplateDescriptorVersion )
    return descriptor; // already current (idempotent)

  Json::Value upgraded = descriptor;
  // v1 → v2: stamp the governance version; a v1 descriptor without
  // required_furniture derives the contract from its declared slot roles,
  // so loading a legacy catalog yields v2 documents with the SAME
  // enforcement surface a hand-authored v2 descriptor has.
  Json::Value required( Json::arrayValue );
  const Json::Value slotList = descriptor.isMember( "slots" ) &&
                                   descriptor["slots"].isArray()
                                 ? descriptor["slots"]
                                 : ( descriptor.isMember( "required_slots" ) &&
                                             descriptor["required_slots"].isArray()
                                           ? descriptor["required_slots"]
                                           : Json::Value( Json::arrayValue ) );
  for ( const auto &slot : slotList )
  {
    if ( !slot.isObject() || !slot.isMember( "role" ) || !slot["role"].isString() )
      continue;
    const std::string semanticRole = slot["role"].asString();
    std::string governanceRole;
    if ( semanticRole.rfind( "title.", 0 ) == 0 )
      governanceRole = "title";
    else if ( semanticRole.rfind( "legend.", 0 ) == 0 )
      governanceRole = "legend";
    else if ( semanticRole.rfind( "scalebar.", 0 ) == 0 )
      governanceRole = "scale_bar";
    else if ( semanticRole.rfind( "north_arrow.", 0 ) == 0 )
      governanceRole = "north_arrow";
    else if ( semanticRole.rfind( "source.", 0 ) == 0 )
      governanceRole = "data_source";
    else if ( semanticRole.rfind( "map.", 0 ) == 0 )
      governanceRole = "map";
    if ( governanceRole.empty() )
      continue;
    bool present = false;
    for ( const auto &entry : required )
      if ( entry.isObject() && entry.isMember( "role" ) && entry["role"].isString() &&
           entry["role"].asString() == governanceRole )
        present = true;
    if ( present )
      continue;
    Json::Value entry( Json::objectValue );
    entry["role"] = governanceRole;
    entry["derived"] = true;
    required.append( entry );
  }
  if ( !descriptor.isMember( "required_furniture" ) && !required.empty() )
    upgraded["required_furniture"] = required;
  upgraded["descriptor_version"] = kTemplateDescriptorVersion;
  return upgraded;
}

Json::Value templateLifecycle( const Json::Value &descriptor )
{
  Json::Value lifecycle( Json::objectValue );
  lifecycle["deprecated"] =
    descriptor.isMember( "deprecated" ) && descriptor["deprecated"].isBool()
      ? descriptor["deprecated"].asBool()
      : false;
  lifecycle["replaced_by"] =
    descriptor.isMember( "replaced_by" ) && descriptor["replaced_by"].isString()
      ? Json::Value( descriptor["replaced_by"] )
      : Json::Value( Json::nullValue );
  return lifecycle;
}

Json::Value TemplateRegistry::instantiateTemplate( const QString &id, const Json::Value &params,
                                                   QString *error ) const
{
  const Json::Value tmpl = find( id );
  if ( tmpl.isNull() )
  {
    if ( error )
      *error = QStringLiteral( "unknown template '%1'" ).arg( id );
    return Json::Value();
  }

  const std::string layoutName =
    params.isMember( "layout_name" ) && params["layout_name"].isString()
      ? params["layout_name"].asString()
      : id.toStdString();
  Json::Value spec = mapspec::makeMapSpec( layoutName, tmpl.get( "page", Json::Value( Json::objectValue ) ) );
  spec["template"] = id.toStdString();
  // Platform 9.0: structured provenance — the instantiated draft records
  // WHICH resolved template produced it (id + declared version + linearized
  // parents), so a downstream preflight/compose report can name the exact
  // catalog lineage. `template` stays a plain id string for compatibility.
  Json::Value provenance( Json::objectValue );
  provenance["id"] = id.toStdString();
  if ( tmpl.isMember( "version" ) )
    provenance["version"] = tmpl["version"];
  if ( tmpl.isMember( "inheritance" ) && tmpl["inheritance"].isObject() &&
       tmpl["inheritance"].isMember( "parents" ) )
    provenance["parents"] = tmpl["inheritance"]["parents"];
  spec["template_provenance"] = provenance;
  // Production 11.0: governance travels with the draft — the lifecycle is
  // surfaced (never refused: deprecation is knowledge, not a lock) and the
  // required_furniture contract is stamped so preflight can enforce it
  // against the finished document.
  spec["template_lifecycle"] = templateLifecycle( tmpl );
  if ( tmpl.isMember( "required_furniture" ) && tmpl["required_furniture"].isArray() &&
       !tmpl["required_furniture"].empty() )
    spec["template_required_furniture"] = tmpl["required_furniture"];
  // Template style (token set + medium) travels into the draft.
  if ( tmpl.isMember( "style" ) && tmpl["style"].isObject() )
    spec["style"] = tmpl["style"];
  // Platform 5.0: multi-page templates declare their additional pages; page
  // roles (cover|map|report|appendix) ride along for compiler/preflight.
  if ( tmpl.isMember( "pages" ) && tmpl["pages"].isArray() )
    spec["pages"] = tmpl["pages"];

  // Slots may be declared as `slots` (v2) or `required_slots` (v1 compat).
  // NB: the local is not named `slots` — Qt's moc keyword macro would eat it.
  const Json::Value emptyArray = Json::Value( Json::arrayValue );
  const Json::Value slotList = tmpl.isMember( "slots" ) && tmpl["slots"].isArray()
                                 ? tmpl["slots"]
                                 : ( tmpl.isMember( "required_slots" ) &&
                                         tmpl["required_slots"].isArray()
                                       ? tmpl["required_slots"]
                                       : emptyArray );
  // Per-slot parameter overrides: params.slots = {<role>: {…item fields…}}.
  const Json::Value slotParams =
    params.isMember( "slots" ) && params["slots"].isObject() ? params["slots"] : Json::Value();

  for ( const auto &slot : slotList )
  {
    if ( !slot.isObject() || !slot.isMember( "role" ) || !slot.isMember( "accepts" ) )
      continue;
    // #2280: asString() throws LogicError when accepts or role is an array
    // or object. That exception used to leave Compose as a canned failure.
    if ( !slot["role"].isString() || !slot["accepts"].isString() )
    {
      if ( error )
        *error = QStringLiteral( "template '%1' slot role and accepts must be strings" ).arg( id );
      return Json::Value();
    }
    Json::Value item( Json::objectValue );
    item["semantic_role"] = slot["role"];
    if ( slot.isMember( "rect_mm" ) )
      item["rect_mm"] = slot["rect_mm"];
    // Multi-page slot placement (1-based page index).
    if ( slot.isMember( "page" ) && slot["page"].isIntegral() )
      item["page"] = slot["page"];
    const std::string collection = slot["accepts"].asString();

    // Slot content draft (v2): item-shaped fields deep-merged under the role.
    if ( slot.isMember( "content" ) && slot["content"].isObject() )
      item = mergeTokenValues( item, slot["content"] );
    // Slot component reference supplies defaults as well.
    if ( slot.isMember( "component" ) )
      item["source_component"] = slot["component"];

    // Conventional parameter bindings (v1 compat surface).
    if ( collection == "titles" && !item.isMember( "text" ) )
      item["text"] = params.get( "title", "地图标题" );
    else if ( collection == "source_notes" && !item.isMember( "text" ) )
      item["text"] = params.get( "source_note", "数据来源: SICNU GEO RS / exp-rs" );
    else if ( collection == "legends" && !item.isMember( "title" ) )
      item["title"] = "图例";
    else if ( collection == "scale_bars" )
    {
      if ( !item.isMember( "style" ) )
        item["style"] = "Single Box";
      if ( !item.isMember( "units" ) )
        item["units"] = "km";
    }
    else if ( collection == "colorbars" && !item.isMember( "ramp" ) )
      item["ramp"] = "sequential";
    else if ( collection == "map_frames" )
    {
      if ( params.isMember( "layers" ) && params["layers"].isArray() && !item.isMember( "layers" ) )
        item["layers"] = params["layers"];
      if ( params.isMember( "extent" ) && params["extent"].isArray() && !item.isMember( "extent" ) )
        item["extent"] = params["extent"];
    }

    // Per-slot agent overrides win over everything above.
    if ( slotParams.isMember( slot["role"].asString() ) &&
         slotParams[slot["role"].asString()].isObject() )
      item = mergeTokenValues( item, slotParams[slot["role"].asString()] );

    // Resolve component defaults last (they never override explicit fields).
    applyComponentDefaults( item, nullptr );
    mapspec::appendMapSpecItem( spec, collection, item );
  }

  // Recommended components: string id or {id, variant}.
  if ( tmpl.isMember( "recommended_components" ) && tmpl["recommended_components"].isArray() )
  {
    for ( const auto &ref : tmpl["recommended_components"] )
    {
      QString componentId;
      QString variantId;
      if ( ref.isString() )
        componentId = QString::fromStdString( ref.asString() );
      else if ( ref.isObject() && ref.isMember( "id" ) && ref["id"].isString() )
      {
        componentId = QString::fromStdString( ref["id"].asString() );
        if ( ref.isMember( "variant" ) && ref["variant"].isString() )
          variantId = QString::fromStdString( ref["variant"].asString() );
      }
      const Json::Value component = resolveComponent( componentId, variantId );
      if ( component.isNull() )
        continue;
      const std::string category = component.get( "category", "" ).asString();
      // Map frames come from slots, never from recommended components.
      if ( category == "map-frame" )
        continue;
      const std::string collection = collectionForCategory( category );
      if ( collection.empty() )
        continue;
      Json::Value item( Json::objectValue );
      item["source_component"] = ref;
      if ( collection == "north_arrows" )
      {
        // Classic placement: inside the first map frame's top-right corner
        // (north arrows are overlay furniture; map frames are not overlap
        // obstacles). Without a map frame, fall back to the top-right margin
        // strip below the title band.
        double size = 12.0;
        const Json::Value sizeParam = component.get( "parameters", Json::Value( Json::objectValue ) )
                                        .get( "size_mm", Json::Value() );
        if ( sizeParam.isNumeric() )
          size = sizeParam.asDouble();
        Json::Value rect( Json::arrayValue );
        if ( spec.isMember( "map_frames" ) && spec["map_frames"].isArray() &&
             !spec["map_frames"].empty() && spec["map_frames"][0].isMember( "rect_mm" ) &&
             spec["map_frames"][0]["rect_mm"].isArray() &&
             spec["map_frames"][0]["rect_mm"].size() == 4 )
        {
          const Json::Value &frameRect = spec["map_frames"][0]["rect_mm"];
          rect.append( frameRect[0].asDouble() + frameRect[2].asDouble() - size - 4.0 );
          rect.append( frameRect[1].asDouble() + 4.0 );
        }
        else
        {
          rect.append( spec["page"]["width_mm"].asDouble() - size - 4.0 );
          rect.append( 6.0 );
        }
        rect.append( size );
        rect.append( size );
        item["rect_mm"] = rect;
      }
      else if ( collection == "grids" )
      {
        item["map_ref"] = spec["map_frames"].empty()
                            ? ""
                            : spec["map_frames"][0].get( "id", "" );
      }
      else if ( collection == "constraints" )
      {
        item["kind"] = "frame_style";
        item["style"] = component["parameters"];
      }
      applyComponentDefaults( item, nullptr );
      // Templates that already place this furniture via slots (same
      // semantic_role) win — a recommended component must not duplicate it.
      const std::string role = item.get( "semantic_role", "" ).asString();
      bool roleTaken = false;
      if ( !role.empty() && spec.isMember( collection ) && spec[collection].isArray() )
      {
        for ( const auto &existing : spec[collection] )
          roleTaken = roleTaken ||
                      ( existing.isObject() &&
                        existing.get( "semantic_role", "" ).asString() == role );
      }
      if ( roleTaken )
        continue;
      mapspec::appendMapSpecItem( spec, collection, item );
    }
  }
  return spec;
}

} // namespace sicnu::agent::cartography
