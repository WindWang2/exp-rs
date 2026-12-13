// src/agent/harness/capability_knowledge.cpp
#include "capability_knowledge.h"
#include "jsonio.h"

#include "intent_vocabulary.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QIODevice>
#include <QProcessEnvironment>
#include <QString>

#include <algorithm>
#include <exception>
#include <iomanip>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>

namespace sicnu::agent::harness {

namespace {

// --- closed vocabularies (validated at load; extended only with a drift-test
// --- update — these strings are wire-visible through tool outputs) ----------

const char *const kModalities[] = {
  "optical", "sar", "thermal", "dem", "vector", "tabular", "multimodal",
  // Platform 8.0: temporal model inputs (time-series / STAC series feeds).
  "temporal",
};
const char *const kBandRoles[] = {
  "blue", "green", "red", "red_edge", "nir", "swir", "swir1", "swir2", "pan",
  "thermal", "vv", "vh", "hh", "hv", "dem", "index", "mask", "rgb",
};
const char *const kCostClasses[] = { "light", "medium", "heavy" };
const char *const kVerificationChecks[] = {
  "existence", "opens", "crs_present", "crs_matches", "dimensions",
  "finite_fraction", "nodata_fraction", "class_domain", "feature_count",
  "provenance", "extent", "uncertainty",
};
const char *const kArifactKinds[] = { "raster", "vector", "table", "json", "collection" };

bool inVocabulary( const char *const *vocabulary, size_t size, const std::string &value )
{
  return std::any_of( vocabulary, vocabulary + size,
                      [ &value ]( const char *candidate ) { return value == candidate; } );
}

std::string lowered( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return text;
}

/// Known top-level keys; anything else is rejected so a renamed field cannot
/// silently carry a fact no consumer reads.
const std::set<std::string> &knownKeys()
{
  static const std::set<std::string> kKeys = {
    "id", "kind", "family", "extends", "intents", "variants", "modality",
    "band_roles", "radiometric", "crs", "sar", "temporal", "model_compatibility",
    "resource", "side_effects", "artifacts", "verification", "applicability",
    "limitations", "when", "surface",
  };
  return kKeys;
}

/// Harness 8.0: which live registry an entry's id must resolve against.
/// "operator" (default) = RSOperatorRegistry; "spatial_tool" =
/// SpatialToolRegistry; "data_platform_tool" = dataPlatformToolDefs().
/// The drift test cross-checks each surface against its authoritative
/// registry so knowledge can never name a tool that does not exist.
const std::set<std::string> &knownSurfaces()
{
  static const std::set<std::string> kSurfaces = {
    "operator", "spatial_tool", "data_platform_tool",
  };
  return kSurfaces;
}

constexpr long long kMaxKnowledgeFileBytes = 4LL * 1024 * 1024;

/// Bounded sidecar reader: enforce the byte cap before readAll(), cap jsoncpp
/// recursion, and convert its depth exception into this file's load problem.
bool readJsonFileBounded( QFile &file, Json::Value &parsed, std::string &problem )
{
  if ( file.size() > kMaxKnowledgeFileBytes )
  {
    problem = "exceeds the knowledge byte bound (" + std::to_string( file.size() ) + " > " +
              std::to_string( kMaxKnowledgeFileBytes ) + ")";
    return false;
  }
  const QByteArray raw = file.readAll();
  if ( raw.size() > kMaxKnowledgeFileBytes )
  {
    problem = "exceeds the knowledge byte bound";
    return false;
  }
  Json::CharReaderBuilder builder;
  builder[ "stackLimit" ] = 128;
  try
  {
    std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    std::string errors;
    if ( !reader->parse( raw.constData(), raw.constData() + raw.size(), &parsed, &errors ) )
    {
      problem = errors.empty() ? "JSON parse failed" : errors;
      return false;
    }
  }
  catch ( const std::exception &e )
  {
    problem = std::string( "JSON parse exception: " ) + e.what();
    return false;
  }
  catch ( ... )
  {
    problem = "JSON parse exception";
    return false;
  }
  return true;
}

} // namespace

CapabilityKnowledge &CapabilityKnowledge::instance()
{
  static CapabilityKnowledge knowledge;
  return knowledge;
}

void CapabilityKnowledge::setDirectory( const std::string &directory )
{
  mDirectory = directory;
  mLoaded = false;
}

std::string CapabilityKnowledge::directory() const
{
  return mDirectory.empty() ? defaultDirectory() : mDirectory;
}

std::string CapabilityKnowledge::defaultDirectory() const
{
  const QString envDir = QProcessEnvironment::systemEnvironment().value(
    QStringLiteral( "SICNU_CAPABILITIES_DIR" ) );
  if ( !envDir.isEmpty() )
    return envDir.toStdString();

  const QDir cwdCapabilities(
    QDir::current().filePath( QStringLiteral( "data/agent/capabilities" ) ) );
  if ( cwdCapabilities.exists() )
    return cwdCapabilities.absolutePath().toStdString();

  if ( QCoreApplication::instance() )
  {
    const QDir appCapabilities( QCoreApplication::applicationDirPath()
                                + QStringLiteral( "/../data/agent/capabilities" ) );
    if ( appCapabilities.exists() )
      return appCapabilities.absolutePath().toStdString();
  }

#ifdef SICNU_SOURCE_DIR
  {
    const QDir sourceCapabilities( QDir( QString::fromUtf8( SICNU_SOURCE_DIR ) ).filePath(
      QStringLiteral( "data/agent/capabilities" ) ) );
    if ( sourceCapabilities.exists() )
      return sourceCapabilities.absolutePath().toStdString();
  }
#endif
  return std::string();
}

int CapabilityKnowledge::reload()
{
  // Concurrent first queries can both observe an empty catalog. Serialize
  // the scan and publish through the atomic loaded bit only after all entry,
  // revision, and digest writes are complete.
  std::lock_guard<std::mutex> lock( mReloadMutex );
  const std::string dir = directory();
  mLoaded.store( false, std::memory_order_release );
  mEntries = Json::Value( Json::objectValue );
  mFamilyDefaults = Json::Value( Json::objectValue );
  mOrder.clear();
  mLoadProblems.clear();

  // A missing directory is a deployment problem, not an empty catalog —
  // surface it so tools can distinguish "no knowledge" from "broken install".
  if ( !QDir( QString::fromStdString( dir ) ).exists() )
  {
    mLoadProblems.push_back( "capabilities directory not found: " + dir );
    mLoaded.store( true, std::memory_order_release );
    return 0;
  }
  QDirIterator it( QString::fromStdString( dir ), { QStringLiteral( "*.json" ) }, QDir::Files );
  while ( it.hasNext() )
  {
    it.next();
    QFile file( it.filePath() );
    if ( !file.open( QIODevice::ReadOnly ) )
    {
      mLoadProblems.push_back( it.fileName().toStdString() + ": unreadable" );
      continue;
    }
    Json::Value parsed;
    std::string problem;
    if ( !readJsonFileBounded( file, parsed, problem ) )
    {
      mLoadProblems.push_back( it.fileName().toStdString() + ": " + problem );
      continue;
    }

    const bool isArray = parsed.isArray();
    const bool isSingle = parsed.isObject();
    if ( !isArray && !isSingle )
    {
      mLoadProblems.push_back( it.fileName().toStdString() + ": entry or entry array expected" );
      continue;
    }
    Json::Value singleWrap( Json::arrayValue );
    if ( isSingle )
      singleWrap.append( parsed );
    const Json::Value &list = isSingle ? singleWrap : parsed;

    int index = 0;
    for ( const Json::Value &entry : list )
    {
      ++index;
      const std::string where = isArray
        ? it.fileName().toStdString() + "[" + std::to_string( index ) + "]"
        : it.fileName().toStdString();
      for ( const std::string &problem : validateEntry( entry ) )
        mLoadProblems.push_back( where + ": " + problem );
      // Type-gated reads: asString() on an object/array id/kind throws
      // past the problems gate and aborts the whole reload() scan.
      const Json::Value &idValue = entry.get( "id", Json::Value() );
      const std::string id = idValue.isString() ? idValue.asString() : std::string();
      if ( id.empty() )
        continue;
      // Exact 'where + ": "' prefix: a bare `where` prefix would also
      // cross-match a file literally named like another file's array
      // position ("a.json[1]" vs "a.json[1].json") and skip a healthy
      // entry for problems that are not its own (R2 P3).
      const std::string ownPrefix = where + ": ";
      const bool problems =
        std::any_of( mLoadProblems.begin(), mLoadProblems.end(),
                     [ &ownPrefix ]( const std::string &p ) { return p.rfind( ownPrefix, 0 ) == 0; } );
      if ( problems )
        continue;
      const Json::Value &kindValue = entry.get( "kind", Json::Value() );
      if ( kindValue.isString() && kindValue.asString() == "family_default" )
      {
        if ( mFamilyDefaults.isMember( id ) )
          mLoadProblems.push_back( where + ": duplicate family_default id " + id );
        else
          mFamilyDefaults[ id ] = entry;
      }
      else if ( mEntries.isMember( id ) )
      {
        mLoadProblems.push_back( where + ": duplicate entry id " + id );
      }
      else
      {
        mEntries[ id ] = entry;
        mOrder.push_back( id );
      }
    }
  }
  // Deterministic order: directory iteration order is filesystem-dependent,
  // and operatorsForIntent/candidates use mOrder as a tiebreak.
  std::sort( mOrder.begin(), mOrder.end() );

  // Revision seam: advance only when the loaded content actually changed, so
  // caches keyed on revision() never churn on a same-content rescan.
  Json::StreamWriterBuilder digestBuilder;
  digestBuilder[ "indentation" ] = "";
  std::uint64_t fnv = 14695981039346656037ULL;
  const auto mixByte = [ &fnv ]( const unsigned char byte ) {
    fnv ^= byte;
    fnv *= 1099511628211ULL;
  };
  const auto mixText = [ &mixByte ]( const std::string &text ) {
    for ( const char c : text )
      mixByte( static_cast<unsigned char>( c ) );
  };
  const auto mixEntry = [ & ]( const std::string &id, const Json::Value &entryValue ) {
    mixText( id );
    mixByte( 0x1f );
    mixText( Json::writeString( digestBuilder, entryValue ) );
    mixByte( 0x1e );
  };
  for ( const std::string &id : mOrder )
    mixEntry( id, mEntries[ id ] );
  for ( const std::string &id : mFamilyDefaults.getMemberNames() )
    mixEntry( id, mFamilyDefaults[ id ] );
  std::ostringstream digestHex;
  digestHex << std::hex << std::setfill( '0' ) << std::setw( 16 ) << fnv;
  const std::string digest = digestHex.str();
  if ( digest != mContentDigest )
  {
    ++mRevision;
    mContentDigest = digest;
  }
  mLoaded.store( true, std::memory_order_release );
  return static_cast<int>( mOrder.size() );
}

std::vector<std::string> CapabilityKnowledge::loadProblems() const
{
  return mLoadProblems;
}

namespace {

/// The knowledge layer auto-loads on first query (same contract as
/// RecipeCatalog::recipe) so tool paths never answer from an empty catalog.
void ensureLoaded( CapabilityKnowledge &knowledge )
{
  // The check itself must be inside the lock: two concurrent first queries
  // otherwise both enter reload() and one can rescan while the other is
  // already reading the first published catalog.
  static std::mutex firstLoadMutex;
  std::lock_guard<std::mutex> lock( firstLoadMutex );
  if ( !knowledge.loaded() )
    knowledge.reload();
}

} // namespace

std::uint64_t CapabilityKnowledge::revision() const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  return mRevision;
}

std::string CapabilityKnowledge::contentDigest() const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  return mContentDigest;
}

Json::Value CapabilityKnowledge::mergedEntry( const Json::Value &raw,
                                              const Json::Value &variantParams ) const
{
  // Bounded extends chain: explicit parent first, then the family default.
  // Depth cap 4 keeps malformed graphs from looping.
  std::vector<const Json::Value *> chain;
  chain.push_back( &raw );
  const Json::Value *cursor = &raw;
  for ( int depth = 0; depth < 4; ++depth )
  {
    std::string parentId = cursor->get( "extends", "" ).asString();
    if ( parentId.empty() )
    {
      const std::string family = cursor->get( "family", "" ).asString();
      if ( family.empty() )
        break;
      parentId = std::string( "family:" ) + family;
    }
    const Json::Value *parent = nullptr;
    if ( parentId.rfind( "family:", 0 ) == 0 )
    {
      // Family defaults are stored under their full id ("family:<name>").
      const Json::Value &fallback = mFamilyDefaults[ parentId ];
      parent = fallback.isNull() ? nullptr : &fallback;
    }
    else
    {
      parent = mEntries[ parentId ].isNull() ? nullptr : &mEntries[ parentId ];
    }
    if ( !parent )
      break;
    chain.push_back( parent );
    cursor = parent;
  }

  Json::Value merged( Json::objectValue );
  // chain = [raw, parent, grandparent, ...]. Processing from the entry toward
  // its deepest ancestor with "first writer wins" gives the entry's own keys
  // priority and lets each explicit `extends` override the family default.
  for ( const Json::Value *source : chain )
  {
    for ( const std::string &key : source->getMemberNames() )
    {
      if ( key == "extends" || key == "id" || key == "kind" || key == "when" )
        continue;
      if ( !merged.isMember( key ) )
        merged[ key ] = source->get( key, Json::Value() );
    }
  }

  // Variant overrides: first variant whose "when" matches wins wholesale for
  // the keys it declares (top-level replace — variants stay small and whole).
  if ( variantParams.isObject() )
  {
    for ( const Json::Value &variant : raw.get( "variants", Json::Value( Json::arrayValue ) ) )
    {
      const Json::Value &when = variant.get( "when", Json::Value() );
      const std::string param = when.get( "param", "" ).asString();
      if ( param.empty() || !variantParams.isMember( param ) )
        continue;
      // The supplied value is CALLER input (node/tool params), not
      // entry-controlled: an array/object there must skip the match, not
      // throw asString() out of the query/extends walk (R2 P2).
      const Json::Value &supplied = variantParams.get( param, Json::Value() );
      if ( !supplied.isString() )
        continue;
      const std::string actual = lowered( supplied.asString() );
      bool matches = false;
      for ( const Json::Value &candidate : when.get( "values", Json::Value( Json::arrayValue ) ) )
      {
        if ( candidate.isString() && lowered( candidate.asString() ) == actual )
        {
          matches = true;
          break;
        }
      }
      if ( !matches )
        continue;
      for ( const std::string &key : variant.getMemberNames() )
      {
        if ( key == "when" )
          continue;
        merged[ key ] = variant.get( key, Json::Value() );
      }
      break;
    }
  }
  return merged;
}

Json::Value CapabilityKnowledge::entryForOperator( const std::string &operatorId,
                                                   const Json::Value &variantParams ) const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  const Json::Value &raw = mEntries[ operatorId ];
  if ( raw.isNull() )
    return Json::Value();
  return mergedEntry( raw, variantParams.isObject() ? variantParams : Json::Value() );
}

Json::Value CapabilityKnowledge::rawEntry( const std::string &operatorId ) const
{
  const Json::Value &raw = mEntries[ operatorId ];
  return raw.isNull() ? Json::Value() : raw;
}

std::vector<std::string> CapabilityKnowledge::operatorsForIntent( const std::string &intent ) const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  std::vector<std::string> ids;
  for ( const std::string &id : mOrder )
  {
    const Json::Value merged = mergedEntry( mEntries[ id ], Json::Value() );
    bool declared = false;
    for ( const Json::Value &candidate : merged.get( "intents", Json::Value( Json::arrayValue ) ) )
    {
      if ( candidate.isString() && candidate.asString() == intent )
      {
        declared = true;
        break;
      }
    }
    for ( const Json::Value &variant : mEntries[ id ].get( "variants", Json::Value( Json::arrayValue ) ) )
    {
      if ( declared )
        break;
      for ( const Json::Value &candidate : variant.get( "intents", Json::Value( Json::arrayValue ) ) )
      {
        if ( candidate.isString() && candidate.asString() == intent )
        {
          declared = true;
          break;
        }
      }
    }
    if ( declared )
      ids.push_back( id );
  }
  return ids;
}

std::vector<Json::Value> CapabilityKnowledge::factSetsForIntent( const std::string &intent ) const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  std::vector<Json::Value> candidates;
  for ( const std::string &id : mOrder )
  {
    const Json::Value &raw = mEntries[ id ];
    bool baseDeclares = false;
    for ( const Json::Value &candidate : raw.get( "intents", Json::Value( Json::arrayValue ) ) )
    {
      if ( candidate.isString() && candidate.asString() == intent )
      {
        baseDeclares = true;
        break;
      }
    }
    if ( baseDeclares )
    {
      Json::Value merged = mergedEntry( raw, Json::Value() );
      if ( merged.isObject() )
        merged[ "id" ] = id; // mergedEntry intentionally strips ancestor ids
      candidates.push_back( merged );
    }
    for ( const Json::Value &variant : raw.get( "variants", Json::Value( Json::arrayValue ) ) )
    {
      const Json::Value &when = variant.get( "when", Json::Value() );
      if ( !when.isObject() )
        continue;
      bool variantDeclares = false;
      for ( const Json::Value &candidate : variant.get( "intents", Json::Value( Json::arrayValue ) ) )
      {
        if ( candidate.isString() && candidate.asString() == intent )
        {
          variantDeclares = true;
          break;
        }
      }
      if ( !variantDeclares )
        continue;
      // Same overlay semantics as mergedEntry variants: variant keys win,
      // everything undeclared still applies from the base; no params select
      // variants here — the intent declaration itself scopes this fact-set.
      Json::Value merged = mergedEntry( raw, Json::Value() );
      for ( const std::string &key : variant.getMemberNames() )
      {
        if ( key == "when" || key == "intents" )
          continue;
        merged[ key ] = variant[ key ];
      }
      // Variant candidates carry the overlay only — the base's intent list
      // is wiring bookkeeping a fact-set consumer must not re-read.
      if ( merged.isMember( "intents" ) )
        merged.removeMember( "intents" );
      merged[ "id" ] = id;
      candidates.push_back( merged );
    }
  }
  return candidates;
}

Json::Value CapabilityKnowledge::familyDefault( const std::string &family ) const
{
  const std::string key = family.rfind( "family:", 0 ) == 0 ? family : "family:" + family;
  const Json::Value &fallback = mFamilyDefaults[ key ];
  return fallback.isNull() ? Json::Value() : fallback;
}

std::vector<std::string> CapabilityKnowledge::entryIds() const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  return mOrder;
}

std::vector<std::string> CapabilityKnowledge::entryIdsForSurface(
  const std::string &surface ) const
{
  ensureLoaded( const_cast<CapabilityKnowledge &>( *this ) );
  std::vector<std::string> ids;
  for ( const std::string &id : mOrder )
  {
    const Json::Value raw = mEntries[ id ];
    const std::string entrySurface = raw.get( "surface", "operator" ).asString();
    if ( entrySurface == surface )
      ids.push_back( id );
  }
  return ids;
}

int CapabilityKnowledge::bandRoleMinimum( const Json::Value &entry, const std::string &role )
{
  const Json::Value &bandRoles = entry.get( "band_roles", Json::Value() );
  if ( !bandRoles.isObject() )
    return 0;
  const Json::Value &minimum = bandRoles.get( role, Json::Value() );
  return minimum.isInt() ? std::max( 0, minimum.asInt() ) : 0;
}

std::vector<std::string> CapabilityKnowledge::validateEntry( const Json::Value &entry )
{
  std::vector<std::string> problems;
  if ( !entry.isObject() )
  {
    problems.push_back( "entry must be an object" );
    return problems;
  }

  for ( const std::string &key : entry.getMemberNames() )
  {
    if ( !knownKeys().count( key ) )
      problems.push_back( "unknown key '" + key + "'" );
  }

  // Type-gated scalars: a wrong-typed id/family/kind/extends must be a
  // named problem, never a Json::LogicError thrown past this gate (the
  // loader and the query-time extends walk both consume these fields).
  const Json::Value &idValue = entry.get( "id", Json::Value() );
  if ( entry.isMember( "id" ) && !idValue.isString() )
    problems.push_back( "'id' must be a string" );
  const std::string id = idValue.isString() ? idValue.asString() : std::string();
  const Json::Value &familyValue = entry.get( "family", Json::Value() );
  if ( entry.isMember( "family" ) && !familyValue.isString() )
    problems.push_back( "'family' must be a string" );
  const std::string family = familyValue.isString() ? familyValue.asString() : std::string();
  const Json::Value &kindValue = entry.get( "kind", Json::Value() );
  if ( entry.isMember( "kind" ) && !kindValue.isString() )
    problems.push_back( "'kind' must be a string" );
  const bool isFamilyDefault = kindValue.isString() && kindValue.asString() == "family_default";
  // extends deliberately keeps the wider null-tolerant vocabulary (null
  // and absent both mean "no extension"); id/family/kind above reject an
  // EXPLICIT null as wrong-typed. Do not harmonize these two behaviors.
  const Json::Value &extendsValue = entry.get( "extends", Json::Value() );
  if ( !extendsValue.isNull() && !extendsValue.isString() )
    problems.push_back( "'extends' must be a string" );
  if ( isFamilyDefault && id.rfind( "family:", 0 ) != 0 )
    problems.push_back( "family_default id must start with 'family:'" );
  if ( !isFamilyDefault && id.empty() )
    problems.push_back( "missing 'id'" );
  if ( family.empty() )
    problems.push_back( "missing 'family'" );

  // Harness 8.0: surface discriminator. The default "operator" keeps the
  // 7.0 semantics; tool surfaces must stay out of the scientific intent
  // vocabulary (intents route to processing operators only).
  if ( entry.isMember( "surface" ) )
  {
    const Json::Value &surface = entry["surface"];
    if ( !surface.isString() || !knownSurfaces().count( surface.asString() ) )
      problems.push_back( "'surface' must be operator|spatial_tool|data_platform_tool" );
    else if ( surface.asString() != "operator" && entry.isMember( "intents" ) )
      problems.push_back( "tool-surface entries must not declare 'intents'" );
  }

  const auto checkStringArray = [ &problems ]( const Json::Value &value,
                                               const std::string &field )
  {
    if ( value.isNull() )
      return;
    if ( !value.isArray() )
    {
      problems.push_back( "'" + field + "' must be an array" );
      return;
    }
    for ( const Json::Value &item : value )
      if ( !item.isString() )
        problems.push_back( "'" + field + "' entries must be strings" );
  };

  // intents: closed vocabulary (built from the shared intent_vocabulary.h —
  // the same source isKnownIntent() reads; the drift test pins the agreement).
  static const std::set<std::string> kIntents(
    kIntentVocabulary,
    kIntentVocabulary + sizeof( kIntentVocabulary ) / sizeof( kIntentVocabulary[0] ) );
  checkStringArray( entry.get( "intents", Json::Value() ), "intents" );
  for ( const Json::Value &candidate : entry.get( "intents", Json::Value( Json::arrayValue ) ) )
    if ( candidate.isString() && !kIntents.count( candidate.asString() ) )
      problems.push_back( "unknown intent '" + candidate.asString() + "'" );

  // modality / applicability.modalities
  const auto checkModalityList = [ &problems ]( const Json::Value &value,
                                                const std::string &field )
  {
    if ( value.isNull() )
      return;
    if ( !value.isArray() )
    {
      problems.push_back( "'" + field + "' must be an array" );
      return;
    }
    for ( const Json::Value &item : value )
    {
      if ( !item.isString() ||
           !inVocabulary( kModalities, sizeof( kModalities ) / sizeof( kModalities[0] ),
                          lowered( item.asString() ) ) )
        problems.push_back( "unknown modality in '" + field + "'" );
    }
  };
  checkModalityList( entry.get( "modality", Json::Value() ), "modality" );
  if ( entry.isMember( "applicability" ) )
  {
    const Json::Value &applicability = entry["applicability"];
    if ( !applicability.isObject() )
      problems.push_back( "'applicability' must be an object" );
    else
    {
      checkModalityList( applicability.get( "modalities", Json::Value() ),
                         "applicability.modalities" );
      const Json::Value &range =
        applicability.get( "resolution_range", Json::Value() );
      if ( !range.isNull() &&
           ( !range.isArray() || range.size() != 2 || !range[0].isNumeric() ||
             !range[1].isNumeric() || range[0].asDouble() > range[1].asDouble() ) )
        problems.push_back( "'applicability.resolution_range' must be [min,max] numerics" );
    }
  }

  // band_roles
  const Json::Value &bandRoles = entry.get( "band_roles", Json::Value() );
  if ( !bandRoles.isNull() )
  {
    if ( !bandRoles.isObject() )
      problems.push_back( "'band_roles' must be an object" );
    else
    {
      for ( const std::string &role : bandRoles.getMemberNames() )
      {
        if ( !inVocabulary( kBandRoles, sizeof( kBandRoles ) / sizeof( kBandRoles[0] ),
                            lowered( role ) ) )
          problems.push_back( "unknown band role '" + role + "'" );
        else if ( !bandRoles[role].isInt() || bandRoles[role].asInt() < 1 )
          problems.push_back( "band role '" + role + "' needs a positive integer count" );
      }
    }
  }

  if ( entry.isMember( "crs" ) )
  {
    const Json::Value &crs = entry["crs"];
    if ( !crs.isObject() )
      problems.push_back( "'crs' must be an object" );
    else
    {
      const Json::Value &projected = crs.get( "requires_projected", Json::Value() );
      if ( !projected.isNull() && !projected.isBool() )
        problems.push_back( "'crs.requires_projected' must be boolean" );
    }
  }

  // radiometric / sar / temporal / resource / verification / artifacts
  if ( entry.isMember( "radiometric" ) )
  {
    const Json::Value &radiometric = entry["radiometric"];
    if ( !radiometric.isObject() )
      problems.push_back( "'radiometric' must be an object" );
    else
    {
      checkStringArray( radiometric.get( "acceptable", Json::Value() ),
                        "radiometric.acceptable" );
      checkStringArray( radiometric.get( "warn", Json::Value() ), "radiometric.warn" );
    }
  }
  if ( entry.isMember( "sar" ) )
  {
    const Json::Value &sar = entry["sar"];
    if ( !sar.isObject() )
      problems.push_back( "'sar' must be an object" );
    else
    {
      checkStringArray( sar.get( "polarizations", Json::Value() ), "sar.polarizations" );
      checkStringArray( sar.get( "calibration", Json::Value() ), "sar.calibration" );
    }
  }
  if ( entry.isMember( "temporal" ) )
  {
    const Json::Value &temporal = entry["temporal"];
    if ( !temporal.isObject() )
      problems.push_back( "'temporal' must be an object" );
    else
    {
      const Json::Value &minScenes = temporal.get( "min_scenes", Json::Value() );
      if ( !minScenes.isNull() && ( !minScenes.isInt() || minScenes.asInt() < 0 ) )
        problems.push_back( "'temporal.min_scenes' must be a non-negative integer" );
      const Json::Value &maxGap = temporal.get( "max_gap_days", Json::Value() );
      if ( !maxGap.isNull() && ( !maxGap.isInt() || maxGap.asInt() < 0 ) )
        problems.push_back( "'temporal.max_gap_days' must be a non-negative integer" );
      const Json::Value &requiresTime =
        temporal.get( "requires_acquisition_time", Json::Value() );
      if ( !requiresTime.isNull() && !requiresTime.isBool() )
        problems.push_back( "'temporal.requires_acquisition_time' must be boolean" );
    }
  }
  if ( entry.isMember( "resource" ) )
  {
    const Json::Value &resource = entry["resource"];
    if ( !resource.isObject() )
      problems.push_back( "'resource' must be an object" );
    else
    {
      const Json::Value &costClass = resource.get( "cost_class", Json::Value() );
      if ( !costClass.isNull() &&
           ( !costClass.isString() ||
             !inVocabulary( kCostClasses, sizeof( kCostClasses ) / sizeof( kCostClasses[0] ),
                            lowered( costClass.asString() ) ) ) )
        problems.push_back( "unknown resource.cost_class" );
      const Json::Value &largeSafe = resource.get( "large_raster_safe", Json::Value() );
      if ( !largeSafe.isNull() && !largeSafe.isBool() )
        problems.push_back( "'resource.large_raster_safe' must be boolean" );
    }
  }
  if ( entry.isMember( "verification" ) )
  {
    const Json::Value &verification = entry["verification"];
    if ( !verification.isObject() )
      problems.push_back( "'verification' must be an object" );
    else
    {
      const Json::Value &expectedKind = verification.get( "expected_kind", Json::Value() );
      if ( !expectedKind.isNull() &&
           ( !expectedKind.isString() ||
             !inVocabulary( kArifactKinds, sizeof( kArifactKinds ) / sizeof( kArifactKinds[0] ),
                            lowered( expectedKind.asString() ) ) ) )
        problems.push_back( "unknown verification.expected_kind" );
      checkStringArray( verification.get( "checks", Json::Value() ), "verification.checks" );
      for ( const Json::Value &check : verification.get( "checks", Json::Value( Json::arrayValue ) ) )
        if ( check.isString() &&
             !inVocabulary( kVerificationChecks,
                            sizeof( kVerificationChecks ) / sizeof( kVerificationChecks[0] ),
                            lowered( check.asString() ) ) )
          problems.push_back( "unknown verification check '" + check.asString() + "'" );
    }
  }
  if ( entry.isMember( "artifacts" ) )
  {
    const Json::Value &artifacts = entry["artifacts"];
    if ( !artifacts.isObject() )
      problems.push_back( "'artifacts' must be an object" );
    else
    {
      for ( const std::string &artifact : artifacts.getMemberNames() )
      {
        const Json::Value &contract = artifacts[ artifact ];
        if ( !contract.isObject() )
          problems.push_back( "artifacts." + artifact + " must be an object" );
        else
        {
          const Json::Value &kind = contract.get( "kind", Json::Value() );
          if ( !kind.isNull() &&
               ( !kind.isString() ||
                 !inVocabulary( kArifactKinds, sizeof( kArifactKinds ) / sizeof( kArifactKinds[0] ),
                                lowered( kind.asString() ) ) ) )
            problems.push_back( "unknown artifacts." + artifact + ".kind" );
        }
      }
    }
  }
  if ( entry.isMember( "model_compatibility" ) )
  {
    const Json::Value &model = entry["model_compatibility"];
    if ( !model.isObject() )
      problems.push_back( "'model_compatibility' must be an object" );
    else
      checkStringArray( model.get( "families", Json::Value() ),
                        "model_compatibility.families" );
  }
  if ( entry.isMember( "variants" ) )
  {
    const Json::Value &variants = entry["variants"];
    if ( !variants.isArray() )
      problems.push_back( "'variants' must be an array" );
    else
    {
      int index = 0;
      for ( const Json::Value &variant : variants )
      {
        ++index;
        if ( !variant.isObject() )
        {
          problems.push_back( "variants[" + std::to_string( index ) + "] must be an object" );
          continue;
        }
        const Json::Value &when = variant.get( "when", Json::Value() );
        // Type-gate param before reading it: asString() on an array/object
        // throws past this per-file gate and aborts the whole reload (the
        // exact escape W2 exists to close; R2 P1). Numbers/bools are a
        // wrong type too — the vocabulary is authored strings.
        const Json::Value &paramValue = when.isObject() ? when.get( "param", Json::Value() )
                                                        : when;
        if ( !when.isObject() || !paramValue.isString() || paramValue.asString().empty() ||
             !when.get( "values", Json::Value() ).isArray() )
          problems.push_back( "variants[" + std::to_string( index ) +
                              "] needs when:{param, values[]}" );
        // Variant payloads obey exactly the same shape and closed-vocabulary
        // rules as top-level entries: mergedEntry overlays them wholesale, so
        // a malformed temporal/resource/radiometric block here reaches the
        // same consumers. Validate a probe copy rather than maintaining a
        // partial mirror; strip nested variants so a hostile document cannot
        // recurse this validator indefinitely.
        Json::Value probe = variant;
        probe.removeMember( "when" );
        probe.removeMember( "variants" );
        probe["id"] = id.empty() ? "variant-probe" : id;
        probe["family"] = family.empty() ? "unknown" : family;
        for ( const std::string &problem : validateEntry( probe ) )
          problems.push_back( "variants[" + std::to_string( index ) + "] " + problem );
      }
    }
  }
  const Json::Value &sideEffects = entry.get( "side_effects", Json::Value() );
  if ( !sideEffects.isNull() && !sideEffects.isBool() )
    problems.push_back( "'side_effects' must be boolean" );
  checkStringArray( entry.get( "limitations", Json::Value() ), "limitations" );

  return problems;
}

} // namespace sicnu::agent::harness
