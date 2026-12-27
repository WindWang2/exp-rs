// export_archive.cpp — see export_archive.h. Everything here delegates to
// OutputCrypto (container + crypto) and output_export.h (manifest chain);
// no policy of its own beyond the manifest verdict aggregation.
#include "processing/framework/export_archive.h"

#include "platform/portable.h"
#include "processing/framework/output_export.h"

#include <filesystem>

namespace fs = std::filesystem;

namespace sicnu::outputs
{

namespace
{

ExportArchiveResult toArchiveResult( const VaultResult &vault )
{
    ExportArchiveResult result;
    result.ok = vault.ok;
    result.error = vault.error;
    result.message = vault.message;
    return result;
}

void fillTotals( ExportArchiveResult *result, const std::string &vaultPath )
{
    VaultHeader header;
    if ( OutputCrypto::readHeader( vaultPath, &header ).ok )
    {
        result->entryCount = header.files.size();
        for ( const VaultFileEntry &entry : header.files )
            result->totalBytes += entry.size;
    }
}

} // namespace

ExportArchiveResult ExportArchive::packDirectory( const std::string &dir, const std::string &vaultPath,
                                                  const std::string &password,
                                                  const VaultOptions &options )
{
    ExportArchiveResult result = toArchiveResult( OutputCrypto::packVault( dir, vaultPath, password, options ) );
    if ( result.ok )
        fillTotals( &result, vaultPath );
    return result;
}

ExportArchiveResult ExportArchive::unpackDirectory( const std::string &vaultPath,
                                                    const std::string &destDir,
                                                    const std::string &password,
                                                    const VaultOptions &options )
{
    ExportArchiveResult result = toArchiveResult( OutputCrypto::unpackVault( vaultPath, destDir, password, options ) );
    if ( !result.ok )
        return result;
    fillTotals( &result, vaultPath );

    const fs::path manifest = sicnu::portable::pathFromUtf8( destDir ) / "manifest.json";
    std::error_code ec;
    if ( fs::exists( manifest, ec ) )
    {
        result.manifestChecked = true;
        // verifyExportedTree's contract: empty string = every entry checks
        // out; normalize to the verdict token callers compare against.
        const std::string problem = verifyExportedTree( sicnu::portable::pathToUtf8( manifest ) );
        result.manifestVerdict = problem.empty() ? std::string( "ok" ) : problem;
    }
    return result;
}

ExportArchiveResult ExportArchive::verifyVault( const std::string &vaultPath,
                                                const std::string &password,
                                                const VaultOptions &options )
{
    ExportArchiveResult result = toArchiveResult( OutputCrypto::verifyVault( vaultPath, password, options ) );
    if ( result.ok )
        fillTotals( &result, vaultPath );
    return result;
}

VaultResult ExportArchive::listVault( const std::string &vaultPath, VaultHeader *out )
{
    return OutputCrypto::readHeader( vaultPath, out );
}

} // namespace sicnu::outputs
