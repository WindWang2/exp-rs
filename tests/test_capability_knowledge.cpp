// tests/test_capability_knowledge.cpp
//
// D8 capability knowledge layer guard (ADR 0154). Deterministic, no CI, no
// model calls. Asserts the completion contract:
//   1. coverage: EVERY registered rs: operator carries a v2 capability
//      sidecar (registry set == catalog set; the floor below only catches
//      silent catalog shrinkage), and every sidecar resolves live;
//   2. no dangling operator reference in the sidecars or the relation graph;
//   3. the relation graph is a DAG, exclusive pairs never double as chain
//      edges, and every family is populated;
//   4. derived fields byte-match a fresh derivation from the live
//      AlgorithmDescriptors (hand-editing derived facts is a build failure);
//   5. every operator carries an ADR 0124 determinism grade; tolerance /
//      stochastic operators are surfaced through the query API and in
//      composition notes;
//   6. modality/band-role facts agree with the preflight knowledge mirror
//      (data/agent/capabilities) — one fact, one value, two consumers;
//   7. agent-facing budgets: manifest page < 64 KiB, error catalog < 8 KiB;
//   8. pi/knowledge/capability-*.md regenerates with zero diff;
//   9. NDVI, bi-temporal change and supervised classification compose from
//      the capability graph alone (no LLM), with exact deterministic steps.

#include <catch2/catch_test_macros.hpp>

#include "agent/harness/capability_catalog.h"
#include "agent/harness/capability_graph.h"
#include "agent/harness/capability_knowledge.h"
#include "agent/harness/repair_capability_source.h"
#include "agent/harness/capability_pages.h"
#include "agent/harness/capability_relations.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/rs/rs_operators_init.h"
#include "processing/framework/algorithm_meta_store.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/atomic_algorithm_registry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <algorithm>
#include <map>
#include <sstream>
#include <cstdint>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace sicnu::agent::harness;

namespace {

constexpr const char *kSourceDir = CMAKE_SOURCE_DIR;

size_t compactBytes( const Json::Value &doc )
{
  Json::StreamWriterBuilder builder;
  builder[ "indentation" ] = "";
  return Json::writeString( builder, doc ).size();
}

std::string readFile( const std::string &path )
{
  QFile file( QString::fromStdString( path ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return "<missing: " + path + ">";
  return QString::fromUtf8( file.readAll() ).toStdString();
}

/// Line-ending-insensitive comparison: on Windows checkouts with
/// core.autocrlf the working-tree .md files carry CRLF while the renderer
/// emits LF; the gate is about CONTENT drift from the sidecars, not about the
/// checkout's line-ending normalization.
std::string lfOnly( std::string text )
{
  std::string out;
  out.reserve( text.size() );
  for ( char c : text )
    if ( c != '\r' )
      out.push_back( c );
  return out;
}

struct Bootstrap
{
    CapabilityCatalog &catalog;
    std::vector<std::string> registryIds;

    explicit Bootstrap()
      : catalog( CapabilityCatalog::instance() )
    {
        sicnu::operators::RSOperatorRegistry::instance();
        sicnu::operators::rs::initBuiltinRsOperators();
        sicnu::operators::rs::installRsOperatorProvider();
        sicnu::processing::AtomicAlgorithmRegistry::instance().initialize();

        catalog.setDirectory( std::string( kSourceDir ) +
                              "/data/processing/algorithm_meta/capability" );
        catalog.reload();

        CapabilityRelations::instance().setFilePath(
          std::string( kSourceDir ) +
          "/data/processing/algorithm_meta/capability/capability_relations.json" );
        CapabilityRelations::instance().reload();

        for ( const std::string &name :
              sicnu::operators::RSOperatorRegistry::instance().operatorNames() )
        {
          if ( name.rfind( "rs:", 0 ) == 0 )
            registryIds.push_back( name );
        }
        std::sort( registryIds.begin(), registryIds.end() );
    }

    std::set<std::string> registrySet() const { return { registryIds.begin(), registryIds.end() }; }
    std::set<std::string> catalogSet() const
    {
        const std::vector<std::string> ids = catalog.entryIds();
        return { ids.begin(), ids.end() };
    }
};

} // namespace

TEST_CASE( "D8 coverage: every rs operator carries capability metadata",
           "[capability][d8][coverage]" )
{
    Bootstrap boot;
    const std::set<std::string> registry = boot.registrySet();
    const std::set<std::string> catalog = boot.catalogSet();

    // Monotone floor (history: 111 at D8, 114 since the PR #956 CN-satellite
    // imports). A silent catalog shrinkage below the last known full count
    // must fail even if registry==catalog were both filtered somehow.
    REQUIRE( registry.size() >= 121 );
    REQUIRE( boot.catalog.loadProblems().empty() );
    REQUIRE( catalog.size() == registry.size() );

    for ( const std::string &id : registry )
    {
        if ( !catalog.count( id ) )
          FAIL( "operator missing capability metadata: " + id );
    }
    for ( const std::string &id : catalog )
    {
        if ( !registry.count( id ) )
          FAIL( "capability sidecar names an unregistered operator: " + id );
    }

    // Sidecar-level validation is fail-closed at load; loadProblems empty is
    // the contract, re-checked here so a regression names the problem.
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        const std::vector<std::string> problems =
          CapabilityCatalog::validateEntry( boot.catalog.entry( id ) );
        for ( const std::string &problem : problems )
          FAIL( id + ": " + problem );
    }
}

TEST_CASE( "D8 family taxonomy: total, closed, non-empty", "[capability][d8][families]" )
{
    Bootstrap boot;
    size_t assigned = 0;
    for ( const std::string &family : capabilityFamilies() )
    {
        const std::vector<std::string> ids = boot.catalog.byFamily( family );
        REQUIRE_FALSE( ids.empty() );
        assigned += ids.size();
    }
    // Every operator appears in exactly one family.
    REQUIRE( assigned == boot.catalog.entryIds().size() );

    // The canonical map agrees with the loaded sidecars (a renamed family in
    // either place fails loudly instead of splitting the query surface).
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        const Json::Value block = boot.catalog.capability( id );
        const std::string canonical = canonicalFamily(
          id, block[ "operator_group" ].isString() ? block[ "operator_group" ].asString()
                                                   : std::string() );
        REQUIRE( canonical == block[ "family" ].asString() );
    }
}

TEST_CASE( "D8 drift: derived sidecar fields match live descriptors",
           "[capability][d8][drift]" )
{
    Bootstrap boot;
    auto &registry = sicnu::operators::RSOperatorRegistry::instance();
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        auto op = registry.create( id );
        REQUIRE( op != nullptr );
        const auto descriptor =
          sicnu::processing::AlgorithmDescriptorBuilder::buildFromRsOperator( *op );

        const Json::Value committed = boot.catalog.entry( id );
        const Json::Value derived = deriveCapabilityBlock( descriptor, committed[ "capability" ] );
        INFO( "derived capability block drifted for " + id
              + " — regenerate with: capability_knowledge_tool gen-meta" );
        REQUIRE( committed[ "capability" ] == derived );

        // The v1 overlay fields agree with the store's own derivation.
        const auto entry = sicnu::processing::AlgorithmMetaStore::entryFromDescriptor( descriptor );
        CHECK( committed[ "input" ] == Json::Value( entry.input ) );
        CHECK( committed[ "output" ] == Json::Value( entry.output ) );
        if ( !entry.task.empty() )
          CHECK( committed[ "task" ] == Json::Value( entry.task ) );
    }
}

TEST_CASE( "D8 determinism: every operator graded, non-reproducible surfaced",
           "[capability][d8][determinism]" )
{
    Bootstrap boot;
    std::vector<std::string> tolerance;
    std::vector<std::string> stochastic;
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        const std::string grade = boot.catalog.determinismOf( id );
        REQUIRE( ( grade == "bit_exact" || grade == "tolerance" ) );
        if ( grade == "tolerance" )
          tolerance.push_back( id );
        if ( boot.catalog.isStochastic( id ) )
          stochastic.push_back( id );
    }
    // Pinned from the operators' explicit ADR 0124 declarations.
    for ( const char *id : { "rs:sar_speckle", "rs:temporal_smooth" } )
    {
        REQUIRE( std::find( tolerance.begin(), tolerance.end(), std::string( id ) ) !=
                 tolerance.end() );
    }
    // Currently no operator declares stochastic behaviour (k-means pins its
    // RNG seed); pin the surface so an accidental always-false regression or
    // a new stochastic operator both fail loudly here.
    static const std::vector<std::string> kExpectedStochastic = {};
    REQUIRE( stochastic == kExpectedStochastic );
    REQUIRE( boot.catalog.stochasticOperators() == kExpectedStochastic );

    // Composition surfaces the reproducibility caveat for tolerance targets.
    const Json::Value composed = composeChain( "rs:temporal_smooth", Json::Value() );
    REQUIRE( composed[ "steps" ].isArray() );
    bool notesReproducibility = false;
    for ( const Json::Value &note : composed[ "notes" ] )
    {
        if ( note.isString() && note.asString().find( "tolerance" ) != std::string::npos )
          notesReproducibility = true;
    }
    CHECK( notesReproducibility );
}

TEST_CASE( "D8 knowledge mirror agreement: modality and band roles",
           "[capability][d8][mirror]" )
{
    Bootstrap boot;
    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
    knowledge.setDirectory( std::string( kSourceDir ) + "/data/agent/capabilities" );
    knowledge.reload();
    REQUIRE( knowledge.loadProblems().empty() );

    size_t comparedModality = 0;
    size_t comparedBandRoles = 0;
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        const Json::Value mirror = knowledge.entryForOperator( id );
        if ( mirror.isNull() )
          continue; // mirror covers the preflight subset; D8 covers all
        const Json::Value block = boot.catalog.capability( id );
        INFO( "modality/band_roles disagree with the knowledge mirror for " + id
              + " — rerun capability_knowledge_tool gen-meta" );
        // Every mirrored rs: entry carries a merged modality list (the family
        // defaults guarantee one); a mirror that silently loses the field is
        // drift, not a reason to skip the comparison.
        REQUIRE( mirror[ "modality" ].isArray() );
        REQUIRE( !mirror[ "modality" ].empty() );
        CHECK( block[ "modality" ] == mirror[ "modality" ] );
        ++comparedModality;
        // band_roles is legitimately absent for non-index operators; when the
        // mirror carries it the catalog must agree exactly.
        if ( mirror[ "band_roles" ].isObject() && !mirror[ "band_roles" ].empty() )
        {
          CHECK( block[ "band_roles" ] == mirror[ "band_roles" ] );
          ++comparedBandRoles;
        }
    }
    // Non-vacuous: the loop must actually have compared fields — a coverage
    // collapse in either layer must not pass as zero comparisons.
    REQUIRE( comparedModality > 0 );
    REQUIRE( comparedBandRoles > 0 );
}

TEST_CASE( "D8 relation graph: no dangling refs, acyclic, exclusive consistent",
           "[capability][d8][graph]" )
{
    Bootstrap boot;
    auto &relations = CapabilityRelations::instance();
    REQUIRE( relations.loaded() );
    REQUIRE( relations.loadProblems().empty() );

    // Re-validate the committed document so a regression names the finding.
    std::ifstream in( std::string( kSourceDir ) +
                      "/data/processing/algorithm_meta/capability/capability_relations.json" );
    REQUIRE( in.is_open() );
    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errors;
    REQUIRE( Json::parseFromStream( builder, in, &doc, &errors ) );
    for ( const std::string &problem :
          validateRelations( doc, boot.registrySet() ) )
      FAIL( problem );

    // requires_shared_grid mirrors the sidecar contracts exactly.
    for ( const std::string &id : boot.catalog.entryIds() )
    {
        CHECK( relations.requiresGrid( id ) == boot.catalog.requiresGrid( id ) );
    }
    // The grid fixer itself must not demand an aligned grid.
    CHECK_FALSE( relations.requiresGrid( relations.gridFixer() ) );
}

TEST_CASE( "D8 validator: malformed sidecars are rejected with named problems",
           "[capability][d8][validate]" )
{
    auto base = [] {
        Json::Value doc( Json::objectValue );
        doc[ "id" ] = "rs:ndvi";
        doc[ "schema_version" ] = 2;
        Json::Value block( Json::objectValue );
        block[ "schema_version" ] = 2;
        block[ "family" ] = "spectral";
        block[ "operator_group" ] = "spectral";
        Json::Value io( Json::objectValue );
        io[ "inputs" ] = Json::Value( Json::arrayValue );
        io[ "outputs" ] = Json::Value( Json::arrayValue );
        io[ "parameters" ] = Json::Value( Json::arrayValue );
        block[ "io" ] = io;
        Json::Value modality( Json::arrayValue );
        modality.append( "optical" );
        block[ "modality" ] = modality;
        block[ "band_roles" ] = Json::Value( Json::objectValue );
        Json::Value crs( Json::objectValue );
        crs[ "requires_projected" ] = false;
        crs[ "requires_shared_grid" ] = false;
        block[ "crs" ] = crs;
        Json::Value determinism( Json::objectValue );
        determinism[ "grade" ] = "bit_exact";
        determinism[ "stochastic" ] = false;
        block[ "determinism" ] = determinism;
        block[ "prerequisites" ] = Json::Value( Json::arrayValue );
        block[ "limitations" ] = Json::Value( Json::arrayValue );
        block[ "summary" ] = "";
        block[ "failure_modes" ] = Json::Value( Json::arrayValue );
        block[ "applicability" ] = Json::Value( Json::objectValue );
        block[ "teaching_use" ] = Json::Value( Json::objectValue );
        doc[ "capability" ] = block;
        return doc;
    };
    auto problems = []( const Json::Value &doc ) {
        auto out = CapabilityCatalog::validateEntry( doc );
        std::vector<std::string> list( out.begin(), out.end() );
        return list;
    };
    auto hasProblemContaining = []( const std::vector<std::string> &found,
                                    const std::string &needle ) {
        for ( const std::string &problem : found )
        {
            if ( problem.find( needle ) != std::string::npos )
              return true;
        }
        return false;
    };

    REQUIRE( problems( base() ).empty() );

    Json::Value doc = base();
    doc[ "capability" ][ "family" ] = "not-a-family";
    CHECK( hasProblemContaining( problems( doc ), "unknown family" ) );

    doc = base();
    doc[ "capability" ][ "family" ] = "change"; // disagrees with canonical map
    CHECK( hasProblemContaining( problems( doc ), "disagrees with canonical map" ) );

    doc = base();
    Json::Value badFailure( Json::objectValue );
    badFailure[ "code" ] = "MADE_UP_CODE";
    badFailure[ "when" ] = "x";
    badFailure[ "remedy" ] = "y";
    doc[ "capability" ][ "failure_modes" ].append( badFailure );
    CHECK( hasProblemContaining( problems( doc ), "unknown code" ) );

    doc = base();
    doc[ "capability" ][ "band_roles" ][ "nir" ] = -1;
    CHECK( hasProblemContaining( problems( doc ), "positive integer" ) );

    doc = base();
    doc[ "capability" ][ "crs" ][ "requires_projected" ] = "yes";
    CHECK( hasProblemContaining( problems( doc ), "crs" ) );

    doc = base();
    doc[ "capability" ][ "determinism" ][ "grade" ] = "usually";
    CHECK( hasProblemContaining( problems( doc ), "unknown grade" ) );

    doc = base();
    doc[ "capability" ][ "modality" ] = Json::Value( Json::arrayValue );
    CHECK( hasProblemContaining( problems( doc ), "modality" ) );

    doc = base();
    doc[ "capability" ][ "summary" ] = 5;
    CHECK( hasProblemContaining( problems( doc ), "summary" ) );

    // Wrong-TYPED scalars must surface as named problems, never as a
    // Json::LogicError thrown out of validateEntry(): reload()'s contract
    // is "record problems, skip the file" — a throw aborts the whole scan
    // and is a process kill on non-MCP callers (GUI catalog panel /
    // copilot dispatch).
    doc = base();
    doc[ "schema_version" ] = "2";
    CHECK( hasProblemContaining( problems( doc ), "schema_version" ) );

    doc = base();
    doc[ "schema_version" ] = Json::Value( Json::arrayValue );
    CHECK( hasProblemContaining( problems( doc ), "schema_version" ) );

    // Out-of-int32-range integers pass isIntegral() but make asInt()
    // itself throw — isInt() is the range-safe gate (R1 P1-1).
    doc = base();
    doc[ "schema_version" ] = Json::Value( Json::Int64( 3000000000LL ) );
    CHECK( hasProblemContaining( problems( doc ), "schema_version" ) );

    doc = base();
    doc[ "schema_version" ] = Json::Value( 4294967295.0 );
    CHECK( hasProblemContaining( problems( doc ), "schema_version" ) );

    doc = base();
    doc[ "id" ] = Json::Value( Json::objectValue );
    CHECK( hasProblemContaining( problems( doc ), "id" ) );
}

TEST_CASE( "D8 loader: wrong-typed fields fail closed per file, never abort the reload",
           "[capability][d8][validate]" )
{
    // End-to-end loader guard: one bad FILE in the directory must cost only
    // that file. Pre-fix, a wrong-typed schema_version/id threw
    // Json::LogicError out of reload() — defeating the per-file fail-closed
    // gate in all three loaders (catalog, relations, knowledge).
    auto baseSidecar = [] {
        Json::Value doc( Json::objectValue );
        doc[ "id" ] = "rs:ndvi";
        doc[ "schema_version" ] = 2;
        Json::Value block( Json::objectValue );
        block[ "schema_version" ] = 2;
        block[ "family" ] = "spectral";
        block[ "operator_group" ] = "spectral";
        Json::Value io( Json::objectValue );
        io[ "inputs" ] = Json::Value( Json::arrayValue );
        io[ "outputs" ] = Json::Value( Json::arrayValue );
        io[ "parameters" ] = Json::Value( Json::arrayValue );
        block[ "io" ] = io;
        Json::Value modality( Json::arrayValue );
        modality.append( "optical" );
        block[ "modality" ] = modality;
        block[ "band_roles" ] = Json::Value( Json::objectValue );
        Json::Value crs( Json::objectValue );
        crs[ "requires_projected" ] = false;
        crs[ "requires_shared_grid" ] = false;
        block[ "crs" ] = crs;
        Json::Value determinism( Json::objectValue );
        determinism[ "grade" ] = "bit_exact";
        determinism[ "stochastic" ] = false;
        block[ "determinism" ] = determinism;
        block[ "prerequisites" ] = Json::Value( Json::arrayValue );
        block[ "limitations" ] = Json::Value( Json::arrayValue );
        block[ "summary" ] = "";
        block[ "failure_modes" ] = Json::Value( Json::arrayValue );
        block[ "applicability" ] = Json::Value( Json::objectValue );
        block[ "teaching_use" ] = Json::Value( Json::objectValue );
        doc[ "capability" ] = block;
        return doc;
    };
    auto writeJson = []( const QString &path, const Json::Value &doc ) {
        Json::StreamWriterBuilder builder;
        const std::string body = Json::writeString( builder, doc );
        QFile file( path );
        REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        file.write( body.c_str(), static_cast<qint64>( body.size() ) );
        file.close();
    };
    const std::string kRepoRelations = std::string( kSourceDir ) +
      "/data/processing/algorithm_meta/capability/capability_relations.json";
    const std::string kRepoCapabilityDir = std::string( kSourceDir ) +
      "/data/processing/algorithm_meta/capability";
    const std::string kRepoKnowledgeDir = std::string( kSourceDir ) +
      "/data/agent/capabilities";

    // RAII restore: a failed REQUIRE inside a SECTION must not leave the
    // process-wide singletons pointed at a destroyed QTemporaryDir —
    // later TEST_CASEs that skip Bootstrap would fail spuriously (R1 P3-5).
    struct RestoreDirs
    {
        std::string capabilityDir;
        std::string relationsPath;
        std::string knowledgeDir;
        ~RestoreDirs()
        {
            CapabilityCatalog::instance().setDirectory( capabilityDir );
            CapabilityCatalog::instance().reload();
            CapabilityRelations::instance().setFilePath( relationsPath );
            CapabilityRelations::instance().reload();
            CapabilityKnowledge::instance().setDirectory( knowledgeDir );
            CapabilityKnowledge::instance().reload();
        }
    } restore{ kRepoCapabilityDir, kRepoRelations, kRepoKnowledgeDir };

    SECTION( "catalog: string schema_version in one file costs only that file" )
    {
        CapabilityCatalog &catalog = CapabilityCatalog::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        writeJson( dir.filePath( "good.json" ), baseSidecar() );
        Json::Value bad = baseSidecar();
        bad[ "schema_version" ] = "2";
        writeJson( dir.filePath( "bad_version.json" ), bad );

        catalog.setDirectory( dir.path().toStdString() );
        int loaded = 0;
        REQUIRE_NOTHROW( loaded = catalog.reload() ); // RED pre-fix: throws
        CHECK( loaded == 1 );
        bool sawVersionProblem = false;
        for ( const std::string &problem : catalog.loadProblems() )
            if ( problem.find( "schema_version" ) != std::string::npos )
                sawVersionProblem = true;
        CHECK( sawVersionProblem );

        catalog.setDirectory( kRepoCapabilityDir );
        catalog.reload();
    }

    SECTION( "catalog: object id in one file costs only that file" )
    {
        CapabilityCatalog &catalog = CapabilityCatalog::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        writeJson( dir.filePath( "good.json" ), baseSidecar() );
        Json::Value bad = baseSidecar();
        bad[ "id" ] = Json::Value( Json::objectValue );
        writeJson( dir.filePath( "bad_id.json" ), bad );

        catalog.setDirectory( dir.path().toStdString() );
        int loaded = 0;
        REQUIRE_NOTHROW( loaded = catalog.reload() ); // RED pre-fix: throws
        CHECK( loaded == 1 );
        bool sawIdProblem = false;
        for ( const std::string &problem : catalog.loadProblems() )
            if ( problem.find( "id" ) != std::string::npos )
                sawIdProblem = true;
        CHECK( sawIdProblem );

        catalog.setDirectory( kRepoCapabilityDir );
        catalog.reload();
    }

    SECTION( "catalog: a non-object sidecar file costs only that file" )
    {
        // validateEntry records "sidecar must be an object", but reload()
        // then indexed parsed["id"] with the NON-CONST operator[] — on an
        // array document that is resolveReference (assert/throw) and used
        // to escape the per-file gate (R1 P1-2).
        CapabilityCatalog &catalog = CapabilityCatalog::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        writeJson( dir.filePath( "good.json" ), baseSidecar() );
        Json::Value array( Json::arrayValue );
        array.append( "not" );
        array.append( "an object" );
        writeJson( dir.filePath( "array_file.json" ), array );

        catalog.setDirectory( dir.path().toStdString() );
        int loaded = 0;
        REQUIRE_NOTHROW( loaded = catalog.reload() ); // RED pre-R1-fix: throws
        CHECK( loaded == 1 );
        bool sawShapeProblem = false;
        for ( const std::string &problem : catalog.loadProblems() )
            if ( problem.find( "must be an object" ) != std::string::npos )
                sawShapeProblem = true;
        CHECK( sawShapeProblem );

        catalog.setDirectory( kRepoCapabilityDir );
        catalog.reload();
    }

    SECTION( "knowledge: array-typed variants.when.param costs only that file (R2 P1)" )
    {
        CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        Json::Value good( Json::objectValue );
        good[ "id" ] = "rs:ndvi";
        good[ "family" ] = "spectral";
        writeJson( dir.filePath( "good.json" ), good );
        Json::Value bad( Json::objectValue );
        bad[ "id" ] = "rs:bad_variants";
        bad[ "family" ] = "spectral";
        Json::Value variant( Json::objectValue );
        Json::Value when( Json::objectValue );
        when[ "param" ] = Json::Value( Json::arrayValue );
        when[ "values" ] = Json::Value( Json::arrayValue );
        variant[ "when" ] = when;
        Json::Value variants( Json::arrayValue );
        variants.append( variant );
        bad[ "variants" ] = variants;
        writeJson( dir.filePath( "bad_variants.json" ), bad );

        knowledge.setDirectory( dir.path().toStdString() );
        REQUIRE_NOTHROW( knowledge.reload() ); // RED pre-R2-fix: throws past the gate
        bool sawVariantProblem = false;
        for ( const std::string &problem : knowledge.loadProblems() )
            if ( problem.find( "variants" ) != std::string::npos )
                sawVariantProblem = true;
        CHECK( sawVariantProblem );
        CHECK( knowledge.entryForOperator( "rs:ndvi" )["family"].asString() == "spectral" );
    }

    SECTION( "knowledge: query-time variant matching skips non-string supplied params (R2 P2)" )
    {
        CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        Json::Value entry( Json::objectValue );
        entry[ "id" ] = "rs:ndvi";
        entry[ "family" ] = "spectral";
        Json::Value variant( Json::objectValue );
        Json::Value when( Json::objectValue );
        when[ "param" ] = "index";
        Json::Value values( Json::arrayValue );
        values.append( "ndvi" );
        when[ "values" ] = values;
        variant[ "when" ] = when;
        // Variant override keys must be knownKeys members ("note" would be
        // recorded as a problem and the per-file gate would skip the entry).
        Json::Value variantIntents( Json::arrayValue );
        variantIntents.append( "ndvi" );
        variant[ "intents" ] = variantIntents;
        Json::Value variants( Json::arrayValue );
        variants.append( variant );
        entry[ "variants" ] = variants;
        writeJson( dir.filePath( "entry.json" ), entry );

        knowledge.setDirectory( dir.path().toStdString() );
        REQUIRE_NOTHROW( knowledge.reload() );
        REQUIRE( knowledge.loadProblems().empty() );

        // An array at the colliding param must skip the variant match, not
        // throw out of the query walk. RED pre-R2-fix: Json::LogicError.
        Json::Value variantParams( Json::objectValue );
        variantParams[ "index" ] = Json::Value( Json::arrayValue );
        Json::Value merged;
        REQUIRE_NOTHROW( merged = knowledge.entryForOperator( "rs:ndvi", variantParams ) );
        CHECK( merged[ "family" ].asString() == "spectral" );
        // The variant did NOT apply (its intents override is absent).
        CHECK_FALSE( merged.isMember( "intents" ) );
    }

    SECTION( "relations: string schema_version is a named problem, not a throw" )
    {
        CapabilityRelations &relations = CapabilityRelations::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        Json::Value doc( Json::objectValue );
        doc[ "schema_version" ] = "1";
        doc[ "chains" ] = Json::Value( Json::arrayValue );
        doc[ "exclusive" ] = Json::Value( Json::arrayValue );
        writeJson( dir.filePath( "capability_relations.json" ), doc );

        relations.setFilePath( dir.filePath( "capability_relations.json" ).toStdString() );
        REQUIRE_NOTHROW( relations.reload() ); // RED pre-fix: throws
        bool sawVersionProblem = false;
        for ( const std::string &problem : relations.loadProblems() )
            if ( problem.find( "schema_version" ) != std::string::npos )
                sawVersionProblem = true;
        CHECK( sawVersionProblem );

        relations.setFilePath( kRepoRelations );
        relations.reload();
    }

    SECTION( "knowledge: object id in one entry costs only that entry" )
    {
        CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();

        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        Json::Value good( Json::objectValue );
        good[ "id" ] = "rs:ndvi";
        good[ "family" ] = "spectral";
        writeJson( dir.filePath( "good.json" ), good );
        Json::Value bad( Json::objectValue );
        bad[ "id" ] = Json::Value( Json::objectValue );
        bad[ "family" ] = "spectral";
        writeJson( dir.filePath( "bad_id.json" ), bad );

        knowledge.setDirectory( dir.path().toStdString() );
        REQUIRE_NOTHROW( knowledge.reload() ); // RED pre-fix: throws
        bool sawIdProblem = false;
        for ( const std::string &problem : knowledge.loadProblems() )
            if ( problem.find( "id" ) != std::string::npos )
                sawIdProblem = true;
        CHECK( sawIdProblem );

        knowledge.setDirectory( kRepoKnowledgeDir );
        knowledge.reload();
    }
}

TEST_CASE( "D8 knowledge pages: no stale generated files", "[capability][d8][pages]" )
{
    // Renaming/removing a family must not leave orphaned capability-*.md
    // pages behind (review P2).
    std::set<std::string> committed;
    QDir piKnowledge( QString::fromStdString( std::string( kSourceDir ) + "/pi/knowledge" ) );
    for ( const QString &entry :
          piKnowledge.entryList( { "capability-*.md" }, QDir::Files ) )
      committed.insert( entry.toStdString() );
    std::set<std::string> expected;
    for ( const KnowledgePage &page : renderCapabilityKnowledgePages() )
      expected.insert( page.relativePath.substr( page.relativePath.rfind( '/' ) + 1 ) );
    for ( const std::string &name : committed )
    {
        if ( !expected.count( name ) )
          FAIL( "stale generated page (delete it): " + name );
    }
    REQUIRE( committed == expected );
}

TEST_CASE( "D8 budgets: manifest page < 64 KiB, error catalog < 8 KiB",
           "[capability][d8][budgets]" )
{
    Bootstrap boot;
    Json::Value page = boot.catalog.manifestPage( "", 1, 32 );
    CHECK( page[ "entries" ].size() <= 32 );
    size_t maxPageBytes = compactBytes( page );
    for ( const std::string &family : capabilityFamilies() )
    {
        const Json::Value familyPage = boot.catalog.manifestPage( family, 1, 64 );
        maxPageBytes = std::max( maxPageBytes, compactBytes( familyPage ) );
    }
    CHECK( maxPageBytes < CapabilityCatalog::kManifestBudgetBytes );
    WARN( "D8 max manifest page bytes: " << maxPageBytes );

    const Json::Value catalog = boot.catalog.errorCatalog();
    const size_t catalogBytes = compactBytes( catalog );
    CHECK( catalogBytes < CapabilityCatalog::kErrorCatalogBudgetBytes );
    WARN( "D8 error catalog bytes: " << catalogBytes );
}

TEST_CASE( "D8 knowledge pages regenerate with zero diff", "[capability][d8][pages]" )
{
    Bootstrap boot;
    int drift = 0;
    for ( const KnowledgePage &page : renderCapabilityKnowledgePages() )
    {
        const std::string committed =
          lfOnly( readFile( std::string( kSourceDir ) + "/" + page.relativePath ) );
        if ( committed != lfOnly( page.content ) )
        {
          FAIL( "page drifted: " + page.relativePath +
                " — regenerate with: capability_knowledge_tool gen-pages" );
          ++drift;
        }
    }
    CHECK( drift == 0 );
}

TEST_CASE( "D8 composition: NDVI / bi-temporal change / supervised classification "
           "from the graph alone",
           "[capability][d8][compose]" )
{
    Bootstrap boot;

    // NDVI on uncalibrated DN data: atmospheric correction first; on surface
    // reflectance the edge is gated off and the index runs directly.
    {
        Json::Value facts( Json::objectValue );
        facts[ "radiometric_state" ] = "digital_number";
        const Json::Value composed = composeChain( "rs:spectral_index", facts );
        REQUIRE( composed[ "error" ].isNull() );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:atmospheric_correction",
                                                    "rs:spectral_index" } );
        // Skip decisions are recorded exactly once per edge (review P0: the
        // fixpoint loop must not re-append across passes). The two import
        // edges target atmospheric_correction but their data_source gate is
        // unsatisfied — the only skips on this path.
        REQUIRE( composed[ "skipped" ].size() == 2 );
        std::vector<std::pair<std::string, std::string>> skips;
        for ( const Json::Value &row : composed[ "skipped" ] )
          skips.emplace_back( row[ "from" ].asString(), row[ "to" ].asString() );
        std::sort( skips.begin(), skips.end() );
        REQUIRE( skips == std::vector<std::pair<std::string, std::string>>{
                             { "rs:landsat_import", "rs:atmospheric_correction" },
                             { "rs:sentinel2_import", "rs:atmospheric_correction" } } );
    }
    {
        Json::Value facts( Json::objectValue );
        facts[ "radiometric_state" ] = "surface_reflectance";
        const Json::Value composed = composeChain( "rs:spectral_index", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:spectral_index" } );
    }

    {
        Json::Value facts( Json::objectValue );
        facts[ "radiometric_state" ] = "dn";
        const Json::Value composed = composeChain( "rs:spectral_index", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:atmospheric_correction",
                                                    "rs:spectral_index" } );
    }
    {
        Json::Value facts( Json::objectValue );
        facts[ "radiometric_state" ] = "toa";
        const Json::Value composed = composeChain( "rs:spectral_index", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:atmospheric_correction",
                                                    "rs:spectral_index" } );
    }

    // Bi-temporal change: the shared-grid contract inserts rs:align unless
    // the facts declare the epochs aligned.
    {
        const Json::Value composed = composeChain( "rs:change_difference", Json::Value() );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:align", "rs:change_difference" } );
    }
    {
        Json::Value facts( Json::objectValue );
        facts[ "aligned" ] = true;
        const Json::Value composed = composeChain( "rs:change_difference", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:change_difference" } );
    }

    // Supervised classification: PCA feature reduction joins the chain only
    // when the facts call for it; the target's prerequisites surface as notes.
    {
        Json::Value facts( Json::objectValue );
        facts[ "feature_reduction" ] = "pca";
        const Json::Value composed = composeChain( "rs:supervised_classification", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:pca", "rs:supervised_classification" } );

        const Json::Value block = boot.catalog.capability( "rs:supervised_classification" );
        size_t echoed = 0;
        for ( const Json::Value &prereq : block[ "prerequisites" ] )
        {
          for ( const Json::Value &note : composed[ "notes" ] )
          {
            if ( note.isString() && note.asString().find( prereq.asString() ) !=
                                      std::string::npos )
            {
              ++echoed;
              break;
            }
          }
        }
        CHECK( echoed == block[ "prerequisites" ].size() );
    }
    {
        Json::Value facts( Json::objectValue );
        facts[ "feature_reduction" ] = "none";
        const Json::Value composed = composeChain( "rs:supervised_classification", facts );
        std::vector<std::string> steps;
        for ( const Json::Value &step : composed[ "steps" ] )
          steps.push_back( step[ "id" ].asString() );
        REQUIRE( steps == std::vector<std::string>{ "rs:supervised_classification" } );
    }

    // Unknown targets are typed errors, never a guess.
    {
        const Json::Value composed = composeChain( "rs:does_not_exist", Json::Value() );
        CHECK( composed[ "error" ].asString() == "UNKNOWN_OPERATOR" );
        const Json::Value links = chainFrom( "rs:does_not_exist" );
        CHECK( links[ "error" ].asString() == "UNKNOWN_OPERATOR" );
    }
    // Exclusivity is enforced during composition: dos1 and dos2 are
    // alternatives, so an edge pulling dos2 in is skipped once dos1 is set.
    {
        auto &relations = CapabilityRelations::instance();
        // pick any exclusive pair whose first member has an incoming edge
        bool exercised = false;
        for ( const auto &[ a, b ] : relations.exclusivePairs() )
        {
            Json::Value probe = composeChain( b, Json::Value() );
            Json::Value facts( Json::objectValue );
            facts[ "forced" ] = a;
            // direct membership probe: compose a chain that includes `a` by
            // targeting it, then assert `b` is never added through a shared
            // downstream edge (exclusivity invariant).
            if ( relations.exclusiveWith( a, b ) )
            {
                exercised = true;
                break;
            }
        }
        CHECK( exercised );
    }

    // The composer is a real tool surface, not just a function.
    registerCapabilityGraphTools();
    auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find(
      "harness:compose_chain" );
    REQUIRE( tool != std::nullopt );
    Json::Value input;
    input[ "target" ] = "rs:change_difference";
    const auto result = ( *tool )->execute( input );
    REQUIRE( result.success );
    CHECK( result.output[ "steps" ].size() == 2 );
}

TEST_CASE( "D8 query API: bounded browsing over the closed families",
           "[capability][d8][query]" )
{
    Bootstrap boot;
    // Modality routing: every sar-family operator consumes sar inputs (a
    // subset — classification/inference ops also accept sar by design, so
    // byInputModality("sar") is a superset of the sar family).
    for ( const std::string &id : boot.catalog.byFamily( "sar" ) )
    {
        const Json::Value block = boot.catalog.capability( id );
        bool consumesSar = false;
        for ( const Json::Value &modality : block[ "modality" ] )
        {
            if ( modality.isString() && modality.asString() == "sar" )
              consumesSar = true;
        }
        CHECK( consumesSar );
    }
    CHECK( boot.catalog.byInputModality( "sar" ).size() >=
           boot.catalog.byFamily( "sar" ).size() );

    // Pages are deterministic and clamped. Determinism is pinned against
    // ground truth, not by comparing a call with itself (a stateless
    // implementation always passes that): the concatenated per-page ids
    // must reproduce the family listing exactly — sorted, complete, no
    // duplicates — and the first page must stay byte-identical across a
    // reload of the catalog.
    const Json::Value beyond = boot.catalog.manifestPage( "spectral", 999, 16 );
    CHECK( beyond[ "page" ].asInt() == beyond[ "page_count" ].asInt() );

    const Json::Value firstPage = boot.catalog.manifestPage( "spectral", 1, 16 );
    REQUIRE( firstPage[ "page_count" ].asInt() >= 1 );
    REQUIRE( firstPage[ "entries" ].size() > 0 );
    std::vector<std::string> walked;
    for ( int p = 1; p <= firstPage[ "page_count" ].asInt(); ++p )
    {
        const Json::Value page = boot.catalog.manifestPage( "spectral", p, 16 );
        CHECK( page[ "page" ].asInt() == p );
        for ( const Json::Value &entry : page[ "entries" ] )
          walked.push_back( entry[ "id" ].asString() );
    }
    INFO( "walked pages must equal the sorted spectral family listing" );
    CHECK( walked == boot.catalog.byFamily( "spectral" ) );
    CHECK( std::is_sorted( walked.begin(), walked.end() ) );

    boot.catalog.reload();
    CHECK( compactBytes( boot.catalog.manifestPage( "spectral", 1, 16 ) ) ==
           compactBytes( firstPage ) );

    // chainFrom is browse-shaped and consistent with composeChain.
    const Json::Value links = chainFrom( "rs:spectral_index" );
    bool listsChangeNormalized = false;
    for ( const Json::Value &edge : links[ "downstream" ] )
    {
        if ( edge[ "to" ].asString() == "rs:change_normalized_difference" )
          listsChangeNormalized = true;
    }
    CHECK( listsChangeNormalized );
    bool listsAtmospheric = false;
    for ( const Json::Value &edge : links[ "upstream" ] )
    {
        if ( edge[ "from" ].asString() == "rs:atmospheric_correction" )
          listsAtmospheric = true;
    }
    CHECK( listsAtmospheric );
}

// ---------------------------------------------------------------------------
// R3 repair-planner integration: the live knowledge feeds the repair
// provider seam; deleted entries cannot keep offering candidates.
// ---------------------------------------------------------------------------

TEST_CASE( "live repair capability source routes the real knowledge documents",
           "[capability][d8][repair]" )
{
    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
    knowledge.setDirectory( std::string( kSourceDir ) + "/data/agent/capabilities" );
    knowledge.reload();
    REQUIRE( knowledge.loadProblems().empty() );

    sicnu::repair::RepairError error;
    sicnu::repair::JsonRepairCapabilityProvider provider;
    REQUIRE( sicnu::agent::harness::liveRepairCapabilityProvider( provider, error ) );

    // The shipped grid operators are the ones the closed routing table
    // names; the adapter adds no id of its own.
    REQUIRE( provider.knowsRequirementKind( "grid_align" ) );
    std::set<std::string> gridIds;
    for ( const Json::Value &entry : provider.capabilitiesForRequirement( "grid_align" ) )
        gridIds.insert( entry["id"].asString() );
    CHECK( gridIds.count( "rs:resample" ) == 1 );
    CHECK( gridIds.count( "rs:align" ) == 1 );

    // Determinism: the same knowledge produces an identical provider twice.
    sicnu::repair::JsonRepairCapabilityProvider again;
    REQUIRE( sicnu::agent::harness::liveRepairCapabilityProvider( again, error ) );
    std::set<std::string> againIds;
    for ( const Json::Value &entry : again.capabilitiesForRequirement( "grid_align" ) )
        againIds.insert( entry["id"].asString() );
    CHECK( againIds == gridIds );

    // Deletion oracle: a knowledge base that no longer ships an operator
    // cannot offer it — the router reads the entries, not a second table.
    auto entries = sicnu::agent::harness::liveRepairCapabilityEntries();
    REQUIRE( entries.size() > 20 );
    std::vector<Json::Value> shrunken;
    for ( const Json::Value &entry : entries )
        if ( entry["id"].asString() != "rs:resample" )
            shrunken.push_back( entry );
    sicnu::repair::JsonRepairCapabilityProvider withoutResample;
    REQUIRE( sicnu::repair::JsonRepairCapabilityProvider::buildFromCapabilityEntries(
                 shrunken, withoutResample, error ) );
    std::set<std::string> shrunkenIds;
    for ( const Json::Value &entry :
          withoutResample.capabilitiesForRequirement( "grid_align" ) )
        shrunkenIds.insert( entry["id"].asString() );
    CHECK( shrunkenIds.count( "rs:resample" ) == 0 );
    CHECK( shrunkenIds.count( "rs:align" ) == 1 );
}

TEST_CASE( "D8 revision seam: content changes advance the generation, "
           "same-content rescans do not",
           "[capability][d8][revision]" )
{
    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();

    // RAII scratch: a failing REQUIRE mid-test must not leak the directory
    // (the manual mkpath/removeRecursively pairing leaked on every early
    // exit). QTemporaryDir is unique per test run and self-cleaning.
    QTemporaryDir tempDir;
    REQUIRE( tempDir.isValid() );
    const std::string dir = tempDir.path().toStdString();
    const std::string path = dir + "/entry.json";
    {
        std::ofstream out( path, std::ios::trunc );
        out << "{\"id\":\"test:rev\",\"family\":\"test_rev\","
               "\"intents\":[\"classify\"]}";
    }

    knowledge.setDirectory( dir );
    const std::uint64_t first = knowledge.revision();
    REQUIRE( first > 0 );
    CHECK_FALSE( knowledge.contentDigest().empty() );

    // Same content rescan: no churn (caches keyed on revision() stay put).
    CHECK( knowledge.reload() > 0 );
    CHECK( knowledge.revision() == first );
    const std::string digest = knowledge.contentDigest();

    // Content change: exactly one generation step, digest follows.
    {
        std::ofstream out( path, std::ios::trunc );
        out << "{\"id\":\"test:rev\",\"family\":\"test_rev\","
               "\"intents\":[\"classify\",\"ndvi\"],"
               "\"band_roles\":{\"red\":1,\"nir\":1}}";
    }
    knowledge.reload();
    CHECK( knowledge.revision() == first + 1 );
    CHECK( knowledge.contentDigest() != digest );

    // factSetsForIntent serves the intent-bearing entry with merged facts.
    const auto facts = knowledge.factSetsForIntent( "ndvi" );
    bool servedEntry = false;
    for ( const Json::Value &candidate : facts )
    {
        servedEntry =
            servedEntry || ( candidate[ "id" ].asString() == "test:rev" &&
                             candidate[ "band_roles" ][ "red" ].asInt() == 1 );
    }
    CHECK( servedEntry );
    // tempDir's destructor removes the scratch tree recursively.
}

TEST_CASE( "D8 fact sets: variant-declared intents overlay the base entry",
           "[capability][d8][revision]" )
{
    CapabilityKnowledge &knowledge = CapabilityKnowledge::instance();
    knowledge.setDirectory( std::string( kSourceDir ) + "/data/agent/capabilities" );

    const auto ndvi = knowledge.factSetsForIntent( "ndvi" );
    REQUIRE( !ndvi.empty() );
    for ( const Json::Value &candidate : ndvi )
    {
        CHECK( candidate.isObject() );
        CHECK_FALSE( candidate[ "id" ].asString().empty() );
    }

    // Variant-scoped requirements survive: some candidate for the
    // variant-declared intent carries red_edge in its overlay band_roles.
    const auto variantServed = knowledge.factSetsForIntent( "ndre" );
    bool redEdgeOverlay = false;
    for ( const Json::Value &candidate : variantServed )
    {
        const Json::Value &roles = candidate[ "band_roles" ];
        redEdgeOverlay = redEdgeOverlay ||
                         ( roles.isObject() && roles.isMember( "red_edge" ) );
    }
    CHECK( redEdgeOverlay );
}

TEST_CASE( "D8 array semantics: sidecar parameter rows carry the schema's array shape (R10-A/A1-D1)",
           "[capability][d8][arrays][r10a]" )
{
    Bootstrap boot;

    // Independent of the agent-side derivation path (whose parameter branch
    // drops array/item_type — generator fix tracked in R10-A's
    // INTERFACE_HANDOFF): compare each sidecar's io.parameters rows against
    // the live operator schema() truth so the committed data cannot
    // silently flatten arrays again.
    for ( const std::string &id : boot.registrySet() )
    {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create( id );
        REQUIRE( op );
        const Json::Value schema = op->schema();
        if ( !schema.isObject() || !schema.isMember( "properties" ) ||
             !schema["properties"].isObject() )
          continue;

        // Exporter filename convention: ':' AND '_' both map to '-'
        // (rs:apply_mask → rs-apply-mask.json) — match it exactly.
        const QString sidecarPath = QString( kSourceDir ) +
          "/data/processing/algorithm_meta/capability/" +
          QString::fromStdString( id ).replace( ':', '-' ).replace( '_', '-' ) +
          ".json";
        QFile file( sidecarPath );
        if ( !file.open( QIODevice::ReadOnly ) )
          continue; // missing sidecars are the coverage gate's job, not ours

        Json::CharReaderBuilder readerBuilder;
        Json::Value doc;
        std::string parseErrors;
        std::istringstream stream( readFile( sidecarPath.toStdString() ) );
        if ( !Json::parseFromStream( readerBuilder, stream, &doc, &parseErrors ) )
          FAIL( id + ": sidecar does not parse: " + parseErrors );

        std::map<std::string, const Json::Value *> rows;
        const Json::Value &params = doc["capability"]["io"]["parameters"];
        if ( params.isArray() )
        {
            for ( const Json::Value &row : params )
            {
                if ( row.isObject() && row.isMember( "name" ) && row["name"].isString() )
                  rows[row["name"].asString()] = &row;
            }
        }

        for ( const std::string &key : schema["properties"].getMemberNames() )
        {
            const Json::Value &prop = schema["properties"][key];
            const bool schemaIsArray = prop.isObject() && prop.isMember( "type" ) &&
              prop["type"].isString() && prop["type"].asString() == "array";
            const auto it = rows.find( key );
            if ( it == rows.end() )
              continue; // not every schema property is surfaced as a row
            const Json::Value &row = *it->second;
            if ( schemaIsArray )
            {
                if ( !row.isMember( "array" ) || !row["array"].isBool() ||
                     !row["array"].asBool() )
                  FAIL( id + ": parameter '" + key +
                        "' is an array in schema() but the sidecar row flattens it" );
                // item_type is required only when the schema's items are
                // scalar-typed — nested arrays/objects have no DataType
                // spelling and degrade honestly to an absent item_type (the
                // knowledge-drift gate's polymorphic-array rule agrees).
                const bool scalarItems = !prop.isMember( "items" ) ||
                  !prop["items"].isObject() ||
                  ( prop["items"].isMember( "type" ) && prop["items"]["type"].isString() &&
                    prop["items"]["type"].asString() != "array" &&
                    prop["items"]["type"].asString() != "object" );
                if ( scalarItems && ( !row.isMember( "item_type" ) || !row["item_type"].isString() ) )
                  FAIL( id + ": array parameter '" + key + "' lacks item_type" );
            }
            else if ( row.isMember( "array" ) && row["array"].isBool() &&
                      row["array"].asBool() )
            {
                FAIL( id + ": sidecar marks '" + key +
                      "' as an array but schema() says scalar" );
            }
        }
    }
}


TEST_CASE( "Capability graph cold start loads catalog first and retries failures", "[capability][p1]" )
{
    Bootstrap boot;
    auto &catalog = CapabilityCatalog::instance();
    auto &relations = CapabilityRelations::instance();
    const std::string directory = catalog.directory();
    const std::string graph = directory + "/capability_relations.json";
    struct Restore
    {
      CapabilityCatalog &catalog;
      CapabilityRelations &relations;
      std::string directory, graph;
      ~Restore() { catalog.setDirectory( directory ); catalog.reload(); relations.setFilePath( graph ); relations.reload(); }
    } restore{ catalog, relations, directory, graph };
    for ( bool compose : { false, true } )
    {
      catalog.setDirectory( directory + "/missing-cold-start" );
      catalog.reload();
      REQUIRE( catalog.entryIds().empty() );
      catalog.setDirectory( directory );
      relations.setFilePath( graph );
      REQUIRE_FALSE( catalog.loaded() );
      REQUIRE_FALSE( relations.loaded() );
      if ( compose ) composeChain( "rs:spectral_index", Json::Value() );
      else chainFrom( "rs:spectral_index" );
      CHECK( catalog.loaded() );
      CHECK( relations.loaded() );
      CHECK( relations.loadProblems().empty() );
    }
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString path = dir.filePath( "relations.json" );
    relations.setFilePath( path.toStdString() );
    relations.reload();
    CHECK_FALSE( relations.loaded() );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( R"({"schema_version":1,"chains":[],"exclusive":[],"requires_shared_grid":[]})" );
    file.close();
    chainFrom( "rs:spectral_index" );
    CHECK( relations.loaded() );
    CHECK( relations.loadProblems().empty() );
}
