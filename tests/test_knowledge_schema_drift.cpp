// tests/test_knowledge_schema_drift.cpp — X-AG-06 knowledge-page drift gate
// (#2317): the capability pages in pi/knowledge/ are the agent's primary
// contract documentation. Parameter names they mention must exist in the
// live operator schema, with a compatible type — a page documenting a
// nonexistent parameter (seed, mask_value, scalar bands) teaches the agent
// to call tools incorrectly, and no snapshot sees it because the pages are
// hand-written markdown.
//
// Method: parse every `## rs:*` section's `- 参数：name（type）、…` line,
// instantiate the operator through RSOperatorRegistry, and compare against
// schema().properties. Documenting an unresolvable operator id is itself
// drift and fails the gate.

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include "operators/framework/rs_operator_registry.h"

#include <json/json.h>

#include <map>
#include <string>
#include <vector>

#ifndef SICNU_SOURCE_DIR
#error "SICNU_SOURCE_DIR must point at the repo source tree"
#endif

namespace
{

struct KnowledgeParam
{
  QString name;
  QString type;
};

struct KnowledgeSection
{
  QString toolId;
  QString file;
  std::vector<KnowledgeParam> params;
};

/// Parse one capability page: `## rs:xyz` sections and their first
/// `- 参数：` bullet. Free-text headings (no rs: prefix) are skipped.
std::vector<KnowledgeSection> parseKnowledgePage( const QString &path )
{
  QFile file( path );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  const QString content = QString::fromUtf8( file.readAll() );
  const QStringList lines = content.split( u'\n' );

  std::vector<KnowledgeSection> sections;
  KnowledgeSection *current = nullptr;
  static const QRegularExpression headingRe( QStringLiteral( "^##\\s+(rs:\\S+)\\s*$" ) );
  static const QRegularExpression anyHeadingRe( QStringLiteral( "^##\\s+" ) );
  static const QRegularExpression paramLineRe( QStringLiteral( "^-\\s*参数：\\s*(.+?)\\s*$" ) );
  // name（type）— fullwidth parentheses, entries separated by 、
  static const QRegularExpression paramRe( QStringLiteral( "([A-Za-z_][A-Za-z0-9_]*)（([A-Za-z]+(?:\\[\\])?)）" ) );

  for ( const QString &line : lines )
  {
    const QRegularExpressionMatch heading = headingRe.match( line );
    if ( heading.hasMatch() )
    {
      sections.push_back( KnowledgeSection{ heading.captured( 1 ), path, {} } );
      current = &sections.back();
      continue;
    }
    if ( anyHeadingRe.match( line ).hasMatch() )
    {
      current = nullptr;
      continue;
    }
    if ( !current )
      continue;
    const QRegularExpressionMatch paramLine = paramLineRe.match( line );
    if ( paramLine.hasMatch() && current->params.empty() )
    {
      QRegularExpressionMatchIterator it = paramRe.globalMatch( paramLine.captured( 1 ) );
      while ( it.hasNext() )
      {
        const QRegularExpressionMatch m = it.next();
        current->params.push_back( KnowledgeParam{ m.captured( 1 ), m.captured( 2 ) } );
      }
    }
  }
  return sections;
}

/// knowledge type vocabulary → acceptable schema types. enum is declared
/// as string+enum in operator schemas; numeric means number-or-integer.
bool typeCompatible( const QString &knowledgeType, const Json::Value &prop )
{
  const std::string schemaType = prop.get( "type", "" ).asString();
  if ( knowledgeType.endsWith( u"[]" ) )
  {
    // Array contract: schema must be an array whose items match the base type.
    if ( schemaType != "array" )
      return false;
    const QString base = knowledgeType.left( knowledgeType.size() - 2 );
    const Json::Value &items = prop["items"];
    const std::string itemType = items.isObject() ? items.get( "type", "" ).asString() : "";
    // An untyped items schema (polymorphic arrays, e.g. paths-or-objects)
    // makes no item-type claim, so the page's item-type claim cannot
    // contradict it — under-documentation is not drift.
    if ( itemType.empty() )
      return true;
    if ( base == u"integer" )
      return itemType == "integer";
    if ( base == u"numeric" )
      return itemType == "number" || itemType == "integer";
    if ( base == u"string" )
      return itemType == "string";
    if ( base == u"object" )
      return itemType == "object";
    if ( base == u"boolean" )
      return itemType == "boolean";
    if ( base == u"json" )
      return itemType == "object" || itemType.empty();
    if ( base == u"any" )
      return true;
    return false;
  }
  if ( knowledgeType == u"integer" )
    return schemaType == "integer";
  if ( knowledgeType == u"numeric" )
    return schemaType == "number" || schemaType == "integer";
  if ( knowledgeType == u"string" )
    return schemaType == "string";
  if ( knowledgeType == u"enum" )
    return schemaType == "string" || prop.isMember( "enum" );
  if ( knowledgeType == u"boolean" )
    return schemaType == "boolean";
  if ( knowledgeType == u"array" )
    return schemaType == "array";
  if ( knowledgeType == u"object" )
    return schemaType == "object";
  // `any` is a truthful wildcard — the schema carries an anyOf union (e.g.
  // scalar-or-per-band-array kernel weights); the page makes no type claim,
  // so no type drift is possible.
  if ( knowledgeType == u"any" )
    return true;
  // `json` is artifact vocabulary, not a schema type: a JSON artifact passed
  // by path is a string in the schema, an inline JSON document is an object.
  if ( knowledgeType == u"json" )
    return schemaType == "string" || schemaType == "object";
  // raster/vector/table file artifacts are string paths in the schema.
  if ( knowledgeType == u"raster" || knowledgeType == u"vector" || knowledgeType == u"table" )
    return schemaType == "string";
  // Unknown knowledge type vocabulary — the page itself is malformed.
  return false;
}

} // namespace

TEST_CASE( "knowledge pages document only schema-declared parameters (#2317)", "[knowledge][drift]" )
{
  const QDir knowledgeDir( QStringLiteral( SICNU_SOURCE_DIR ) + QStringLiteral( "/pi/knowledge" ) );
  const QStringList pages = knowledgeDir.entryList( { QStringLiteral( "capability-*.md" ) }, QDir::Files );
  REQUIRE( !pages.isEmpty() );

  std::vector<KnowledgeSection> sections;
  for ( const QString &page : pages )
  {
    const std::vector<KnowledgeSection> parsed = parseKnowledgePage( knowledgeDir.filePath( page ) );
    sections.insert( sections.end(), parsed.begin(), parsed.end() );
  }
  REQUIRE( !sections.empty() );

  auto &registry = sicnu::operators::RSOperatorRegistry::instance();

  int checkedParams = 0;
  for ( const KnowledgeSection &section : sections )
  {
    if ( section.params.empty() )
      continue;
    auto op = registry.create( section.toolId.toStdString() );
    // Nonfatal CHECKs throughout: one bad page must not hide the rest of the census.
    if ( !op )
    {
      fprintf( stderr, "DRIFT\tunknown-operator\t%s\t%s\t%s\t%s\n", section.toolId.toStdString().c_str(),
               "-", "-", section.file.toStdString().c_str() );
      CHECK( op != nullptr );
      continue;
    }
    // schema() returns by value — own the document, or references into it dangle.
    const Json::Value schema = op->schema();
    const Json::Value &props = schema["properties"];
    for ( const KnowledgeParam &param : section.params )
    {
      ++checkedParams;
      // Machine-readable violation lines on stderr — the Catch INFO noise
      // accumulates across passes and makes census extraction unreliable.
      if ( !props.isMember( param.name.toStdString() ) )
      {
        fprintf( stderr, "DRIFT\tmissing\t%s\t%s\t%s\t%s\n", section.toolId.toStdString().c_str(),
                 param.name.toStdString().c_str(), param.type.toStdString().c_str(), "-" );
        CHECK( props.isMember( param.name.toStdString() ) );
        continue;
      }
      if ( !typeCompatible( param.type, props[param.name.toStdString()] ) )
      {
        fprintf( stderr, "DRIFT\ttype\t%s\t%s\t%s\t%s\n", section.toolId.toStdString().c_str(),
                 param.name.toStdString().c_str(), param.type.toStdString().c_str(),
                 props[param.name.toStdString()].get( "type", "?" ).asString().c_str() );
        CHECK( typeCompatible( param.type, props[param.name.toStdString()] ) );
      }
    }
  }
  // Fail-closed: if parsing degenerates and nothing is ever checked, the
  // gate must not silently pass.
  REQUIRE( checkedParams > 100 );
}
