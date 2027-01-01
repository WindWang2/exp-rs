// test_output_crypto.cpp — `sicnu.export-vault/1` container core (GOAL 04 /
// WP-A). Qt-free Catch2 suite: primitives against NIST/RFC published vectors
// (independent sources of truth), container roundtrip, typed auth/tamper
// failures, listing without password, streaming memory ceiling, backend seam.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/framework/output_crypto.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <optional>
#include <string>
#include <vector>

#include "support/sicnu_test_portability.h"

#ifdef __linux__
#include <sys/resource.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

std::string hex( const uint8_t *data, size_t len )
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

/// Unique throwaway directory tree per test.
struct TempTree
{
    fs::path root;

    explicit TempTree( const std::string &tag )
        : root( fs::temp_directory_path() /
                ( "sicnu-vault-test-" + tag + "-" + std::to_string( sicnu_test::pid() ) + "-" +
                  std::to_string( s_seq++ ) ) )
    {
        fs::create_directories( root );
    }
    ~TempTree() { fs::remove_all( root, ec ); }

    TempTree( const TempTree & ) = delete;
    TempTree &operator=( const TempTree & ) = delete;

    static void writeFile( const fs::path &path, const std::string &content )
    {
        fs::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        REQUIRE( static_cast<bool>( out ) );
        out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
        REQUIRE( static_cast<bool>( out ) );
    }

    static std::string readFile( const fs::path &path )
    {
        std::ifstream in( path, std::ios::binary );
        REQUIRE( static_cast<bool>( in ) );
        return std::string( std::istreambuf_iterator<char>( in ), std::istreambuf_iterator<char>() );
    }

    /// Peak RSS in KiB (Linux getrusage, Windows GetProcessMemoryInfo; 0 =
    /// unsupported platform — the memory-ceiling assertion then degrades to
    /// a structural check, same contract as test_io_fabric_scale).
    static long peakRssKb()
    {
#ifdef __linux__
        rusage usage{};
        getrusage( RUSAGE_SELF, &usage );
        return usage.ru_maxrss;
#elif defined( _WIN32 )
        PROCESS_MEMORY_COUNTERS counters;
        counters.cb = sizeof( counters );
        if ( !GetProcessMemoryInfo( GetCurrentProcess(), &counters, sizeof( counters ) ) )
            return 0;
        return static_cast<long>( counters.PeakWorkingSetSize / 1024 );
#else
        return 0;
#endif
    }

private:
    inline static int s_seq = 0;
    std::error_code ec;
};

/// Test double for the backend seam: reports availability, delegates nothing.
struct UnavailableBackend : OutputCryptoBackend
{
    std::string name() const override { return "unavailable-test-backend"; }
    bool available() override { return false; }
    std::string encryptFile( const std::string &, const std::string &, const SecureBytes &,
                             const std::array<uint8_t, 16> & ) override
    {
        return "not implemented";
    }
    std::string decryptFile( const std::string &, const std::string &, const SecureBytes &,
                             const std::array<uint8_t, 16> & ) override
    {
        return "not implemented";
    }
};

/// Deterministic pseudo-random filler (fast, reproducible big files).
void writeRandomFile( const fs::path &path, size_t bytes, uint32_t seed )
{
    std::mt19937 rng( seed );
    fs::create_directories( path.parent_path() );
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    REQUIRE( static_cast<bool>( out ) );
    std::vector<char> chunk( 64 * 1024, '\0' );
    size_t left = bytes;
    while ( left > 0 )
    {
        const size_t n = std::min( left, chunk.size() );
        for ( size_t i = 0; i + 4 <= n; i += 4 )
        {
            const uint32_t v = rng();
            std::memcpy( chunk.data() + i, &v, 4 );
        }
        out.write( chunk.data(), static_cast<std::streamsize>( n ) );
        left -= n;
    }
    REQUIRE( static_cast<bool>( out ) );
}

/// Container layout constants mirrored from the format (D-11): 8B magic +
/// u16 version + u16 flags, then u32 headerLen (bytes 12..15) + headerJson +
/// 32B headerMac, then per-file ciphertext + 32B mac.
constexpr size_t kPreambleBytes = 12;
constexpr size_t kHeaderLenPrefixBytes = 4;
constexpr size_t kHeaderMacBytes = 32;
constexpr size_t kFileMacBytes = 32;

uint32_t headerLenFromContainer( const std::string &bytes )
{
    const size_t base = kPreambleBytes;
    return static_cast<uint32_t>( static_cast<uint8_t>( bytes[base] ) ) |
           ( static_cast<uint32_t>( static_cast<uint8_t>( bytes[base + 1] ) ) << 8 ) |
           ( static_cast<uint32_t>( static_cast<uint8_t>( bytes[base + 2] ) ) << 16 ) |
           ( static_cast<uint32_t>( static_cast<uint8_t>( bytes[base + 3] ) ) << 24 );
}

/// Restore one process environment variable even when a Catch assertion
/// leaves the test case early.
struct EnvVarRestore
{
    explicit EnvVarRestore( std::string variable )
        : name( std::move( variable ) )
    {
        if ( const char *current = std::getenv( name.c_str() ) )
            previous = current;
    }
    ~EnvVarRestore()
    {
        if ( previous )
            sicnu_test::setEnv( name, *previous );
        else
            sicnu_test::unsetEnv( name );
    }
    std::string name;
    std::optional<std::string> previous;
};

} // namespace

TEST_CASE( "SHA-256 matches FIPS 180-4 published vectors", "[output_crypto][sha256]" )
{
    uint8_t digest[32];

    const std::string empty;
    sha256Bytes( reinterpret_cast<const uint8_t *>( empty.data() ), 0, digest );
    REQUIRE( hex( digest, 32 ) ==
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" );

    const std::string abc = "abc";
    sha256Bytes( reinterpret_cast<const uint8_t *>( abc.data() ), abc.size(), digest );
    REQUIRE( hex( digest, 32 ) ==
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" );

    const std::string longInput = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256Bytes( reinterpret_cast<const uint8_t *>( longInput.data() ), longInput.size(), digest );
    REQUIRE( hex( digest, 32 ) ==
             "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" );

    // one million 'a' — crosses many block boundaries (FIPS 180-4 vector)
    std::string million( 1000000, 'a' );
    sha256Bytes( reinterpret_cast<const uint8_t *>( million.data() ), million.size(), digest );
    REQUIRE( hex( digest, 32 ) ==
             "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0" );
}

TEST_CASE( "HMAC-SHA256 matches RFC 4231 published vectors", "[output_crypto][hmac]" )
{
    uint8_t mac[32];

    // RFC 4231 case 1: key = 0x0b repeated 20 times, data "Hi There"
    {
        const std::vector<uint8_t> key( 20, 0x0b );
        const std::string data = "Hi There";
        HmacSha256 hmac( key.data(), key.size() );
        hmac.update( data.data(), data.size() );
        hmac.final( mac );
        REQUIRE( hex( mac, 32 ) ==
                 "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7" );
    }

    // RFC 4231 case 2: key "Jefe", data "what do ya want for nothing?"
    {
        const std::string key = "Jefe";
        const std::string data = "what do ya want for nothing?";
        HmacSha256 hmac( reinterpret_cast<const uint8_t *>( key.data() ), key.size() );
        hmac.update( data.data(), data.size() );
        hmac.final( mac );
        REQUIRE( hex( mac, 32 ) ==
                 "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843" );
    }

    // RFC 4231 case 6: oversized key (131 bytes of 0xaa)
    {
        const std::vector<uint8_t> key( 131, 0xaa );
        const std::string data = "Test Using Larger Than Block-Size Key - Hash Key First";
        HmacSha256 hmac( key.data(), key.size() );
        hmac.update( data.data(), data.size() );
        hmac.final( mac );
        REQUIRE( hex( mac, 32 ) ==
                 "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54" );
    }

    // streamed update() must equal one-shot over the concatenation
    {
        const std::string key = "stream-key";
        const std::string part1 = "part-one-";
        const std::string part2 = "part-two";
        HmacSha256 streamed( reinterpret_cast<const uint8_t *>( key.data() ), key.size() );
        streamed.update( part1.data(), part1.size() );
        streamed.update( part2.data(), part2.size() );
        streamed.final( mac );
        uint8_t mac2[32];
        HmacSha256 oneshot( reinterpret_cast<const uint8_t *>( key.data() ), key.size() );
        const std::string whole = part1 + part2;
        oneshot.update( whole.data(), whole.size() );
        oneshot.final( mac2 );
        REQUIRE( hex( mac, 32 ) == hex( mac2, 32 ) );
    }
}

TEST_CASE( "PBKDF2-HMAC-SHA256 matches published vectors and hits the speed budget",
           "[output_crypto][pbkdf2]" )
{
    uint8_t out[64];

    // Published PBKDF2-HMAC-SHA256 vectors (RFC 7914 §11 / draft-josefsson)
    {
        const std::string pw = "password";
        const std::string salt = "salt";
        pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( pw.data() ), pw.size(),
                          reinterpret_cast<const uint8_t *>( salt.data() ), salt.size(), 1, out, 32 );
        REQUIRE( hex( out, 32 ) ==
                 "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b" );
    }
    {
        const std::string pw = "password";
        const std::string salt = "salt";
        pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( pw.data() ), pw.size(),
                          reinterpret_cast<const uint8_t *>( salt.data() ), salt.size(), 2, out, 32 );
        REQUIRE( hex( out, 32 ) ==
                 "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43" );
    }
    {
        const std::string pw = "password";
        const std::string salt = "salt";
        pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( pw.data() ), pw.size(),
                          reinterpret_cast<const uint8_t *>( salt.data() ), salt.size(), 4096, out, 32 );
        REQUIRE( hex( out, 32 ) ==
                 "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a" );
    }
    // multi-block output (dkLen 40 → second block continues the sequence)
    {
        const std::string pw = "passwordPASSWORDpassword";
        const std::string salt = "saltSALTsaltSALTsaltSALTsaltSALTsalt";
        pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( pw.data() ), pw.size(),
                          reinterpret_cast<const uint8_t *>( salt.data() ), salt.size(), 4096, out, 40 );
        REQUIRE( hex( out, 40 ) ==
                 "348c89dbcbd32b2f32d814b8116e84cf"
                 "2b17347ebc1800181c4e2a1fb8dd53e1"
                 "c635518c7dac47e9" );
    }

    // GOAL default 4: derivation at the default 600000 iterations must stay
    // inside ~1 s on this host (guarded at 2.5 s against scheduler noise on
    // the shared 16-core box; the measured number lands in EVIDENCE.md).
    {
        const std::string pw = "correct horse battery staple";
        std::vector<uint8_t> salt( 16 );
        for ( size_t i = 0; i < salt.size(); ++i )
            salt[i] = static_cast<uint8_t>( i * 17 + 3 );
        const auto start = std::chrono::steady_clock::now();
        pbkdf2HmacSha256( reinterpret_cast<const uint8_t *>( pw.data() ), pw.size(),
                          salt.data(), salt.size(), OutputCrypto::kDefaultIterations, out, 64 );
        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() -
                                                                   start )
                .count();
        INFO( "pbkdf2 600k iterations took " << ms << " ms" );
#if defined( NDEBUG )
        // optimized build budget (GOAL default 4: ≤ 1 s; guarded with slack
        // against scheduler noise on the shared 16-core host)
        REQUIRE( ms < 2500 );
#else
        // Debug (-O0) on the shared host measured ~3.2 s for the same code;
        // the GOAL's 1 s budget is a product requirement on optimized builds
        // and is measured separately in EVIDENCE.md.
        REQUIRE( ms < 8000 );
#endif
    }
}

TEST_CASE( "SecureBytes wipes and refuses copies", "[output_crypto][secure]" )
{
    SecureBytes secret( 32 );
    std::fill( secret.data(), secret.data() + secret.size(), uint8_t{0xAA} );
    REQUIRE( secret.size() == 32 );
    // vector::clear() (inside wipe) keeps the allocated capacity. Capture the
    // storage address before wiping so the zeroization half of wipe is really
    // asserted; iterating secret after clear() would be a vacuous empty loop.
    uint8_t *storage = secret.data();
    secret.wipe();
    REQUIRE( secret.empty() );
    for ( size_t i = 0; i < 32; ++i )
        REQUIRE( storage[i] == 0 );

    // move transfers ownership; the donor is left empty
    secret.resize( 32 );
    std::fill( secret.data(), secret.data() + secret.size(), uint8_t{0xBB} );
    SecureBytes moved( std::move( secret ) );
    REQUIRE( moved.size() == 32 );
    REQUIRE( moved.data()[0] == 0xBB );
    REQUIRE( secret.empty() );
}

TEST_CASE( "entry name safety rejects traversal, absolute and empty names",
           "[output_crypto][names]" )
{
    REQUIRE( OutputCrypto::isSafeEntryName( "plain.txt" ) );
    REQUIRE( OutputCrypto::isSafeEntryName( "sub/dir/file.bin" ) );
    REQUIRE( OutputCrypto::isSafeEntryName( "数据.txt" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "/etc/passwd" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( ".." ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "../escape.txt" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "sub/../escape.txt" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "a\\b.txt" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "trailing/" ) );
    REQUIRE_FALSE( OutputCrypto::isSafeEntryName( "inner\\..\\stealth" ) );
}

TEST_CASE( "pack → verify → unpack roundtrip preserves a mixed export tree",
           "[output_crypto][vault]" )
{
    TempTree tree( "roundtrip" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "manifest.json",
                         R"({"schema":"sicnu.output-manifest/1"})" );
    TempTree::writeFile( fs::path( srcDir ) / "band_stack.tif", std::string( "TIFFDATA\0\1\2\3", 13 ) );
    TempTree::writeFile( fs::path( srcDir ) / "nested" / "deep" / "result.csv", "lat,lon,value\n1,2,3\n" );
    TempTree::writeFile( fs::path( srcDir ) / "empty.bin", "" );
    TempTree::writeFile( fs::path( srcDir ) / "数据.txt", "unicode name content\n" );

    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    const std::string password = "correct horse battery staple";

    VaultResult packed = OutputCrypto::packVault( srcDir, vaultPath, password );
    REQUIRE( packed.ok );
    REQUIRE( fs::exists( vaultPath ) );

    // verify without unpacking (no plaintext file is ever produced)
    VaultResult verified = OutputCrypto::verifyVault( vaultPath, password );
    INFO( "verify message: " << verified.message );
    REQUIRE( verified.ok );

    // header listing works with NO password
    VaultHeader header;
    VaultResult listed = OutputCrypto::readHeader( vaultPath, &header );
    REQUIRE( listed.ok );
    REQUIRE( header.backend == OutputCrypto::kDefaultBackend );
    REQUIRE( header.iterations == OutputCrypto::kDefaultIterations );
    REQUIRE( header.files.size() == 5 );
    std::vector<std::string> names;
    for ( const auto &entry : header.files )
        names.push_back( entry.name );
    REQUIRE( std::is_sorted( names.begin(), names.end() ) );
    const auto manifestEntry = std::find_if( header.files.begin(), header.files.end(),
                                             []( const VaultFileEntry &e ) {
                                                 return e.name == "manifest.json";
                                             } );
    REQUIRE( manifestEntry != header.files.end() );
    REQUIRE( manifestEntry->size == strlen( R"({"schema":"sicnu.output-manifest/1"})" ) );
    REQUIRE( manifestEntry->sha256.size() == 64 );

    // unpack and compare every file byte-for-byte
    const std::string destDir = ( tree.root / "restored" ).string();
    VaultResult unpacked = OutputCrypto::unpackVault( vaultPath, destDir, password );
    REQUIRE( unpacked.ok );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "manifest.json" ) ==
             TempTree::readFile( fs::path( srcDir ) / "manifest.json" ) );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "band_stack.tif" ) ==
             TempTree::readFile( fs::path( srcDir ) / "band_stack.tif" ) );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "nested" / "deep" / "result.csv" ) ==
             TempTree::readFile( fs::path( srcDir ) / "nested" / "deep" / "result.csv" ) );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "empty.bin" ).empty() );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "数据.txt" ) ==
             TempTree::readFile( fs::path( srcDir ) / "数据.txt" ) );
}

TEST_CASE( "wrong password is typed AUTH_FAILED and unpack writes nothing",
           "[output_crypto][auth]" )
{
    TempTree tree( "auth" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "secret.txt", "location-sensitive payload" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();

    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, "right-password" ).ok );

    VaultResult verified = OutputCrypto::verifyVault( vaultPath, "wrong-password" );
    REQUIRE_FALSE( verified.ok );
    REQUIRE( verified.error == VaultError::AuthFailed );

    const std::string destDir = ( tree.root / "restored" ).string();
    VaultResult unpacked = OutputCrypto::unpackVault( vaultPath, destDir, "wrong-password" );
    REQUIRE_FALSE( unpacked.ok );
    REQUIRE( unpacked.error == VaultError::AuthFailed );
    // nothing was written
    REQUIRE_FALSE( fs::exists( destDir ) );
}

TEST_CASE( "any single flipped byte is detected as tampering", "[output_crypto][tamper]" )
{
    TempTree tree( "tamper" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "data.bin", std::string( 4096, 'x' ) );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    const std::string password = "tamper-check";
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, password ).ok );

    const std::string original = TempTree::readFile( vaultPath );
    VaultHeader header;
    REQUIRE( OutputCrypto::readHeader( vaultPath, &header ).ok );
    REQUIRE( header.files.size() == 1 );
    const VaultFileEntry entry = header.files.front();
    const uint32_t headerLen = headerLenFromContainer( original );
    const size_t headerJsonStart = kPreambleBytes + kHeaderLenPrefixBytes;
    const size_t headerMacStart = headerJsonStart + headerLen;

    struct Probe
    {
        size_t offset;
        VaultError expected;
        const char *label;
    };
    const std::vector<Probe> probes = {
        { 0, VaultError::BadFormat, "magic" },
        { 8, VaultError::UnsupportedVersion, "version" },
        { headerJsonStart + 5, VaultError::BadHeader, "header-json" },
        { headerMacStart + 3, VaultError::AuthFailed, "header-mac" },
        { entry.offset + 16, VaultError::AuthFailed, "ciphertext" },
        { original.size() - 1, VaultError::AuthFailed, "file-mac-tail" },
    };

    for ( const Probe &probe : probes )
    {
        std::string mutated = original;
        mutated[probe.offset] = static_cast<char>( mutated[probe.offset] ^ 0x01 );
        TempTree::writeFile( fs::path( vaultPath ), mutated );
        INFO( "probe region: " << probe.label );
        VaultResult verified = OutputCrypto::verifyVault( vaultPath, password );
        REQUIRE_FALSE( verified.ok );
        REQUIRE( verified.error == probe.expected );
    }

    TempTree::writeFile( fs::path( vaultPath ), original );
    REQUIRE( OutputCrypto::verifyVault( vaultPath, password ).ok );
}

TEST_CASE( "structural corruption is typed (bad magic, truncation)",
           "[output_crypto][structure]" )
{
    TempTree tree( "structure" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    const std::string password = "structure-check";
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, password ).ok );
    const std::string original = TempTree::readFile( vaultPath );

    // not a vault at all
    TempTree::writeFile( fs::path( vaultPath ), "totally not a vault" );
    VaultHeader header;
    VaultResult listed = OutputCrypto::readHeader( vaultPath, &header );
    REQUIRE_FALSE( listed.ok );
    REQUIRE( listed.error == VaultError::BadFormat );

    // truncated inside the entry region (small cut: the header itself stays
    // intact; a 100-byte cut would reach the header on this tiny container)
    {
        std::string truncated = original.substr( 0, original.size() - 30 );
        TempTree::writeFile( fs::path( vaultPath ), truncated );
        VaultResult verified = OutputCrypto::verifyVault( vaultPath, password );
        REQUIRE_FALSE( verified.ok );
        REQUIRE( verified.error == VaultError::IoError );
    }
    TempTree::writeFile( fs::path( vaultPath ), original );
}

TEST_CASE( "vault refuses to overwrite an existing file and refuses a missing source dir",
           "[output_crypto][io]" )
{
    TempTree tree( "io" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, "pw" ).ok );

    VaultResult again = OutputCrypto::packVault( srcDir, vaultPath, "pw" );
    REQUIRE_FALSE( again.ok );
    REQUIRE( again.error == VaultError::IoError );

    VaultResult missing =
        OutputCrypto::packVault( ( tree.root / "no-such-dir" ).string(),
                                 ( tree.root / "other.vault" ).string(), "pw" );
    REQUIRE_FALSE( missing.ok );
    REQUIRE( missing.error == VaultError::IoError );

    // unpack into an existing directory is refused
    VaultResult unpacked = OutputCrypto::unpackVault( vaultPath, srcDir, "pw" );
    REQUIRE_FALSE( unpacked.ok );
    REQUIRE( unpacked.error == VaultError::IoError );
}

TEST_CASE( "empty export directory packs into an empty-list vault", "[output_crypto][empty]" )
{
    TempTree tree( "empty" );
    const std::string srcDir = ( tree.root / "export" ).string();
    fs::create_directories( srcDir );
    const std::string vaultPath = ( tree.root / "empty.vault" ).string();
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, "pw" ).ok );

    VaultHeader header;
    REQUIRE( OutputCrypto::readHeader( vaultPath, &header ).ok );
    REQUIRE( header.files.empty() );
    REQUIRE( OutputCrypto::verifyVault( vaultPath, "pw" ).ok );
    const std::string destDir = ( tree.root / "restored" ).string();
    REQUIRE( OutputCrypto::unpackVault( vaultPath, destDir, "pw" ).ok );
    REQUIRE( fs::is_empty( destDir ) );
}

TEST_CASE( "symlinks are skipped with a note, never followed", "[output_crypto][symlink]" )
{
    TempTree tree( "symlink" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "real.txt", "real" );
    const fs::path link = fs::path( srcDir ) / "link.txt";
    fs::create_symlink( ( tree.root / "outside-secret.txt" ).string(), link );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();

    VaultResult packed = OutputCrypto::packVault( srcDir, vaultPath, "pw" );
    REQUIRE( packed.ok );
    VaultHeader header;
    REQUIRE( OutputCrypto::readHeader( vaultPath, &header ).ok );
    REQUIRE( header.files.size() == 1 );
    REQUIRE( header.files.front().name == "real.txt" );
    REQUIRE_THAT( packed.message, ContainsSubstring( "symlink" ) );
}

TEST_CASE( "header-declared KDF parameters are honored on verify/unpack",
           "[output_crypto][kdf]" )
{
    TempTree tree( "kdfopts" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();

    // low iterations only for the test's runtime; production default is 600000
    VaultOptions options;
    options.iterations = 1000;
    VaultResult packed = OutputCrypto::packVault( srcDir, vaultPath, "pw", options );
    REQUIRE( packed.ok );

    VaultHeader header;
    REQUIRE( OutputCrypto::readHeader( vaultPath, &header ).ok );
    REQUIRE( header.iterations == 1000 );
    REQUIRE( OutputCrypto::verifyVault( vaultPath, "pw" ).ok );
    VaultResult wrong = OutputCrypto::verifyVault( vaultPath, "nope" );
    REQUIRE_FALSE( wrong.ok );
    REQUIRE( wrong.error == VaultError::AuthFailed );

    const std::string destDir = ( tree.root / "restored" ).string();
    REQUIRE( OutputCrypto::unpackVault( vaultPath, destDir, "pw" ).ok );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "a.txt" ) == "content" );
}

TEST_CASE( "backend seam: unavailable backend is typed BackendUnavailable; name mismatch refuses unpack",
           "[output_crypto][backend]" )
{
    TempTree tree( "backend" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();

    UnavailableBackend unavailable;
    VaultOptions options;
    options.backend = &unavailable;
    VaultResult packed = OutputCrypto::packVault( srcDir, vaultPath, "pw", options );
    REQUIRE_FALSE( packed.ok );
    REQUIRE( packed.error == VaultError::BackendUnavailable );
    REQUIRE_FALSE( fs::exists( vaultPath ) );

    // pack with the real backend, then try to unpack against a backend whose
    // name differs from the header declaration
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, "pw" ).ok );
    VaultResult mismatched =
        OutputCrypto::unpackVault( vaultPath, ( tree.root / "out" ).string(), "pw", options );
    REQUIRE_FALSE( mismatched.ok );
    REQUIRE( mismatched.error == VaultError::BadHeader );
}

TEST_CASE( "openssl backend never exposes the vault key in the parent environment",
           "[output_crypto][backend][secret-inheritance]" )
{
#ifndef _WIN32
    TempTree tree( "keyenv" );
    const fs::path binDir = tree.root / "bin";
    fs::create_directories( binDir );
    const fs::path fakeOpenssl = binDir / "openssl";
    const fs::path probeOut = tree.root / "parent-env.txt";
    TempTree::writeFile( fakeOpenssl, R"SH(#!/bin/sh
if [ -r /proc/$PPID/environ ]; then
    if tr '\0' '\n' < /proc/$PPID/environ | grep -q '^SICNU_EXPORT_VAULT_KEK='; then
        echo parent-exposed > "$SICNU_OPENSSL_PROBE_OUT"
    else
        echo parent-clean > "$SICNU_OPENSSL_PROBE_OUT"
    fi
fi
out=
in=
prev=
for arg in "$@"; do
    if [ "$prev" = "-out" ]; then
        out="$arg"
    fi
    if [ "$prev" = "-in" ]; then
        in="$arg"
    fi
    prev="$arg"
done
if [ -n "$out" ] && [ -n "$in" ]; then
    cp "$in" "$out"
elif [ -n "$out" ]; then
    : > "$out"
fi
exit 0
)SH" );
    fs::permissions( fakeOpenssl, fs::perms::owner_all, fs::perm_options::replace );

    EnvVarRestore restorePath( "PATH" );
    EnvVarRestore restoreProbe( "SICNU_OPENSSL_PROBE_OUT" );
    const std::string originalPath = std::getenv( "PATH" ) ? std::getenv( "PATH" ) : "";
    REQUIRE( sicnu_test::setEnv( "PATH", binDir.string() + ":" + originalPath ) );
    REQUIRE( sicnu_test::setEnv( "SICNU_OPENSSL_PROBE_OUT", probeOut.string() ) );

    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    REQUIRE( OutputCrypto::packVault( srcDir, ( tree.root / "export.vault" ).string(), "pw" ).ok );

    REQUIRE( fs::exists( probeOut ) );
    CHECK( TempTree::readFile( probeOut ).find( "parent-clean" ) == 0 );
#else
    // The oracle is a /bin/sh double that reads /proc/$PPID/environ. That
    // process image does not exist on Windows; the assertion stays on POSIX.
    SKIP( "parent-env openssl probe is a POSIX /proc oracle" );
#endif
}

TEST_CASE( "default backend is available on this host (system openssl probe)",
           "[output_crypto][backend-probe]" )
{
    auto backend = makeDefaultCryptoBackend();
    REQUIRE( backend != nullptr );
    REQUIRE( backend->available() );
}

TEST_CASE( "64 MiB file roundtrips within the streaming memory ceiling",
           "[output_crypto][big]" )
{
    TempTree tree( "big" );
    const std::string srcDir = ( tree.root / "export" ).string();
    writeRandomFile( fs::path( srcDir ) / "big.tif", 64ull * 1024ull * 1024ull, 20261225u );
    const std::string vaultPath = ( tree.root / "big.vault" ).string();
    const std::string password = "big-file-check";

    const long rssBefore = TempTree::peakRssKb();

    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, password ).ok );
    REQUIRE( OutputCrypto::verifyVault( vaultPath, password ).ok );
    const std::string destDir = ( tree.root / "restored" ).string();
    REQUIRE( OutputCrypto::unpackVault( vaultPath, destDir, password ).ok );

    const long rssAfter = TempTree::peakRssKb();
    const long deltaKb = rssAfter - rssBefore;
    INFO( "peak RSS delta " << deltaKb << " KiB for a 64 MiB file" );
    // streaming design: O(64 KiB) working set in this process (the openssl
    // child streams its own buffers and is gone by the time we measure).
    // A 64 MiB ceiling proves nothing was buffered whole.
    REQUIRE( deltaKb < 64 * 1024 );

    // content integrity across the big file
    uint8_t digestA[32];
    uint8_t digestB[32];
    REQUIRE( sha256FileBytes( ( fs::path( srcDir ) / "big.tif" ).string(), digestA ) );
    REQUIRE( sha256FileBytes( ( fs::path( destDir ) / "big.tif" ).string(), digestB ) );
    REQUIRE( hex( digestA, 32 ) == hex( digestB, 32 ) );
}

TEST_CASE( "header-declared kdf iterations are bounded pre-authentication",
           "[output_crypto][kdf]" )
{
    TempTree tree( "kdfcap" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    REQUIRE( OutputCrypto::packVault( srcDir, vaultPath, "pw" ).ok );

    // pack refuses an over-the-cap request outright
    VaultOptions absurd;
    absurd.iterations = OutputCrypto::kMaxIterations + 1;
    const VaultResult refused =
        OutputCrypto::packVault( srcDir, ( tree.root / "nope.vault" ).string(), "pw", absurd );
    REQUIRE_FALSE( refused.ok );
    REQUIRE( refused.error == VaultError::BadHeader );

    // a hostile container declares the same field pre-authentication: patch
    // the header JSON (600000 → 99000000, +2 bytes) and grow the declared
    // header length to match. The bound must fire BEFORE any key derivation,
    // otherwise this vault is a minutes-long CPU-denial gadget.
    std::string blob = TempTree::readFile( vaultPath );
    const std::string from = "\"iterations\":600000";
    const std::string to = "\"iterations\":99000000";
    const size_t pos = blob.find( from );
    REQUIRE( pos != std::string::npos );
    blob.replace( pos, from.size(), to );
    uint32_t headerLen = 0;
    std::memcpy( &headerLen, blob.data() + 12, 4 );
    headerLen += static_cast<uint32_t>( to.size() - from.size() );
    std::memcpy( blob.data() + 12, &headerLen, 4 );
    TempTree::writeFile( vaultPath, blob );

    const VaultResult verify = OutputCrypto::verifyVault( vaultPath, "pw" );
    REQUIRE_FALSE( verify.ok );
    REQUIRE( verify.error == VaultError::BadHeader );
}

TEST_CASE( "pre-placed symlinks at scratch paths are never written through",
           "[output_crypto][scratch]" )
{
    // Adversarial-review P2: the old fixed `.part-N` scratch names let a
    // local attacker pre-place symlinks so pack truncates an arbitrary file.
    // Scratch names are now unpredictable and the vault is renamed into
    // place — both legacy attack surfaces must stay inert.
    TempTree tree( "scratch-link" );
    const std::string srcDir = ( tree.root / "export" ).string();
    TempTree::writeFile( fs::path( srcDir ) / "a.txt", "content" );

    const fs::path victimPart = tree.root / "victim-part.txt";
    TempTree::writeFile( victimPart, "do not truncate" );
    const fs::path victimVault = tree.root / "victim-vault.txt";
    TempTree::writeFile( victimVault, "do not truncate either" );

    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    std::error_code linkEc;
    fs::create_symlink( victimPart, fs::path( vaultPath + ".part-0.ct" ), linkEc );
    REQUIRE( !linkEc );
    fs::create_symlink( victimVault, fs::path( vaultPath ), linkEc );
    REQUIRE( !linkEc );

    // A pre-placed link AT the vault path is refused outright (no
    // overwrite policy), so it can never be written through either.
    const VaultResult refused = OutputCrypto::packVault( srcDir, vaultPath, "pw" );
    REQUIRE_FALSE( refused.ok );
    REQUIRE( refused.error == VaultError::IoError );
    REQUIRE( TempTree::readFile( victimVault ) == "do not truncate either" );

    // The legacy scratch symlink does not block pack: scratch names are
    // unpredictable now, the planted `.part-0.ct` link is simply ignored…
    const std::string vault2 = ( tree.root / "export2.vault" ).string();
    const VaultResult packed = OutputCrypto::packVault( srcDir, vault2, "pw" );
    REQUIRE( packed.ok );
    // …and the victim the attacker pointed it at kept its bytes.
    REQUIRE( TempTree::readFile( victimPart ) == "do not truncate" );

    VaultHeader header;
    REQUIRE( OutputCrypto::readHeader( vault2, &header ).ok );
    REQUIRE( OutputCrypto::verifyVault( vault2, "pw" ).ok );
    // Unpack-side scratch cannot be pre-placed at all: the destination
    // directory is freshly created by unpackVault, and scratch names inside
    // it are unpredictable (`.sicnu-vault-<hex>-part-N.{ct,plain}`).
    const std::string destDir = ( tree.root / "restored" ).string();
    REQUIRE( OutputCrypto::unpackVault( vault2, destDir, "pw" ).ok );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "a.txt" ) == "content" );
}
