// recent_projects.cpp — implementation of the Qt-free recent-projects store
// (see recent_projects.h).
#include "platform/portable.h"
#include "platform/jsonio.h"
#include "recent_projects.h"

#include "autosave_store.h" // writeFileSyncAtomic

#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

#include <json/json.h>

#include <unistd.h>

#if defined( _WIN32 )
#include <windows.h>
#endif

namespace sicnu::app::session
{
namespace
{

bool fileExists( const std::string &path )
{
  std::error_code ec;
  return std::filesystem::is_regular_file( sicnu::portable::pathFromUtf8( path ), ec ) && !ec;
}

std::string readFileOrEmpty( const std::string &path )
{
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in )
    return std::string();
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

Json::Value parseOrEmpty( const std::string &bytes )
{
  if ( bytes.empty() )
    return Json::Value();
  Json::Value root;
  if ( !sicnu::jsonio::parseBounded( bytes, root, nullptr ) )
    return Json::Value();
  return root;
}

std::string serialize( const std::vector<RecentProjectEntry> &entries )
{
  Json::Value root( Json::objectValue );
  root[ "schema" ] = RecentProjects::kSchema;
  Json::Value array( Json::arrayValue );
  for ( const RecentProjectEntry &entry : entries )
  {
    Json::Value item( Json::objectValue );
    item[ "path" ] = entry.path;
    item[ "openedAtMs" ] = static_cast<Json::Int64>( entry.openedAtMs );
    item[ "pin" ] = entry.pin;
    array.append( item );
  }
  root[ "projects" ] = array;
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  return Json::writeString( builder, root );
}

bool writeStore( const std::string &path, const std::vector<RecentProjectEntry> &entries )
{
  return !path.empty() && writeFileSyncAtomic( path, serialize( entries ) );
}

/// Parsed store; corrupted / foreign schema / wrong shape → empty vector.
std::vector<RecentProjectEntry> parseStore( const std::string &bytes )
{
  std::vector<RecentProjectEntry> entries;
  const Json::Value root = parseOrEmpty( bytes );
  if ( !root.isObject() )
    return entries;
  const Json::Value &schema = root[ "schema" ];
  if ( !schema.isString() || schema.asString() != RecentProjects::kSchema )
    return entries;
  const Json::Value &array = root[ "projects" ];
  if ( !array.isArray() )
    return entries;
  for ( const Json::Value &item : array )
  {
    if ( !item.isObject() || !item[ "path" ].isString() )
      continue;
    RecentProjectEntry entry;
    entry.path = item[ "path" ].asString();
    entry.openedAtMs = item[ "openedAtMs" ].isInt64() ? item[ "openedAtMs" ].asInt64() : 0;
    entry.pin = item[ "pin" ].isBool() ? item[ "pin" ].asBool() : false;
    if ( !entry.path.empty() )
      entries.push_back( entry );
  }
  return entries;
}

long long nowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::system_clock::now().time_since_epoch() )
    .count();
}

} // namespace

std::string RecentProjects::storePathFor( const std::string &sessionDir )
{
  if ( sessionDir.empty() )
    return std::string();
  if ( sessionDir.back() == '/' || sessionDir.back() == '\\' )
    return sessionDir + "recent-projects.json";
  return sessionDir + "/recent-projects.json";
}

bool RecentProjects::recordOpen( const std::string &sessionDir,
                                 const std::string &projectPath, long long openedAtMs )
{
  if ( sessionDir.empty() || projectPath.empty() )
    return false;
  // Recovery copies live INSIDE a sidecar directory (<x>.sicnu-autosave/…);
  // they are transient states of <x>, not separate projects — recording
  // them would pollute the list with sidecar paths (ADR 0213).
  // Windows paths use backslashes; both separators are the marker.
  if ( projectPath.find( ".sicnu-autosave/" ) != std::string::npos
       || projectPath.find( ".sicnu-autosave\\" ) != std::string::npos )
    return true; // deliberate no-op, reported as success
  const std::string storePath = storePathFor( sessionDir );

  std::vector<RecentProjectEntry> entries = parseStore( readFileOrEmpty( storePath ) );
  const long long stamp = openedAtMs != 0 ? openedAtMs : nowMs();

  // Dedupe by CANONICAL path (D-015): the same project opened through a
  // different spelling or a symlink is one project. A re-open KEEPS the
  // pin — pins are an explicit user promise, not reset by touching the
  // entry (review #2 F-05).
  std::error_code canonicalEc;
  const std::string canonicalProject =
    sicnu::portable::pathToUtf8( std::filesystem::weakly_canonical( sicnu::portable::pathFromUtf8( projectPath ), canonicalEc ) );
  const std::string dedupeKey = canonicalEc ? projectPath : canonicalProject;
  std::vector<RecentProjectEntry> deduped;
  deduped.reserve( entries.size() + 1 );
  bool hadPin = false;
  for ( RecentProjectEntry &entry : entries )
  {
    std::error_code entryEc;
    const std::string entryKey = entry.path == projectPath
      ? dedupeKey
      : ( sicnu::portable::pathToUtf8( std::filesystem::weakly_canonical( sicnu::portable::pathFromUtf8( entry.path ), entryEc ) ) );
    const std::string key = entryEc ? entry.path : entryKey;
    if ( key == dedupeKey )
    {
      hadPin = entry.pin;
      continue;
    }
    deduped.push_back( entry );
  }
  RecentProjectEntry fresh;
  fresh.path = projectPath;
  fresh.openedAtMs = stamp;
  fresh.pin = hadPin;
  deduped.insert( deduped.begin(), fresh );

  // Rolling cap: evict from the OLDEST end (back), skipping pinned entries;
  // a list whose old tail is entirely pinned may exceed the cap (pins are
  // an explicit user promise — documented in the ADR).
  if ( deduped.size() > kMaxEntries )
  {
    long index = static_cast<long>( deduped.size() ) - 1;
    while ( deduped.size() > kMaxEntries && index >= 0 )
    {
      if ( !deduped[ static_cast<size_t>( index ) ].pin )
        deduped.erase( deduped.begin() + index );
      --index;
    }
  }
  entries = deduped;
  return writeStore( storePath, entries );
}

std::vector<RecentProjectEntry> RecentProjects::list( const std::string &sessionDir )
{
  std::vector<RecentProjectEntry> entries =
    parseStore( readFileOrEmpty( storePathFor( sessionDir ) ) );
  for ( RecentProjectEntry &entry : entries )
    entry.missing = !fileExists( entry.path );
  // Newest first regardless of pin status; the UI orders pinned on top.
  std::stable_sort( entries.begin(), entries.end(),
                    []( const RecentProjectEntry &a, const RecentProjectEntry &b ) {
                      return a.openedAtMs > b.openedAtMs;
                    } );
  return entries;
}

bool RecentProjects::setPinned( const std::string &sessionDir, const std::string &projectPath,
                                bool pinned )
{
  const std::string storePath = storePathFor( sessionDir );
  std::vector<RecentProjectEntry> entries = parseStore( readFileOrEmpty( storePath ) );
  bool changed = false;
  for ( RecentProjectEntry &entry : entries )
  {
    if ( entry.path == projectPath )
    {
      entry.pin = pinned;
      changed = true;
    }
  }
  if ( !changed )
    return false;
  return writeStore( storePath, entries );
}

bool RecentProjects::clear( const std::string &sessionDir )
{
  const std::string storePath = storePathFor( sessionDir );
  if ( storePath.empty() )
    return false;
  std::error_code rmEc;
  std::filesystem::remove( sicnu::portable::pathFromUtf8( storePath ), rmEc );
  if ( rmEc )
    return false;
  return true;
}

} // namespace sicnu::app::session
