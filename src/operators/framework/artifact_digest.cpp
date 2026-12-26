// src/operators/framework/artifact_digest.cpp
#include "artifact_digest.h"

#include "platform/digest.h"
#include "platform/portable.h"

#include <cctype>
#include <fstream>
#include <vector>

namespace sicnu::operators {

std::string artifactSha256Hex( const std::string &path )
{
  // The digest authority is sicnu::digest (ADR 0218); this file previously
  // carried a QCryptographicHash pass over 1 MiB chunks — same chunk size,
  // same lowercase hex, no Qt dependency. The path is UTF-8 bytes like every
  // std::string path in the repo, so it goes through the portable boundary
  // (QFile decoded UTF-8 itself; a bare std::string would not, on Windows).
  std::ifstream file( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !file )
    return std::string();
  sicnu::digest::Sha256 hash;
  std::vector<char> buffer( 1024 * 1024 );
  while ( true )
  {
    file.read( buffer.data(), static_cast<std::streamsize>( buffer.size() ) );
    const std::streamsize got = file.gcount();
    if ( got < 0 )
      return std::string();
    if ( got > 0 )
      hash.update( buffer.data(), static_cast<std::size_t>( got ) );
    if ( !file )
      break;
  }
  if ( file.bad() )
    return std::string();
  return hash.finalizeHex();
}

bool isSha256Hex( const std::string &digest )
{
  if ( digest.size() != 64 )
    return false;
  for ( char c : digest )
  {
    if ( !std::isxdigit( static_cast<unsigned char>( c ) ) )
      return false;
  }
  return true;
}

} // namespace sicnu::operators
