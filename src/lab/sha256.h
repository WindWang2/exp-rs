/***************************************************************************
  lab/sha256.h
  LabSpec v3 lab runtime — digest surface over the repository's single
  SHA-256 (platform/digest.h, ADR 0218).

  The lab runtime is a Qt-free metadata layer that links jsoncpp only (the
  layer guard is the test link graph), so the wrapper stays header-only and
  digest.cpp compiles directly into sicnu_lab_runtime — no QCryptographicHash,
  no new downstream link. The former local LabSha256 streaming class is
  retired in favor of sicnu::digest::Sha256 (same update()/finalizeHex()
  surface; finalize resets the instance — see platform/digest.h). FIPS
  180-4 known-answer vectors stay pinned in tests/test_lab_runtime.cpp and
  tests/test_digest_unification.cpp. Not for adversarial crypto use —
  digests here are identity/drift evidence, not a trust root.
***************************************************************************/

#ifndef SICNU_LAB_SHA256_H
#define SICNU_LAB_SHA256_H

#include "platform/digest.h"

#include <string>
#include <string_view>

namespace sicnu::lab
{

/// One-shot SHA-256 over a byte range; returns 64 lowercase hex chars.
inline std::string sha256Hex( std::string_view bytes )
{
  return sicnu::digest::sha256Hex( bytes );
}

} // namespace sicnu::lab

#endif // SICNU_LAB_SHA256_H
