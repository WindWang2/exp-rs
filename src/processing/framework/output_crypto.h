// output_crypto.h — `sicnu.export-vault/1`: password-protected export vault
// (GOAL 04 / WP-A). Qt-free container core: authenticated encryption for an
// exported-output directory, streamed file-by-file, with a plaintext header
// that carries name/size/sha256 per file so the listing (and integrity of the
// listing) is checkable without decrypting.
//
// Standard building blocks only (no home-grown primitives):
//   SHA-256 (FIPS 180-4, via the repository's single platform/digest
//   implementation — ADR 0218),
//   HMAC-SHA256 (RFC 2104), PBKDF2-HMAC-SHA256 (RFC 8018, default 600000
//   iterations), AES-256-CTR (NIST SP 800-38A) via the pluggable cipher
//   backend, Encrypt-then-MAC composition. Qt has no block cipher, so the
//   default backend shells out to the system `openssl` tool; when it is not
//   available every entry point answers typed BackendUnavailable — never a
//   homemade cipher. DECISIONS D-1/D-2 (see .planning of this track).
//
//   master = PBKDF2-HMAC-SHA256(password, salt, iterations, 64 bytes)
//   encKey = master[0:32)   — handed to the backend per file (never argv)
//   macKey = master[32:64)
//   file_i ciphertext = AES-256-CTR(encKey, nonce_i)      (nonce = per-file IV)
//   headerMac = HMAC-SHA256(macKey, "SICNU vault hdr" || headerJson)
//   fileMac_i  = HMAC-SHA256(macKey, "SICNU vault fil" || le64(i) ||
//                            le64(nameLen) || name || le64(size) ||
//                            sha256 || nonce || ciphertext)
// Derived keys live in SecureBytes and are wiped after use.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sicnu::outputs
{

/// Byte container that wipes its storage on destruction/reset. Used for the
/// PBKDF2 master and the enc/mac keys. Copies are deleted on purpose: secret
/// material moves as const references, never by silent duplication.
class SecureBytes
{
public:
    SecureBytes() = default;
    explicit SecureBytes( size_t size );
    SecureBytes( const void *data, size_t size );
    ~SecureBytes();
    SecureBytes( const SecureBytes & ) = delete;
    SecureBytes &operator=( const SecureBytes & ) = delete;
    SecureBytes( SecureBytes &&other ) noexcept;
    SecureBytes &operator=( SecureBytes &&other ) noexcept;

    void wipe();
    void assign( const void *data, size_t size );
    void resize( size_t size );
    uint8_t *data() { return m_data.data(); }
    const uint8_t *data() const { return m_data.data(); }
    size_t size() const { return m_data.size(); }
    bool empty() const { return m_data.empty(); }

private:
    std::vector<uint8_t> m_data;
};

/// Volatile-writes zeros over @p size bytes at @p p (best effort against
/// dead-store elimination; documented in docs/security/export-encryption.md).
void secureZero( void *p, size_t size );

/// Stable wire names for the typed failure modes (ADR 0211-adjacent: the CLI
/// maps these onto the published exit-code table; the MCP/agent surface
/// keeps the string).
enum class VaultError
{
    None,               ///< success
    BadFormat,          ///< not a sicnu.export-vault container (magic/length)
    UnsupportedVersion, ///< readable magic, unknown version/flags
    BadHeader,          ///< header JSON malformed / limits exceeded / bad mac
    NameUnsafe,         ///< entry name is absolute, empty, or escapes ("..")
    BackendUnavailable, ///< cipher backend (system openssl) not usable
    AuthFailed,         ///< wrong password / tampered bytes (MAC mismatch)
    IoError,            ///< filesystem read/write failure
    TooLarge            ///< single entry beyond the 8 GiB streaming ceiling
};

const char *vaultErrorToString( VaultError error );

/// One file inside the vault. name is the RELATIVE, '/'-separated path as
/// stored in the container; sha256 is the lowercase hex digest of the
/// PLAINTEXT (header stays readable without the password by design). The
/// per-file MAC is NOT part of the header JSON — it trails each entry's
/// ciphertext in the container body — because it is computed from the
/// ciphertext itself; the header therefore never depends on crypto output.
struct VaultFileEntry
{
    std::string name;
    uint64_t size = 0;
    std::string sha256;
    std::array<uint8_t, 16> nonce{};
    std::array<uint8_t, 32> mac{}; ///< container-stored; zero-filled by readHeader
    uint64_t offset = 0; ///< absolute offset of the ciphertext in the container
    uint64_t bytes = 0;  ///< ciphertext length (== size for CTR: no padding)
};

/// Parsed plaintext header (no password needed).
struct VaultHeader
{
    uint16_t version = 0;
    uint32_t iterations = 0;
    std::array<uint8_t, 16> salt{};
    std::string backend;
    std::vector<VaultFileEntry> files;
};

/// Options shared by pack/verify/unpack.
struct VaultOptions
{
    /// nullptr → makeDefaultCryptoBackend() is used for the operation.
    class OutputCryptoBackend *backend = nullptr;
    /// unpack: allow writing over existing destination files.
    bool overwrite = false;
    /// PBKDF2 iteration count for pack; 0 → kDefaultIterations. verify and
    /// unpack always follow the count declared by the container header.
    uint32_t iterations = 0;
};

struct VaultResult
{
    bool ok = false;
    VaultError error = VaultError::None;
    std::string message; ///< human-readable, never contains password/key bytes
};

class OutputCrypto
{
public:
    static constexpr uint16_t kVersion = 1;
    static constexpr uint32_t kDefaultIterations = 600000; // OWASP 2023 (PBKDF2-HMAC-SHA256)
    /// Header-declared iterations above this are refused before any key
    /// derivation. The field is read pre-authentication, so an unbounded
    /// value in a hostile container would burn unbounded CPU (adversarial
    /// review P3); 10M ≈ 16× the OWASP default is generous headroom for
    /// legitimate hardening.
    static constexpr uint32_t kMaxIterations = 10000000;
    /// Streaming ceiling per file (GOAL default 4): larger entries are typed
    /// TooLarge, never buffered whole.
    static constexpr uint64_t kMaxFileBytes = 8ull * 1024ull * 1024ull * 1024ull;
    static constexpr char kSchema[] = "sicnu.export-vault/1";
    static constexpr char kDefaultBackend[] = "openssl-enc-aes-256-ctr";
    /// Wire schema of the `--check-backend` probe document (GOAL 05 / WP-A).
    static constexpr char kBackendStatusSchema[] = "sicnu.crypto-backend-status/1";

    /// Packs @p dir (recursive walk; symlinks are skipped with a note) into a
    /// password-protected vault at @p vaultPath (parent must exist; the file
    /// must not exist). Filenames in the container are sorted for determinism.
    static VaultResult packVault( const std::string &dir, const std::string &vaultPath,
                                  const std::string &password, const VaultOptions &options = {} );

    /// Full integrity check WITHOUT producing plaintext: header MAC plus every
    /// per-file MAC, streamed in 64 KiB chunks.
    static VaultResult verifyVault( const std::string &vaultPath, const std::string &password,
                                    const VaultOptions &options = {} );

    /// Verifies the container (see verifyVault semantics) and then decrypts
    /// every file into @p destDir (created by the call; must not exist), each
    /// to a part-file first and atomically renamed only after its sha256
    /// matches the header. Fails without writing on any MAC mismatch.
    static VaultResult unpackVault( const std::string &vaultPath, const std::string &destDir,
                                    const std::string &password, const VaultOptions &options = {} );

    /// Reads and validates ONLY the plaintext header (listing peek; no
    /// password, no ciphertext touched beyond the header bounds).
    static VaultResult readHeader( const std::string &vaultPath, VaultHeader *out );

    /// True when @p name is a packable/unpackable relative path: non-empty,
    /// no absolute form, no ".." component, no backslash separators.
    static bool isSafeEntryName( const std::string &name );
};

/// Cipher backend seam (DECISIONS D-1). An implementation owns HOW bytes are
/// turned into AES-256-CTR ciphertext for one file; the container format does
/// not change with the backend.
class OutputCryptoBackend
{
public:
    virtual ~OutputCryptoBackend() = default;
    /// Container header identifier; unpack refuses unknown backends typed.
    virtual std::string name() const = 0;
    /// Whether the backend can run right now (probed once per process).
    virtual bool available() = 0;
    /// Encrypt @p plainPath → @p ctPath under @p encKey with @p nonce as the
    /// CTR IV. Paths are UTF-8 byte strings (the repo-wide std::string path
    /// convention). Empty string = success, else a caller-safe message. The
    /// key MUST NOT reach argv, logs, or disk (implementation contract).
    virtual std::string encryptFile( const std::string &plainPath, const std::string &ctPath,
                                     const SecureBytes &encKey, const std::array<uint8_t, 16> &nonce ) = 0;
    /// Inverse of encryptFile (CTR: no padding, sizes must match).
    virtual std::string decryptFile( const std::string &ctPath, const std::string &plainPath,
                                     const SecureBytes &encKey, const std::array<uint8_t, 16> &nonce ) = 0;
};

/// Default backend: the system `openssl` tool (DECISIONS D-1/D-2).
std::unique_ptr<OutputCryptoBackend> makeDefaultCryptoBackend();

/// Structured backend probe (GOAL 05 / WP-A): what `outputs pack
/// --check-backend` prints and what the BackendUnavailable failure hint
/// embeds. Never touches user data — no vault, no export tree, no secret
/// material, no environment VALUES and no user paths in any field.
struct CryptoBackendStatus
{
    /// Container header identifier (kDefaultBackend for the default probe).
    std::string backend;
    /// True when the backend can encrypt right now.
    bool available = false;
    /// Empty when available; otherwise WHAT is absent (the tool, named —
    /// never the probe command's raw stderr, never env values or paths).
    std::string missing;
    /// The tool's self-reported version line when obtainable ("" otherwise);
    /// best-effort diagnostics, truncated to one bounded line.
    std::string version;
    /// Always three executable next steps (install the tool / use the
    /// unencrypted export path / the pending in-process-backend decision).
    std::vector<std::string> nextSteps;
};

/// Probes the cipher backend WITHOUT touching any user data (GOAL 05 /
/// WP-A). With the default @p backend (nullptr) the system `openssl` tool is
/// probed freshly on every call — this is the DIAGNOSTIC entry point and
/// deliberately does NOT consult (or populate) the encrypt path's process
/// availability cache, so `--check-backend` answers honestly even after a
/// failed pack already cached a verdict. A caller-provided backend answers
/// through its own available() (no tool-level diagnostics exist for custom
/// backends). Fast by construction (one version query, ≤ 2 s budget).
CryptoBackendStatus probeCryptoBackend( OutputCryptoBackend *backend = nullptr );

// ── Standard primitives (FIPS 180-4 / RFC 2104 / RFC 8018) ─────────────────
// Exposed for published-vector tests (test_output_crypto.cpp) and reuse; the
// container entry points only consume them through derive/mac paths below.

/// One-shot SHA-256 over @p length bytes (FIPS 180-4, via the repository's
/// single platform/digest implementation — ADR 0218).
void sha256Bytes( const uint8_t *data, size_t length, uint8_t out[32] );

/// Streaming SHA-256 of a file in 64 KiB chunks; false when the file cannot
/// be opened (and @p out is left untouched).
bool sha256FileBytes( const std::string &path, uint8_t out[32] );

/// HMAC-SHA256 (RFC 2104) with cached ipad/opad midstates: construction is
/// O(key), every update() is O(data), any split of the byte stream yields
/// the same digest.
class Hmac
{
public:
    /// @p keyLen may exceed the 64-byte block (RFC 2104 long-key path).
    Hmac( const uint8_t *key, size_t keyLen );
    Hmac( const SecureBytes &key );
    ~Hmac();
    Hmac( const Hmac & ) = delete;
    Hmac &operator=( const Hmac & ) = delete;
    void update( const void *data, size_t length );
    void final( uint8_t out[32] );

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

/// Historical name (pre-ADR 0218). HMAC-SHA256 is an HMAC construction over
/// the single digest, not a second SHA-256 implementation; the alias keeps
/// every call site and published-vector test unchanged.
using HmacSha256 = Hmac;

/// PBKDF2-HMAC-SHA256 (RFC 8018) with midstate caching (600000 iterations
/// defaults well under a second on one core).
void pbkdf2HmacSha256( const uint8_t *password, size_t passwordLen, const uint8_t *salt,
                       size_t saltLen, uint32_t iterations, uint8_t *out, size_t outLen );

/// Cryptographically secure random bytes (OS entropy; POSIX getentropy /
/// Windows rand_s). Aborts the process when the OS entropy source fails —
/// a vault with predictable salt/nonce is worse than no vault.
std::array<uint8_t, 16> randomNonce();
std::array<uint8_t, 32> randomSalt256();

} // namespace sicnu::outputs
