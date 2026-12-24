// export_archive.h — export directory ↔ password-protected vault
// orchestration (GOAL 04 / WP-B). Thin layer over OutputCrypto
// (sicnu.export-vault/1, Qt-free) that reconnects the decrypted tree to the
// existing export verification chain: when the restored directory carries a
// `sicnu.output-manifest/1` manifest.json, output_export's verifyExportedTree
// re-checks size+sha256 per entry and the verdict is surfaced alongside the
// vault result. output_export itself is consumed read-only (public API only).
#pragma once

#include "processing/framework/output_crypto.h"

#include <cstdint>
#include <string>

namespace sicnu::outputs
{

struct ExportArchiveResult
{
    /// Vault-level outcome: true when pack/verify/unpack succeeded.
    bool ok = false;
    VaultError error = VaultError::None;
    std::string message;
    /// unpack only: true when the restored tree carried a manifest.json and
    /// verifyExportedTree ran over it.
    bool manifestChecked = false;
    /// unpack only: "ok" or the manifest mismatch description. A failed
    /// manifest verdict does NOT flip ok — the vault did deliver the bytes it
    /// promised; the verdict tells the caller the SOURCE tree was already
    /// inconsistent when it was packed.
    std::string manifestVerdict;
    /// Aggregates from the vault header (pack: what was written; unpack/verify:
    /// what the container declares).
    size_t entryCount = 0;
    uint64_t totalBytes = 0;
};

class ExportArchive
{
public:
    /// Packs @p dir into a password-protected vault. Any directory is
    /// packable (export tree or not); manifest-awareness happens on unpack.
    static ExportArchiveResult packDirectory( const std::string &dir, const std::string &vaultPath,
                                              const std::string &password,
                                              const VaultOptions &options = {} );

    /// Unpacks @p vaultPath into @p destDir (must not exist) and, when the
    /// restored tree carries manifest.json, re-verifies the export manifest
    /// chain (verifyExportedTree) — the decrypted files are checked against
    /// the same sha256 chain the original export produced.
    static ExportArchiveResult unpackDirectory( const std::string &vaultPath,
                                                const std::string &destDir,
                                                const std::string &password,
                                                const VaultOptions &options = {} );

    /// Vault integrity without producing plaintext (header + per-file MACs).
    static ExportArchiveResult verifyVault( const std::string &vaultPath,
                                            const std::string &password,
                                            const VaultOptions &options = {} );

    /// Header-only listing without a password (names/sizes/digests visible).
    static VaultResult listVault( const std::string &vaultPath, VaultHeader *out );
};

} // namespace sicnu::outputs
