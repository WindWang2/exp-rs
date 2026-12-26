// util/sha256.h — sicnu::faultlab digest surface over the repository's
// single SHA-256 (platform/digest.h, ADR 0218).
//
// The fault-lab core stays dependency-free: this wrapper is header-only and
// digest.cpp compiles directly into sicnu_faultlab (the leaf's link graph is
// unchanged — jsoncpp only). The FIPS 180-4 known-answer vectors stay
// pinned in test_faultlab.
#pragma once

#include "platform/digest.h"

#include <cstddef>
#include <string>

namespace sicnu::faultlab
{

/// Lowercase hex SHA-256 digest (64 chars) of a byte range.
inline std::string sha256Hex( const void *data, std::size_t length )
{
  return sicnu::digest::sha256Hex( data, length );
}

/// Lowercase hex SHA-256 digest (64 chars) of a string.
inline std::string sha256Hex( const std::string &text )
{
  return sicnu::digest::sha256Hex( text );
}

} // namespace sicnu::faultlab
