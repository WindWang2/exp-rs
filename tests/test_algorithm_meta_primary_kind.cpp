#include <catch2/catch_test_macros.hpp>

#include "processing/framework/algorithm_meta_store.h"

using sicnu::processing::AlgorithmMetaStore;
using sicnu::processing::DataType;
using sicnu::processing::PortDescriptor;

namespace {

PortDescriptor port( DataType type )
{
  PortDescriptor descriptor;
  descriptor.type = type;
  return descriptor;
}

} // namespace

TEST_CASE( "primaryDataKind publishes table and json data artifacts", "[processing][algorithm-meta]" )
{
  CHECK( AlgorithmMetaStore::primaryDataKind( { port( DataType::Integer ), port( DataType::Table ) } ) == "table" );
  CHECK( AlgorithmMetaStore::primaryDataKind( { port( DataType::Integer ), port( DataType::Json ) } ) == "json" );
  CHECK( AlgorithmMetaStore::primaryDataKind( { port( DataType::Json ), port( DataType::Raster ) } ) == "raster" );
  CHECK( AlgorithmMetaStore::primaryDataKind( { port( DataType::Integer ), port( DataType::String ) } ).empty() );
}
