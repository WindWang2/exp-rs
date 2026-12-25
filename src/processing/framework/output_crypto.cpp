// output_crypto.cpp — sicnu.export-vault/1 implementation. See
// output_crypto.h for the format and threat-model summary. Every
// cryptographic building block here is a published standard (FIPS 180-4
// SHA-256, RFC 2104 HMAC, RFC 8018 PBKDF2, NIST SP 800-38A CTR through the
// backend seam) — the module composes them Encrypt-then-MAC; it invents no
// primitive (DECISIONS D-1).
#include "processing/framework/output_crypto.h"

#include <json/json.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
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
#include <sys/wait.h>
#include <unistd.h>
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

// ── SHA-256 core (FIPS 180-4) ──────────────────────────────────────────────

constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

inline uint32_t rotr( uint32_t x, unsigned n )
{
    return ( x >> n ) | ( x << ( 32 - n ) );
}

struct Sha256Core
{
    uint32_t h[8];
    uint64_t totalLen = 0;
    uint8_t buffer[kShaBlock];
    size_t bufLen = 0;

    void init()
    {
        h[0] = 0x6a09e667;
        h[1] = 0xbb67ae85;
        h[2] = 0x3c6ef372;
        h[3] = 0xa54ff53a;
        h[4] = 0x510e527f;
        h[5] = 0x9b05688c;
        h[6] = 0x1f83d9ab;
        h[7] = 0x5be0cd19;
        totalLen = 0;
        bufLen = 0;
    }

    static void compress( uint32_t state[8], const uint8_t block[64] )
    {
        uint32_t w[64];
        for ( int i = 0; i < 16; ++i )
        {
            w[i] = ( uint32_t( block[i * 4] ) << 24 ) | ( uint32_t( block[i * 4 + 1] ) << 16 ) |
                   ( uint32_t( block[i * 4 + 2] ) << 8 ) | uint32_t( block[i * 4 + 3] );
        }
        for ( int i = 16; i < 64; ++i )
        {
            const uint32_t s0 = rotr( w[i - 15], 7 ) ^ rotr( w[i - 15], 18 ) ^ ( w[i - 15] >> 3 );
            const uint32_t s1 = rotr( w[i - 2], 17 ) ^ rotr( w[i - 2], 19 ) ^ ( w[i - 2] >> 10 );
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        uint32_t e = state[4], f = state[5], g = state[6], hh = state[7];
        for ( int i = 0; i < 64; ++i )
        {
            const uint32_t s1 = rotr( e, 6 ) ^ rotr( e, 11 ) ^ rotr( e, 25 );
            const uint32_t ch = ( e & f ) ^ ( ~e & g );
            const uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
            const uint32_t s0 = rotr( a, 2 ) ^ rotr( a, 13 ) ^ rotr( a, 22 );
            const uint32_t maj = ( a & b ) ^ ( a & c ) ^ ( b & c );
            const uint32_t t2 = s0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += hh;
    }

    void absorb( const uint8_t *data, size_t length )
    {
        totalLen += length;
        while ( length > 0 )
        {
            if ( bufLen == 0 && length >= kShaBlock )
            {
                compress( h, data );
                data += kShaBlock;
                length -= kShaBlock;
                continue;
            }
            const size_t take = std::min( length, kShaBlock - bufLen );
            std::memcpy( buffer + bufLen, data, take );
            bufLen += take;
            data += take;
            length -= take;
            if ( bufLen == kShaBlock )
            {
                compress( h, buffer );
                bufLen = 0;
            }
        }
    }

    /// Standard padding + last blocks. The core is NOT reusable after final.
    void finish( uint8_t out[32] )
    {
        const uint64_t bitLen = totalLen * 8;
        // 0x80 + zero padding + 8-byte length, appended in one absorb.
        const size_t padLen = ( bufLen < 56 ) ? ( 56 - bufLen ) : ( 120 - bufLen );
        uint8_t tail[72];
        std::memset( tail, 0, sizeof( tail ) );
        tail[0] = 0x80;
        for ( int i = 0; i < 8; ++i )
            tail[padLen + i] = static_cast<uint8_t>( bitLen >> ( 56 - i * 8 ) );
        absorb( tail, padLen + 8 );
        for ( int i = 0; i < 8; ++i )
        {
            out[i * 4] = static_cast<uint8_t>( h[i] >> 24 );
            out[i * 4 + 1] = static_cast<uint8_t>( h[i] >> 16 );
            out[i * 4 + 2] = static_cast<uint8_t>( h[i] >> 8 );
            out[i * 4 + 3] = static_cast<uint8_t>( h[i] );
        }
    }
};

// ── HMAC-SHA256 (RFC 2104) with cached midstates ───────────────────────────

} // namespace

// The Impl TYPE must be defined at sicnu::outputs scope: defining a class
// member type inside an anonymous namespace would create a distinct
// internal-linkage type and leave unique_ptr<Impl> staring at an incomplete
// type (caught by the first build).
struct HmacSha256::Impl
{
    Sha256Core inner;
    Sha256Core outer;
    uint32_t innerMid[8];
    uint32_t outerMid[8];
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
        inner.init();
        Sha256Core::compress( inner.h, ipad );
        std::memcpy( innerMid, inner.h, sizeof( innerMid ) );
        inner.totalLen = kShaBlock;
        inner.bufLen = 0;

        outer.init();
        Sha256Core::compress( outer.h, opad );
        std::memcpy( outerMid, outer.h, sizeof( outerMid ) );
        outer.totalLen = kShaBlock;
        outer.bufLen = 0;

        secureZero( block, sizeof( block ) );
        secureZero( ipad, sizeof( ipad ) );
        secureZero( opad, sizeof( opad ) );
    }

    void update( const uint8_t *data, size_t length )
    {
        inner.absorb( data, length );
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
        inner.finish( digest );
        std::memcpy( outer.h, outerMid, sizeof( outerMid ) );
        outer.totalLen = kShaBlock;
        outer.bufLen = 0;
        outer.absorb( digest, 32 );
        outer.finish( out );
        secureZero( digest, sizeof( digest ) );
    }
};

HmacSha256::HmacSha256( const uint8_t *key, size_t keyLen )
    : m_impl( std::make_unique<Impl>() )
{
    m_impl->setKey( key, keyLen );
}

HmacSha256::HmacSha256( const SecureBytes &key )
    : HmacSha256( key.data(), key.size() )
{
}

void HmacSha256::update( const void *data, size_t length )
{
    m_impl->update( static_cast<const uint8_t *>( data ), length );
}

void HmacSha256::final( uint8_t out[32] )
{
    m_impl->finish( out );
}

HmacSha256::~HmacSha256() = default;

namespace
{

// ── PBKDF2-HMAC-SHA256 (RFC 8018) ──────────────────────────────────────────

/// One HMAC evaluation with midstate reuse: inner = compress(innerMid, msg),
/// outer = compress(outerMid, innerDigest||pad). msg must be ≤ 55 bytes so
/// the inner digest fits one padded block (true for PBKDF2: messages are the
/// 32-byte U values, or salt||i for the first round when salt is short —
/// handled by the generic path below).
void hmacMid( const uint32_t innerMid[8], const uint32_t outerMid[8], const uint8_t *msg,
              size_t msgLen, uint8_t out[32] )
{
    Sha256Core core;
    std::memcpy( core.h, innerMid, sizeof( core.h ) );
    core.totalLen = kShaBlock;
    core.bufLen = 0;
    core.absorb( msg, msgLen );
    uint8_t digest[32];
    core.finish( digest );

    std::memcpy( core.h, outerMid, sizeof( core.h ) );
    core.totalLen = kShaBlock;
    core.bufLen = 0;
    core.absorb( digest, 32 );
    core.finish( out );
    secureZero( digest, sizeof( digest ) );
}

void pbkdf2Block( const uint8_t *password, size_t passwordLen, const uint8_t *salt, size_t saltLen,
                  uint32_t iterations, uint32_t blockIndex, uint8_t out[32] )
{
    // Midstate setup per block (same ipad/opad math as HmacSha256::Impl).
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
    uint32_t innerMid[8];
    uint32_t outerMid[8];
    {
        Sha256Core core;
        core.init();
        Sha256Core::compress( core.h, ipad );
        std::memcpy( innerMid, core.h, sizeof( innerMid ) );
    }
    {
        Sha256Core core;
        core.init();
        Sha256Core::compress( core.h, opad );
        std::memcpy( outerMid, core.h, sizeof( outerMid ) );
    }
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
    Sha256Core core;
    core.init();
    core.absorb( data, length );
    core.finish( out );
}

bool sha256FileBytes( const std::string &path, uint8_t out[32] )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return false;
    Sha256Core core;
    core.init();
    std::vector<char> chunk( kIoChunk );
    while ( in.good() )
    {
        in.read( chunk.data(), static_cast<std::streamsize>( chunk.size() ) );
        const size_t got = static_cast<size_t>( in.gcount() );
        if ( got > 0 )
            core.absorb( reinterpret_cast<const uint8_t *>( chunk.data() ), got );
    }
    if ( !in.eof() )
        return false;
    core.finish( out );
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
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream( text );
    if ( !Json::parseFromStream( builder, stream, &root, &errors ) || !root.isObject() )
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
    std::ifstream in( vaultPath, std::ios::binary );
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

    const fs::path srcDir( dir );
    std::error_code ec;
    if ( !fs::is_directory( srcDir, ec ) )
        return failResult( VaultError::IoError, "source directory missing: " + dir );
    if ( fs::exists( vaultPath, ec ) )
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
        std::string relative = fs::relative( entry.path(), srcDir, ec ).generic_string();
        if ( ec )
            return failResult( VaultError::IoError, "relative path failed: " + ec.message() );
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
        const fs::path path = srcDir / fs::path( name );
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
        if ( !sha256FileBytes( path.string(), digest ) )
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
    std::ofstream out( buildingPath, std::ios::binary | std::ios::trunc );
    if ( !out )
        return failResult( VaultError::IoError, "cannot create vault: " + vaultPath );

    auto abortPack = [&]( VaultError error, const std::string &message ) -> VaultResult {
        out.close();
        fs::remove( buildingPath, ec );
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
        const fs::path plainPath = srcDir / fs::path( entry.name );
        const std::string ctPath =
            vaultPath + "." + scratchToken() + "-part-" + std::to_string( i ) + ".ct";

        const std::string backendError =
            backend->encryptFile( plainPath.string(), ctPath, encKey, entry.nonce );
        if ( !backendError.empty() )
        {
            fs::remove( ctPath, ec ); // backend may have left a partial file
            return abortPack( VaultError::BackendUnavailable,
                              "cipher backend failed: " + backendError );
        }

        std::error_code ctEc;
        const uint64_t ctSize = static_cast<uint64_t>( fs::file_size( ctPath, ctEc ) );
        if ( ctEc || ctSize != entry.bytes )
        {
            fs::remove( ctPath, ctEc );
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

        std::ifstream ctIn( ctPath, std::ios::binary );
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
        fs::remove( ctPath, ctEc );
    }

    out.flush();
    if ( !out )
        return abortPack( VaultError::IoError, "vault flush failed" );
    out.close();

    fs::rename( buildingPath, vaultPath, ec );
    if ( ec )
    {
        fs::remove( buildingPath, ec );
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
    const uint64_t fileSize = static_cast<uint64_t>( fs::file_size( vaultPath, ec ) );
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
        std::ifstream in( vaultPath, std::ios::binary );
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
    std::ifstream in( vaultPath, std::ios::binary );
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
    if ( fs::exists( destDir, ec ) )
        return failResult( VaultError::IoError, "destination already exists: " + destDir );
    if ( !fs::create_directories( destDir, ec ) || ec )
        return failResult( VaultError::IoError,
                           "cannot create destination: " + destDir + ": " + ec.message() );

    SecureBytes encKey;
    SecureBytes macKey;
    deriveKeys( password, header, &encKey, &macKey );

    std::vector<fs::path> created;
    auto abortUnpack = [&]( VaultError error, const std::string &message ) -> VaultResult {
        for ( const fs::path &path : created )
            fs::remove( path, ec );
        fs::remove( destDir, ec );
        encKey.wipe();
        macKey.wipe();
        return failResult( error, message );
    };

    const fs::path dest( destDir );
    for ( size_t i = 0; i < header.files.size(); ++i )
    {
        const VaultFileEntry &entry = header.files[i];
        // Scratch files live in the (freshly created) destination directory:
        // same filesystem as the final rename target (no EXDEV on a vault
        // delivered from another mount), and the names are unpredictable so
        // a local attacker cannot pre-place symlinks for the backend to
        // write through.
        const std::string ctPath = ( dest / ( ".sicnu-vault-" + scratchToken() + "-part-" +
                                              std::to_string( i ) + ".ct" ) )
                                       .string();
        created.push_back( fs::path( ctPath ) );

        // extract this entry's ciphertext to a scratch file for the backend
        {
            std::ifstream in( vaultPath, std::ios::binary );
            if ( !in )
                return abortUnpack( VaultError::IoError, "cannot reopen vault" );
            in.seekg( static_cast<std::streamoff>( entry.offset ), std::ios::beg );
            std::ofstream ctOut( ctPath, std::ios::binary | std::ios::trunc );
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
                    fs::remove( ctPath, ec );
                    return abortUnpack( VaultError::IoError,
                                        "vault truncated inside entry " + entry.name );
                }
                ctOut.write( chunk.data(), static_cast<std::streamsize>( want ) );
                remaining -= want;
            }
            ctOut.close();
        }

        const fs::path target = dest / fs::path( entry.name );
        const fs::path partPath = dest / ( ".sicnu-vault-" + scratchToken() + "-part-" +
                                           std::to_string( i ) + ".plain" );
        created.push_back( partPath );
        fs::create_directories( target.parent_path(), ec );
        if ( ec )
            return abortUnpack( VaultError::IoError,
                                "cannot create subdirectory for " + entry.name );
        if ( fs::exists( target, ec ) && !options.overwrite )
        {
            fs::remove( ctPath, ec );
            return abortUnpack( VaultError::IoError, "destination entry exists: " + entry.name );
        }

        const std::string backendError =
            backend->decryptFile( ctPath, partPath.string(), encKey, entry.nonce );
        fs::remove( ctPath, ec );
        if ( !backendError.empty() )
            return abortUnpack( VaultError::IoError,
                                "cipher backend failed for " + entry.name + ": " + backendError );

        // double integrity: header sha256 over the decrypted bytes
        uint8_t digest[32];
        if ( !sha256FileBytes( partPath.string(), digest ) ||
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

/// POSIX single-quote shell escaping ('…' with '\'' for embedded quotes).
std::string posixQuote( const std::string &path )
{
    std::string out = "'";
    for ( const char c : path )
    {
        if ( c == '\'' )
            out += "'\\''";
        else
            out += c;
    }
    out += "'";
    return out;
}

#if defined( _WIN32 )
std::string windowsQuote( const std::string &path )
{
    std::string out = "\"";
    for ( const char c : path )
    {
        if ( c == '"' )
            out += "\\\"";
        else
            out += c;
    }
    out += "\"";
    return out;
}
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

        // The key travels through the process environment under a fixed name —
        // never argv, never disk (DECISIONS D-2). The hex copy is wiped after.
        std::string keyHex = hexEncode( encKey.data(), encKey.size() );
#if defined( _WIN32 )
        if ( _putenv_s( keyEnvVar(), keyHex.c_str() ) != 0 )
#else
        if ( ::setenv( keyEnvVar(), keyHex.c_str(), 1 ) != 0 )
#endif
        {
            secureZero( keyHex.data(), keyHex.size() );
            return "cannot set key environment";
        }

        std::string nonceHex = hexEncode( nonce.data(), nonce.size() );
        std::string command = "openssl enc ";
        command += decrypt ? "-d " : "";
        command += "-aes-256-ctr -nosalt -pbkdf2 -iter 1 -md sha256 ";
        command += std::string( "-pass env:" ) + keyEnvVar() + " ";
        command += std::string( "-iv " ) + nonceHex + " ";
#if defined( _WIN32 )
        command += "-in " + windowsQuote( inPath ) + " -out " + windowsQuote( outPath );
        command += " >nul 2>nul";
#else
        command += "-in " + posixQuote( inPath ) + " -out " + posixQuote( outPath );
        command += " 2>/dev/null";
#endif
        const int status = runSystemCommand( command );

        secureZero( keyHex.data(), keyHex.size() );
        secureZero( nonceHex.data(), nonceHex.size() );
#if defined( _WIN32 )
        _putenv_s( keyEnvVar(), "" );
#else
        ::unsetenv( keyEnvVar() );
#endif
        if ( status != 0 )
            return "openssl enc exited with status " + std::to_string( status );
        return {};
    }
};

} // namespace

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
