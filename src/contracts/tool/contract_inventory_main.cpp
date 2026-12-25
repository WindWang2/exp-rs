/***************************************************************************
 * contract_inventory_main.cpp — contract graph snapshot tool (M0/M10)
 *
 * Regenerates or verifies the committed contract snapshot:
 *
 *   contract_inventory --source-root <repo> --out <snapshot.json>
 *   contract_inventory --source-root <repo> --check <snapshot.json>
 *
 * `--check` byte-compares the snapshot against a fresh generation of the
 * live graph and exits non-zero with a summary when they differ (the
 * snapshot is stale — regenerate or consciously accept the contract
 * change). Regeneration is the documented remedy; silent acceptance is not
 * possible.
 ***************************************************************************/
#include "contracts/contract_graph.h"
#include "contracts/determinism_census.h"
#include "contracts/graph_assembly.h"
#include "contracts/snapshot_diff.h"
#include "contracts/text_scan.h"

#include "agent/harness/jsonio.h"

#include <operators/framework/rs_operator_registry.h>
#include <operators/rs/rs_operators_init.h>

#include <json/json.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>

namespace {

// Deterministic snapshot writer — deliberately NOT the #1387 digest
// authority (canonicalizeJsonRfc8785): the snapshot is byte-compared, never
// hashed, so it is not a digest input; and the two-space pretty-print is the
// documented human review surface ("review the diff as a conscious contract
// update"). Generation and --check use this same function, so the gate is
// self-consistent. See ADR 0178.
std::string canonicalJson( const Json::Value &root )
{
    Json::StreamWriterBuilder b;
    b["indentation"] = "  ";
    std::string out = Json::writeString( b, root );
    out += "\n";
    return out;
}

// #2862: bounded read + bounded parse for snapshot and descriptor documents
// (the largest committed snapshot is 456 KB and the artifact grows with the
// contract surface; 4 MiB is the contract-data lane's bound, as in
// graph_assembly — master had no bound here).
constexpr std::size_t kMaxSnapshotDocumentBytes = 4 * 1024 * 1024;

std::string readFile( const std::string &path )
{
    std::string bytes;
    std::string error;
    if ( !sicnu::jsonio::readFileBounded( path, bytes, &error, kMaxSnapshotDocumentBytes ) )
        return {};
    return bytes;
}

bool parseJsonDocument( const std::string &text, Json::Value &out,
                        std::string &error )
{
    std::string errs;
    if ( !sicnu::jsonio::parseBounded( text, out, &errs, 128, kMaxSnapshotDocumentBytes ) )
    {
        error = errs;
        return false;
    }
    return true;
}

/// Write the complete snapshot and verify the stream after flush/close. A
/// disk-full or NFS failure otherwise leaves a truncated artifact while the
/// process exits as though generation succeeded. Once truncation/opening
/// succeeds, every failure path removes the partial artifact rather than
/// leaving a plausible-looking snapshot fragment behind.
bool writeSnapshotFile( const std::string &path, const std::string &bytes,
                        std::string &error )
{
    const auto removeFragment = [ &path ]() {
        std::error_code ec;
        std::filesystem::remove( path, ec );
    };
    {
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        if ( !out )
        {
            error = "cannot write " + path;
            return false;
        }
        out << bytes;
        out.flush();
        if ( !out.good() )
        {
            error = "write failed for " + path;
            out.close();
            removeFragment();
            return false;
        }
    }
    // Size alone can hide a short-write/torn-page failure on the final
    // allocation. Compare the exact bytes the process meant to publish.
    if ( readFile( path ) != bytes )
    {
        error = "write verification failed for " + path;
        removeFragment();
        return false;
    }
    return true;
}

/// Print the readable element diff for a byte-stale snapshot when both sides
/// parse. The byte gate remains the authority; this is the maintainer-facing
/// explanation that used to be missing from --check failures.
void printSnapshotDiffReport( const std::string &recordedBytes,
                              const std::string &liveBytes )
{
    Json::Value recorded;
    Json::Value live;
    std::string parseError;
    if ( !parseJsonDocument( recordedBytes, recorded, parseError )
         || !parseJsonDocument( liveBytes, live, parseError ) )
    {
        std::cerr << "readable diff unavailable: snapshot JSON parse failed\n";
        return;
    }
    sicnu::contracts::SnapshotDiffReport report;
    std::string diffError;
    if ( !sicnu::contracts::diffContractSnapshot( recorded, live, report,
                                                  diffError ) )
    {
        std::cerr << "readable diff unavailable: " << diffError << "\n";
        return;
    }
    std::cerr << sicnu::contracts::formatSnapshotDiff( report );
}

} // namespace

int main( int argc, char **argv )
{
    std::string sourceRoot, outPath, checkPath, censusOutPath, censusCheckPath;
    for ( int i = 1; i < argc; ++i )
    {
        const std::string arg = argv[i];
        if ( arg == "--source-root" && i + 1 < argc )
            sourceRoot = argv[++i];
        else if ( arg == "--out" && i + 1 < argc )
            outPath = argv[++i];
        else if ( arg == "--check" && i + 1 < argc )
            checkPath = argv[++i];
        else if ( arg == "--census-out" && i + 1 < argc )
            censusOutPath = argv[++i];
        else if ( arg == "--census-check" && i + 1 < argc )
            censusCheckPath = argv[++i];
        else
        {
            std::cerr << "usage: contract_inventory --source-root <repo> "
                         "(--out <file> | --check <file> | --census-out <file> "
                         "| --census-check <file>)\n";
            return 2;
        }
    }
    if ( sourceRoot.empty() )
    {
        std::cerr << "--source-root is required\n";
        return 2;
    }

    // Census 2.0 (Platform 11.0): generate/verify the determinism & contract
    // coverage census snapshot. The census is source-grounded, so it needs no
    // operator registry initialization.
    if ( !censusOutPath.empty() || !censusCheckPath.empty() )
    {
        if ( censusOutPath.empty() == censusCheckPath.empty() )
        {
            std::cerr << "exactly one of --census-out / --census-check is required\n";
            return 2;
        }
        if ( !outPath.empty() || !checkPath.empty() )
        {
            std::cerr << "--census-* and --out/--check are mutually exclusive\n";
            return 2;
        }
        const auto census = sicnu::contracts::buildDeterminismCensus( sourceRoot );
        const std::string expected = canonicalJson(
            sicnu::contracts::determinismCensusToJson( census ) );
        if ( !censusOutPath.empty() )
        {
            std::string writeError;
            if ( !writeSnapshotFile( censusOutPath, expected, writeError ) )
            {
                std::cerr << writeError << "\n";
                return 2;
            }
            std::cout << "census entries: " << census.entries.size() << " -> "
                      << censusOutPath << "\n";
            return 0;
        }
        const std::string actual = readFile( censusCheckPath );
        if ( actual.empty() )
        {
            std::cerr << "snapshot missing or empty: " << censusCheckPath << "\n";
            return 1;
        }
        if ( expected != actual )
        {
            std::cerr << "CENSUS SNAPSHOT STALE: " << censusCheckPath
                      << " differs from the live census.\n";
            printSnapshotDiffReport( actual, expected );
            std::cerr << "Remedy: contract_inventory --source-root <repo> "
                         "--census-out " << censusCheckPath << "\n";
            return 1;
        }
        std::cout << "census snapshot up to date: entries " << census.entries.size()
                  << "\n";
        return 0;
    }

    if ( outPath.empty() == checkPath.empty() )
    {
        std::cerr << "exactly one of --out / --check is required\n";
        return 2;
    }

    // Install every operator family before assembly.
    sicnu::operators::rs::initBuiltinRsOperators();
    sicnu::operators::RSOperatorRegistry::instance();

    const auto assembled = sicnu::contracts::buildLiveGraph( sourceRoot );
    for ( const auto &note : assembled.notes )
        std::cerr << "note: " << note << "\n";

    const auto findings = assembled.graph.computeFindings();
    for ( const auto &f : findings )
        std::cerr << "finding: " << f.kind << " " << f.id << " (" << f.detail
                  << ")\n";

    if ( !outPath.empty() )
    {
        const std::string bytes = canonicalJson( assembled.graph.toJson() );
        std::string writeError;
        if ( !writeSnapshotFile( outPath, bytes, writeError ) )
        {
            std::cerr << writeError << "\n";
            return 2;
        }
        std::cout << "nodes: " << assembled.graph.nodes().size()
                  << " edges: " << assembled.graph.edges().size()
                  << " findings: " << findings.size() << " -> " << outPath
                  << "\n";
        return findings.empty() ? 0 : 1;
    }

    // --check: byte-compare.
    const std::string expected = canonicalJson( assembled.graph.toJson() );
    const std::string actual = readFile( checkPath );
    if ( actual.empty() )
    {
        std::cerr << "snapshot missing or empty: " << checkPath << "\n";
        return 1;
    }
    if ( expected != actual )
    {
        std::cerr << "SNAPSHOT STALE: " << checkPath
                  << " differs from the live contract graph.\n";
        printSnapshotDiffReport( actual, expected );
        std::cerr << "Remedy: rebuild contract_inventory and run:\n"
                  << "  contract_inventory --source-root <repo> --out "
                  << checkPath << "\n"
                  << "then review the diff as a conscious contract update.\n";
        return 1;
    }
    std::cout << "snapshot up to date: nodes "
              << assembled.graph.nodes().size()
              << " edges " << assembled.graph.edges().size() << "\n";
    return findings.empty() ? 0 : 1;
}
