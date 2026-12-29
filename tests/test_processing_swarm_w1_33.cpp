/***************************************************************************
  tests/test_processing_swarm_w1_33.cpp — Cluster W1-33 regression cases.

  Covers processing-framework honesty:
    * sidecar filenames sanitize path/unsafe characters and disambiguate the
      non-injective ":"/"-" and case-folded collisions;
    * an explicit per-property "required": false overrides the root list;
    * AlgorithmEngine::registerProvider is first-registration-wins (a second
      initialize cannot double-register a provider's algorithms);
    * a local raster that EXISTS but cannot be opened is a gdal_open_failed
      blocker, not a valid preflight;
    * the fused spectral-index head declares the numeric-offset conditioning
      its unfused operator applies.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include "operators/framework/rs_operator.h"  // complete type: this TU creates/destroys RSOperator instances (arch-debt-layer2 fwd-decl in plugin_interface.h)

#include "processing/framework/algorithm_engine.h"
#include "processing/framework/algorithm_meta_store.h"
#include "processing/framework/algorithm_preflight.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/fused_chain.h"
#include "processing/framework/provider_algorithm_adapter.h"

#include <operators/framework/rs_operator.h>

#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <json/json.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{

class SchemaOperator final : public sicnu::operators::RSOperator
{
  public:
    std::string name() const override { return "w133:schema"; }
    Json::Value schema() const override
    {
        Json::Value schema( Json::objectValue );
        schema["type"] = "object";
        schema["required"].append( "a" );
        Json::Value props( Json::objectValue );
        Json::Value a( Json::objectValue );
        a["type"] = "string";
        a["required"] = false; // explicit override of the root list
        props["a"] = a;
        Json::Value b( Json::objectValue );
        b["type"] = "string";
        b["required"] = true; // not in the root list
        props["b"] = b;
        schema["properties"] = props;
        return schema;
    }
    Json::Value run( const Json::Value &, sicnu::operators::RSOperatorContext & ) override
    {
        return Json::Value( Json::objectValue );
    }
};

class CountingProvider final : public sicnu::AlgorithmProviderAdapter
{
  public:
    QString providerId() const override { return QStringLiteral( "w133-fake" ); }
    QString providerName() const override { return QStringLiteral( "W1-33 Fake" ); }
    sicnu::ProviderResourceProfile resourceProfile() const override
    {
        return sicnu::ProviderResourceProfile::InProcessThread;
    }
    void initialize() override { ++initialized; }
    void discoverAlgorithms( sicnu::AlgorithmEngine & ) override { ++discovered; }

    int initialized = 0;
    int discovered = 0;
};

/// Minimal adapter over a caller-supplied descriptor (preflight seam).
class StubAdapter final : public sicnu::processing::AtomicAlgorithmAdapter
{
  public:
    explicit StubAdapter( sicnu::processing::AlgorithmDescriptor desc )
        : mDesc( std::move( desc ) )
    {
    }
    std::string algorithmId() const override { return mDesc.id; }
    sicnu::processing::AlgorithmDescriptor descriptor() const override { return mDesc; }
    Json::Value execute( const Json::Value &, sicnu::processing::ProgressCallback,
                         std::function<bool()> ) override
    {
        return Json::Value( Json::objectValue );
    }

  private:
    sicnu::processing::AlgorithmDescriptor mDesc;
};

} // namespace

// ---------------------------------------------------------------------------
// Sidecar filename discipline
// ---------------------------------------------------------------------------

TEST_CASE( "sidecar filenames sanitize paths and disambiguate collisions",
           "[mixed][w1_33][meta]" )
{
    using sicnu::processing::AlgorithmDescriptor;
    using sicnu::processing::AlgorithmMetaStore;

    // Path separators and traversal components never reach the filesystem.
    const std::string traversal = AlgorithmMetaStore::idToFileName( "../../evil:id" );
    CHECK( traversal.find( '/' ) == std::string::npos );
    CHECK( traversal.find( '\\' ) == std::string::npos );
    // The historical canonical form is preserved.
    CHECK( AlgorithmMetaStore::idToFileName( "rs:spectral_index" )
           == "rs-spectral-index.json" );

    // "rs:foo_bar" and "rs:foo-bar" share a canonical name; both sidecars
    // must survive (the map used to overwrite one).
    AlgorithmDescriptor a;
    a.id = "rs:foo_bar";
    a.agentMetadata.taskFamily = "test";
    AlgorithmDescriptor b;
    b.id = "rs:foo-bar";
    b.agentMetadata.taskFamily = "test";
    const auto catalog = AlgorithmMetaStore::generateCatalog( { a, b } );
    CHECK( catalog.size() == 2 );
}

// ---------------------------------------------------------------------------
// Port required precedence
// ---------------------------------------------------------------------------

TEST_CASE( "an explicit property required:false overrides the root list",
           "[mixed][w1_33][adapter]" )
{
    sicnu::processing::RsOperatorAdapter adapter(
      std::unique_ptr<sicnu::operators::RSOperator>( new SchemaOperator() ) );
    const auto descriptor = adapter.descriptor();
    bool sawA = false;
    bool sawB = false;
    for ( const auto &port : descriptor.inputs )
    {
        if ( port.name == "a" )
        {
            sawA = true;
            CHECK_FALSE( port.required );
        }
        if ( port.name == "b" )
        {
            sawB = true;
            CHECK( port.required );
        }
    }
    CHECK( sawA );
    CHECK( sawB );
}

// ---------------------------------------------------------------------------
// Provider registration idempotence
// ---------------------------------------------------------------------------

TEST_CASE( "registering the same provider twice initializes it once",
           "[mixed][w1_33][engine]" )
{
    auto provider = std::make_shared<CountingProvider>();
    auto &engine = sicnu::AlgorithmEngine::instance();
    engine.registerProvider( provider );
    engine.registerProvider( provider );
    CHECK( provider->initialized == 1 );
    CHECK( provider->discovered == 1 );
}

// ---------------------------------------------------------------------------
// Preflight: local file exists but cannot be opened
// ---------------------------------------------------------------------------

TEST_CASE( "an unreadable local raster is a gdal_open_failed blocker",
           "[mixed][w1_33][preflight]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString corrupt = dir.filePath( QStringLiteral( "corrupt.tif" ) );
    {
        QFile file( corrupt );
        REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
        QTextStream out( &file );
        out << "this is not a GeoTIFF\n";
    }

    sicnu::processing::AlgorithmDescriptor descriptor;
    descriptor.id = "w133:preflight";
    sicnu::processing::PortDescriptor input;
    input.name = "input";
    input.type = sicnu::processing::DataType::Raster;
    input.required = true;
    descriptor.inputs.push_back( input );
    StubAdapter adapter( descriptor );

    Json::Value params( Json::objectValue );
    params["input"] = corrupt.toStdString();
    const Json::Value result = sicnu::processing::preflightAdapter( adapter, params );

    CHECK_FALSE( result["valid"].asBool() );
    const Json::Value &issues = result["compatibility"]["issues"];
    REQUIRE( issues.isArray() );
    bool sawOpenFailure = false;
    for ( const auto &issue : issues )
        if ( issue["code"].asString() == "gdal_open_failed" )
            sawOpenFailure = true;
    CHECK( sawOpenFailure );
    // The file itself exists — this must not be misreported as not found.
    CHECK( result["datasets"]["input"]["exists"].asBool() );
}

// ---------------------------------------------------------------------------
// Fused chain: declared-offset conditioning
// ---------------------------------------------------------------------------

TEST_CASE( "the fused NDVI head declares the numeric-offset conditioning",
           "[mixed][w1_33][fused]" )
{
    Json::Value params( Json::objectValue );
    params["index"] = "NDVI";
    params["nir"] = 4;
    params["red"] = 3;
    const auto stage = sicnu::processing::makeFusedStageFor( "rs:spectral_index", params );
    REQUIRE( stage.has_value() );
    CHECK( stage->headAppliesNumericOffset );
    CHECK( stage->headInputBands == std::vector<int>{ 4, 3 } );
}
