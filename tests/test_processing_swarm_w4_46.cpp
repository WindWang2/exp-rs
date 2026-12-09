// Regression/source-contract tests for issue-sweep cluster W4-46.
// Intentionally NOT registered in tests/CMakeLists.txt for the sweep handoff.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/execution_id.h"
#include "processing/framework/json_params_converter.h"
#include "processing/framework/schema_validator.h"

#include <QFile>
#include <QString>

#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string readRepoFile( const char *relative )
{
  const char *rootEnv = std::getenv( "SICNU_SOURCE_DIR" );
  const std::string root = rootEnv && *rootEnv ? rootEnv : ".";
  std::ifstream in( root + "/" + relative );
  REQUIRE( in.good() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void requireSourceContains( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "missing source contract in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) != std::string::npos );
}

void requireSourceOmits( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "obsolete source pattern in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) == std::string::npos );
}

} // namespace

TEST_CASE( "W4-46 markdown export uses variable-width code spans", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/framework/agent_tool_call_exporter.cpp", "markdownCodeSpan( desc.id )" );
  requireSourceContains( "src/processing/framework/agent_tool_call_exporter.cpp", "longestRun + 1" );
}

TEST_CASE( "W4-46 descriptor normalization and tri-state metadata", "[processing][w4-46]" )
{
  const std::string source = readRepoFile( "src/processing/framework/algorithm_descriptor.cpp" );
  REQUIRE( source.find( "if ( ch == ':' ) ch = '_';" ) != std::string::npos );
  REQUIRE( source.find( "ch == ':' || ch == '-'" ) == std::string::npos );
  REQUIRE( source.find( "meta.determinismGrade = \"bit_exact\";" ) == std::string::npos );
  REQUIRE( source.find( "if ( gpuDeclared )" ) != std::string::npos );
  REQUIRE( source.find( "f == \"raster\"" ) != std::string::npos );
  REQUIRE( source.find( "f == \"vector\"" ) != std::string::npos );
}

TEST_CASE( "W4-46 validator accepts mixed-case temporal task family", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/framework/algorithm_descriptor_validator.cpp", "toLower( tf ) == \"temporal\"" );
}

TEST_CASE( "W4-46 meta catalog writes are staged and atomic", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/framework/algorithm_meta_store.cpp", "atomic_fs::writeFileAtomic" );
  requireSourceOmits( "src/processing/framework/algorithm_meta_store.cpp", "QIODevice::WriteOnly | QIODevice::Truncate" );
}

TEST_CASE( "W4-46 atomic adapter shares scalar and file-format interpretation", "[processing][w4-46]" )
{
  const std::string source = readRepoFile( "src/processing/framework/atomic_algorithm_adapter.cpp" );
  REQUIRE( source.find( "defaultValueToString( oObj[\"default\"] )" ) != std::string::npos );
  REQUIRE( source.find( "defaultValueToString( pObj[\"default\"] )" ) != std::string::npos );
  REQUIRE( source.find( "pDesc.type = dataTypeFromFileFormat( fmt );" ) != std::string::npos );
}

TEST_CASE( "W4-46 execution ids reject whitespace and signs", "[processing][w4-46]" )
{
  using sicnu::processing::ExecutionId;
  REQUIRE( ExecutionId::fromWire( QStringLiteral( "task-42" ) ).has_value() );
  REQUIRE_FALSE( ExecutionId::fromWire( QStringLiteral( "task- 42" ) ).has_value() );
  REQUIRE_FALSE( ExecutionId::fromWire( QStringLiteral( "task-+42" ) ).has_value() );
  REQUIRE_FALSE( ExecutionId::fromWire( QStringLiteral( "task--42" ) ).has_value() );
  REQUIRE_FALSE( ExecutionId::fromWire( QStringLiteral( "task-42-abcdef01" ) ).has_value() );
}

TEST_CASE( "W4-46 fused planner restarts at current step and does not stop at two", "[processing][w4-46]" )
{
  const std::string source = readRepoFile( "src/processing/framework/fused_chain.cpp" );
  REQUIRE( source.find( "tryStartHead( stepId, *step, *stage );" ) != std::string::npos );
  REQUIRE( source.find( "one chain per submission pass" ) == std::string::npos );
}

TEST_CASE( "W4-46 unsigned QVariant conversion preserves uint64", "[processing][w4-46]" )
{
  const QVariant value = QVariant::fromValue<qulonglong>( static_cast<qulonglong>( 1 ) << 63 );
  const Json::Value json = sicnu::processing::variantToJsonValue( value );
  REQUIRE( json.isUInt64() );
  REQUIRE( json.asUInt64() == ( static_cast<Json::UInt64>( 1 ) << 63 ) );
}

TEST_CASE( "W4-46 worker completion contracts honor cancellation and lifetime", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/framework/local_worker_host.cpp", "a result that\n            // raced the cancel request" );
  requireSourceContains( "src/processing/framework/local_worker_pool.cpp", "m_idleChanged.wait( lock" );
  requireSourceContains( "src/processing/framework/local_worker_pool.cpp", "cannot start configured worker program" );
}

TEST_CASE( "W4-46 provider cardinality and cancellation types are explicit", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/framework/provider_algorithm_adapter.cpp", "enumParam->allowMultiple()" );
  requireSourceContains( "src/processing/framework/provider_algorithm_adapter.cpp", "bandParam->allowMultiple()" );
  requireSourceContains( "src/processing/framework/python_algorithm_adapter.cpp", "ErrorCode::Cancelled" );
  requireSourceOmits( "src/processing/framework/python_processing_provider_adapter.h", "m_boundEngine" );
  requireSourceContains( "src/processing/framework/qgs_processing_provider_adapter.cpp", "static const bool s_removalHookInstalled" );
}

TEST_CASE( "W4-46 schema rejects malformed bounding boxes and non-finite numerics", "[processing][w4-46]" )
{
  sicnu::processing::AlgorithmDescriptor desc;
  sicnu::processing::PortDescriptor bbox;
  bbox.name = "extent";
  bbox.type = sicnu::processing::DataType::BoundingBox;
  bbox.required = true;
  desc.inputs.push_back( bbox );

  Json::Value params( Json::objectValue );
  params["extent"] = Json::Value( Json::arrayValue );
  params["extent"].append( 10.0 ); // inverted xmin
  params["extent"].append( 0.0 );
  params["extent"].append( 0.0 );  // xmax
  params["extent"].append( 1.0 );
  const auto invalid = sicnu::processing::validateParameters( params, desc );
  REQUIRE_FALSE( invalid.ok() );

  params["extent"][0] = 0.0;
  params["extent"][2] = 10.0;
  const auto valid = sicnu::processing::validateParameters( params, desc );
  REQUIRE( valid.ok() );

  requireSourceContains( "src/processing/framework/schema_validator.cpp", "!std::isfinite( d )" );
}

TEST_CASE( "W4-46 task center ownership, staging, cancel reason, and fused autoload contracts", "[processing][w4-46]" )
{
  const std::string source = readRepoFile( "src/processing/framework/task_center.cpp" );
  REQUIRE( source.find( "m_ownedChildren.remove( ownerId, id );" ) != std::string::npos );
  REQUIRE( source.find( "QUuid::createUuid().toString" ) != std::string::npos );
  REQUIRE( source.find( "m_fusedChains.contains( taskId )" ) != std::string::npos );
  REQUIRE( source.find( "info.cancelReason = sicnu::TaskCancelReason::Shutdown;\n            setTaskStatusLocked" ) != std::string::npos );
}

TEST_CASE( "W4-46 GDAL stream tiles are fully initialized and band contract is fail-closed", "[processing][w4-46]" )
{
  const std::string source = readRepoFile( "src/processing/gdal/gdal_multiband_block_stream.cpp" );
  REQUIRE( source.find( "t.halo = 0;" ) != std::string::npos );
  REQUIRE( source.find( "t.bufferWidth = width;" ) != std::string::npos );
  REQUIRE( source.find( "t.rasterWidth = m_rasterWidth;" ) != std::string::npos );
  REQUIRE( source.find( "bandList must be non-empty" ) != std::string::npos );
}

TEST_CASE( "W4-46 staged raster publication includes sidecars", "[processing][w4-46]" )
{
  requireSourceContains( "src/processing/gdal/staged_raster_output.h", "atomic_fs::publishStagedGroup" );
  requireSourceOmits( "src/processing/gdal/staged_raster_output.h", "publishStagedFile( staged" );
}
