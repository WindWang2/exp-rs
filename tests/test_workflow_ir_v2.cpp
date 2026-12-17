// tests/test_workflow_ir_v2.cpp — Workflow IR 2.0 contract tests (D17 Package A)
//
// Ground truth: hand-authored golden fixtures under
// tests/fixtures/workflow_ir_v2/ (canonical documents), hand-constructed
// adversarial documents, and a hand-traced V1 migration expectation.
// No expectation is derived by calling into the code under test.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFile>
#include <QDir>

#include "workflow/workflow_ir_v2.h"
#include <QJsonObject>

using sicnu::workflow::EdgeFact;
using sicnu::workflow::NodeFact;
using sicnu::workflow::PortFact;
using sicnu::workflow::Result;
using sicnu::workflow::WorkflowDocument;
using sicnu::workflow::WorkflowIR;

namespace {

QString fixturesDir()
{
    return QString( "%1/tests/fixtures/workflow_ir_v2" ).arg( CMAKE_SOURCE_DIR );
}

QJsonObject loadGoldenJson( const QString &fileName )
{
    QFile file( QString( "%1/%2" ).arg( fixturesDir(), fileName ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
    REQUIRE( !doc.isNull() );
    REQUIRE( doc.isObject() );
    return doc.object();
}

} // namespace

TEST_CASE( "Golden linear pipeline parses and round-trips byte-identically", "[d17][workflow][ir]" )
{
    const QJsonObject inDoc = loadGoldenJson( QStringLiteral( "linear_pipeline_v2.json" ) );

    auto parseResult = WorkflowIR::fromJson( inDoc );
    REQUIRE( parseResult.isSuccess() );

    const WorkflowDocument &def = parseResult.value();
    REQUIRE( def.version == QStringLiteral( "2.0" ) );
    REQUIRE( def.nodes.size() == 5 );
    REQUIRE( def.edges.size() == 4 );
    REQUIRE( def.findNode( "node_ndvi" ) != nullptr );
    REQUIRE( def.findNode( "node_ndvi" )->operatorId == QStringLiteral( "rs:spectral_index" ) );
    REQUIRE( def.findNode( "node_ndvi" )->parameters["index"].toString() == QStringLiteral( "NDVI" ) );

    QJsonObject outJson = WorkflowIR::toJson( def );
    REQUIRE( QJsonDocument( outJson ).toJson( QJsonDocument::Indented )
             == QJsonDocument( inDoc ).toJson( QJsonDocument::Indented ) );
}

TEST_CASE( "All golden fixtures survive parse -> serialize -> parse unchanged", "[d17][workflow][ir]" )
{
    const QDir dir( fixturesDir() );
    const QStringList v2Fixtures = dir.entryList( { "*_v2.json" }, QDir::Files, QDir::Name );
    REQUIRE( v2Fixtures.size() == 9 );

    for ( const QString &fixture : v2Fixtures )
    {
        DYNAMIC_SECTION( fixture.toStdString() )
        {
            const QJsonObject inDoc = loadGoldenJson( fixture );
            auto first = WorkflowIR::fromJson( inDoc );
            REQUIRE( first.isSuccess() );

            const QJsonObject once = WorkflowIR::toJson( first.value() );
            INFO( "fixture: " << fixture.toStdString() );
            REQUIRE( QJsonDocument( once ).toJson( QJsonDocument::Indented )
                     == QJsonDocument( inDoc ).toJson( QJsonDocument::Indented ) );

            // D(S(A)) == A: reparsing the canonical serialization is the same AST.
            auto second = WorkflowIR::fromJson( once );
            REQUIRE( second.isSuccess() );
            REQUIRE( second.value() == first.value() );
        }
    }
}

TEST_CASE( "fromDocument round trip of in-memory AST equals AST (D(S(A)) == A)", "[d17][workflow][ir]" )
{
    WorkflowDocument def;
    def.workflowId = QStringLiteral( "wf-mem-1" );
    def.name = QStringLiteral( "In-memory" );
    NodeFact node;
    node.nodeId = QStringLiteral( "n1" );
    node.operatorId = QStringLiteral( "rs:import_raster" );
    node.displayName = QStringLiteral( "Import" );
    node.parameters = QJsonObject{ { "sensor", QStringLiteral( "GF-1" ) } };
    node.inputPorts = {};
    node.outputPorts = { PortFact{ QStringLiteral( "output" ), QStringLiteral( "Raster" ), QStringLiteral( "EPSG:32649" ),
                                   QStringLiteral( "DN" ), 10.0, 10.0, 4, false } };
    node.canvasPosition = QPointF( 12.5, -3.25 );
    def.nodes = { node };

    auto reparsed = WorkflowIR::fromJson( WorkflowIR::toJson( def ) );
    REQUIRE( reparsed.isSuccess() );
    REQUIRE( reparsed.value() == def );
}

TEST_CASE( "fromJson rejects malformed documents with fail-closed errors", "[d17][workflow][ir]" )
{
    SECTION( "missing version" )
    {
        QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
        doc.remove( QStringLiteral( "version" ) );
        auto result = WorkflowIR::fromJson( doc );
        REQUIRE_FALSE( result.isSuccess() );
        REQUIRE( result.error().contains( QStringLiteral( "version" ) ) );
    }
    SECTION( "wrong version" )
    {
        QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
        doc[QStringLiteral( "version" )] = QStringLiteral( "9.9" );
        REQUIRE_FALSE( WorkflowIR::fromJson( doc ).isSuccess() );
    }
    SECTION( "node without nodeId" )
    {
        QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
        QJsonArray nodes = doc[QStringLiteral( "nodes" )].toArray();
        QJsonObject first = nodes[0].toObject();
        first.remove( QStringLiteral( "nodeId" ) );
        nodes[0] = first;
        doc[QStringLiteral( "nodes" )] = nodes;
        auto result = WorkflowIR::fromJson( doc );
        REQUIRE_FALSE( result.isSuccess() );
        REQUIRE( result.error().contains( QStringLiteral( "nodeId" ) ) );
    }
    SECTION( "node without operatorId" )
    {
        QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
        QJsonArray nodes = doc[QStringLiteral( "nodes" )].toArray();
        QJsonObject first = nodes[0].toObject();
        first.remove( QStringLiteral( "operatorId" ) );
        nodes[0] = first;
        doc[QStringLiteral( "nodes" )] = nodes;
        REQUIRE_FALSE( WorkflowIR::fromJson( doc ).isSuccess() );
    }
    SECTION( "duplicate node ids" )
    {
        QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
        QJsonArray nodes = doc[QStringLiteral( "nodes" )].toArray();
        nodes.append( nodes[0] );
        doc[QStringLiteral( "nodes" )] = nodes;
        auto result = WorkflowIR::fromJson( doc );
        // Structural duplication is a semantics failure.
        REQUIRE( result.isSuccess() );
        QString error;
        REQUIRE_FALSE( WorkflowIR::validateSemantics( result.value(), &error ) );
        REQUIRE( error.contains( QStringLiteral( "solo" ) ) );
    }
}

TEST_CASE( "fromJson fails closed on a port with a missing resolution field", "[d17][workflow][ir]" )
{
    QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
    QJsonArray ports = doc[QStringLiteral( "nodes" )].toArray()[0].toObject()[QStringLiteral( "outputPorts" )].toArray();
    QJsonObject first = ports[0].toObject();
    first.remove( QStringLiteral( "resolutionX" ) );
    ports[0] = first;
    QJsonArray nodes = doc[QStringLiteral( "nodes" )].toArray();
    QJsonObject solo = nodes[0].toObject();
    solo[QStringLiteral( "outputPorts" )] = ports;
    nodes[0] = solo;
    doc[QStringLiteral( "nodes" )] = nodes;

    auto result = WorkflowIR::fromJson( doc );
    REQUIRE_FALSE( result.isSuccess() );
    REQUIRE( result.error().contains( QStringLiteral( "resolutionX" ) ) );
}

TEST_CASE( "fromJson fails closed on a fractional bandCount instead of truncating", "[d17][workflow][ir]" )
{
    QJsonObject doc = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
    QJsonArray ports = doc[QStringLiteral( "nodes" )].toArray()[0].toObject()[QStringLiteral( "outputPorts" )].toArray();
    QJsonObject first = ports[0].toObject();
    first[QStringLiteral( "bandCount" )] = 1.5;
    ports[0] = first;
    QJsonArray nodes = doc[QStringLiteral( "nodes" )].toArray();
    QJsonObject solo = nodes[0].toObject();
    solo[QStringLiteral( "outputPorts" )] = ports;
    nodes[0] = solo;
    doc[QStringLiteral( "nodes" )] = nodes;

    auto result = WorkflowIR::fromJson( doc );
    REQUIRE_FALSE( result.isSuccess() );
    REQUIRE( result.error().contains( QStringLiteral( "bandCount" ) ) );
}

TEST_CASE( "Semantic validation rejects dangling edges naming the offender", "[d17][workflow][ir]" )
{
    WorkflowDocument def;
    def.version = QStringLiteral( "2.0" );
    def.nodes = { NodeFact{ QStringLiteral( "node_b" ), QStringLiteral( "rs:threshold" ), QStringLiteral( "B" ), {},
                            { PortFact{ QStringLiteral( "in" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, true } },
                            {}, QPointF() } };
    def.edges = { EdgeFact{ QStringLiteral( "e1" ), QStringLiteral( "non_existent_node" ), QStringLiteral( "out" ),
                            QStringLiteral( "node_b" ), QStringLiteral( "in" ) } };

    QString error;
    REQUIRE_FALSE( WorkflowIR::validateSemantics( def, &error ) );
    REQUIRE( error.contains( QStringLiteral( "non_existent_node" ) ) );
}

TEST_CASE( "Semantic validation enforces the single-source in-degree invariant", "[d17][workflow][ir]" )
{
    // Two edges feeding the SAME input port of the same node — degree 2 > 1.
    PortFact outPort{ QStringLiteral( "output" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, false };
    PortFact inPort{ QStringLiteral( "in" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, true };
    NodeFact src1{ QStringLiteral( "src1" ), QStringLiteral( "rs:import_raster" ), {}, {}, {}, { outPort }, QPointF() };
    NodeFact src2{ QStringLiteral( "src2" ), QStringLiteral( "rs:import_raster" ), {}, {}, {}, { outPort }, QPointF() };
    NodeFact sink{ QStringLiteral( "sink" ), QStringLiteral( "rs:spatial_filter" ), {}, {}, { inPort }, {}, QPointF() };
    WorkflowDocument def;
    def.nodes = { src1, src2, sink };
    def.edges = { EdgeFact{ QStringLiteral( "e1" ), QStringLiteral( "src1" ), QStringLiteral( "output" ), QStringLiteral( "sink" ), QStringLiteral( "in" ) },
                  EdgeFact{ QStringLiteral( "e2" ), QStringLiteral( "src2" ), QStringLiteral( "output" ), QStringLiteral( "sink" ), QStringLiteral( "in" ) } };

    QString error;
    REQUIRE_FALSE( WorkflowIR::validateSemantics( def, &error ) );
    REQUIRE( error.contains( QStringLiteral( "in" ) ) );

    // Feeding two DIFFERENT ports is legal (fan-in at node level).
    sink.inputPorts = { inPort, PortFact{ QStringLiteral( "aux" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, true } };
    def.nodes = { src1, src2, sink };
    def.edges = { EdgeFact{ QStringLiteral( "e1" ), QStringLiteral( "src1" ), QStringLiteral( "output" ), QStringLiteral( "sink" ), QStringLiteral( "in" ) },
                  EdgeFact{ QStringLiteral( "e2" ), QStringLiteral( "src2" ), QStringLiteral( "output" ), QStringLiteral( "sink" ), QStringLiteral( "aux" ) } };
    REQUIRE( WorkflowIR::validateSemantics( def ) );
}

TEST_CASE( "Semantic validation rejects edges onto missing ports", "[d17][workflow][ir]" )
{
    NodeFact src{ QStringLiteral( "src" ), QStringLiteral( "rs:import_raster" ), {}, {}, {}, { PortFact{ QStringLiteral( "output" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, false } }, QPointF() };
    NodeFact dst{ QStringLiteral( "dst" ), QStringLiteral( "rs:spatial_filter" ), {}, {}, { PortFact{ QStringLiteral( "in" ), QStringLiteral( "Raster" ), QStringLiteral( "*" ), QStringLiteral( "None" ), 0, 0, 0, true } }, {}, QPointF() };
    WorkflowDocument def;
    def.nodes = { src, dst };
    def.edges = { EdgeFact{ QStringLiteral( "e1" ), QStringLiteral( "src" ), QStringLiteral( "no_such_port" ), QStringLiteral( "dst" ), QStringLiteral( "in" ) } };
    QString error;
    REQUIRE_FALSE( WorkflowIR::validateSemantics( def, &error ) );
    REQUIRE( error.contains( QStringLiteral( "no_such_port" ) ) );

    def.edges = { EdgeFact{ QStringLiteral( "e1" ), QStringLiteral( "src" ), QStringLiteral( "output" ), QStringLiteral( "dst" ), QStringLiteral( "no_such_port" ) } };
    REQUIRE_FALSE( WorkflowIR::validateSemantics( def ) );
}

TEST_CASE( "isValid reflects version, id and operator completeness", "[d17][workflow][ir]" )
{
    WorkflowDocument def;
    REQUIRE( def.isValid() ); // empty document with default version is structurally valid

    def.version = QStringLiteral( "1.0" );
    REQUIRE_FALSE( def.isValid() );
    def.version = QStringLiteral( "2.0" );

    def.nodes = { NodeFact{ QString(), QStringLiteral( "rs:x" ), {}, {}, {}, {}, QPointF() } };
    REQUIRE_FALSE( def.isValid() );

    def.nodes = { NodeFact{ QStringLiteral( "n" ), QString(), {}, {}, {}, {}, QPointF() } };
    REQUIRE_FALSE( def.isValid() );

    def.nodes = { NodeFact{ QStringLiteral( "n" ), QStringLiteral( "rs:x" ), {}, {}, {}, {}, QPointF() } };
    REQUIRE( def.isValid() );
}

TEST_CASE( "findNode and findEdge resolve by id and return nullptr when absent", "[d17][workflow][ir]" )
{
    const WorkflowDocument def = WorkflowIR::fromJson(
        loadGoldenJson( QStringLiteral( "diamond_branch_merge_v2.json" ) ) ).value();

    REQUIRE( def.findNode( "node_a" ) != nullptr );
    REQUIRE( def.findNode( "node_zzz" ) == nullptr );
    REQUIRE( def.findEdge( "d_e3" ) != nullptr );
    REQUIRE( def.findEdge( "d_e3" )->sourceNodeId == QStringLiteral( "node_a" ) );
    REQUIRE( def.findEdge( "missing" ) == nullptr );
}

TEST_CASE( "migrateFromV1 lifts the ADR 0149 document with defaulted facts", "[d17][workflow][ir]" )
{
    const QJsonObject v1 = loadGoldenJson( QStringLiteral( "migrate_from_v1.json" ) );
    auto result = WorkflowIR::migrateFromV1( v1 );
    REQUIRE( result.isSuccess() );

    const WorkflowDocument &def = result.value();
    REQUIRE( def.version == QStringLiteral( "2.1" ) ); // migrations land on the current schema
    REQUIRE( def.nodes.size() == 2 );
    REQUIRE( def.edges.size() == 1 );

    // Hand-traced expectations: V1 nodes keep ids and operators, wiring is
    // lifted 1:1, DN domain maps to radiometricState "DN".
    const NodeFact *importNode = def.findNode( "v1_import" );
    REQUIRE( importNode != nullptr );
    REQUIRE( importNode->operatorId == QStringLiteral( "rs:import_raster" ) );
    REQUIRE( importNode->outputPorts.size() == 1 );
    REQUIRE( importNode->outputPorts[0].radiometricState == QStringLiteral( "DN" ) );
    REQUIRE( importNode->outputPorts[0].crs == QStringLiteral( "EPSG:32649" ) );
    REQUIRE( importNode->outputPorts[0].bandCount == 4 );
    // X-AG-06-F04: the real understanding vocabulary drives the lift —
    // pixel_size array + band_count on the import node.
    REQUIRE( importNode->outputPorts[0].resolutionX == 10.0 );
    // canvasPosition was absent in V1: deterministic grid layout.
    REQUIRE( importNode->canvasPosition == QPointF( 0.0, 0.0 ) );

    const NodeFact *ndvi = def.findNode( "v1_ndvi" );
    REQUIRE( ndvi != nullptr );
    REQUIRE( ndvi->inputPorts[0].radiometricState == QStringLiteral( "DN" ) );
    REQUIRE( ndvi->outputPorts[0].radiometricState == QStringLiteral( "Index" ) );
    // The legacy fixture-only spellings remain readable as a fallback
    // (resolution_m / scalar bands), never the primary vocabulary.
    REQUIRE( ndvi->outputPorts[0].bandCount == 1 );
    REQUIRE( ndvi->outputPorts[0].resolutionX == 10.0 );
    REQUIRE( ndvi->canvasPosition == QPointF( 280.0, 0.0 ) );

    REQUIRE( def.edges[0].sourceNodeId == QStringLiteral( "v1_import" ) );
    REQUIRE( def.edges[0].targetNodeId == QStringLiteral( "v1_ndvi" ) );
    REQUIRE( def.edges[0].targetPortName == QStringLiteral( "input" ) );

    // The lifted document is semantically valid and round-trips.
    REQUIRE( WorkflowIR::validateSemantics( def ) );
    const QJsonObject canonical = WorkflowIR::toJson( def );
    auto reparsed = WorkflowIR::fromJson( canonical );
    REQUIRE( reparsed.isSuccess() );
    REQUIRE( reparsed.value() == def );
}

TEST_CASE( "migrateFromV1 fails closed on malformed V1 documents", "[d17][workflow][ir]" )
{
    SECTION( "wrong kind" )
    {
        QJsonObject v1 = loadGoldenJson( QStringLiteral( "migrate_from_v1.json" ) );
        v1[QStringLiteral( "kind" )] = QStringLiteral( "something_else" );
        REQUIRE_FALSE( WorkflowIR::migrateFromV1( v1 ).isSuccess() );
    }
    SECTION( "wrong schema_version" )
    {
        QJsonObject v1 = loadGoldenJson( QStringLiteral( "migrate_from_v1.json" ) );
        v1[QStringLiteral( "schema_version" )] = QStringLiteral( "2.0" );
        REQUIRE_FALSE( WorkflowIR::migrateFromV1( v1 ).isSuccess() );
    }
    SECTION( "wiring references a ghost upstream node" )
    {
        const QJsonObject v1 = loadGoldenJson( QStringLiteral( "invalid_v1_document.json" ) );
        auto result = WorkflowIR::migrateFromV1( v1 );
        // Production fails CLOSED at migration time (workflow_ir_v2.cpp:
        // "Wiring referencing ghost nodes fails closed" — the lift does NOT
        // succeed structurally). The previous either-branch assertion
        // accepted success and failure alike, so both the contract and its
        // own comment being wrong stayed green.
        REQUIRE_FALSE( result.isSuccess() );
        REQUIRE( result.error().contains( QStringLiteral( "ghost" ) ) );
    }
    SECTION( "wrong-typed node params are malformed, not dropped" )
    {
        QJsonObject v1 = loadGoldenJson( QStringLiteral( "migrate_from_v1.json" ) );
        QJsonArray nodes = v1[QStringLiteral( "nodes" )].toArray();
        QJsonObject node = nodes[0].toObject();
        node[QStringLiteral( "params" )] = QStringLiteral( "sensor=GF-1" );
        nodes[0] = node;
        v1[QStringLiteral( "nodes" )] = nodes;
        const auto result = WorkflowIR::migrateFromV1( v1 );
        REQUIRE_FALSE( result.isSuccess() );
        REQUIRE( result.error().contains( QStringLiteral( "params" ) ) );
    }
    SECTION( "empty object" )
    {
        REQUIRE_FALSE( WorkflowIR::migrateFromV1( QJsonObject{} ).isSuccess() );
    }
}

// ---------------------------------------------------------------------------
// Schema versioning (flash-workflow-engine-12 / DECISIONS D7): closed
// accept-set {"2.0","2.1"}, claimed version preserved verbatim, unknown
// versions refused by name, additive-optional fields round-trip.
// ---------------------------------------------------------------------------

TEST_CASE( "Schema version set: known versions accepted, future refused by name", "[d17][workflow][ir]" )
{
    REQUIRE( WorkflowIR::supportedSchemaVersions()
             == QStringList{ QStringLiteral( "2.0" ), QStringLiteral( "2.1" ) } );
    REQUIRE( WorkflowIR::currentSchemaVersion() == QStringLiteral( "2.1" ) );

    const QJsonObject base = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );

    // A vN-1 (2.0) fixture migrates into the current IR unchanged and keeps
    // its claimed version — round-trip is byte-stable.
    auto v20 = WorkflowIR::fromJson( base );
    REQUIRE( v20.isSuccess() );
    REQUIRE( v20.value().version == QStringLiteral( "2.0" ) );
    REQUIRE( QJsonDocument( WorkflowIR::toJson( v20.value() ) ).toJson( QJsonDocument::Indented )
             == QJsonDocument( base ).toJson( QJsonDocument::Indented ) );

    // The same document claiming the current version parses identically.
    QJsonObject v21Doc = base;
    v21Doc[QStringLiteral( "version" )] = QStringLiteral( "2.1" );
    auto v21 = WorkflowIR::fromJson( v21Doc );
    REQUIRE( v21.isSuccess() );
    REQUIRE( v21.value().version == QStringLiteral( "2.1" ) );

    // Unknown/future versions are refused and the error names the offender.
    for ( const QString &bad : { QStringLiteral( "9.9" ), QStringLiteral( "3.0" ),
                                 QStringLiteral( "2.2" ), QStringLiteral( "v2" ) } )
    {
        QJsonObject doc = base;
        doc[QStringLiteral( "version" )] = bad;
        const auto result = WorkflowIR::fromJson( doc );
        INFO( "version: " << bad.toStdString() );
        REQUIRE_FALSE( result.isSuccess() );
        REQUIRE( result.error().contains( bad ) );
        REQUIRE( result.error().contains( QStringLiteral( "2.1" ) ) ); // names the supported set
    }
}

TEST_CASE( "isValid accepts every supported schema version", "[d17][workflow][ir]" )
{
    WorkflowDocument def;
    REQUIRE( def.version == WorkflowIR::currentSchemaVersion() ); // new docs claim current
    REQUIRE( def.isValid() );
    def.version = QStringLiteral( "2.0" );
    REQUIRE( def.isValid() );
    def.version = QStringLiteral( "9.9" );
    REQUIRE_FALSE( def.isValid() );
}

TEST_CASE( "2.1 originNodeId is additive-optional and round-trips", "[d17][workflow][ir]" )
{
    WorkflowDocument def; // default claims 2.1
    NodeFact node;
    node.nodeId = QStringLiteral( "n1" );
    node.operatorId = QStringLiteral( "rs:step" );
    node.parameters = QJsonObject{};
    node.canvasPosition = QPointF( 0, 0 );
    node.originNodeId = QStringLiteral( "fragment_a" );
    def.nodes = { node };

    // Field materializes when set.
    const QJsonObject json = WorkflowIR::toJson( def );
    REQUIRE( json[QStringLiteral( "nodes" )].toArray()[0].toObject()
                 .value( QLatin1String( "originNodeId" ) )
                 .toString()
             == QStringLiteral( "fragment_a" ) );
    const auto reparsed = WorkflowIR::fromJson( json );
    REQUIRE( reparsed.isSuccess() );
    REQUIRE( reparsed.value() == def );

    // Absent when empty — a 2.0-shaped document stays byte-identical.
    WorkflowDocument plain;
    plain.version = QStringLiteral( "2.0" );
    node.originNodeId.clear();
    plain.nodes = { node };
    const QJsonObject plainJson = WorkflowIR::toJson( plain );
    REQUIRE( !plainJson[QStringLiteral( "nodes" )].toArray()[0].toObject()
                  .contains( QLatin1String( "originNodeId" ) ) );
}

TEST_CASE( "Unknown metadata keys survive the round-trip; unknown top-level keys do not",
           "[d17][workflow][ir]" )
{
    // The sanctioned extension channel: metadata/parameters objects pass
    // through verbatim, so forward-extension payloads are never silently
    // dropped by a parser that does not understand them yet. (The title used
    // to promise top-level round-tripping too, but the body never inserted
    // any top-level key — and WorkflowDocument has no field that could carry
    // one, so top-level unknowns are dropped by design; the version gate is
    // the fail-closed mechanism for documents a build does not understand.)
    const QJsonObject base = loadGoldenJson( QStringLiteral( "minimal_single_node_v2.json" ) );
    auto parsed = WorkflowIR::fromJson( base );
    REQUIRE( parsed.isSuccess() );
    WorkflowDocument def = parsed.value();
    def.metadata.insert( QStringLiteral( "x-extension" ),
                         QJsonObject{ { QStringLiteral( "alpha" ), 1 },
                                      { QStringLiteral( "nested" ),
                                        QJsonObject{ { QStringLiteral( "k" ),
                                                     QStringLiteral( "v" ) } } } } );
    const auto reparsed = WorkflowIR::fromJson( WorkflowIR::toJson( def ) );
    REQUIRE( reparsed.isSuccess() );
    REQUIRE( reparsed.value() == def );
    REQUIRE( reparsed.value().metadata.value( QLatin1String( "x-extension" ) )
                 .toObject()
                 .value( QLatin1String( "nested" ) )
                 .toObject()
                 .value( QLatin1String( "k" ) )
                 .toString()
             == QStringLiteral( "v" ) );

    // Pin the top-level contract explicitly: an unknown top-level key parses
    // without error but does not survive serialization — metadata is the
    // only forward-extension channel.
    QJsonObject withUnknown = WorkflowIR::toJson( def );
    withUnknown.insert( QStringLiteral( "x-top-level-unknown" ), 42 );
    const auto reparsedUnknown = WorkflowIR::fromJson( withUnknown );
    REQUIRE( reparsedUnknown.isSuccess() );
    REQUIRE( !WorkflowIR::toJson( reparsedUnknown.value() )
                  .contains( QLatin1String( "x-top-level-unknown" ) ) );
}
