// src/planner/sha256_util.h
#pragma once

//
// RS14-09 Scientific Task Planner — digest surface over the repository's
// single SHA-256 (platform/digest.h, ADR 0218).
//
// The repo's fingerprint convention (planFingerprint, workflowIrFingerprint,
// repair_plan fingerprint, preflight) is SHA-256 truncated to 16 lowercase
// hex chars over the compact canonical JSON serialization. This module is a
// Qt-free leaf: the wrapper is header-only and digest.cpp compiles directly
// into sicnu_planner (no new downstream link). The Qt-linked layers keep
// their QCryptographicHash convention untouched.
//
// Deterministic and endian-correct on little- and big-endian hosts.
//

#include "platform/digest.h"

#include <string>

namespace sicnu::planner {

/// Lowercase hex SHA-256 of `data` (64 chars).
inline std::string sha256Hex( const std::string &data )
{
  return sicnu::digest::sha256Hex( data );
}

/// The repo fingerprint form: first 16 hex chars of sha256Hex (lowercase).
inline std::string fingerprint16( const std::string &data )
{
  return sha256Hex( data ).substr( 0, 16 );
}

} // namespace sicnu::planner
