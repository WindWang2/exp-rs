// output_crypto.cpp — sicnu.export-vault/1 implementation. See
// output_crypto.h for the format and threat-model summary. Every
// cryptographic building block here is a published standard (FIPS 180-4
// SHA-256, RFC 2104 HMAC, RFC 8018 PBKDF2, NIST SP 800-38A CTR through the
// backend seam) — the module composes them Encrypt-then-MAC; it invents no
// primitive (DECISIONS D-1).
#include "processing/framework/output_crypto.h"
#include "platform/jsonio.h"

#include "platform/digest.h"
#include "platform/portable.h"

#include <json/json.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined( _WIN32 )
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define _CRT_RAND_S
#include <cstdlib>
#else
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
// getentropy(3) is declared in <sys/random.h> on both glibc and macOS —
// <unistd.h> does not expose it on macOS, where the vault nonce code
// below failed to compile (Tier 3 macOS leg red on master).
#include <sys/random.h>
#endif

namespace fs = std::filesystem;

namespace sicnu::outputs
{

namespace
{

constexpr char kMagic[8] = { 'S', 'I', 'C', 'N', 'U', 'V', 'L', 'T' };
constexpr size_t kPreambleBytes = 12;   // 8 magic + u16 version + u16 flags
constexpr size_t kHeaderLenPrefix = 4;  // u32le headerJsonLen (bytes 12..15)
constexpr size_t kHeaderMacBytes = 32;
constexpr size_t kFileMacBytes = 32;
constexpr size_t kShaBlock = 64;
constexpr size_t kIoChunk = 64 * 1024;
/// Header bound (DoS guard): 500 export entries ≈ 150 KB; 16 MiB is generous.
constexpr uint32_t kMaxHeaderBytes = 16u * 1024u * 1024u;
constexpr size_t kMaxVaultEntries = 100000;
constexpr char kHdrDomain[] = "SICNU vault hdr";
constexpr char kFilDomain[] = "SICNU vault fil";

// ── SHA-256 (FIPS 180-4) via the repository's single implementation ───────
//
// The compression function used to live here (with an absorb() fast path and
// raw word-array midstate plumbing). ADR 0218 converges every digest in the
// repo on sicnu::digest::Sha256; the HMAC/PBKDF2 midstate trick survives by
// copying the small streaming object after update(key block) — the same
// one-block-per-compression cost as the cached-word form.
// ── HMAC-SHA256 (RFC 2104) with cached midstates ───────────────────────────

} // namespace

// The Impl TYPE must be defined at sicnu::outputs scope: defining a class
// member type inside an anonymous namespace would create a distinct
// internal-linkage type and leave unique_ptr<Impl> staring at an incomplete
// type (caught by the first build).
struct Hmac::Impl
{
    sicnu::digest::Sha256 innerBase; // midstate after update(ipad)
    sicnu::digest::Sha256 outerBase; // midstate after update(opad)
    sicnu::digest::Sha256 inner;     // working copy of innerBase
    bool finished = false;

    void setKey( const uint8_t *key, size_t keyLen )
    {
        uint8_t block[kShaBlock];
        if ( keyLen > kShaBlock )
        {
            // RFC 2104: keys longer than the block are replaced by their digest
            sha256Bytes( key, keyLen, block );
            keyLen = 32;
        }
        else
        {
            std::memcpy( block, key, keyLen );
        }
        std::memset( block + keyLen, 0, kShaBlock - keyLen );

        uint8_t ipad[kShaBlock];
        uint8_t opad[kShaBlock];
        for ( size_t i = 0; i < kShaBlock; ++i )
        {
            ipad[i] = block[i] ^ 0x36;
            opad[i] = block[i] ^ 0x5c;
        }
        innerBase = sicnu::digest::Sha256{};
        innerBase.update( ipad, kShaBlock );
        outerBase = sicnu::digest::Sha256{};
        outerBase.update( opad, kShaBlock );
        inner = innerBase;

        secureZero( block, sizeof( block ) );
        secureZero( ipad, sizeof( ipad ) );
        secureZero( opad, sizeof( opad ) );
    }

    void update( const uint8_t *data, size_t length )
    {
        inner.update( data, length );
    }

    void finish( uint8_t out[32] )
    {
        if ( finished )
        {
            // one-shot per instance contract; final() twice is a caller bug
            std::memset( out, 0, 32 );
            return;
        }
        finished = true;
        uint8_t digest[32];
        inner.finalize( digest );
        sicnu::digest::Sha256 outer = outerBase;
        outer.update( digest, 32 );
        outer.finalize( out );
        secureZero( digest, sizeof( digest ) );
    }
};


Hmac::Hmac( const uint8_t *key, size_t keyLen )
    : m_impl( std::make_unique<Impl>() )
{
    m_impl->setKey( key, keyLen );
}

Hmac::Hmac( const SecureBytes &key )
    : Hmac( key.data(), key.size() )
{
}

void Hmac::update( const void *data, size_t length )
{
    m_impl->update( static_cast<const uint8_t *>( data ), length );
}

void Hmac::final( uint8_t out[32] )
{
    m_impl->finish( out );
}

Hmac::~Hmac() = default;

namespace
{

// ── PBKDF2-HMAC-SHA256 (RFC 8018) ──────────────────────────────────────────

/// One HMAC evaluation with midstate reuse: the midstate is the small
/// streaming object copied after update(key block) — same compression count
/// as the former raw-word form (inner = pad block + one padded message
/// block). msg must be ≤ 55 bytes so the inner digest fits one padded block
/// (true for PBKDF2: messages are the 32-byte U values, or salt||i for the
/// first round when salt is short — handled by the generic path below).
void hmacMid( const sicnu::digest::Sha256 &innerMid, const sicnu::digest::Sha256 &outerMid,
              const uint8_t *msg, size_t msgLen, uint8_t out[32] )
{
    sicnu::digest::Sha256 inner = innerMid;
    inner.update( msg, msgLen );
    uint8_t digest[32];
    inner.finalize( digest );
    sicnu::digest::Sha256 outer = outerMid;
    outer.update( digest, 32 );
    outer.finalize( out );
    secureZero( digest, sizeof( digest ) );
}

void pbkdf2Block( const uint8_t *password, size_t passwordLen, const uint8_t *salt, size_t saltLen,
                  uint32_t iterations, uint32_t blockIndex, uint8_t out[32] )
{
    // Midstate setup per block (same ipad/opad math as Hmac::Impl).
    uint8_t block[kShaBlock];
    if ( passwordLen > kShaBlock )
    {
        sha256Bytes( password, passwordLen, block );
        passwordLen = 32;
    }
    else
    {
        std::memcpy( block, password, passwordLen );
    }
    std::memset( block + passwordLen, 0, kShaBlock - passwordLen );
    uint8_t ipad[kShaBlock];
    uint8_t opad[kShaBlock];
    for ( size_t i = 0; i < kShaBlock; ++i )
    {
        ipad[i] = block[i] ^ 0x36;
        opad[i] = block[i] ^ 0x5c;
    }
    sicnu::digest::Sha256 innerMid;
    innerMid.update( ipad, kShaBlock );
    sicnu::digest::Sha256 outerMid;
    outerMid.update( opad, kShaBlock );
    secureZero( block, sizeof( block ) );
    secureZero( ipad, sizeof( ipad ) );
    secureZero( opad, sizeof( opad ) );

    // U1 = HMAC(pw, salt || INT_32_BE(blockIndex))
    std::vector<uint8_t> first( saltLen + 4 );
    if ( saltLen > 0 )
        std::memcpy( first.data(), salt, saltLen );
    first[saltLen] = static_cast<uint8_t>( blockIndex >> 24 );
    first[saltLen + 1] = static_cast<uint8_t>( blockIndex >> 16 );
    first[saltLen + 2] = static_cast<uint8_t>( blockIndex >> 8 );
    first[saltLen + 3] = static_cast<uint8_t>( blockIndex );

    uint8_t u[32];
    uint8_t t[32];
    std::memset( t, 0, 32 );
    hmacMid( innerMid, outerMid, first.data(), first.size(), u );
    for ( size_t i = 0; i < 32; ++i )
        t[i] ^= u[i];
    for ( uint32_t round = 1; round < iterations; ++round )
    {
        hmacMid( innerMid, outerMid, u, 32, u );
        for ( size_t i = 0; i < 32; ++i )
            t[i] ^= u[i];
    }
    std::memcpy( out, t, 32 );
    secureZero( u, sizeof( u ) );
    secureZero( t, sizeof( t ) );
    secureZero( first.data(), first.size() );
}

} // namespace

// ── Public primitives ──────────────────────────────────────────────────────

void sha256Bytes( const uint8_t *data, size_t length, uint8_t out[32] )
{
    const auto digest = sicnu::digest::sha256Bytes( data, length );
    std::memcpy( out, digest.data(), 32 );
}

bool sha256FileBytes( const std::string &path, uint8_t out[32] )
{
    std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
    if ( !in )
        return false;
    sicnu::digest::Sha256 hash;
    std::vector<char> chunk( kIoChunk );
    while ( in.good() )
    {
        in.read( chunk.data(), static_cast<std::streamsize>( chunk.size() ) );
        const size_t got = static_cast<size_t>( in.gcount() );
        if ( got > 0 )
            hash.update( chunk.data(), got );
    }
    if ( !in.eof() )
        return false;
    const auto digest = hash.finalize();
    std::memcpy( out, digest.data(), 32 );
    return true;
}


void pbkdf2HmacSha256( const uint8_t *password, size_t passwordLen, const uint8_t *salt,
                       size_t saltLen, uint32_t iterations, uint8_t *out, size_t outLen )
{
    const size_t blocks = ( outLen + 31 ) / 32;
    for ( size_t i = 0; i < blocks; ++i )
    {
        uint8_t block[32];
        pbkdf2Block( password, passwordLen, salt, saltLen, iterations,
                     static_cast<uint32_t>( i + 1 ), block );
        const size_t take = std::min<size_t>( 32, outLen - i * 32 );
        std::memcpy( out + i * 32, block, take );
        secureZero( block, sizeof( block ) );
    }
}

// ── SecureBytes / zeroization / entropy ────────────────────────────────────

void secureZero( void *p, size_t size )
{
    volatile uint8_t *v = static_cast<volatile uint8_t *>( p );
    while ( size-- > 0 )
        *v++ = 0;
}

SecureBytes::SecureBytes( size_t size )
    : m_data( size, 0 )
{
}

SecureBytes::SecureBytes( const void *data, size_t size )
    : m_data( static_cast<const uint8_t *>( data ), static_cast<const uint8_t *>( data ) + size )
{
}

SecureBytes::~SecureBytes()
{
    wipe();
}

SecureBytes::SecureBytes( SecureBytes &&other ) noexcept
    : m_data( std::move( other.m_data ) )
{
}

SecureBytes &SecureBytes::operator=( SecureBytes &&other ) noexcept
{
    if ( this != &other )
    {
        wipe();
        m_data = std::move( other.m_data );
    }
    return *this;
}

void SecureBytes::wipe()
{
    if ( !m_data.empty() )
        secureZero( m_data.data(), m_data.size() );
    m_data.clear();
}

void SecureBytes::assign( const void *data, size_t size )
{
    wipe();
    m_data.resize( size );
    std::memcpy( m_data.data(), data, size );
}

void SecureBytes::resize( size_t size )
{
    if ( size < m_data.size() )
        secureZero( m_data.data() + size, m_data.size() - size );
    m_data.resize( size );
}

std::array<uint8_t, 16> randomNonce()
{
    std::array<uint8_t, 16> out{};
#if defined( _WIN32 )
    for ( size_t off = 0; off < out.size(); off += 4 )
    {
        unsigned int value = 0;
        if ( rand_s( &value ) != 0 )
        {
            std::fputs( "sicnu vault: OS entropy source (rand_s) failed\n", stderr );
            std::abort();
        }
        std::memcpy( out.data() + off, &value, 4 );
    }
#else
    if ( ::getentropy( out.data(), out.size() ) != 0 )
    {
        std::fputs( "sicnu vault: OS entropy source (getentropy) failed\n", stderr );
        std::abort();
    }
#endif
    return out;
}

std::array<uint8_t, 32> randomSalt256()
{
    std::array<uint8_t, 32> out{};
    for ( int half = 0; half < 2; ++half )
    {
        const std::array<uint8_t, 16> part = randomNonce();
        std::memcpy( out.data() + half * 16, part.data(), part.size() );
    }
    return out;
}

// ── small wire helpers ─────────────────────────────────────────────────────

namespace
{

void putU16( std::string &out, uint16_t v )
{
    out.push_back( static_cast<char>( v & 0xFF ) );
    out.push_back( static_cast<char>( ( v >> 8 ) & 0xFF ) );
}

void putU32( std::string &out, uint32_t v )
{
    out.push_back( static_cast<char>( v & 0xFF ) );
    out.push_back( static_cast<char>( ( v >> 8 ) & 0xFF ) );
    out.push_back( static_cast<char>( ( v >> 16 ) & 0xFF ) );
    out.push_back( static_cast<char>( ( v >> 24 ) & 0xFF ) );
}

uint16_t getU16( const uint8_t *p )
{
    return static_cast<uint16_t>( p[0] ) | static_cast<uint16_t>( p[1] << 8 );
}

uint32_t getU32( const uint8_t *p )
{
    return static_cast<uint32_t>( p[0] ) | ( static_cast<uint32_t>( p[1] ) << 8 ) |
           ( static_cast<uint32_t>( p[2] ) << 16 ) | ( static_cast<uint32_t>( p[3] ) << 24 );
}

const char base64Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64Encode( const uint8_t *data, size_t len )
{
    std::string out;
    out.reserve( ( ( len + 2 ) / 3 ) * 4 );
    size_t i = 0;
    while ( i + 2 < len )
    {
        const uint32_t v = ( uint32_t( data[i] ) << 16 ) | ( uint32_t( data[i + 1] ) << 8 ) | data[i + 2];
        out += base64Alphabet[( v >> 18 ) & 0x3F];
        out += base64Alphabet[( v >> 12 ) & 0x3F];
        out += base64Alphabet[( v >> 6 ) & 0x3F];
        out += base64Alphabet[v & 0x3F];
        i += 3;
    }
    if ( i + 1 == len )
    {
        const uint32_t v = uint32_t( data[i] ) << 16;
        out += base64Alphabet[( v >> 18 ) & 0x3F];
        out += base64Alphabet[( v >> 12 ) & 0x3F];
        out += "==";
    }
    else if ( i + 2 == len )
    {
        const uint32_t v = ( uint32_t( data[i] ) << 16 ) | ( uint32_t( data[i + 1] ) << 8 );
        out += base64Alphabet[( v >> 18 ) & 0x3F];
        out += base64Alphabet[( v >> 12 ) & 0x3F];
        out += base64Alphabet[( v >> 6 ) & 0x3F];
        out += "=";
    }
    return out;
}

int b64Value( char c )
{
    if ( c >= 'A' && c <= 'Z' )
        return c - 'A';
    if ( c >= 'a' && c <= 'z' )
        return c - 'a' + 26;
    if ( c >= '0' && c <= '9' )
        return c - '0' + 52;
    if ( c == '+' )
        return 62;
    if ( c == '/' )
        return 63;
    return -1;
}

bool base64Decode( const std::string &text, std::vector<uint8_t> &out )
{
    out.clear();
    if ( text.size() < 4 || text.size() % 4 != 0 )
        return false;
    const size_t len = text.size();
    size_t end = len;
    if ( text[end - 1] == '=' )
        --end;
    if ( end > 0 && text[end - 1] == '=' )
        --end;
    // only '=' may appear past the last data character
    for ( size_t i = end; i < len; ++i )
    {
        if ( text[i] != '=' )
            return false;
    }
    out.reserve( ( len / 4 ) * 3 );
    for ( size_t i = 0; i < len; i += 4 )
    {
        uint32_t combined = 0;
        int dataChars = 0;
        for ( int j = 0; j < 4; ++j )
        {
            const size_t pos = i + static_cast<size_t>( j );
            if ( pos < end )
            {
                const int v = b64Value( text[pos] );
                if ( v < 0 )
                    return false;
                combined = ( combined << 6 ) | static_cast<uint32_t>( v );
                ++dataChars;
            }
            else
            {
                combined <<= 6;
            }
        }
        out.push_back( static_cast<uint8_t>( combined >> 16 ) );
        if ( dataChars >= 3 )
            out.push_back( static_cast<uint8_t>( combined >> 8 ) );
        if ( dataChars >= 4 )
            out.push_back( static_cast<uint8_t>( combined ) );
    }
    return true;
}

std::string hexEncode( const uint8_t *data, size_t len )
{
    static const char *digits = "0123456789abcdef";
    std::string out;
    out.reserve( len * 2 );
    for ( size_t i = 0; i < len; ++i )
    {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 0x0F];
    }
    return out;
}

bool hexDecode32( const std::string &text, uint8_t out[32] )
{
    if ( text.size() != 64 )
        return false;
    for ( int i = 0; i < 32; ++i )
    {
        const auto nibble = []( char c ) -> int {
            if ( c >= '0' && c <= '9' )
                return c - '0';
            if ( c >= 'a' && c <= 'f' )
                return c - 'a' + 10;
            if ( c >= 'A' && c <= 'F' )
                return c - 'A' + 10;
            return -1;
        };
        const int hi = nibble( text[i * 2] );
        const int lo = nibble( text[i * 2 + 1] );
        if ( hi < 0 || lo < 0 )
            return false;
        out[i] = static_cast<uint8_t>( ( hi << 4 ) | lo );
    }
    return true;
}

VaultResult okResult()
{
    VaultResult result;
    result.ok = true;
    return result;
}

VaultResult failResult( VaultError error, const std::string &message )
{
    VaultResult result;
    result.ok = false;
    result.error = error;
    result.message = message;
    return result;
}

std::string le64Bytes( uint64_t v )
{
    std::string out( 8, '\0' );
    for ( int i = 0; i < 8; ++i )
        out[static_cast<size_t>( i )] = static_cast<char>( ( v >> ( i * 8 ) ) & 0xFF );
    return out;
}

bool constantTimeEquals( const uint8_t *a, const uint8_t *b, size_t len )
{
    uint8_t diff = 0;
    for ( size_t i = 0; i < len; ++i )
        diff |= static_cast<uint8_t>( a[i] ^ b[i] );
    return diff == 0;
}

// ── header (de)serialization ───────────────────────────────────────────────

/// Unpredictable scratch-name component (8 random bytes as 16 hex chars).
/// Scratch paths are never guessable, so a local attacker cannot pre-place a
/// symlink where pack/unpack will open their temporary files.
std::string scratchToken()
{
    const std::array<uint8_t, 16> raw = randomNonce();
    return hexEncode( raw.data(), 8 );
}

/// '/'-separated UTF-8 rendering of a filesystem path. Container entry names
/// follow the repo-wide std::string path convention (UTF-8), never the
/// Windows ANSI code page produced by path::generic_string().
std::string genericPathToUtf8( const fs::path &path )
{
    const std::u8string text = path.generic_u8string();
    return std::string( text.begin(), text.end() );
}

std::string serializeHeaderJson( uint16_t version, uint32_t iterations,
                                 const std::array<uint8_t, 16> &salt, const std::string &backend,
                                 const std::vector<VaultFileEntry> &files )
{
    Json::Value root( Json::objectValue );
    root["schema"] = OutputCrypto::kSchema;
    root["version"] = version;
    Json::Value kdf( Json::objectValue );
    kdf["name"] = "PBKDF2-HMAC-SHA256";
    kdf["iterations"] = Json::Value::Int64( iterations );
    kdf["salt"] = base64Encode( salt.data(), salt.size() );
    root["kdf"] = kdf;
    Json::Value cipher( Json::objectValue );
    cipher["backend"] = backend;
    root["cipher"] = cipher;
    Json::Value fileArray( Json::arrayValue );
    for ( const VaultFileEntry &entry : files )
    {
        Json::Value item( Json::objectValue );
        item["name"] = entry.name;
        item["size"] = Json::Value::Int64( static_cast<int64_t>( entry.size ) );
        item["sha256"] = entry.sha256;
        item["nonce"] = base64Encode( entry.nonce.data(), entry.nonce.size() );
        item["offset"] = Json::Value::Int64( static_cast<int64_t>( entry.offset ) );
        item["bytes"] = Json::Value::Int64( static_cast<int64_t>( entry.bytes ) );
        fileArray.append( item );
    }
    root["files"] = fileArray;

    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString( builder, root );
}

VaultError parseHeaderJson( const std::string &text, VaultHeader *out )
{
    Json::Value root;
    if ( !sicnu::jsonio::parseBounded( text, root, nullptr ) || !root.isObject() )
        return VaultError::BadHeader;

    const Json::Value schema = root["schema"];
    if ( !schema.isString() || schema.asString() != OutputCrypto::kSchema )
        return VaultError::BadHeader;

    const Json::Value version = root["version"];
    if ( !version.isInt() || version.asInt() != OutputCrypto::kVersion )
        return VaultError::UnsupportedVersion;

    const Json::Value kdf = root["kdf"];
    if ( !kdf.isObject() )
        return VaultError::BadHeader;
    const Json::Value kdfName = kdf["name"];
    if ( !kdfName.isString() || kdfName.asString() != "PBKDF2-HMAC-SHA256" )
        return VaultError::BadHeader;
    const Json::Value iterations = kdf["iterations"];
    if ( !iterations.isInt64() || iterations.asInt64() <= 0 || iterations.asInt64() > 100000000 )
        return VaultError::BadHeader;
    const Json::Value saltText = kdf["salt"];
    if ( !saltText.isString() )
        return VaultError::BadHeader;
    std::vector<uint8_t> salt;
    if ( !base64Decode( saltText.asString(), salt ) || salt.size() != 16 )
        return VaultError::BadHeader;

    const Json::Value cipher = root["cipher"];
    if ( !cipher.isObject() || !cipher["backend"].isString() ||
         cipher["backend"].asString().empty() )
        return VaultError::BadHeader;

    const Json::Value files = root["files"];
    if ( !files.isArray() )
        return VaultError::BadHeader;
    if ( files.size() > kMaxVaultEntries )
        return VaultError::BadHeader;

    VaultHeader header;
    header.version = static_cast<uint16_t>( version.asInt() );
    header.iterations = static_cast<uint32_t>( iterations.asInt64() );
    std::copy( salt.begin(), salt.end(), header.salt.begin() );
    header.backend = cipher["backend"].asString();

    // Two entries claiming the same name would silently overwrite each other
    // on unpack (overwrite=true) — the format forbids duplicates outright.
    std::vector<std::string> seenNames;
    seenNames.reserve( static_cast<size_t>( files.size() ) );

    for ( const Json::Value &item : files )
    {
        if ( !item.isObject() )
            return VaultError::BadHeader;
        VaultFileEntry entry;
        if ( !item["name"].isString() )
            return VaultError::BadHeader;
        entry.name = item["name"].asString();
        if ( !OutputCrypto::isSafeEntryName( entry.name ) )
            return VaultError::NameUnsafe;
        if ( std::find( seenNames.begin(), seenNames.end(), entry.name ) != seenNames.end() )
            return VaultError::BadHeader;
        seenNames.push_back( entry.name );
        const Json::Value size = item["size"];
        if ( !size.isInt64() || size.asInt64() < 0 )
            return VaultError::BadHeader;
        entry.size = static_cast<uint64_t>( size.asInt64() );
        if ( entry.size > OutputCrypto::kMaxFileBytes )
            return VaultError::TooLarge;
        if ( !item["sha256"].isString() )
            return VaultError::BadHeader;
        entry.sha256 = item["sha256"].asString();
        uint8_t shaRaw[32];
        if ( !hexDecode32( entry.sha256, shaRaw ) )
            return VaultError::BadHeader;
        const Json::Value nonceText = item["nonce"];
        if ( !nonceText.isString() )
            return VaultError::BadHeader;
        std::vector<uint8_t> nonce;
        if ( !base64Decode( nonceText.asString(), nonce ) || nonce.size() != 16 )
            return VaultError::BadHeader;
        std::copy( nonce.begin(), nonce.end(), entry.nonce.begin() );
        // per-file MACs live in the container (trailing each entry), not in
        // the header — see the format note in output_crypto.h / D-11.
        const Json::Value offset = item["offset"];
        const Json::Value bytes = item["bytes"];
        if ( !offset.isInt64() || offset.asInt64() < 0 || !bytes.isInt64() || bytes.asInt64() < 0 )
            return VaultError::BadHeader;
        entry.offset = static_cast<uint64_t>( offset.asInt64() );
        entry.bytes = static_cast<uint64_t>( bytes.asInt64() );
        if ( entry.bytes != entry.size )
            return VaultError::BadHeader; // CTR has no padding
        header.files.push_back( std::move( entry ) );
    }
    *out = std::move( header );
    return VaultError::None;
}

/// Reads the preamble + header JSON; validates structure but NOT the header
/// MAC (that needs the password). On success returns the raw header bytes.
VaultResult readPreambleAndHeader( const std::string &vaultPath, VaultHeader *out,
                                   std::string *headerJsonOut, uint64_t *headerMacOffsetOut )
{
    std::ifstream in( sicnu::portable::pathFromUtf8( vaultPath ), std::ios::binary );
    if ( !in )
        return failResult( VaultError::IoError, "cannot open vault: " + vaultPath );
    in.seekg( 0, std::ios::end );
    const std::streamoff fileSize = in.tellg();
    if ( fileSize < 0 )
        return failResult( VaultError::IoError, "cannot size vault: " + vaultPath );
    in.seekg( 0, std::ios::beg );

    if ( static_cast<uint64_t>( fileSize ) < kPreambleBytes + kHeaderLenPrefix + kHeaderMacBytes )
        return failResult( VaultError::BadFormat, "vault too small: " + vaultPath );

    uint8_t preamble[kPreambleBytes + kHeaderLenPrefix];
    in.read( reinterpret_cast<char *>( preamble ), sizeof( preamble ) );
    if ( !in )
        return failResult( VaultError::IoError, "vault read failed: " + vaultPath );
    if ( std::memcmp( preamble, kMagic, sizeof( kMagic ) ) != 0 )
        return failResult( VaultError::BadFormat, "not a sicnu.export-vault container" );
    const uint16_t version = getU16( preamble + 8 );
    if ( version != OutputCrypto::kVersion )
        return failResult( VaultError::UnsupportedVersion,
                           "unsupported vault version: " + std::to_string( version ) );
    const uint16_t flags = getU16( preamble + 10 );
    if ( flags != 0 )
        return failResult( VaultError::UnsupportedVersion, "unknown vault flags" );

    const uint32_t headerLen = getU32( preamble + kPreambleBytes );
    if ( headerLen == 0 || headerLen > kMaxHeaderBytes )
        return failResult( VaultError::BadHeader, "header length out of bounds" );
    const uint64_t headerJsonOffset = kPreambleBytes + kHeaderLenPrefix;
    if ( static_cast<uint64_t>( fileSize ) < headerJsonOffset + headerLen + kHeaderMacBytes )
        return failResult( VaultError::BadFormat, "vault truncated before header mac" );

    std::string headerJson( headerLen, '\0' );
    in.read( headerJson.data(), static_cast<std::streamsize>( headerLen ) );
    if ( !in )
        return failResult( VaultError::IoError, "header read failed" );

    VaultError parseError = parseHeaderJson( headerJson, out );
    if ( parseError != VaultError::None )
    {
        const std::string detail = vaultErrorToString( parseError );
        return failResult( parseError, "vault header rejected: " + detail );
    }
    // KDF runs before the header MAC can be checked, so the declared
    // iteration count is attacker-controlled on a hostile file: bound it
    // here, before any derivation, or a tampered container becomes a
    // CPU-denial gadget (adversarial review P3).
    if ( out->iterations == 0 || out->iterations > OutputCrypto::kMaxIterations )
        return failResult( VaultError::BadHeader, "kdf iterations out of bounds" );
    *headerJsonOut = std::move( headerJson );
    *headerMacOffsetOut = headerJsonOffset + headerLen;
    return okResult();
}

void deriveKeys( const std::string &password, const VaultHeader &header, SecureBytes *encKey,
                 SecureBytes *macKey )
{
    SecureBytes master( 64 );
    pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( password.data() ), password.size(),
                      header.salt.data(), header.salt.size(), header.iterations, master.data(), 64 );
    encKey->assign( master.data(), 32 );
    macKey->assign( master.data() + 32, 32 );
    master.wipe();
}

/// True when the backend name in the header can be served by @p backend.
bool backendMatches( const OutputCryptoBackend &backend, const std::string &headerBackend )
{
    return backend.name() == headerBackend;
}

} // namespace

// ── OutputCrypto entry points ──────────────────────────────────────────────

bool OutputCrypto::isSafeEntryName( const std::string &name )
{
    if ( name.empty() || name.front() == '/' || name.back() == '/' )
        return false;
    if ( name.find( '\\' ) != std::string::npos )
        return false;
    size_t start = 0;
    while ( start <= name.size() )
    {
        const size_t slash = name.find( '/', start );
        const std::string component =
            name.substr( start, slash == std::string::npos ? std::string::npos : slash - start );
        if ( component.empty() || component == "." || component == ".." )
            return false;
        if ( slash == std::string::npos )
            break;
        start = slash + 1;
    }
    return true;
}

VaultResult OutputCrypto::readHeader( const std::string &vaultPath, VaultHeader *out )
{
    if ( out == nullptr )
        return failResult( VaultError::BadHeader, "null out" );
    VaultHeader header;
    std::string headerJson;
    uint64_t headerMacOffset = 0;
    VaultResult result = readPreambleAndHeader( vaultPath, &header, &headerJson, &headerMacOffset );
    if ( result.ok )
        *out = std::move( header );
    return result;
}

VaultResult OutputCrypto::packVault( const std::string &dir, const std::string &vaultPath,
                                     const std::string &password, const VaultOptions &options )
{
    std::unique_ptr<OutputCryptoBackend> ownedBackend;
    OutputCryptoBackend *backend = options.backend;
    if ( backend == nullptr )
    {
        ownedBackend = makeDefaultCryptoBackend();
        backend = ownedBackend.get();
    }
    if ( !backend->available() )
        return failResult( VaultError::BackendUnavailable,
                           "cipher backend '" + backend->name() + "' is not available on this host" );

    const fs::path srcDir = sicnu::portable::pathFromUtf8( dir );
    const fs::path vaultFsPath = sicnu::portable::pathFromUtf8( vaultPath );
    std::error_code ec;
    if ( !fs::is_directory( srcDir, ec ) )
        return failResult( VaultError::IoError, "source directory missing: " + dir );
    if ( fs::exists( vaultFsPath, ec ) )
        return failResult( VaultError::IoError, "vault path already exists: " + vaultPath );

    // Collect relative entry names (sorted for a deterministic layout).
    std::vector<std::string> names;
    size_t skippedSymlinks = 0;
    for ( fs::recursive_directory_iterator it( srcDir, fs::directory_options::none, ec ), end;
          it != end; it.increment( ec ) )
    {
        if ( ec )
            return failResult( VaultError::IoError, "directory walk failed: " + ec.message() );
        const fs::directory_entry &entry = *it;
        if ( entry.is_symlink( ec ) )
        {
            ++skippedSymlinks;
            if ( it->is_directory( ec ) )
                it.disable_recursion_pending();
            continue;
        }
        if ( !entry.is_regular_file( ec ) )
            continue;
        const fs::path relativePath = fs::relative( entry.path(), srcDir, ec );
        if ( ec )
            return failResult( VaultError::IoError, "relative path failed: " + ec.message() );
        std::string relative = genericPathToUtf8( relativePath );
        if ( !isSafeEntryName( relative ) )
            return failResult( VaultError::NameUnsafe,
                               "unrepresentable entry name: " + relative );
        names.push_back( std::move( relative ) );
    }
    std::sort( names.begin(), names.end() );
    if ( names.size() > kMaxVaultEntries )
        return failResult( VaultError::TooLarge, "too many entries: " + std::to_string( names.size() ) );

    // Pass 1: sizes + plaintext digests.
    std::vector<VaultFileEntry> entries;
    entries.reserve( names.size() );
    for ( const std::string &name : names )
    {
        const fs::path path = srcDir / sicnu::portable::pathFromUtf8( name );
        std::error_code sizeEc;
        const uint64_t size = static_cast<uint64_t>( fs::file_size( path, sizeEc ) );
        if ( sizeEc )
            return failResult( VaultError::IoError, "size failed for " + name + ": " + sizeEc.message() );
        if ( size > kMaxFileBytes )
            return failResult( VaultError::TooLarge,
                               "entry beyond the 8 GiB streaming ceiling: " + name );
        VaultFileEntry entry;
        entry.name = name;
        entry.size = size;
        uint8_t digest[32];
        if ( !sha256FileBytes( sicnu::portable::pathToUtf8( path ), digest ) )
            return failResult( VaultError::IoError, "digest failed for " + name );
        entry.sha256 = hexEncode( digest, 32 );
        entries.push_back( std::move( entry ) );
    }

    // Salt / nonces / iteration count.
    const std::array<uint8_t, 16> salt = randomNonce();
    const uint32_t iterations = options.iterations != 0 ? options.iterations : kDefaultIterations;
    if ( iterations > OutputCrypto::kMaxIterations )
        return failResult( VaultError::BadHeader, "requested kdf iterations out of bounds" );
    for ( VaultFileEntry &entry : entries )
        entry.nonce = randomNonce();

    // Layout: preamble(12) + headerLen(4) + headerJson + headerMac(32) + entries.
    // The header embeds entry offsets, and its own length depends on those
    // offsets' digit counts — iterate to the fixed point (digit counts only
    // grow, so this converges within a few passes).
    std::string headerJson;
    for ( int pass = 0; pass < 8; ++pass )
    {
        headerJson = serializeHeaderJson( kVersion, iterations, salt, backend->name(), entries );
        uint64_t offset = kPreambleBytes + kHeaderLenPrefix + headerJson.size() + kHeaderMacBytes;
        bool stable = true;
        for ( VaultFileEntry &entry : entries )
        {
            const uint64_t newOffset = offset;
            entry.bytes = entry.size; // CTR: ciphertext length equals plaintext length
            if ( entry.offset != newOffset )
            {
                entry.offset = newOffset;
                stable = false;
            }
            offset += entry.bytes + kFileMacBytes;
        }
        if ( stable && pass > 0 )
            break;
    }
    const uint32_t headerLen = static_cast<uint32_t>( headerJson.size() );

    SecureBytes encKey;
    SecureBytes macKey;
    VaultHeader headerForKeys;
    headerForKeys.salt = salt;
    headerForKeys.iterations = iterations;
    deriveKeys( password, headerForKeys, &encKey, &macKey );

    // Build the vault under an unpredictable scratch name in the vault's own
    // directory, then rename into place: an attacker-planted symlink at the
    // final path is replaced by the rename instead of being written through,
    // and a crash never leaves a half-written vault at the real path.
    const std::string buildingPath = vaultPath + "." + scratchToken() + ".building";
    const fs::path buildingFsPath = sicnu::portable::pathFromUtf8( buildingPath );
    std::ofstream out( buildingFsPath, std::ios::binary | std::ios::trunc );
    if ( !out )
        return failResult( VaultError::IoError, "cannot create vault: " + vaultPath );

    auto abortPack = [&]( VaultError error, const std::string &message ) -> VaultResult {
        out.close();
        fs::remove( buildingFsPath, ec );
        return failResult( error, message );
    };

    std::string preamble;
    preamble.reserve( kPreambleBytes + kHeaderLenPrefix + headerJson.size() );
    preamble.append( kMagic, sizeof( kMagic ) );
    putU16( preamble, kVersion );
    putU16( preamble, 0 );
    putU32( preamble, headerLen );
    preamble.append( headerJson );

    // headerMac over the exact header bytes
    {
        HmacSha256 mac( macKey );
        mac.update( kHdrDomain, sizeof( kHdrDomain ) - 1 );
        mac.update( preamble.data() + kPreambleBytes + kHeaderLenPrefix, headerJson.size() );
        uint8_t macBytes[32];
        mac.final( macBytes );
        preamble.append( reinterpret_cast<const char *>( macBytes ), 32 );
        secureZero( macBytes, sizeof( macBytes ) );
    }
    out.write( preamble.data(), static_cast<std::streamsize>( preamble.size() ) );
    if ( !out )
        return abortPack( VaultError::IoError, "vault write failed (header)" );

    // Pass 2: encrypt each file and append ciphertext + mac.
    for ( size_t i = 0; i < entries.size(); ++i )
    {
        const VaultFileEntry &entry = entries[i];
        const fs::path plainPath = srcDir / sicnu::portable::pathFromUtf8( entry.name );
        const std::string ctPath =
            vaultPath + "." + scratchToken() + "-part-" + std::to_string( i ) + ".ct";
        const fs::path ctFsPath = sicnu::portable::pathFromUtf8( ctPath );

        const std::string backendError =
            backend->encryptFile( sicnu::portable::pathToUtf8( plainPath ), ctPath, encKey, entry.nonce );
        if ( !backendError.empty() )
        {
            fs::remove( ctFsPath, ec ); // backend may have left a partial file
            return abortPack( VaultError::BackendUnavailable,
                              "cipher backend failed: " + backendError );
        }

        std::error_code ctEc;
        const uint64_t ctSize = static_cast<uint64_t>( fs::file_size( ctFsPath, ctEc ) );
        if ( ctEc || ctSize != entry.bytes )
        {
            fs::remove( ctFsPath, ctEc );
            return abortPack( VaultError::IoError,
                              "ciphertext size mismatch for " + entry.name );
        }

        // stream ciphertext into the vault while MACing it
        HmacSha256 mac( macKey );
        mac.update( kFilDomain, sizeof( kFilDomain ) - 1 );
        const std::string indexBytes = le64Bytes( i );
        mac.update( indexBytes.data(), indexBytes.size() );
        const std::string nameLenBytes = le64Bytes( entry.name.size() );
        mac.update( nameLenBytes.data(), nameLenBytes.size() );
        mac.update( entry.name.data(), entry.name.size() );
        const std::string sizeBytes = le64Bytes( entry.size );
        mac.update( sizeBytes.data(), sizeBytes.size() );
        mac.update( entry.sha256.data(), entry.sha256.size() );
        mac.update( entry.nonce.data(), entry.nonce.size() );

        std::ifstream ctIn( ctFsPath, std::ios::binary );
        if ( !ctIn )
            return abortPack( VaultError::IoError, "ciphertext reopen failed: " + entry.name );
        std::vector<char> chunk( kIoChunk );
        while ( ctIn.good() )
        {
            ctIn.read( chunk.data(), static_cast<std::streamsize>( chunk.size() ) );
            const size_t got = static_cast<size_t>( ctIn.gcount() );
            if ( got == 0 )
                break;
            mac.update( chunk.data(), got );
            out.write( chunk.data(), static_cast<std::streamsize>( got ) );
            if ( !out )
            {
                ctIn.close();
                return abortPack( VaultError::IoError, "vault write failed: " + entry.name );
            }
        }
        uint8_t macBytes[32];
        mac.final( macBytes );
        out.write( reinterpret_cast<const char *>( macBytes ), kFileMacBytes );
        if ( !out )
            return abortPack( VaultError::IoError, "vault write failed (mac): " + entry.name );

        ctIn.close();
        fs::remove( ctFsPath, ctEc );
    }

    out.flush();
    if ( !out )
        return abortPack( VaultError::IoError, "vault flush failed" );
    out.close();

    fs::rename( buildingFsPath, vaultFsPath, ec );
    if ( ec )
    {
        fs::remove( buildingFsPath, ec );
        return failResult( VaultError::IoError, "cannot finalize vault: " + ec.message() );
    }

    encKey.wipe();
    macKey.wipe();

    VaultResult result = okResult();
    if ( skippedSymlinks > 0 )
        result.message = "skipped " + std::to_string( skippedSymlinks ) +
                         " symlink(s) (vaults never follow links)";
    return result;
}

VaultResult OutputCrypto::verifyVault( const std::string &vaultPath, const std::string &password,
                                       const VaultOptions &options )
{
    std::unique_ptr<OutputCryptoBackend> ownedBackend;
    OutputCryptoBackend *backend = options.backend;
    if ( backend == nullptr )
    {
        ownedBackend = makeDefaultCryptoBackend();
        backend = ownedBackend.get();
    }
    (void)backend; // verification needs no cipher, only MACs

    VaultHeader header;
    std::string headerJson;
    uint64_t headerMacOffset = 0;
    VaultResult read = readPreambleAndHeader( vaultPath, &header, &headerJson, &headerMacOffset );
    if ( !read.ok )
        return read;

    std::error_code ec;
    const fs::path vaultFsPath = sicnu::portable::pathFromUtf8( vaultPath );
    const uint64_t fileSize = static_cast<uint64_t>( fs::file_size( vaultFsPath, ec ) );
    if ( ec )
        return failResult( VaultError::IoError, "cannot size vault: " + ec.message() );

    // layout sanity before any MAC work — written subtraction-safe so a
    // near-2^63 offset can't wrap around the sum and slip past the bound
    for ( const VaultFileEntry &entry : header.files )
    {
        if ( entry.offset > fileSize || entry.bytes > fileSize - entry.offset ||
             kFileMacBytes > fileSize - entry.offset - entry.bytes )
            return failResult( VaultError::IoError,
                               "vault truncated inside entry " + entry.name );
    }

    SecureBytes encKey;
    SecureBytes macKey;
    deriveKeys( password, header, &encKey, &macKey );

    // header MAC first: a tampered header must fail here, before any entry work
    {
        std::ifstream in( vaultFsPath, std::ios::binary );
        if ( !in )
            return failResult( VaultError::IoError, "cannot reopen vault" );
        in.seekg( static_cast<std::streamoff>( headerMacOffset ), std::ios::beg );
        uint8_t storedMac[32];
        in.read( reinterpret_cast<char *>( storedMac ), 32 );
        if ( !in )
            return failResult( VaultError::IoError, "header mac read failed" );
        uint8_t computedMac[32];
        {
            HmacSha256 mac( macKey );
            mac.update( kHdrDomain, sizeof( kHdrDomain ) - 1 );
            mac.update( headerJson.data(), headerJson.size() );
            mac.final( computedMac );
        }
        if ( !constantTimeEquals( storedMac, computedMac, 32 ) )
        {
            encKey.wipe();
            macKey.wipe();
            return failResult( VaultError::AuthFailed, "header authentication failed" );
        }
    }

    // per-file MACs, streamed
    std::ifstream in( vaultFsPath, std::ios::binary );
    if ( !in )
        return failResult( VaultError::IoError, "cannot reopen vault" );
    for ( size_t i = 0; i < header.files.size(); ++i )
    {
        const VaultFileEntry &entry = header.files[i];
        in.seekg( static_cast<std::streamoff>( entry.offset ), std::ios::beg );
        HmacSha256 mac( macKey );
        mac.update( kFilDomain, sizeof( kFilDomain ) - 1 );
        const std::string indexBytes = le64Bytes( i );
        mac.update( indexBytes.data(), indexBytes.size() );
        const std::string nameLenBytes = le64Bytes( entry.name.size() );
        mac.update( nameLenBytes.data(), nameLenBytes.size() );
        mac.update( entry.name.data(), entry.name.size() );
        const std::string sizeBytes = le64Bytes( entry.size );
        mac.update( sizeBytes.data(), sizeBytes.size() );
        mac.update( entry.sha256.data(), entry.sha256.size() );
        mac.update( entry.nonce.data(), entry.nonce.size() );

        std::vector<char> chunk( kIoChunk );
        uint64_t remaining = entry.bytes;
        while ( remaining > 0 )
        {
            const size_t want = static_cast<size_t>( std::min<uint64_t>( remaining, kIoChunk ) );
            in.read( chunk.data(), static_cast<std::streamsize>( want ) );
            if ( in.gcount() != static_cast<std::streamsize>( want ) )
            {
                encKey.wipe();
                macKey.wipe();
                return failResult( VaultError::IoError,
                                   "vault truncated inside entry " + entry.name );
            }
            mac.update( chunk.data(), want );
            remaining -= want;
        }
        uint8_t storedMac[32];
        in.read( reinterpret_cast<char *>( storedMac ), 32 );
        if ( in.gcount() != 32 )
        {
            encKey.wipe();
            macKey.wipe();
            return failResult( VaultError::IoError, "vault truncated after entry " + entry.name );
        }
        uint8_t computedMac[32];
        mac.final( computedMac );
        if ( !constantTimeEquals( storedMac, computedMac, 32 ) )
        {
            encKey.wipe();
            macKey.wipe();
            return failResult( VaultError::AuthFailed,
                               "authentication failed for entry " + entry.name );
        }
    }

    encKey.wipe();
    macKey.wipe();
    return okResult();
}

VaultResult OutputCrypto::unpackVault( const std::string &vaultPath, const std::string &destDir,
                                       const std::string &password, const VaultOptions &options )
{
    std::unique_ptr<OutputCryptoBackend> ownedBackend;
    OutputCryptoBackend *backend = options.backend;
    if ( backend == nullptr )
    {
        ownedBackend = makeDefaultCryptoBackend();
        backend = ownedBackend.get();
    }

    VaultHeader header;
    std::string headerJson;
    uint64_t headerMacOffset = 0;
    VaultResult read = readPreambleAndHeader( vaultPath, &header, &headerJson, &headerMacOffset );
    if ( !read.ok )
        return read;
    if ( !backendMatches( *backend, header.backend ) )
        return failResult( VaultError::BadHeader,
                           "vault declares backend '" + header.backend + "' but '" +
                               backend->name() + "' was supplied" );
    if ( !backend->available() )
        return failResult( VaultError::BackendUnavailable,
                           "cipher backend '" + backend->name() + "' is not available on this host" );

    // authenticate everything BEFORE a single plaintext byte is written
    VaultResult verified = verifyVault( vaultPath, password, options );
    if ( !verified.ok )
        return verified;

    std::error_code ec;
    const fs::path dest = sicnu::portable::pathFromUtf8( destDir );
    const fs::path vaultFsPath = sicnu::portable::pathFromUtf8( vaultPath );
    if ( fs::exists( dest, ec ) )
        return failResult( VaultError::IoError, "destination already exists: " + destDir );
    if ( !fs::create_directories( dest, ec ) || ec )
        return failResult( VaultError::IoError,
                           "cannot create destination: " + destDir + ": " + ec.message() );

    SecureBytes encKey;
    SecureBytes macKey;
    deriveKeys( password, header, &encKey, &macKey );

    std::vector<fs::path> created;
    auto abortUnpack = [&]( VaultError error, const std::string &message ) -> VaultResult {
        for ( const fs::path &path : created )
            fs::remove( path, ec );
        fs::remove( dest, ec );
        encKey.wipe();
        macKey.wipe();
        return failResult( error, message );
    };

    for ( size_t i = 0; i < header.files.size(); ++i )
    {
        const VaultFileEntry &entry = header.files[i];
        // Scratch files live in the (freshly created) destination directory:
        // same filesystem as the final rename target (no EXDEV on a vault
        // delivered from another mount), and the names are unpredictable so
        // a local attacker cannot pre-place symlinks for the backend to
        // write through.
        const fs::path ctFsPath = dest / ( ".sicnu-vault-" + scratchToken() + "-part-" +
                                           std::to_string( i ) + ".ct" );
        const std::string ctPath = sicnu::portable::pathToUtf8( ctFsPath );
        created.push_back( ctFsPath );

        // extract this entry's ciphertext to a scratch file for the backend
        {
            std::ifstream in( vaultFsPath, std::ios::binary );
            if ( !in )
                return abortUnpack( VaultError::IoError, "cannot reopen vault" );
            in.seekg( static_cast<std::streamoff>( entry.offset ), std::ios::beg );
            std::ofstream ctOut( ctFsPath, std::ios::binary | std::ios::trunc );
            if ( !ctOut )
                return abortUnpack( VaultError::IoError, "cannot write scratch ciphertext" );
            std::vector<char> chunk( kIoChunk );
            uint64_t remaining = entry.bytes;
            while ( remaining > 0 )
            {
                const size_t want = static_cast<size_t>( std::min<uint64_t>( remaining, kIoChunk ) );
                in.read( chunk.data(), static_cast<std::streamsize>( want ) );
                if ( in.gcount() != static_cast<std::streamsize>( want ) )
                {
                    ctOut.close();
                    fs::remove( ctFsPath, ec );
                    return abortUnpack( VaultError::IoError,
                                        "vault truncated inside entry " + entry.name );
                }
                ctOut.write( chunk.data(), static_cast<std::streamsize>( want ) );
                remaining -= want;
            }
            ctOut.close();
        }

        const fs::path target = dest / sicnu::portable::pathFromUtf8( entry.name );
        const fs::path partPath = dest / ( ".sicnu-vault-" + scratchToken() + "-part-" +
                                           std::to_string( i ) + ".plain" );
        created.push_back( partPath );
        fs::create_directories( target.parent_path(), ec );
        if ( ec )
            return abortUnpack( VaultError::IoError,
                                "cannot create subdirectory for " + entry.name );
        if ( fs::exists( target, ec ) && !options.overwrite )
        {
            fs::remove( ctFsPath, ec );
            return abortUnpack( VaultError::IoError, "destination entry exists: " + entry.name );
        }

        const std::string backendError =
            backend->decryptFile( ctPath, sicnu::portable::pathToUtf8( partPath ), encKey, entry.nonce );
        fs::remove( ctFsPath, ec );
        if ( !backendError.empty() )
            return abortUnpack( VaultError::IoError,
                                "cipher backend failed for " + entry.name + ": " + backendError );

        // double integrity: header sha256 over the decrypted bytes
        uint8_t digest[32];
        if ( !sha256FileBytes( sicnu::portable::pathToUtf8( partPath ), digest ) ||
             hexEncode( digest, 32 ) != entry.sha256 )
        {
            fs::remove( partPath, ec );
            return abortUnpack( VaultError::AuthFailed,
                                "decrypted content fails the header digest for " + entry.name );
        }

        fs::rename( partPath, target, ec );
        if ( ec )
        {
            fs::remove( partPath, ec );
            return abortUnpack( VaultError::IoError,
                                "cannot finalize " + entry.name + ": " + ec.message() );
        }
        created.push_back( target );
    }

    encKey.wipe();
    macKey.wipe();
    return okResult();
}

// ── Default backend: system openssl ────────────────────────────────────────

namespace
{

#if defined( _WIN32 )
constexpr char kPathSeparator = ';';
#else
constexpr char kPathSeparator = ':';
#endif

int runSystemCommand( const std::string &command )
{
    const int status = std::system( command.c_str() );
#if defined( _WIN32 )
    return status;
#else
    if ( status == -1 )
        return -1;
    if ( WIFEXITED( status ) )
        return WEXITSTATUS( status );
    return -1;
#endif
}

#if !defined( _WIN32 )
/// Runs openssl directly with the password hex supplied only through an
/// inherited pipe descriptor (`-pass fd:N`). The parent process environment
/// is never mutated, so unrelated children spawned concurrently cannot
/// inherit the vault key.
int runOpenSslWithKeyFd( const std::vector<std::string> &args, const std::string &keyHex )
{
    int pipeFds[2] = { -1, -1 };
    if ( ::pipe( pipeFds ) != 0 )
        return -1;
    // Keep the parent-side descriptors close-on-exec: only the openssl
    // child receives a deliberate dup through the spawn file actions. An
    // unrelated child spawned concurrently must not inherit the key pipe.
    if ( ::fcntl( pipeFds[0], F_SETFD, FD_CLOEXEC ) != 0 ||
         ::fcntl( pipeFds[1], F_SETFD, FD_CLOEXEC ) != 0 )
    {
        ::close( pipeFds[0] );
        ::close( pipeFds[1] );
        return -1;
    }

    size_t written = 0;
    bool writeFailed = false;
    while ( written < keyHex.size() )
    {
        const ssize_t n = ::write( pipeFds[1], keyHex.data() + written, keyHex.size() - written );
        if ( n < 0 )
        {
            if ( errno == EINTR )
                continue;
            writeFailed = true;
            break;
        }
        written += static_cast<size_t>( n );
    }
    ::close( pipeFds[1] );
    if ( writeFailed )
    {
        ::close( pipeFds[0] );
        return -1;
    }

    std::vector<std::string> argvStorage = args;
    int childPassFd = pipeFds[0] == 19 ? 18 : 19;
    const std::string passFd = std::to_string( childPassFd );
    for ( std::string &arg : argvStorage )
        if ( const size_t pos = arg.find( "@PASSFD@" ); pos != std::string::npos )
            arg.replace( pos, 8, passFd );

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init( &actions );
    posix_spawn_file_actions_adddup2( &actions, pipeFds[0], childPassFd );
    if ( pipeFds[0] != childPassFd )
        posix_spawn_file_actions_addclose( &actions, pipeFds[0] );
    const int devNull = ::open( "/dev/null", O_WRONLY | O_CLOEXEC );
    if ( devNull >= 0 )
        posix_spawn_file_actions_adddup2( &actions, devNull, STDERR_FILENO );

    std::vector<char *> argv;
    argv.reserve( argvStorage.size() + 1 );
    for ( std::string &arg : argvStorage )
        argv.push_back( arg.data() );
    argv.push_back( nullptr );

    pid_t pid = -1;
    const int spawnError = posix_spawnp( &pid, argv[0], &actions, nullptr, argv.data(), environ );
    posix_spawn_file_actions_destroy( &actions );
    if ( devNull >= 0 )
        ::close( devNull );
    ::close( pipeFds[0] );
    if ( spawnError != 0 )
        return -1;

    int status = 0;
    while ( ::waitpid( pid, &status, 0 ) < 0 )
    {
        if ( errno != EINTR )
            return -1;
    }
    if ( WIFEXITED( status ) )
        return WEXITSTATUS( status );
    return -1;
}
#else
std::wstring wideAscii( const std::string &text )
{
    return std::wstring( text.begin(), text.end() );
}

void appendWideArgument( std::wstring &command, const std::wstring &arg )
{
    command += L" \"";
    for ( const wchar_t c : arg )
    {
        if ( c == L'"' )
            command += L"\\\"";
        else
            command += c;
    }
    command += L"\"";
}

/// Runs openssl with a private environment block. The key is present only in
/// the openssl child's environment; the parent process environment is never
/// mutated and therefore cannot be inherited by unrelated concurrent children.
int runOpenSslWithKeyEnvironment( const std::vector<std::string> &args, const std::string &keyHex )
{
    std::wstring command;
    for ( size_t i = 0; i < args.size(); ++i )
    {
        if ( i == 0 )
            command = sicnu::portable::wideFromUtf8( args[i] );
        else
            appendWideArgument( command, sicnu::portable::wideFromUtf8( args[i] ) );
    }
    std::vector<wchar_t> mutableCommand( command.begin(), command.end() );
    mutableCommand.push_back( L'\0' );

    std::vector<wchar_t> environment;
    if ( LPWCH parent = ::GetEnvironmentStringsW() )
    {
        for ( const wchar_t *entry = parent; *entry != L'\0'; )
        {
            const size_t len = std::wcslen( entry );
            const std::wstring row( entry, len );
            const size_t equals = row.find( L'=' );
            const std::wstring name = row.substr( 0, equals );
            if ( _wcsicmp( name.c_str(), L"SICNU_EXPORT_VAULT_KEK" ) != 0 )
            {
                environment.insert( environment.end(), row.begin(), row.end() );
                environment.push_back( L'\0' );
            }
            entry += len + 1;
        }
        ::FreeEnvironmentStringsW( parent );
    }
    std::wstring keyRow = L"SICNU_EXPORT_VAULT_KEK=" + wideAscii( keyHex );
    environment.insert( environment.end(), keyRow.begin(), keyRow.end() );
    environment.push_back( L'\0' );
    environment.push_back( L'\0' );
    ::SecureZeroMemory( keyRow.data(), keyRow.size() * sizeof( wchar_t ) );

    STARTUPINFOW startup{};
    startup.cb = sizeof( startup );
    PROCESS_INFORMATION process{};
    const BOOL created = ::CreateProcessW(
        nullptr, mutableCommand.data(), nullptr, nullptr, FALSE,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, environment.data(),
        nullptr, &startup, &process );
    ::SecureZeroMemory( environment.data(), environment.size() * sizeof( wchar_t ) );
    if ( !created )
        return -1;
    ::WaitForSingleObject( process.hProcess, INFINITE );
    DWORD exitCode = 1;
    ::GetExitCodeProcess( process.hProcess, &exitCode );
    ::CloseHandle( process.hThread );
    ::CloseHandle( process.hProcess );
    return static_cast<int>( exitCode );
}
#endif

/// Process-wide openssl availability probe (one `openssl version` per run).
struct ProbeCache
{
    bool probed = false;
    bool available = false;
};

ProbeCache &probeCache()
{
    static ProbeCache cache;
    return cache;
}

class OpenSslCliBackend : public OutputCryptoBackend
{
public:
    std::string name() const override { return OutputCrypto::kDefaultBackend; }

    bool available() override
    {
        ProbeCache &cache = probeCache();
        if ( cache.probed )
            return cache.available;
        // The command runs via PATH first; only a plain success probe counts.
        std::string command = "openssl version";
#if defined( _WIN32 )
        command += " >nul 2>nul";
#else
        command += " >/dev/null 2>&1";
#endif
        cache.available = runSystemCommand( command ) == 0;
        cache.probed = true;
        return cache.available;
    }

    std::string encryptFile( const std::string &plainPath, const std::string &ctPath,
                             const SecureBytes &encKey,
                             const std::array<uint8_t, 16> &nonce ) override
    {
        return runEnc( plainPath, ctPath, encKey, nonce, false );
    }

    std::string decryptFile( const std::string &ctPath, const std::string &plainPath,
                             const SecureBytes &encKey,
                             const std::array<uint8_t, 16> &nonce ) override
    {
        return runEnc( ctPath, plainPath, encKey, nonce, true );
    }

private:
    static const char *keyEnvVar() { return "SICNU_EXPORT_VAULT_KEK"; }

    std::string runEnc( const std::string &inPath, const std::string &outPath,
                        const SecureBytes &encKey, const std::array<uint8_t, 16> &nonce,
                        bool decrypt )
    {
        if ( !available() )
            return "system openssl is not available";

        // The key is never argv, never disk, and never part of the PARENT
        // process environment (DECISIONS D-2 plus the concurrent-child
        // inheritance hardening). POSIX passes it through a pipe fd; Windows
        // builds a private environment block for the openssl child only.
        std::string keyHex = hexEncode( encKey.data(), encKey.size() );
        std::string nonceHex = hexEncode( nonce.data(), nonce.size() );

        std::vector<std::string> args{ "openssl", "enc" };
        if ( decrypt )
            args.push_back( "-d" );
        args.insert( args.end(), { "-aes-256-ctr", "-nosalt", "-pbkdf2", "-iter", "1",
                                   "-md", "sha256" } );
#if defined( _WIN32 )
        args.insert( args.end(), { "-pass", std::string( "env:" ) + keyEnvVar() } );
#else
        args.insert( args.end(), { "-pass", "fd:@PASSFD@" } );
#endif
        args.insert( args.end(), { "-iv", nonceHex, "-in", inPath, "-out", outPath } );

#if defined( _WIN32 )
        const int status = runOpenSslWithKeyEnvironment( args, keyHex );
#else
        const int status = runOpenSslWithKeyFd( args, keyHex );
#endif

        secureZero( keyHex.data(), keyHex.size() );
        secureZero( nonceHex.data(), nonceHex.size() );
        if ( status != 0 )
            return "openssl enc exited with status " + std::to_string( status );
        return {};
    }
};

/// Runs @p command capturing its first stdout line (bounded, one line).
/// False when the command cannot be run or exits non-zero. Used ONLY by the
/// diagnostic probe on a fixed command string — never on user input.
bool runCommandCapturingFirstLine( const std::string &command, std::string *out )
{
#if defined( _WIN32 )
    FILE *pipe = ::_popen( command.c_str(), "r" );
#else
    FILE *pipe = ::popen( command.c_str(), "r" );
#endif
    if ( pipe == nullptr )
        return false;
    std::string line;
    int ch = 0;
    while ( line.size() < 256 && ( ch = fgetc( pipe ) ) != EOF && ch != '\n' && ch != '\r' )
        line.push_back( static_cast<char>( ch ) );
    const int closed =
#if defined( _WIN32 )
        ::_pclose( pipe );
#else
        ::pclose( pipe );
#endif
    if ( closed != 0 )
        return false;
    *out = line;
    return true;
}

/// The three executable next steps that ride every probe result and every
/// BackendUnavailable failure hint (GOAL 05 / WP-A, D-6). Static text: no
/// environment values, no user paths.
void appendBackendNextSteps( CryptoBackendStatus &status )
{
    status.nextSteps = {
        "install the system openssl tool (e.g. 'apt install openssl' on "
        "Debian/Ubuntu, 'dnf install openssl' on Fedora, 'brew install "
        "openssl' on macOS)",
        "export without encryption instead: outputs export <project> "
        "--dest=<dir> keeps the manifest verification chain",
        "an in-process crypto backend is a pending maintainer decision — "
        "see docs/security/export-encryption.md (backend facts table)",
    };
}

} // namespace

CryptoBackendStatus probeCryptoBackend( OutputCryptoBackend *backend )
{
    CryptoBackendStatus status;
    if ( backend != nullptr )
    {
        // Custom backend: only its own availability answer exists.
        status.backend = backend->name();
        status.available = backend->available();
        if ( !status.available )
            status.missing = "cipher backend '" + status.backend + "' reported unavailable";
        appendBackendNextSteps( status );
        return status;
    }

    status.backend = OutputCrypto::kDefaultBackend;
    // Fresh diagnostic probe (deliberately NOT the encrypt path's cached
    // available()): the tool's own version line on stdout, stderr suppressed,
    // is the only success signal — same rule as the encrypt path.
    std::string version;
    if ( runCommandCapturingFirstLine( "openssl version 2>/dev/null", &version ) )
    {
        status.available = true;
        status.version = version;
    }
    else
    {
        status.missing =
            "the system openssl tool was not found (looked for: 'openssl' on PATH)";
    }
    appendBackendNextSteps( status );
    return status;
}

std::unique_ptr<OutputCryptoBackend> makeDefaultCryptoBackend()
{
    return std::make_unique<OpenSslCliBackend>();
}

const char *vaultErrorToString( VaultError error )
{
    switch ( error )
    {
        case VaultError::None:
            return "OK";
        case VaultError::BadFormat:
            return "BAD_FORMAT";
        case VaultError::UnsupportedVersion:
            return "UNSUPPORTED_VERSION";
        case VaultError::BadHeader:
            return "BAD_HEADER";
        case VaultError::NameUnsafe:
            return "NAME_UNSAFE";
        case VaultError::BackendUnavailable:
            return "BACKEND_UNAVAILABLE";
        case VaultError::AuthFailed:
            return "AUTH_FAILED";
        case VaultError::IoError:
            return "IO_ERROR";
        case VaultError::TooLarge:
            return "TOO_LARGE";
    }
    return "UNKNOWN";
}

} // namespace sicnu::outputs
