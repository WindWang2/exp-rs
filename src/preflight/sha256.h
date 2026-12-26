// sha256.h — PreflightReport digest surface over the repository's single
// SHA-256 (platform/digest.h, ADR 0218).
//
// The preflight library is a jsoncpp leaf with one recorded exception: the
// report/request digest canonicalization rides the platform's RFC 8785
// authority via a public sicnu_data link (R12-E D8, see report.cpp). The
// wrapper is header-only and digest.cpp compiles directly into
// sicnu_preflight, so the dependency contract stays intact; its output is
// pinned byte-equal to the verify/grader/faultlab entries by the parity
// gate in tests/test_verify_chain_locale_matrix.cpp and by
// tests/test_digest_unification.cpp. Not for secrets — only tamper-evidence
// over report JSON.

#pragma once

#include "platform/digest.h"

#include <string>

namespace sicnu::preflight {

/// Lowercase hex SHA-256 of `bytes` (64 characters).
inline std::string sha256Hex( const std::string &bytes )
{
  return sicnu::digest::sha256Hex( bytes );
}

/// First 16 hex characters of sha256Hex — the repo's content-fingerprint
/// width (same convention as planner plan ids / verifier digests).
inline std::string shortDigest( const std::string &bytes )
{
  return sha256Hex( bytes ).substr( 0, 16 );
}

} // namespace sicnu::preflight
