// src/verification/verify_sha256.h
#pragma once

//
// Unified Scientific Verifier (ADR 0172) — digest primitive.
//
// SHA-256 (FIPS 180-4) through the repository's single implementation,
// platform/digest.h (ADR 0218) — header-only wrapper; digest.cpp is
// compiled directly into each consuming target, so none grows a link edge
// for a digest (platform convention is sha256 for digests:
// artifactFingerprint, result_fingerprint, lab grade digest). Cross-entry
// byte equality with every other former carry-around is pinned by
// tests/test_digest_unification.cpp.
//

#include "platform/digest.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace sicnu::verify
{

/// Lowercase hex SHA-256 of @p bytes.
inline std::string sha256Hex( const std::string &bytes )
{
  return sicnu::digest::sha256Hex( bytes );
}

/// Lowercase hex SHA-256 of the raw buffer.
inline std::string sha256Hex( const std::uint8_t *data, std::size_t size )
{
  return sicnu::digest::sha256Hex( data, size );
}

} // namespace sicnu::verify
