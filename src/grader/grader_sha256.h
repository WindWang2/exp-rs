// grader_sha256.h — grader digest surface over the repository's single
// SHA-256 (platform/digest.h, ADR 0218). Qt-free on purpose: the grader
// links only jsoncpp, and the Qt-side canonicalizer
// (src/data/execution_fingerprint.h) is out of reach. Header-only wrapper;
// digest.cpp compiles directly into sicnu_grader (leaf link graph
// unchanged). The former local streaming class is retired — its one
// non-standard behavior (update-after-hexDigest is a locked no-op) was
// never exercised by production callers (all use the one-shot form or a
// single stream-then-digest pass); sicnu::digest::Sha256 documents the
// reset contract. RFC 6234 / NIST vectors stay pinned in
// tests/test_grader_schema.cpp and tests/test_digest_unification.cpp.
#pragma once

#include "platform/digest.h"

#include <string>

namespace sicnu::grader {

/// One-shot convenience: lowercase hex digest of the bytes.
inline std::string sha256Hex( const std::string &bytes )
{
  return sicnu::digest::sha256Hex( bytes );
}

} // namespace sicnu::grader
