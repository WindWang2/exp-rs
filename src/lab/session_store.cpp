/***************************************************************************
  lab/session_store.cpp — atomic persistence for LabSessions. See the header.
***************************************************************************/

#include "session_store.h"

#include "agent/harness/jsonio.h"

#include "platform/durable_sidecar.h"
#include "platform/portable.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <fstream>
#include <memory>
#include <sstream>

#include <filesystem>
#include <sys/types.h>

namespace sicnu::lab
{
namespace
{

bool isSafeSessionName( const std::string &s )
{
  if ( s.empty() || s.size() > 64 || s == "." || s == ".." || s.front() == '.'
       || s.back() == '.' )
    return false;
  static const std::set<std::string> reserved = {
    "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6",
    "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7",
    "LPT8", "LPT9"
  };
  const std::string stem = s.substr( 0, s.find( '.' ) );
  std::string upper = stem;
  std::transform( upper.begin(), upper.end(), upper.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::toupper( c ) ); } );
  if ( reserved.count( upper ) != 0 )
    return false;
  for ( const char ch : s )
  {
    const bool ok = ( ch >= 'a' && ch <= 'z' ) || ( ch >= 'A' && ch <= 'Z' ) ||
                    ( ch >= '0' && ch <= '9' ) || ch == '_' || ch == '-' || ch == '.';
    if ( !ok )
      return false;
  }
  return true;
}

/// "<labId>/<studentId>/<seq>" → "<labId>/<studentId>-<seq>.session.json".
/// Components are re-validated here: a sessionId coming off disk is untrusted
/// input, and it must never shape a filesystem path outside the store root.
bool sessionPathFromId( const std::string &rootDir, const std::string &sessionId,
                        std::string &outPath )
{
  std::istringstream stream( sessionId );
  std::string labId, studentId, seq;
  std::getline( stream, labId, '/' );
  std::getline( stream, studentId, '/' );
  std::getline( stream, seq, '/' );
  if ( !stream.eof() && !stream.fail() )
  {
    std::string extra;
    std::getline( stream, extra, '/' );
    if ( !extra.empty() )
      return false;
  }
  if ( !isSafeSessionName( labId ) || !isSafeSessionName( studentId ) )
    return false;
  if ( seq.empty() || seq.size() > 18 )
    return false;
  for ( const char ch : seq )
  {
    if ( ch < '0' || ch > '9' )
      return false;
  }
  outPath = rootDir + "/" + labId + "/" + studentId + "-" + seq + ".session.json";
  return true;
}

bool readJsonFile( const std::string &path, Json::Value &out, std::string &error )
{
  // #2862: shared bounded reader + bounded read. The istreambuf slurp used
  // to buffer the whole file before any check; now the size is checked
  // first (16 MiB — session documents carry captured lab state, same lane
  // as the teaching sidecar caps) and a stream that cannot report its size
  // or rewind (a non-seekable path) is refused, so the slurp is bounded by
  // construction; the parse runs through the shared reader: pinned depth
  // 64, comments off, a depth bomb degrading to the typed corruption
  // refusal below, never an escaping Json::Exception. The file is opened
  // through portable::pathFromUtf8 — non-ASCII session paths must resolve
  // on Windows too (jsonio.h's readFileBounded opens the narrow path).
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary | std::ios::ate );
  if ( !in.good() )
  {
    error = "cannot read file";
    return false;
  }
  if ( in.tellg() > std::streamoff( 16 * 1024 * 1024 ) )
  {
    error = "session document exceeds the 16 MiB cap";
    return false;
  }
  in.seekg( 0 );
  if ( !in.good() )
  {
    error = "cannot read file";
    return false;
  }
  std::string bytes( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
  Json::Value doc;
  std::string parseErrors;
  if ( !sicnu::jsonio::parseBounded( bytes, doc, &parseErrors, 64, 16 * 1024 * 1024 ) )
  {
    error = "invalid JSON: " + parseErrors;
    return false;
  }
  out = std::move( doc );
  return true;
}

LabResult<LabSession> loadFromPath( const std::string &path )
{
  Json::Value doc;
  std::string error;
  if ( !readJsonFile( path, doc, error ) )
    return LabResult<LabSession>::failure(
      { LabDiag{ "lab.session.corrupt", path + ": " + error } } );
  return sessionFromJson( doc );
}

} // namespace

LabSessionStore::LabSessionStore( std::string rootDir )
  : m_rootDir( std::move( rootDir ) )
{
}

std::string LabSessionStore::defaultRoot()
{
  // One portable implementation replaces the hand-copied POSIX/Win32 pair:
  // the env read goes through the UTF-8 boundary (the ACP getenv/getcwd/
  // GetCurrentDirectoryA trio returned code-page bytes that later corrupted
  // every path built on this root for non-ASCII homes), and the working
  // directory comes from std::filesystem rendered back to UTF-8. A
  // set-but-empty SICNU_LAB_SESSION_DIR now falls through to the default
  // root instead of yielding "" (which silently made every session path
  // relative to the process CWD).
  std::string env = sicnu::portable::envUtf8( "SICNU_LAB_SESSION_DIR" );
  if ( !env.empty() )
    return env;
  std::error_code ec;
  const std::filesystem::path cwd = std::filesystem::current_path( ec );
  const std::string base =
    ec ? std::string() : sicnu::portable::pathToUtf8( cwd );
  return ( base.empty() ? std::string( "." ) : base ) + "/.sicnu/lab/sessions";
}

std::string LabSessionStore::sessionPath( const std::string &sessionId,
                                          std::vector<LabDiag> &diags ) const
{
  std::string path;
  if ( !sessionPathFromId( m_rootDir, sessionId, path ) )
    diags.push_back( LabDiag{ "lab.session.field",
                              "sessionId '" + sessionId + "' is not a safe store key" } );
  return path;
}

LabResult<LabSession> LabSessionStore::create( const LabRuntimePlan &plan, const SessionMeta &meta,
                                               const std::string &specFingerprint )
{
  std::vector<LabDiag> diags;
  if ( !isSafeSessionName( meta.labId ) || !isSafeSessionName( meta.studentId ) )
  {
    diags.push_back( LabDiag{ "lab.session.field",
                              "labId/studentId must be safe identity components" } );
    return LabResult<LabSession>::failure( std::move( diags ) );
  }

  const std::string dir = m_rootDir + "/" + meta.labId;
  std::error_code ec;
  std::filesystem::create_directories( sicnu::portable::pathFromUtf8( dir ), ec );
  if ( ec )
  {
    return LabResult<LabSession>::failure(
      { LabDiag{ "lab.session.io", "cannot create store directory '" + dir + "': " + ec.message() } } );
  }
  std::error_code typeEc;
  if ( !std::filesystem::is_directory( sicnu::portable::pathFromUtf8( dir ), typeEc ) || typeEc )
  {
    return LabResult<LabSession>::failure(
      { LabDiag{ "lab.session.io", "store path '" + dir + "' is not a readable directory" } } );
  }

  // Sequence allocation is an atomic filesystem claim, not scan-then-use.
  // `.session.json` files and unretired `.claim` placeholders both reserve a
  // sequence; the winner retries on the ordinary lost-race NameExists case.
  for ( int attempt = 0; attempt < 32; ++attempt )
  {
    long long next = 1;
    std::filesystem::directory_iterator it( dir, ec );
    if ( ec )
    {
      return LabResult<LabSession>::failure(
        { LabDiag{ "lab.session.io", "cannot scan store directory '" + dir + "': " + ec.message() } } );
    }
    const std::filesystem::directory_iterator end;
    while ( it != end )
    {
      const std::string name = sicnu::portable::pathToUtf8( it->path().filename() );
      const std::string prefix = meta.studentId + "-";
      std::string suffix = ".session.json";
      std::string comparable = name;
      if ( comparable.size() > 6 && comparable.compare( comparable.size() - 6, 6, ".claim" ) == 0 )
        comparable.resize( comparable.size() - 6 );
      if ( comparable.size() > prefix.size() + suffix.size() &&
           comparable.compare( 0, prefix.size(), prefix ) == 0 &&
           comparable.compare( comparable.size() - suffix.size(), suffix.size(), suffix ) == 0 )
      {
        const std::string digits = comparable.substr( prefix.size(), comparable.size() - prefix.size() - suffix.size() );
        if ( !digits.empty() && digits.size() <= 18 &&
             digits.find_first_not_of( "0123456789" ) == std::string::npos )
        {
          const long long value = std::strtoll( digits.c_str(), nullptr, 10 );
          if ( value > 0 && value >= next )
            next = value + 1;
        }
      }
      it.increment( ec );
      if ( ec )
      {
        return LabResult<LabSession>::failure(
          { LabDiag{ "lab.session.io", "cannot scan store directory '" + dir + "': " + ec.message() } } );
      }
    }

    auto started = startSession( plan, meta, next );
    if ( !started.ok )
      return started;
    std::vector<LabDiag> pathDiags;
    const std::string finalPath = sessionPath( started.value.sessionId, pathDiags );
    if ( !pathDiags.empty() )
      return LabResult<LabSession>::failure( std::move( pathDiags ) );
    sicnu::portable::ClaimFailure failure = sicnu::portable::ClaimFailure::Other;
    std::uint64_t osError = 0;
    if ( sicnu::portable::claimExclusiveUtf8( finalPath + ".claim", &failure, &osError ) )
    {
      started.value.labSpecFingerprint = specFingerprint;
      return LabResult<LabSession>::success( std::move( started.value ) );
    }
    if ( failure != sicnu::portable::ClaimFailure::NameExists )
    {
      return LabResult<LabSession>::failure(
        { LabDiag{ "lab.session.io", "cannot claim session sequence in '" + dir + "' (os error " +
                                       std::to_string( osError ) + ")" } } );
    }
  }
  return LabResult<LabSession>::failure(
    { LabDiag{ "lab.session.io", "cannot allocate a unique session sequence after retries" } } );
}

LabResult<> LabSessionStore::save( const LabSession &session )
{
  std::vector<LabDiag> diags;
  const std::string finalPath = sessionPath( session.sessionId, diags );
  if ( !diags.empty() )
    return LabResult<>::failure( std::move( diags ) );

  std::error_code ec;
  std::filesystem::create_directories(
    sicnu::portable::pathFromUtf8( finalPath ).parent_path(), ec );
  if ( ec )
    return LabResult<>::failure( { LabDiag{ "lab.session.io",
                                            "cannot create store directory: " + ec.message() } } );

  const std::string bytes = sessionToCanonicalBytes( session );
  // R6: the single sidecar write authority owns the sequence this used to
  // hand-roll — the unique O_EXCL staging claim (concurrent saves of one
  // session can never interleave on a shared tmp file), the fsync /
  // FlushFileBuffers durability gate, and the atomic replace publish
  // (old-or-new). The load path reads the main artifact directly, so
  // last-good rotation stays disabled — the previous generation IS the
  // last good.
  const sicnu::platform::sidecar::WriteResult result =
    sicnu::platform::sidecar::write( { finalPath, bytes, "" } );
  if ( !result )
    return LabResult<>::failure( { LabDiag{ "lab.session.io", result.error } } );
  std::error_code removeEc;
  std::filesystem::remove( sicnu::portable::pathFromUtf8( finalPath + ".claim" ), removeEc );
  return LabResult<>::success();
}

LabResult<LabSession> LabSessionStore::load( const std::string &sessionId,
                                             const std::string &currentSpecFingerprint ) const
{
  auto loaded = loadAny( sessionId );
  if ( !loaded.ok )
    return loaded;
  if ( !currentSpecFingerprint.empty() &&
       loaded.value.labSpecFingerprint != currentSpecFingerprint )
  {
    return LabResult<LabSession>::failure( { LabDiag{
      "lab.session.spec_drift",
      "session '" + sessionId + "' was started against spec fingerprint '" +
        loaded.value.labSpecFingerprint + "', current spec is '" + currentSpecFingerprint +
        "' — refusing silent mismatch" } } );
  }
  return loaded;
}

LabResult<LabSession> LabSessionStore::loadAny( const std::string &sessionId ) const
{
  std::vector<LabDiag> diags;
  const std::string path = sessionPath( sessionId, diags );
  if ( !diags.empty() )
    return LabResult<LabSession>::failure( std::move( diags ) );

  std::error_code ec;
  if ( !std::filesystem::exists( path, ec ) )
    return LabResult<LabSession>::failure(
      { LabDiag{ "lab.session.not_found", "no session file at '" + path + "'" } } );
  return loadFromPath( path );
}

std::vector<std::string> LabSessionStore::listSessionIds() const
{
  std::vector<std::string> ids;
  const Listing listing = listSessions();
  ids.reserve( listing.summaries.size() );
  for ( const Summary &summary : listing.summaries )
    ids.push_back( summary.sessionId );
  return ids;
}

LabSessionStore::Listing LabSessionStore::listSessions() const
{
  Listing listing;
  std::error_code ec;
  const bool rootExists = std::filesystem::exists( m_rootDir, ec );
  if ( ec )
  {
    listing.warnings.push_back( LabDiag{ "lab.session.io", "cannot inspect store root '" + m_rootDir +
                                                            "': " + ec.message() } );
    return listing;
  }
  if ( !rootExists )
    return listing;
  std::vector<std::filesystem::path> files;
  std::filesystem::directory_iterator outer( m_rootDir, ec );
  if ( ec )
  {
    listing.warnings.push_back( LabDiag{ "lab.session.io", "cannot scan store root '" + m_rootDir +
                                                            "': " + ec.message() } );
    return listing;
  }
  const std::filesystem::directory_iterator outerEnd;
  while ( outer != outerEnd )
  {
    const std::filesystem::directory_entry &labDir = *outer;
    if ( labDir.is_directory() )
    {
      std::error_code innerEc;
      std::filesystem::directory_iterator inner( labDir.path(), innerEc );
      if ( innerEc )
      {
        listing.warnings.push_back( LabDiag{
          "lab.session.io", "cannot scan store directory '" +
                              sicnu::portable::pathToUtf8( labDir.path() ) + "': " +
                              innerEc.message() } );
      }
      else
      {
        const std::filesystem::directory_iterator innerEnd;
        while ( inner != innerEnd )
        {
          const std::filesystem::directory_entry &entry = *inner;
          if ( entry.is_regular_file() && entry.path().extension() == ".json" &&
               sicnu::portable::pathToUtf8( entry.path().filename() ).ends_with( ".session.json" ) )
            files.push_back( entry.path() );
          inner.increment( innerEc );
          if ( innerEc )
          {
            listing.warnings.push_back( LabDiag{
              "lab.session.io", "cannot scan store directory '" +
                                  sicnu::portable::pathToUtf8( labDir.path() ) + "': " +
                                  innerEc.message() } );
            break;
          }
        }
      }
    }
    outer.increment( ec );
    if ( ec )
    {
      listing.warnings.push_back( LabDiag{ "lab.session.io", "cannot scan store root '" + m_rootDir +
                                                              "': " + ec.message() } );
      break;
    }
  }

  for ( const std::filesystem::path &file : files )
  {
    auto loaded = loadFromPath( sicnu::portable::pathToUtf8( file ) );
    if ( !loaded.ok )
    {
      for ( const LabDiag &diag : loaded.diagnostics )
        listing.warnings.push_back( diag );
      continue;
    }
    Summary summary;
    summary.sessionId = loaded.value.sessionId;
    summary.labId = loaded.value.labId;
    summary.studentId = loaded.value.studentId;
    summary.state = loaded.value.state == SessionState::Active     ? "active"
                    : loaded.value.state == SessionState::Completed ? "completed"
                                                                    : "abandoned";
    summary.planSource = loaded.value.planSource;
    summary.lastSeq = loaded.value.lastSeq;
    listing.summaries.push_back( std::move( summary ) );
  }

  std::sort( listing.summaries.begin(), listing.summaries.end(),
             []( const Summary &a, const Summary &b ) { return a.sessionId < b.sessionId; } );
  return listing;
}

} // namespace sicnu::lab
