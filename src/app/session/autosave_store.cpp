// autosave_store.cpp — Qt-free implementation of the autosave sidecar
// contract (see autosave_store.h for the crash-or-valid ordering).
#include "agent/harness/jsonio.h"
#include "autosave_store.h"
#include "platform/portable.h"

#include <json/json.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <unistd.h>

#if defined( _WIN32 )
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace sicnu::app::session
{
namespace
{

constexpr const char *kStateFileName = "state.json";
constexpr const char *kProjectFileName = "project.qgs";
constexpr const char *kSidecarSuffix = ".sicnu-autosave";

std::string parentDirectoryOf( const std::string &path )
{
  const auto pos = path.find_last_of( "/\\" );
  if ( pos == std::string::npos )
    return std::string();
  if ( pos == 0 )
    return path.substr( 0, 1 );
  return path.substr( 0, pos );
}

std::string baseNameOf( const std::string &path )
{
  const auto pos = path.find_last_of( "/\\" );
  return pos == std::string::npos ? path : path.substr( pos + 1 );
}

/// "." stripped (a trailing separator, or a bare "." component, must not
/// produce a sidecar named "..sicnu-autosave").
std::string completeBaseNameOf( const std::string &path )
{
  std::string base = baseNameOf( path );
  const auto dot = base.find_last_of( '.' );
  if ( dot > 0 )
    base = base.substr( 0, dot );
  return base;
}

#if defined( _WIN32 )
// #2821/#2835: the contract on every string path in this file is UTF-8, but
// the CRT narrow entry points (open/stat/unlink/rename/MoveFileExA) decode
// them through the ANSI code page — every Chinese project path read as
// missing or corrupted. Widen once at the boundary; the POSIX branches stay
// byte-transparent.
int openUtf8( const std::string &path, int flags )
{
  return ::_wopen( sicnu::portable::wideFromUtf8( path ).c_str(), flags | _O_BINARY, _S_IREAD | _S_IWRITE );
}
int unlinkUtf8( const std::string &path )
{
  return ::_wunlink( sicnu::portable::wideFromUtf8( path ).c_str() );
}
bool moveFileReplaceUtf8( const std::string &from, const std::string &to )
{
  return ::MoveFileExW( sicnu::portable::wideFromUtf8( from ).c_str(),
                        sicnu::portable::wideFromUtf8( to ).c_str(), MOVEFILE_REPLACE_EXISTING ) != 0;
}
#else
int openUtf8( const std::string &path, int flags )
{
  return ::open( path.c_str(), flags, 0644 );
}
int unlinkUtf8( const std::string &path )
{
  return ::unlink( path.c_str() );
}
bool moveFileReplaceUtf8( const std::string &from, const std::string &to )
{
  return ::rename( from.c_str(), to.c_str() ) == 0;
}
#endif

Json::Value parseJson( const std::string &bytes, std::string *errorOut )
{
  // #2824: bounded parse — a corrupted/deeply nested session file must not
  // SIGSEGV startup recovery past any catch.
  Json::Value root;
  std::string errors;
  const bool ok = sicnu::jsonio::parseBounded( bytes, root, &errors, 128, 8 * 1024 * 1024 );
  if ( !ok && errorOut )
    *errorOut = errors;
  return root;
}

std::string compactJson( const Json::Value &root )
{
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  builder[ "commentStyle" ] = "None";
  return Json::writeString( builder, root );
}

/// True when @p path exists and is a regular file (symlinks resolved by the
/// OS stat follow).
bool isRegularFile( const std::string &path )
{
  std::error_code ec;
  return std::filesystem::is_regular_file( sicnu::portable::pathFromUtf8( path ), ec ) && !ec;
}

} // namespace

long long autosaveNowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::system_clock::now().time_since_epoch() )
    .count();
}

bool writeFileSyncAtomic( const std::string &targetPath, const std::string &bytes )
{
  if ( targetPath.empty() )
    return false;

  const std::string dir = parentDirectoryOf( targetPath );
  if ( dir.empty() )
    return false;

  char tempTemplate[ 2048 ];
  const int written = std::snprintf( tempTemplate, sizeof( tempTemplate ), "%s/.%s.tmp.%ld",
                                     dir.c_str(), baseNameOf( targetPath ).c_str(),
                                     static_cast<long>( ::getpid() ) );
  if ( written <= 0 || static_cast<size_t>( written ) >= sizeof( tempTemplate ) )
    return false;

  // O_EXCL: a concurrent writer of the same target must not share our temp.
  const int fd = openUtf8( tempTemplate, O_WRONLY | O_CREAT | O_EXCL | O_TRUNC );
  if ( fd < 0 )
    return false;

  size_t off = 0;
  while ( off < bytes.size() )
  {
    const ssize_t n = ::write( fd, bytes.data() + off, bytes.size() - off );
    if ( n < 0 )
    {
      if ( errno == EINTR )
        continue;
      ::close( fd );
      unlinkUtf8( tempTemplate );
      return false;
    }
    off += static_cast<size_t>( n );
  }
  if ( ::fsync( fd ) != 0 )
  {
    ::close( fd );
    unlinkUtf8( tempTemplate );
    return false;
  }
  if ( ::close( fd ) != 0 )
  {
    unlinkUtf8( tempTemplate );
    return false;
  }

#if defined( _WIN32 )
  // MoveFileEx with REPLACE_EXISTING is the closest Windows analogue of a
  // single-syscall overwrite rename. The W form: both paths are UTF-8.
  const bool replaced = moveFileReplaceUtf8( tempTemplate, targetPath );
#else
  const bool replaced = moveFileReplaceUtf8( tempTemplate, targetPath );
#endif
  if ( !replaced )
  {
    unlinkUtf8( tempTemplate );
    return false;
  }
#if !defined( _WIN32 )
  // Best-effort directory fsync so the rename itself survives power loss
  // (review F-13: atomicity without durability of the directory entry).
  const int dirFd = ::open( dir.c_str(), O_RDONLY );
  if ( dirFd >= 0 )
  {
    ::fsync( dirFd );
    ::close( dirFd );
  }
#endif
  return true;
}

std::string AutosaveStore::sidecarDirFor( const std::string &projectPath )
{
  if ( projectPath.empty() )
    return std::string();
  const std::string base = completeBaseNameOf( projectPath );
  if ( base.empty() || base == "." || base == ".." )
    return std::string();
  const std::string dir = parentDirectoryOf( projectPath );
  if ( dir.empty() )
    return std::string();
  return dir + "/" + base + kSidecarSuffix;
}

std::string AutosaveStore::sidecarProjectPathFor( const std::string &projectPath )
{
  const std::string dir = sidecarDirFor( projectPath );
  return dir.empty() ? std::string() : dir + "/" + kProjectFileName;
}

std::string AutosaveStore::sidecarStatePathFor( const std::string &projectPath )
{
  const std::string dir = sidecarDirFor( projectPath );
  return dir.empty() ? std::string() : dir + "/" + kStateFileName;
}

bool AutosaveStore::sidecarExists( const std::string &projectPath )
{
  const std::string statePath = sidecarStatePathFor( projectPath );
  return !statePath.empty() && isRegularFile( statePath );
}

AutosaveWriteResult AutosaveStore::invalidateSidecar( const std::string &projectPath )
{
  AutosaveWriteResult result;
  const std::string statePath = sidecarStatePathFor( projectPath );
  if ( statePath.empty() )
  {
    result.error = "invalid project path";
    return result;
  }
  if ( unlinkUtf8( statePath ) != 0 && errno != ENOENT )
  {
    result.error = std::string( "cannot invalidate marker: " ) + std::strerror( errno );
    return result;
  }
  result.ok = true;
  return result;
}

AutosaveWriteResult AutosaveStore::writeSidecarState( const std::string &projectPath,
                                                      const AutosaveSummary &summary )
{
  AutosaveWriteResult result;
  const std::string dir = sidecarDirFor( projectPath );
  const std::string statePath = sidecarStatePathFor( projectPath );
  if ( dir.empty() || statePath.empty() )
  {
    result.error = "invalid project path";
    return result;
  }

  Json::Value root( Json::objectValue );
  root[ "schema" ] = kSchema;
  root[ "savedAtMs" ] = static_cast<Json::Int64>( summary.savedAtMs );
  root[ "sourceProjectPath" ] = summary.sourceProjectPath;
  root[ "summary" ] = summary.summary;

  if ( !writeFileSyncAtomic( statePath, compactJson( root ) ) )
  {
    result.error = "cannot write " + statePath;
    return result;
  }
  result.ok = true;
  return result;
}

AutosaveWriteResult AutosaveStore::writeSidecar( const std::string &projectPath,
                                                 const std::string &projectFileBytes,
                                                 const AutosaveSummary &summary )
{
  AutosaveWriteResult result;
  const std::string dir = sidecarDirFor( projectPath );
  const std::string copyPath = sidecarProjectPathFor( projectPath );
  if ( dir.empty() || copyPath.empty() )
  {
    result.error = "invalid project path";
    return result;
  }

  std::error_code ec;
  std::filesystem::create_directories( sicnu::portable::pathFromUtf8( dir ), ec );
  if ( ec )
  {
    result.error = "cannot create " + dir + ": " + ec.message();
    return result;
  }

  // Crash-or-valid ordering: invalidate FIRST, then copy, then marker.
  const AutosaveWriteResult invalidated = invalidateSidecar( projectPath );
  if ( !invalidated.ok )
  {
    result.error = invalidated.error;
    return result;
  }
  if ( !writeFileSyncAtomic( copyPath, projectFileBytes ) )
  {
    result.error = "cannot write " + copyPath;
    return result;
  }
  AutosaveSummary stamped = summary;
  if ( stamped.savedAtMs == 0 )
    stamped.savedAtMs = autosaveNowMs();
  const AutosaveWriteResult marked = writeSidecarState( projectPath, stamped );
  if ( !marked.ok )
  {
    result.error = marked.error;
    return result;
  }
  result.ok = true;
  return result;
}

AutosaveReadResult AutosaveStore::readSidecar( const std::string &projectPath )
{
  AutosaveReadResult result;
  const std::string statePath = sidecarStatePathFor( projectPath );
  if ( statePath.empty() )
  {
    // A path that cannot produce a sidecar simply has none (review F-14) —
    // Missing reads honestly, Corrupted would imply files worth keeping.
    result.status = AutosaveReadStatus::Missing;
    result.error = "invalid project path";
    return result;
  }
  if ( !isRegularFile( statePath ) )
  {
    result.status = AutosaveReadStatus::Missing;
    return result;
  }

  std::ifstream in( sicnu::portable::pathFromUtf8( statePath ), std::ios::binary );
  if ( !in )
  {
    result.status = AutosaveReadStatus::Corrupted;
    result.error = "cannot open " + statePath;
    return result;
  }
  std::ostringstream buffer;
  buffer << in.rdbuf();
  std::string parseError;
  const Json::Value root = parseJson( buffer.str(), &parseError );
  if ( !root.isObject() )
  {
    result.status = AutosaveReadStatus::Corrupted;
    result.error = "state.json is not a JSON object" +
                   ( parseError.empty() ? std::string() : ": " + parseError );
    return result;
  }
  const Json::Value &schema = root[ "schema" ];
  if ( !schema.isString() || schema.asString() != kSchema )
  {
    result.status = AutosaveReadStatus::Corrupted;
    result.error = "unsupported schema";
    return result;
  }
  if ( !root[ "savedAtMs" ].isInt64() || !root[ "sourceProjectPath" ].isString() )
  {
    result.status = AutosaveReadStatus::Corrupted;
    result.error = "missing required fields";
    return result;
  }

  result.status = AutosaveReadStatus::Ok;
  result.summary.savedAtMs = root[ "savedAtMs" ].asInt64();
  result.summary.sourceProjectPath = root[ "sourceProjectPath" ].asString();
  result.summary.summary = root[ "summary" ].isString() ? root[ "summary" ].asString()
                                                        : std::string();
  return result;
}

bool AutosaveStore::clearSidecar( const std::string &projectPath )
{
  const std::string dir = sidecarDirFor( projectPath );
  if ( dir.empty() )
    return false;
  // Refuse the pathological self-removal forms outright.
  if ( dir == projectPath || dir + "/" == projectPath )
    return false;
  std::error_code ec;
  std::filesystem::remove_all( sicnu::portable::pathFromUtf8( dir ), ec );
  return !ec && !std::filesystem::exists( sicnu::portable::pathFromUtf8( dir ) );
}

} // namespace sicnu::app::session
