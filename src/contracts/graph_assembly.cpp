/***************************************************************************
 * graph_assembly.cpp — build the contract graph from live sources (M0)
 ***************************************************************************/
#include "graph_assembly.h"

#include "agent/harness/jsonio.h"

#include "scientific_contract.h"

#include "command_ref_scanner.h"
#include "error_code_scanner.h"
#include "operator_param_scanner.h"
#include "text_scan.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace sicnu::contracts {

namespace {

// #2862: bounded read — the slurp used to be unbounded and only the parse
// was checked; a planted huge file must not be buffered whole. 4 MiB covers
// the largest repo data document (data/contracts/contract_graph.snap.json at
// 456 KB) with headroom.
constexpr std::size_t kMaxDataDocumentBytes = 4 * 1024 * 1024;

std::string readFile( const std::string &path )
{
    std::string bytes;
    std::string error;
    if ( !sicnu::jsonio::readFileBounded( path, bytes, &error, kMaxDataDocumentBytes ) )
        return {};
    return bytes;
}

bool readJson( const std::string &path, Json::Value &out )
{
    const std::string text = readFile( path );
    if ( text.empty() )
        return false;
    std::string errs;
    return sicnu::jsonio::parseBounded( text, out, &errs, 128, kMaxDataDocumentBytes );
}

std::string compactJson( const Json::Value &value )
{
    Json::StreamWriterBuilder b;
    b["indentation"] = "";
    return Json::writeString( b, value );
}

std::string joinPath( const std::string &root, const char *rel )
{
    return ( std::filesystem::path( root ) / rel ).string();
}

/// All *.json files under `dir`, sorted. Empty when the directory is absent.
std::vector<std::string> collectDataJsonFiles( const std::string &dir )
{
    std::vector<std::string> out;
    std::error_code ec;
    const std::filesystem::path root( dir );
    if ( !std::filesystem::exists( root, ec ) )
        return out;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied,
        ec );
    std::filesystem::recursive_directory_iterator end;
    while ( !ec && it != end )
    {
        std::error_code fileEc;
        if ( it->is_regular_file( fileEc ) && it->path().extension() == ".json" )
            out.push_back( it->path().string() );
        it.increment( ec );
    }
    std::sort( out.begin(), out.end() );
    return out;
}

} // namespace

AssemblyResult buildLiveGraph( const std::string &sourceRoot )
{
    AssemblyResult result;
    ContractGraph &g = result.graph;

    // The command surface reads three hardcoded sources. A missing file must
    // be reported as a bounded assembly gap (graph_assembly.h: missing files
    // are surfaced in assemblyNotes) — otherwise a renamed/moved path
    // silently empties the registered-command vocabulary with no reason in
    // the snapshot diff.
    auto readSurface = [ &result ]( const std::string &path,
                                    const std::string &surfaceKind = "command source" ) {
        std::error_code ec;
        if ( !std::filesystem::exists( path, ec ) )
        {
            result.notes.push_back( "missing " + surfaceKind + ": " + path );
            return std::string();
        }
        const std::string text = readFile( path );
        if ( text.empty() )
            result.notes.push_back( "empty or unreadable " + surfaceKind + ": " + path );
        return text;
    };

    // ── operators (live registry + scanner facts) ────────────────────────
    OperatorParamScanner scanner( sourceRoot );
    const auto operatorScans = scanner.scanAll();
    std::set<std::string> operatorIds;
    for ( const auto &op : operatorScans )
    {
        ContractNode node;
        node.id = op.operatorId;
        node.kind = "operator";
        node.origin = op.file;
        node.attributes = std::vector<std::string>( op.declaredParams.begin(),
                                                    op.declaredParams.end() );
        g.addNode( std::move( node ) );
        operatorIds.insert( op.operatorId );
    }

    // ── commands ─────────────────────────────────────────────────────────
    CommandRefScanner cmdScanner;
    CommandRefReport refs;
    const std::string commandDefs =
        joinPath( sourceRoot, "src/app/workbench/command_defs.cpp" );
    const std::string workbenchWindow =
        joinPath( sourceRoot, "src/app/main_window_workbench.cpp" );
    cmdScanner.scanRegistered( readSurface( commandDefs ), "command_defs.cpp",
                               refs );
    cmdScanner.scanRegistered( readSurface( workbenchWindow ),
                               "main_window_workbench.cpp", refs );
    for ( const auto &id : refs.registeredIds )
    {
        ContractNode node;
        node.id = id;
        node.kind = "command";
        node.origin = refs.evidence[id];
        g.addNode( std::move( node ) );
    }

    // Consumer reference edges.
    for ( const auto &f : collectCppFiles( joinPath( sourceRoot, "src/app" ) ) )
    {
        const std::string src = readFile( f );
        cmdScanner.scanLookups( src, f, refs );
        cmdScanner.scanCtas( src, f, refs );
    }
    const std::string preflightFile =
        joinPath( sourceRoot, "src/agent/harness/scientific_preflight.cpp" );
    cmdScanner.scanPreflightActions( readSurface( preflightFile ),
                                     "scientific_preflight.cpp", refs );
    for ( const auto &id : refs.lookupIds )
        g.addEdge( { "surface_lookup", id, id, refs.evidence[id] } );
    for ( const auto &id : refs.ctaCommandIds )
        g.addEdge( { "empty_state_cta", id, id, refs.evidence[id] } );
    for ( const auto &id : refs.preflightActionIds )
    {
        // Preflight action ids are their own authoritative vocabulary (the
        // harness suggested-action table resolves them to tools, not to
        // workbench commands). Pin each id as a node so the edge below
        // resolves; without it every tool-kind action reads as a dangling
        // command reference.
        if ( !g.hasNode( "preflight_action", id ) )
        {
            ContractNode node;
            node.id = id;
            node.kind = "preflight_action";
            node.origin = refs.evidence[id];
            g.addNode( std::move( node ) );
        }
        g.addEdge( { "preflight_action", id, id, refs.evidence[id] } );
    }

    // ── help topics ──────────────────────────────────────────────────────
    const std::string helpDir = joinPath( sourceRoot, "data/help" );
    for ( const auto &file : collectDataJsonFiles( helpDir ) )
    {
        Json::Value doc;
        if ( !readJson( file, doc ) || !doc.isArray() )
        {
            result.notes.push_back( "unreadable help file: " + file );
            continue;
        }
        for ( const auto &e : doc )
        {
            const std::string id = e.get( "id", "" ).asString();
            if ( id.empty() )
                continue;
            ContractNode node;
            node.id = id;
            node.kind = "help_topic";
            node.origin = file;
            g.addNode( std::move( node ) );
            if ( id.rfind( "command.", 0 ) == 0 )
                g.addEdge( { "command_help", id.substr( 8 ), id, file } );
        }
    }

    // ── error codes + diagnostics pages ─────────────────────────────────
    ErrorCodeScanner errScanner;
    ErrorCodeReport errReport;
    errScanner.scanEnum(
        readSurface( joinPath( sourceRoot,
                               "src/operators/framework/rs_operator_error.h" ),
                     "error-code source" ),
        "ErrorCode", errReport );
    errScanner.scanToStringSwitch(
        readSurface( joinPath( sourceRoot,
                               "src/operators/framework/rs_operator_error.cpp" ),
                     "error-code source" ),
        "ErrorCode", errReport );
    // Harness-facing codes have three distinct origins. Scan each source
    // into its own report so the graph can attribute a node to the file that
    // actually introduces the wire code instead of blanket-labeling every
    // node harness_error.h.
    ErrorCodeReport harnessHeaderReport;
    errScanner.scanHarnessCodes(
        readSurface( joinPath( sourceRoot,
                               "src/agent/harness/harness_error.h" ),
                     "error-code source" ),
        harnessHeaderReport );
    // The autonomy reason codes are a closed, stable vocabulary too — but
    // their constants live in autonomy_decision.h, not harness_error.h.
    // Without this scan every diagnostics.json page that curates an
    // autonomy code dangles (its error_code node would never exist).
    ErrorCodeReport autonomyReport;
    errScanner.scanHarnessCodes(
        readSurface( joinPath( sourceRoot,
                               "src/agent/autonomy/autonomy_decision.h" ),
                     "error-code source" ),
        autonomyReport );
    // The runtime table (harness_error.cpp) is the wire-truth superset: SAR /
    // InSAR codes ride the wire as literals at their raise sites and have no
    // header constant. The diagnostics census consumes this same table, so
    // the graph's error_code universe must include it. Header constants win
    // attribution precedence; the table explains only table-only literals.
    ErrorCodeReport harnessTableReport;
    errScanner.scanHarnessErrorTable(
        readSurface( joinPath( sourceRoot,
                               "src/agent/harness/harness_error.cpp" ),
                     "error-code source" ),
        harnessTableReport );

    // wire code -> true introducing source. Deduping by wire code mirrors
    // the node identity ("harness/<code>"): a constant and its runtime-table
    // row are one node, not two.
    std::map<std::string, std::string> harnessCodeOrigins;
    const auto mergeHarnessReport = [ &harnessCodeOrigins ](
                                        const ErrorCodeReport &report,
                                        const std::string &origin ) {
        for ( const auto &[var, code] : report.harnessCodes )
        {
            (void)var;
            harnessCodeOrigins.emplace( code, origin );
        }
    };
    mergeHarnessReport( harnessHeaderReport, "src/agent/harness/harness_error.h" );
    mergeHarnessReport( autonomyReport, "src/agent/autonomy/autonomy_decision.h" );
    mergeHarnessReport( harnessTableReport, "src/agent/harness/harness_error.cpp" );
    for ( const auto &[name, str] : errReport.caseMap )
    {
        if ( name == "Success" )
            continue;
        ContractNode node;
        node.id = "operator/" + str;
        node.kind = "error_code";
        node.origin = "rs_operator_error.h";
        g.addNode( std::move( node ) );
    }
    for ( const auto &[code, origin] : harnessCodeOrigins )
    {
        ContractNode node;
        node.id = "harness/" + code;
        node.kind = "error_code";
        node.origin = origin;
        g.addNode( std::move( node ) );
    }

    Json::Value diagDoc;
    if ( readJson( joinPath( sourceRoot, "data/help/diagnostics.json" ),
                   diagDoc ) &&
         diagDoc.isArray() )
    {
        for ( const auto &e : diagDoc )
        {
            const std::string id = e.get( "id", "" ).asString();
            const std::string family = e.get( "family", "" ).asString();
            const std::string code = e.get( "code", "" ).asString();
            ContractNode node;
            node.id = id;
            node.kind = "diagnostic";
            node.origin = "data/help/diagnostics.json";
            g.addNode( std::move( node ) );
            if ( family == "harness" || family == "operator" )
                g.addEdge( { "diagnostic_for", id, family + "/" + code,
                             "diagnostics.json" } );
        }
    }
    else
    {
        result.notes.push_back( "diagnostics.json unreadable" );
    }

    // ── capability knowledge ─────────────────────────────────────────────
    const std::string capsDir = joinPath( sourceRoot, "data/agent/capabilities" );
    for ( const auto &file : collectDataJsonFiles( capsDir ) )
    {
        Json::Value doc;
        if ( !readJson( file, doc ) || !doc.isArray() )
        {
            result.notes.push_back( "unreadable capability file: " + file );
            continue;
        }
        for ( const auto &e : doc )
        {
            const std::string id = e.get( "id", "" ).asString();
            if ( id.empty() )
                continue;
            ContractNode node;
            node.id = id;
            node.kind = "capability_entry";
            node.origin = file;
            g.addNode( std::move( node ) );
            // capability entries come in two flavours: operator entries
            // (rs:ndvi, …) and agent-tool entries (cartography:compose, …).
            // Only operator entries get a capability_for edge — tool entries
            // reference the tool catalog, not the operator registry.
            if ( operatorIds.count( id ) )
                g.addEdge( { "capability_for", id, id, file } );
        }
    }

    // ── scientific contracts (Platform 10.0) ────────────────────────────
    // One node per declared scientific contract, one edge to its operator.
    // The completeness gate itself lives in test_scientific_contract_10;
    // here the declarations become part of the pinned snapshot so a change
    // to any record forces the conscious snapshot-diff ritual.
    for ( const auto &[contractId, contract] : scientificContracts() )
    {
        ContractNode node;
        node.id = contractId;
        node.kind = "scientific_contract";
        node.origin = "src/contracts/scientific_contract.cpp";
        // The byte gate must see the whole record, not only its evidence
        // string: input/output domains, policies, refusal codes and notes are
        // all scientific semantics. The canonical record projection is one
        // deterministic attribute payload.
        node.attributes = { compactJson( scientificContractToJson( contract ) ) };
        g.addNode( std::move( node ) );
        if ( operatorIds.count( contractId ) )
            g.addEdge( { "scientific_contract_for", contractId, contractId,
                         "src/contracts/scientific_contract.cpp" } );
    }

    // Normalize evidence paths to be relative to the source root so the
    // canonical serialization is host- and invocation-independent.
    auto relativize = [ &sourceRoot ]( std::string path ) {
        if ( path.rfind( sourceRoot, 0 ) == 0 &&
             ( path.size() == sourceRoot.size() ||
               path[sourceRoot.size()] == '/' ||
               path[sourceRoot.size()] == '\\' ) )
        {
            path.erase( 0, sourceRoot.size() );
            if ( !path.empty() && ( path.front() == '/' ||
                                    path.front() == '\\' ) )
                path.erase( 0, 1 );
        }
        // Canonical forward slashes: the snapshot must regenerate to the
        // same bytes on MSVC.
        std::replace( path.begin(), path.end(), '\\', '/' );
        // CommandRefScanner evidence is file:line for local diagnosis, but the
        // graph contract stores the evidence FILE. Keeping the line here makes
        // the byte gate red for every unrelated edit above a command.
        const std::size_t colon = path.find_last_of( ':' );
        if ( colon != std::string::npos && colon + 1 < path.size() &&
             std::all_of( path.begin() + static_cast<std::ptrdiff_t>( colon + 1 ),
                          path.end(), []( unsigned char ch ) { return std::isdigit( ch ); } ) )
            path.erase( colon );
        return path;
    };
    for ( auto &n : g.nodesMutable() )
        n.origin = relativize( n.origin );
    for ( auto &e : g.edgesMutable() )
        e.origin = relativize( e.origin );
    for ( auto &note : result.notes )
        note = relativize( note );

    return result;
}

} // namespace sicnu::contracts
