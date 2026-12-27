// src/agent_ops/repair_approval.cpp
#include "agent_ops/repair_approval.h"

#include "platform/digest.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#if !defined( _WIN32 )
#include <sys/random.h>
#else
#define _CRT_RAND_S
#include <cstdlib> // rand_s
#endif

namespace sicnu::agent_ops {
namespace {

std::atomic<long long> gInstanceCounter{0};

std::string intToString(long long value)
{
    return std::to_string(value);
}

// ---------------------------------------------------------------------------
// HMAC-SHA256 (FIPS 198-1) over the repository's single SHA-256
// (platform/digest.h, ADR 0218). The module stays Qt-free by design
// (headless closed-loop tests); the raw 32-byte digest bytes a MAC needs
// come from sicnu::digest::sha256Bytes — the private 32-byte core this file
// used to carry is retired.
// ---------------------------------------------------------------------------
void sha256(const unsigned char *data, std::size_t len, unsigned char out[32])
{
    sicnu::digest::Sha256 hash;
    hash.update(data, len);
    hash.finalize(out);
}

std::array<unsigned char, 32> hmacSha256(const std::string &key, const std::string &message)
{
    // FIPS 198-1: keys longer than the block size are hashed first; shorter
    // keys are zero-padded. Block size 64, output 32.
    std::array<unsigned char, 64> kblock{};
    if (key.size() > 64)
    {
        unsigned char hashed[32];
        sha256(reinterpret_cast<const unsigned char *>(key.data()), key.size(), hashed);
        std::memcpy(kblock.data(), hashed, 32);
    }
    else
    {
        std::memcpy(kblock.data(), key.data(), key.size());
    }
    std::array<unsigned char, 64> ipad{}, opad{};
    for (int i = 0; i < 64; ++i)
    {
        ipad[i] = static_cast<unsigned char>(kblock[i] ^ 0x36);
        opad[i] = static_cast<unsigned char>(kblock[i] ^ 0x5c);
    }
    // inner = SHA256(ipad || message)
    sicnu::digest::Sha256 inner;
    inner.update(ipad.data(), 64);
    inner.update(reinterpret_cast<const unsigned char *>(message.data()), message.size());
    unsigned char innerDigest[32];
    inner.finalize(innerDigest);
    // outer = SHA256(opad || inner)
    sicnu::digest::Sha256 outer;
    outer.update(opad.data(), 64);
    outer.update(innerDigest, sizeof(innerDigest));
    std::array<unsigned char, 32> mac{};
    outer.finalize(mac.data());
    return mac;
}

std::string hexHalf(const std::vector<unsigned char> &bytes)
{
    static const char *digits = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char b : bytes)
    {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 0xf]);
    }
    return out;
}

/// The canonical binding string the MAC covers. "v2|" separates this MAC
/// domain from the legacy unsigned digest domain (a v1 token has no nonce
/// and fails shape validation, so cross-domain confusion is impossible).
std::string canonicalBinding(const Json::Value &tokenDoc)
{
    return std::string("v2|") + tokenDoc["findings_digest"].asString() + "|" +
           intToString(tokenDoc["coordinator_id"].asInt64()) + "|" +
           intToString(tokenDoc["issued_at_ms"].asInt64()) + "|" +
           intToString(tokenDoc["expires_at_ms"].asInt64()) + "|" +
           tokenDoc["nonce"].asString();
}

std::string approvalMac(const Json::Value &tokenDoc, const std::string &secretHex)
{
    const std::array<unsigned char, 32> mac = hmacSha256(secretHex, canonicalBinding(tokenDoc));
    return hexHalf(std::vector<unsigned char>(mac.begin(), mac.end()));
}

bool constantTimeEqual(const std::string &left, const std::string &right)
{
    if (left.size() != right.size())
        return false;
    unsigned char different = 0;
    for (std::size_t i = 0; i < left.size(); ++i)
        different |= static_cast<unsigned char>(left[i]) ^ static_cast<unsigned char>(right[i]);
    return different == 0;
}

bool isHex(const std::string &text, std::size_t expectChars)
{
    if (text.size() != expectChars)
        return false;
    for (char c : text)
    {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!hex)
            return false;
    }
    return true;
}

std::string randomHex(std::size_t bytes)
{
    // OS entropy, not std::random_device: on MinGW/libstdc++ random_device
    // is a deterministic PRNG, and approval secrets would repeat across
    // process restarts (same-shaped instance ids restart at 1 too)
    std::vector<unsigned char> raw(bytes);
#if !defined( _WIN32 )
    if ( ::getentropy( raw.data(), raw.size() ) != 0 )
        return {};
#else
    for ( std::size_t i = 0; i < bytes; i += sizeof( unsigned int ) )
    {
        unsigned int value = 0;
        if ( rand_s( &value ) != 0 )
            return {};
        const std::size_t chunk = std::min( sizeof( value ), bytes - i );
        memcpy( raw.data() + i, &value, chunk );
    }
#endif
    std::string hex;
    hex.reserve(bytes * 2);
    for (const unsigned char b : raw)
    {
        char buf[3];
        std::snprintf(buf, sizeof(buf), "%02x", b);
        hex.append(buf, 2);
    }
    return hex;
}

} // namespace

long long nextRepairApprovalInstanceId()
{
    return gInstanceCounter.fetch_add(1) + 1;
}

std::string generateRepairApprovalSecretHex()
{
    return randomHex(32);
}

Json::Value mintRepairApprovalToken(const std::string &findingsDigest,
                                    long long coordinatorId, long long nowMs,
                                    long long ttlMs, const std::string &secretHex)
{
    // Fail closed: an unusable argument mints nothing, never a bare
    // "approved" marker without binding, expiry or authenticity (#1733).
    if (findingsDigest.empty() || coordinatorId <= 0 || nowMs <= 0 || ttlMs <= 0)
        return Json::Value();
    if (ttlMs > kRepairApprovalMaxTtlMs)
        return Json::Value(); // unbounded approvals are refused at the source
    if (secretHex.size() < kRepairApprovalMinSecretHex)
        return Json::Value();
    if (nowMs > std::numeric_limits<long long>::max() - ttlMs)
        return Json::Value(); // window arithmetic would overflow
    Json::Value doc(Json::objectValue);
    doc["kind"] = kRepairApprovalKind;
    doc["schema_version"] = kRepairApprovalSchema;
    doc["findings_digest"] = findingsDigest;
    doc["coordinator_id"] = static_cast<Json::Int64>(coordinatorId);
    doc["issued_at_ms"] = static_cast<Json::Int64>(nowMs);
    doc["expires_at_ms"] = static_cast<Json::Int64>(nowMs + ttlMs);
    doc["nonce"] = randomHex(8);
    doc["digest"] = approvalMac(doc, secretHex);
    return doc;
}

const char *validateRepairApprovalTokenShape(const Json::Value &tokenDoc)
{
    if (!tokenDoc.isObject() || !tokenDoc["kind"].isString() ||
        tokenDoc["kind"].asString() != kRepairApprovalKind ||
        !tokenDoc["schema_version"].isString() ||
        tokenDoc["schema_version"].asString() != kRepairApprovalSchema ||
        !tokenDoc["findings_digest"].isString() || !tokenDoc["coordinator_id"].isInt64() ||
        !tokenDoc["issued_at_ms"].isInt64() || !tokenDoc["expires_at_ms"].isInt64() ||
        !tokenDoc["nonce"].isString() || !tokenDoc["digest"].isString() ||
        !isHex(tokenDoc["digest"].asString(), 64) || !isHex(tokenDoc["nonce"].asString(), 16))
        return approval_check::kMalformed;
    const long long issued = tokenDoc["issued_at_ms"].asInt64();
    const long long expires = tokenDoc["expires_at_ms"].asInt64();
    if (issued <= 0 || expires <= issued)
        return approval_check::kMalformed;
    if (expires - issued > kRepairApprovalMaxTtlMs)
        return approval_check::kTtlExcessive;
    return approval_check::kOk;
}

const char *verifyRepairApprovalToken(const Json::Value &tokenDoc,
                                      const std::string &findingsDigest,
                                      long long coordinatorId, long long nowMs,
                                      const std::string &secretHex)
{
    const char *shape = validateRepairApprovalTokenShape(tokenDoc);
    if (std::string(shape) != approval_check::kOk)
        return shape;

    if (!constantTimeEqual(tokenDoc["digest"].asString(), approvalMac(tokenDoc, secretHex)))
        return approval_check::kTampered;

    if (tokenDoc["findings_digest"].asString() != findingsDigest)
        return approval_check::kWrongPlan;

    if (tokenDoc["coordinator_id"].asInt64() != coordinatorId)
        return approval_check::kWrongCoordinator;

    // No usable clock means expiry cannot be proven false: the token is
    // treated as expired (fail closed), never as "still valid".
    if (nowMs <= 0 || nowMs > tokenDoc["expires_at_ms"].asInt64())
        return approval_check::kExpired;

    return approval_check::kOk;
}

} // namespace sicnu::agent_ops
