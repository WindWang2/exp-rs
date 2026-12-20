// src/recipes/lab_source.cpp
#include "recipes/lab_source.h"

#include "recipes/recipe_diagnostics.h"

#include <json/json.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include "platform/portable.h"

namespace sicnu::recipes {

namespace fs = std::filesystem;

std::string fnv1a64Hex( const std::string &text )
{
  // FNV-1a 64: deterministic non-cryptographic fingerprint for drift checks.
  unsigned long long hash = 14695981039346656037ULL;
  for ( const unsigned char c : text )
  {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  std::ostringstream out;
  out << std::hex << hash;
  std::string hex = out.str();
  return std::string( 16 - std::min<std::size_t>( 16, hex.size() ), '0' ) + hex;
}

namespace {

/// Bounded read (R14-E audit F5): the lab directory is a scan surface; an
/// oversize file reads as absent (the same typed degradation as unreadable),
/// never as an unbounded rdbuf slurp into memory.
constexpr std::uintmax_t kMaxRegistryBytes = 16ull * 1024ull * 1024ull;

enum class CappedRead { Ok, Missing, Oversize };

// #1648: cap the bytes read. A failed stat used to skip the size check
// and slurp the file; a file that grows after a passing stat did the same.
CappedRead readCapped( const fs::path &path, std::uintmax_t cap, std::string &body )
{
  body.clear();
  std::error_code ec;
  const std::uintmax_t size = fs::file_size( path, ec );
  if ( !ec && size > cap )
    return CappedRead::Oversize;
  std::ifstream in( path, std::ios::binary );
  if ( !in )
    return CappedRead::Missing;
  if ( !ec )
    body.reserve( static_cast<std::size_t>( size ) );
  char chunk[8192];
  while ( body.size() <= cap )
  {
    in.read( chunk, static_cast<std::streamsize>( sizeof chunk ) );
    const auto n = in.gcount();
    if ( n > 0 )
    {
      const auto add = static_cast<std::size_t>( n );
      if ( body.size() > cap || add > cap - body.size() )
      {
        body.clear();
        return CappedRead::Oversize;
      }
      body.append( chunk, add );
    }
    if ( !in )
      break;
  }
  if ( in.bad() )
  {
    body.clear();
    return CappedRead::Missing;
  }
  return CappedRead::Ok;
}

std::string readFile( const fs::path &path )
{
  std::string body;
  if ( readCapped( path, kMaxRegistryBytes, body ) != CappedRead::Ok )
    return {};
  return body;
}

/// Sorted list of files under `dir` matching `suffix`.
std::vector<fs::path> filesWithSuffix( const fs::path &dir, const std::string &suffix )
{
  std::vector<fs::path> out;
  std::error_code ec;
  if ( !fs::is_directory( dir, ec ) )
    return out;
  // Error-code walk (#1463, SP-05-F06): the range-for form only catches
  // CONSTRUCTION failures — an increment error (an entry removed mid-scan)
  // throws filesystem_error out of loadLabDirectory. Increment through the
  // error_code overload; a scan race degrades to the files collected so far,
  // never an escaping throw.
  for ( fs::directory_iterator it( dir, ec ), end; !ec && it != end; it.increment( ec ) )
  {
    std::error_code entryEc;
    const std::string name = it->path().filename().string();
    if ( it->is_regular_file( entryEc ) && !entryEc && name.size() >= suffix.size() &&
         name.compare( name.size() - suffix.size(), suffix.size(), suffix ) == 0 )
      out.push_back( it->path() );
  }
  std::sort( out.begin(), out.end() );
  return out;
}

/// Provenance paths must be machine-independent (committed artifacts are
/// byte-compared). When `path` lives under the repo root — conventionally
/// `labsDir` == <root>/data/labs — return it repo-relative; otherwise just
/// the filename (enough provenance for out-of-tree scans).
std::string repoRelativePath( const fs::path &path, const fs::path &labsDir )
{
  std::error_code ec;
  const fs::path abs = fs::weakly_canonical( path, ec );
  const fs::path root = fs::weakly_canonical( labsDir.parent_path().parent_path(), ec );
  if ( ec || abs.empty() || root.empty() )
    return path.filename().string();
  const fs::path rel = fs::relative( abs, root, ec );
  if ( ec || rel.empty() || rel.generic_string().rfind( "..", 0 ) == 0 )
    return path.filename().string();
  return rel.generic_string();
}

bool isSafeRegistrySource( const std::string &value )
{
  const fs::path source = fs::path( value );
  if ( value.empty() || value.find( '\\' ) != std::string::npos || source.is_absolute() ||
       source.has_root_path() || source.lexically_normal() != source )
    return false;
  const auto first = source.begin();
  return first != source.end() && *first != "..";
}

/// lab-registry.json view: canonicalId → source path (D3 .labspec.json), and
/// alias → canonicalId so D3 file stems map back to their canonical lab.
struct RegistryView
{
  std::map<std::string, std::string> canonicalToSource;
  std::map<std::string, std::string> aliasToCanonical;
  bool present = false;
};

RegistryView loadRegistry( const fs::path &registryPath )
{
  RegistryView view;
  const std::string text = readFile( registryPath );
  if ( text.empty() )
    return view;
  Json::Value root;
  Json::CharReaderBuilder builder;
  // Pinned + caught (scientific_recipe.cpp discipline; same shape as the
  // other registry-scan parsers hardened under #1607): jsoncpp THROWS out of
  // parse() on a stackLimit violation, and lab-registry.json is untrusted
  // scan input — an over-deep document degrades to "registry absent", never
  // a crash.
  builder["stackLimit"] = 256;
  std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
  std::string errors;
  try
  {
    if ( !reader->parse( text.data(), text.data() + text.size(), &root, &errors ) ||
         !root.isObject() || !root["canonical"].isObject() )
      return view;
  }
  catch ( const std::exception & )
  {
    return view;
  }

  for ( const std::string &canonicalId : root["canonical"].getMemberNames() )
  {
    const Json::Value &entry = root["canonical"][canonicalId];
    if ( !entry.isObject() )
      continue;
    const Json::Value &source = entry[ "source" ];
    // isString guard: asString() on a hostile non-string raises LogicError.
    if ( source.isString() && !source.asString().empty() )
      view.canonicalToSource[canonicalId] = source.asString();
    if ( entry["aliases"].isArray() )
      for ( const auto &alias : entry["aliases"] )
        if ( alias.isString() )
          view.aliasToCanonical[alias.asString()] = canonicalId;
  }
  view.present = true;
  return view;
}

/// Merge v2 teaching metadata from a step-less wrapper into the resolved D3
/// document. Canonical id, v2-only fields and grading pointers move over; the
/// D3 executable content (steps/expected_results/questions) is authoritative.
LabDocument mergeWrapperOverD3( const LabDocument &wrapper, LabDocument d3 )
{
  LabDocument merged = std::move( d3 );
  merged.id = wrapper.id;                 // canonical id wins
  merged.titleZh = wrapper.titleZh.empty() ? merged.titleZh : wrapper.titleZh;
  merged.objective = wrapper.objective.empty() ? merged.objective : wrapper.objective;
  merged.objectiveZh = wrapper.objectiveZh.empty() ? merged.objectiveZh : wrapper.objectiveZh;
  merged.specVersion = wrapper.specVersion;
  if ( !wrapper.gradingRules.empty() )
    merged.gradingRules = wrapper.gradingRules;
  if ( !wrapper.gradingPipeline.empty() )
    merged.gradingPipeline = wrapper.gradingPipeline;
  for ( const auto &k : wrapper.prerequisiteKnowledge )
    if ( std::find( merged.prerequisiteKnowledge.begin(), merged.prerequisiteKnowledge.end(), k ) ==
         merged.prerequisiteKnowledge.end() )
      merged.prerequisiteKnowledge.push_back( k );
  // Wrapper v2 artifacts are the authored contract for graded outputs.
  if ( !wrapper.expectedArtifacts.empty() )
    merged.expectedArtifacts = wrapper.expectedArtifacts;
  // Keep BOTH provenances: merged.sourcePath already points at the D3 file
  // that supplied executable content (set by parseLabDocument); wrapperPath
  // records the canonical v2 wrapper that contributed teaching metadata.
  merged.wrapperPath = wrapper.sourcePath;
  return merged;
}

} // namespace

std::vector<LabSourceEntry> loadLabDirectory( const std::string &labsDir,
                                              const std::string &registryPath,
                                              std::vector<LabDocumentError> &errors )
{
  const fs::path root( labsDir );
  const RegistryView registry = registryPath.empty()
                                  ? RegistryView{}
                                  : loadRegistry( registryPath );

  std::vector<LabSourceEntry> entries;
  std::set<std::string> consumedD3; // stems merged into a canonical wrapper
  std::set<std::string> executableCanonicalIds; // canonical .lab.json entries with steps

  // Pass 1: canonical .lab.json files.
  for ( const auto &path : filesWithSuffix( root, ".lab.json" ) )
  {
    LabDocument doc;
    LabDocumentError error;
    if ( !loadLabDocumentFile( path.string(), doc, &error ) )
    {
      errors.push_back( error );
      continue;
    }
    LabSourceEntry entry;
    entry.canonicalId = doc.id;
    entry.sourcePath = path.string();
    doc.sourcePath = repoRelativePath( path, root );
    entry.document = std::move( doc );

    // Step-less wrapper → resolve the D3 source via the registry.
    if ( entry.document.steps.empty() )
    {
      const auto it = registry.canonicalToSource.find( entry.canonicalId );
      if ( it != registry.canonicalToSource.end() )
      {
        // Registry `source` is repo-root relative; labsDir is typically
        // <root>/data/labs, so repo root = labsDir/../..
        if ( !isSafeRegistrySource( it->second ) )
        {
          errors.push_back( LabDocumentError{
            it->second,
            std::string( diag_codes::kUnresolvedRegistrySource ) +
              ": registry source must be a normalized repository-relative path" } );
          entries.push_back( std::move( entry ) );
          continue;
        }
        const fs::path d3Local = fs::path( labsDir ).parent_path().parent_path() / it->second;
        LabDocument d3;
        LabDocumentError d3Error;
        if ( loadLabDocumentFile( d3Local.string(), d3, &d3Error ) )
        {
          d3.sourcePath = repoRelativePath( d3Local, root );
          entry.document = mergeWrapperOverD3( entry.document, std::move( d3 ) );
          entry.sourcePath = d3Local.string();
          entry.resolvedViaRegistry = true;
          consumedD3.insert( d3Local.filename().string() );
        }
        else
        {
          // Typed: the registry promised a source we could not load.
          errors.push_back( LabDocumentError{
            d3Local.string(),
            std::string( diag_codes::kUnresolvedRegistrySource ) + ": " +
              d3Error.reason } );
        }
      }
      // No registry source → entry stays step-less; compiler emits no_steps.
    }
    if ( !entry.document.steps.empty() )
      executableCanonicalIds.insert( entry.canonicalId );
    entries.push_back( std::move( entry ) );
  }

  // Pass 2: standalone D3 .labspec.json files not consumed by a wrapper.
  for ( const auto &path : filesWithSuffix( root, ".labspec.json" ) )
  {
    const std::string filename = path.filename().string();
    if ( consumedD3.count( filename ) )
      continue;
    LabDocument doc;
    LabDocumentError error;
    if ( !loadLabDocumentFile( path.string(), doc, &error ) )
    {
      errors.push_back( error );
      continue;
    }
    LabSourceEntry entry;
    // Prefer the canonical id when this D3 file is a registered alias.
    const std::string stem = filename.substr( 0, filename.size() - std::string( ".labspec.json" ).size() );
    const auto alias = registry.aliasToCanonical.find( doc.id );
    const auto stemAlias = registry.aliasToCanonical.find( stem );
    entry.canonicalId = alias != registry.aliasToCanonical.end() ? alias->second
                        : stemAlias != registry.aliasToCanonical.end() ? stemAlias->second
                        : doc.id;
    // An alias is another name for the canonical lab, not a second lab. If
    // the canonical .lab.json already carries executable steps, compiling the
    // D3 alias as well would run the same lab twice.
    if ( executableCanonicalIds.count( entry.canonicalId ) )
      continue;
    entry.sourcePath = path.string();
    doc.sourcePath = repoRelativePath( path, root );
    entry.document = std::move( doc );
    entries.push_back( std::move( entry ) );
  }

  std::stable_sort( entries.begin(), entries.end(),
                    []( const LabSourceEntry &a, const LabSourceEntry &b ) {
                      if ( a.canonicalId != b.canonicalId )
                        return a.canonicalId < b.canonicalId;
                      return a.sourcePath < b.sourcePath;
                    } );
  return entries;
}

std::string defaultLabDirectory()
{
  // Path-valued env: UTF-8 boundary + UTF-8 path decode (see recipe_registry).
  const std::string env = sicnu::portable::envUtf8( "SICNU_LAB_DIR" );
  if ( !env.empty() && fs::is_directory( sicnu::portable::pathFromUtf8( env ) ) )
    return env;

  const fs::path cwd = fs::current_path() / "data" / "labs";
  if ( fs::is_directory( cwd ) )
    return cwd.string();

#ifdef SICNU_SOURCE_DIR
  const fs::path source = fs::path( SICNU_SOURCE_DIR ) / "data" / "labs";
  if ( fs::is_directory( source ) )
    return source.string();
#endif
  return {};
}

} // namespace sicnu::recipes
