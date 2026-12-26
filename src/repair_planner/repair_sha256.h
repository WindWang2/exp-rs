// src/repair_planner/repair_sha256.h
#pragma once

//
// RS14-03 Scientific Repair Planner — digest surface over the repository's
// single SHA-256 (platform/digest.h, ADR 0218).
//
// The repo's fingerprint convention (agent_plan planFingerprint,
// workflow_ir, …) is SHA-256 truncated to 16 lowercase hex chars over the
// compact canonical JSON serialization. The convention lives in Qt-linked
// layers via QCryptographicHash; this module is a zero-dependency leaf, so
// the wrapper is header-only and digest.cpp compiles directly into
// sicnu_repair_planner (no new downstream link).
//
// Deterministic and endian-correct on little- and big-endian hosts.

#include "platform/digest.h"

#include <string>

namespace sicnu::repair {

/// Lowercase hex SHA-256 of `data` (64 chars).
inline std::string sha256Hex( const std::string &data )
{
  return sicnu::digest::sha256Hex( data );
}

} // namespace sicnu::repair
