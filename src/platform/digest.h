#pragma once

// platform/digest.h — the repository's single SHA-256 implementation (ADR 0218).
//
// Until this file existed the FIPS 180-4 algorithm was carried by eleven
// copies (geospatial, faultlab, grader, lab, planner, preflight,
// repair_planner, the repair-approval MAC, the export vault's HMAC/PBKDF2,
// the export archive and the plugin packager). One implementation means one
// thing to audit, and no two copies that can disagree. Every repo-owned
// SHA-256 implementation converges here — the former sites are thin inline
// wrappers or direct sicnu::digest call sites (ADR 0218, D1). Qt-side code
// that asks QCryptographicHash for a digest is a caller of a library, not an
// implementation, and is untouched.
//
// No Qt, no GDAL, no jsoncpp — a std-only leaf, so leaf libraries that must
// not grow a downstream link compile digest.cpp directly into themselves
// (the same discipline the shared sha256.cpp already followed). Not for
// adversarial crypto use: most digests here are identity/drift evidence,
// not a trust root (same discipline as lab/sha256.h).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sicnu::digest
{

/// Streaming SHA-256 (FIPS 180-4). Feed with update(), finish with
/// finalize()/finalizeHex(); one-shot helpers below cover the common cases.
/// Copyable on purpose: HMAC/PBKDF2 reuse the state after update(key block)
/// as a midstate (same block count as the cached-midstate implementations
/// this class replaces). Not thread-safe per instance — use one per thread.
class Sha256
{
  public:
    Sha256();

    void update( const void *data, std::size_t length );
    void update( const std::string &text ) { update( text.data(), text.size() ); }

    /// Completes the hash into 32 raw bytes — the form the key-derivation
    /// paths use: no allocation, so no intermediate digest is ever left in
    /// a heap buffer. The instance resets to the initial state afterwards
    /// (reusable).
    void finalize( unsigned char *out32 );

    /// Completes the hash and returns the 32 raw bytes. Resets like above.
    std::vector<unsigned char> finalize();

    /// Completes the hash and returns 64 lowercase hex characters. Resets
    /// like above.
    std::string finalizeHex();

  private:
    void processBlock( const unsigned char *block );
    std::uint32_t mState[8];
    unsigned char mBuffer[64];
    std::uint64_t mTotalBytes;
    std::size_t mBufferUsed;
};

/// One-shot SHA-256 of a byte range — 32 raw bytes.
std::vector<unsigned char> sha256Bytes( const void *data, std::size_t length );

/// One-shot SHA-256 of a byte range — lowercase hex (64 chars).
std::string sha256Hex( const void *data, std::size_t length );

/// One-shot SHA-256 of a string or byte view — lowercase hex (64 chars).
/// A single string_view overload on purpose: with a (const std::string&)
/// overload next to it, plain character literals become ambiguous
/// ("abc" converts to both). std::string, char arrays and literals all
/// convert to string_view; buffers use the (void*, length) form above.
std::string sha256Hex( std::string_view text );

/// Lowercase hex of raw bytes.
std::string toHex( const std::vector<unsigned char> &bytes );

} // namespace sicnu::digest
