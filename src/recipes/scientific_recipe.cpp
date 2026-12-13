// src/recipes/scientific_recipe.cpp
#include "recipes/scientific_recipe.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <exception>
#include <map>
#include <memory>
#include <sstream>

namespace sicnu::recipes {

bool isScientificRecipe( const Json::Value &doc )
{
  // isString guard: registry scans feed hostile files through here, and
  // asString() on an object/array raises Json::LogicError.
  return doc.isObject() && doc[ "schema" ].isString() &&
         doc[ "schema" ].asString() == kRecipeSchemaId;
}

std::string serializeRecipe( const Json::Value &recipe )
{
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  builder["commentStyle"] = "None";
  builder["enableYAMLCompatibility"] = false;
  builder["dropNullPlaceholders"] = false;
  builder["useSpecialFloats"] = false;
  builder["emitUTF8"] = true; // keep 中文 readable in committed artifacts
  std::unique_ptr<Json::StreamWriter> writer( builder.newStreamWriter() );
  std::ostringstream out;
  writer->write( recipe, &out );
  return out.str();
}

bool parseRecipeJson( const std::string &text, Json::Value &out, std::string *error )
{
  Json::CharReaderBuilder builder;
  builder["collectComments"] = false;
  // Bound nesting: lab/recipe files are authored, but the parser is also the
  // entry point for registry scans — a depth cap costs nothing.
  builder["stackLimit"] = 256;
  std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
  std::string errors;
  // jsoncpp signals a stackLimit violation by THROWING out of parse()
  // rather than returning false (the passport parser documents and catches
  // exactly this shape, asset_state_json.cpp). The registry is a directory
  // scanner over untrusted files, and refreshRecipes is reached from the
  // default broker's static initialization — the throw must die here as a
  // typed parse failure (#1465).
  try
  {
    if ( !reader->parse( text.data(), text.data() + text.size(), &out, &errors ) )
    {
      if ( error )
        *error = errors;
      return false;
    }
  }
  catch ( const std::exception &e )
  {
    if ( error )
      *error = e.what();
    return false;
  }
  return true;
}

namespace {

/// ASCII-fold a title into a stage-id slug: lowercase, [a-z0-9] runs joined
/// by '_', non-ASCII (zh titles) dropped — falls back to "step" when empty.
std::string slugify( const std::string &text )
{
  std::string slug;
  bool pendingDash = false;
  for ( const unsigned char c : text )
  {
    if ( std::isalnum( c ) )
    {
      if ( pendingDash && !slug.empty() )
        slug.push_back( '_' );
      pendingDash = false;
      slug.push_back( static_cast<char>( std::tolower( c ) ) );
    }
    else if ( c < 0x80 )
      pendingDash = true; // ASCII punctuation → separator
    // UTF-8 continuation bytes (>=0x80) are skipped entirely
  }
  while ( !slug.empty() && slug.back() == '_' )
    slug.pop_back();
  return slug.empty() ? "step" : slug.substr( 0, 40 );
}

} // namespace

std::string makeStageId( int index, const std::string &title, const std::string &preferredId )
{
  std::ostringstream id;
  id << 's';
  if ( index + 1 < 10 )
    id << '0';
  id << ( index + 1 ) << '_';
  if ( !preferredId.empty() )
    id << slugify( preferredId );
  else
    id << slugify( title );
  return id.str();
}

std::string recipeIdForLab( const std::string &labId )
{
  return std::string( kRecipeIdPrefix ) + labId;
}

// ---------------------------------------------------------------------------
// Semantic equivalence
// ---------------------------------------------------------------------------
namespace {

void addDiff( std::vector<std::string> *diff, const std::string &line )
{
  if ( diff )
    diff->push_back( line );
}

std::vector<std::string> assetPaths( const Json::Value &recipe )
{
  std::vector<std::string> out;
  for ( const auto &asset : recipe["required_assets"] )
    if ( asset.isObject() && asset["predicate"].isObject() &&
         asset["predicate"]["path"].isString() )
      out.push_back( asset["predicate"]["path"].asString() );
  std::sort( out.begin(), out.end() );
  return out;
}

/// Sorted string multiset used for order-insensitive preflight arrays.
std::vector<std::string> stringMultiset( const Json::Value &array )
{
  std::vector<std::string> out;
  if ( array.isArray() )
    for ( const auto &value : array )
      out.push_back( value.isString() ? value.asString() : serializeRecipe( value ) );
  std::sort( out.begin(), out.end() );
  return out;
}

/// depends_on normalized to target stage indexes. Stage ids themselves are
/// intentionally ignored by equivalence, but dependency topology is semantic.
std::vector<int> dependencyIndexes( const Json::Value &stages, Json::ArrayIndex stageIndex )
{
  std::vector<int> out;
  if ( !stages.isArray() || stageIndex >= stages.size() || !stages[stageIndex].isObject() ||
       !stages[stageIndex]["depends_on"].isArray() )
    return out;
  std::map<std::string, int> indexById;
  for ( Json::ArrayIndex i = 0; i < stages.size(); ++i )
    if ( stages[i].isObject() && stages[i]["id"].isString() )
      indexById[stages[i]["id"].asString()] = static_cast<int>( i );
  for ( const auto &dep : stages[stageIndex]["depends_on"] )
  {
    if ( !dep.isString() )
    {
      out.push_back( -2 );
      continue;
    }
    const auto it = indexById.find( dep.asString() );
    out.push_back( it == indexById.end() ? -1 : it->second );
  }
  std::sort( out.begin(), out.end() );
  return out;
}

/// hook → "kind|target|ref" tokens, sorted (multiset compare).
std::vector<std::string> hookKeys( const Json::Value &stage )
{
  std::vector<std::string> out;
  for ( const auto &h : stage["verifier_hooks"] )
  {
    if ( !h.isObject() )
    {
      out.emplace_back( "invalid|hook|" );
      continue;
    }
    out.push_back( ( h["kind"].isString() ? h["kind"].asString() : std::string() ) + "|" +
                   ( h["target"].isString() ? h["target"].asString() : std::string() ) + "|" +
                   ( h["ref"].isString() ? h["ref"].asString() : std::string() ) );
  }
  std::sort( out.begin(), out.end() );
  return out;
}

} // namespace

bool recipesEquivalent( const Json::Value &a, const Json::Value &b,
                        std::vector<std::string> *diff )
{
  bool same = true;
  if ( !a.isObject() || !b.isObject() )
  {
    addDiff( diff, "recipe documents must be objects" );
    return false;
  }
  if ( !a["recipe_id"].isString() || !b["recipe_id"].isString() )
  {
    addDiff( diff, "recipe_id must be a string" );
    return false;
  }
  const auto objectOrNull = []( const Json::Value &value ) { return value.isNull() || value.isObject(); };
  if ( !objectOrNull( a["goal_pattern"] ) || !objectOrNull( b["goal_pattern"] ) ||
       !objectOrNull( a["evidence"] ) || !objectOrNull( b["evidence"] ) )
  {
    addDiff( diff, "goal_pattern and evidence must be objects" );
    return false;
  }
  auto check = [&]( bool cond, const std::string &line )
  {
    if ( !cond )
    {
      same = false;
      addDiff( diff, line );
    }
  };

  check( a["recipe_id"] == b["recipe_id"],
         "recipe_id: " + a["recipe_id"].asString() + " != " + b["recipe_id"].asString() );
  check( a["goal_pattern"]["intent"] == b["goal_pattern"]["intent"], "goal_pattern.intent differs" );
  check( a["goal_pattern"]["modality"] == b["goal_pattern"]["modality"], "goal_pattern.modality differs" );
  check( assetPaths( a ) == assetPaths( b ), "required asset paths differ" );

  const Json::Value &sa = a["stages"];
  const Json::Value &sb = b["stages"];
  if ( !sa.isArray() || !sb.isArray() )
  {
    addDiff( diff, "stages must be arrays" );
    return false;
  }
  check( sa.size() == sb.size(),
         "stage count: " + std::to_string( sa.size() ) + " != " + std::to_string( sb.size() ) );
  const Json::ArrayIndex n = std::min( sa.size(), sb.size() );
  for ( Json::ArrayIndex i = 0; i < n; ++i )
  {
    const Json::Value &x = sa[i];
    const Json::Value &y = sb[i];
    const std::string where = "stage " + std::to_string( i );
    if ( !x.isObject() || !y.isObject() || !x["kind"].isString() || !y["kind"].isString() )
    {
      check( false, where + " kind must be a string" );
      continue;
    }
    check( x["kind"] == y["kind"],
           where + " kind: " + x["kind"].asString() + " != " + y["kind"].asString() );
    if ( x["kind"].asString() == stage_kinds::kOperator )
    {
      check( x["operator_id"] == y["operator_id"], where + " operator_id differs" );
      check( x["params"] == y["params"], where + " params differ" );
    }
    if ( x["kind"].asString() == stage_kinds::kHumanOnly )
      check( x["boundary"] == y["boundary"], where + " boundary differs" );
    if ( x["kind"].asString() == stage_kinds::kReflection )
      check( x["prompt"] == y["prompt"], where + " reflection prompt differs" );
    check( dependencyIndexes( sa, i ) == dependencyIndexes( sb, i ),
           where + " depends_on topology differs" );
    check( hookKeys( x ) == hookKeys( y ), where + " verifier hooks differ" );
  }
  check( hookKeys( a ) == hookKeys( b ), "lab-scoped verifier hooks differ" );
  check( stringMultiset( a["preflight"]["required_operators"] ) ==
           stringMultiset( b["preflight"]["required_operators"] ),
         "preflight.required_operators differs" );
  check( stringMultiset( a["preflight"]["required_assets"] ) ==
           stringMultiset( b["preflight"]["required_assets"] ),
         "preflight.required_assets differs" );

  // Evidence: grading refs + artifact paths + claims (order-insensitive).
  const Json::Value &ea = a["evidence"];
  const Json::Value &eb = b["evidence"];
  check( ea["grading_rules"] == eb["grading_rules"], "evidence.grading_rules differs" );
  check( ea["grading_pipeline"] == eb["grading_pipeline"], "evidence.grading_pipeline differs" );
  std::vector<std::string> apaths, bpaths;
  for ( const auto &v : ea["artifacts"] )
    apaths.push_back( v.isObject() && v["path"].isString() ? v["path"].asString() : std::string() );
  for ( const auto &v : eb["artifacts"] )
    bpaths.push_back( v.isObject() && v["path"].isString() ? v["path"].asString() : std::string() );
  std::sort( apaths.begin(), apaths.end() );
  std::sort( bpaths.begin(), bpaths.end() );
  check( apaths == bpaths, "evidence.artifacts differ" );
  std::vector<std::string> ac, bc;
  for ( const auto &v : ea["claims"] ) ac.push_back( serializeRecipe( v ) );
  for ( const auto &v : eb["claims"] ) bc.push_back( serializeRecipe( v ) );
  std::sort( ac.begin(), ac.end() );
  std::sort( bc.begin(), bc.end() );
  check( ac == bc, "evidence.claims differ" );

  return same;
}

} // namespace sicnu::recipes
