// safe_mode.cpp — implementation of the one-shot safe-mode state (see
// safe_mode.h). Pure file + atomics; the engagement actions themselves
// (offline gate, preference override, plugin skip) live at the call sites
// that own those seams (main.cpp / main_window.cpp).
#include <filesystem>
#include "platform/portable.h"
#include "safe_mode.h"

#include "autosave_store.h" // writeFileSyncAtomic

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include <json/json.h>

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

std::atomic<bool> g_safeModeActive{ false };

bool fileExists( const std::string &path )
{
  std::error_code ec;
  return std::filesystem::is_regular_file( sicnu::portable::pathFromUtf8( path ), ec ) && !ec;
}

std::string joinPath( const std::string &dir, const char *fileName )
{
  if ( dir.empty() )
    return std::string();
  if ( dir.back() == '/' || dir.back() == '\\' )
    return dir + fileName;
  return dir + "/" + fileName;
}

std::string requestMarkerPath( const std::string &sessionDir )
{
  return joinPath( sessionDir, kSafeModeRequestFileName );
}

} // namespace

void setSafeModeActive( bool active )
{
  g_safeModeActive.store( active, std::memory_order_release );
}

bool safeModeActive()
{
  return g_safeModeActive.load( std::memory_order_acquire );
}

bool SafeMode::engagedFromEnvironment()
{
  const char *value = std::getenv( "SICNU_SAFE_MODE" );
  return value && std::strcmp( value, "0" ) != 0 && value[ 0 ] != '\0';
}

bool SafeMode::engagedFromArgv( int argc, char **argv )
{
  for ( int i = 1; i < argc; ++i )
  {
    if ( std::strcmp( argv[ i ], "--safe-mode" ) == 0 )
      return true;
  }
  return false;
}

bool SafeMode::writeRequestMarker( const std::string &sessionDir, long long atMs )
{
  SafeModeRequest request;
  request.valid = true;
  request.requestedAtMs = atMs;
  return writeRequestMarkerWithState( sessionDir, request );
}

bool SafeMode::writeRequestMarkerWithState( const std::string &sessionDir,
                                            const SafeModeRequest &request )
{
  if ( sessionDir.empty() )
    return false;
  Json::Value root( Json::objectValue );
  root[ "schema" ] = kSafeModeSchema;
  root[ "requestedAtMs" ] = static_cast<Json::Int64>( request.requestedAtMs );
  root[ "originalBackend" ] = request.originalBackend;
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  return writeFileSyncAtomic( requestMarkerPath( sessionDir ),
                              Json::writeString( builder, root ) );
}

SafeModeRequest SafeMode::readRequestMarker( const std::string &sessionDir )
{
  SafeModeRequest request;
  const std::string path = requestMarkerPath( sessionDir );
  if ( path.empty() || !fileExists( path ) )
    return request;

  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in )
    return request;
  std::ostringstream buffer;
  buffer << in.rdbuf();

  Json::Value root;
  Json::CharReaderBuilder builder;
  builder[ "collectComments" ] = false;
  std::istringstream stream( buffer.str() );
  std::string errors;
  if ( !Json::parseFromStream( builder, stream, &root, &errors ) || !root.isObject() )
    return request; // corrupted → invalid, never fatal (D-003)
  const Json::Value &schema = root[ "schema" ];
  if ( !schema.isString() || schema.asString() != kSafeModeSchema )
    return request;

  request.valid = true;
  request.requestedAtMs = root[ "requestedAtMs" ].isInt64() ? root[ "requestedAtMs" ].asInt64() : 0;
  request.originalBackend =
    root[ "originalBackend" ].isString() ? root[ "originalBackend" ].asString() : std::string();
  return request;
}

bool SafeMode::clearRequestMarker( const std::string &sessionDir )
{
  if ( sessionDir.empty() )
    return false;
  std::error_code rmEc;
  std::filesystem::remove( sicnu::portable::pathFromUtf8( requestMarkerPath( sessionDir ) ), rmEc );
  if ( rmEc )
    return false;
  return true;
}

std::string forceConversationBackendNative(
  const std::function<std::string()> &readBackend,
  const std::function<void( const std::string & )> &writeBackend )
{
  const std::string current = readBackend();
  if ( current.empty() || current == kNativeBackend )
    return std::string(); // nothing to override, nothing to restore
  writeBackend( kNativeBackend );
  return current;
}

bool restoreConversationBackend(
  const std::string &originalBackend,
  const std::function<void( const std::string & )> &writeBackend )
{
  if ( originalBackend.empty() )
    return false;
  writeBackend( originalBackend );
  return true;
}

} // namespace sicnu::app::session
