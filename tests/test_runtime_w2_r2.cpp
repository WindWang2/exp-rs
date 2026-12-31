// tests/test_runtime_w2_r2.cpp — OCR deep-audit P2/P3 wave-2, R2 shard
// (src/runtime). One regression case per checklist id; the id is in the name.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <QFile>
#include <QIODevice>
#include <QTemporaryDir>

#include "platform/portable.h"
#include "runtime/chunk/resumable_tile_run.h"
#include "runtime/chunk/tile_checkpoint.h"
#include "runtime/chunk/tile_run_contract.h"
#include "runtime/gpu/gpu_plane.h"
#include "runtime/observability/trace.h"

// ---------------------------------------------------------------------------
// EN-20-F10 — the chunk digest family uses the standard FNV-1a basis
// ---------------------------------------------------------------------------

TEST_CASE( "EN-20-F10: checkpoint hash matches standard FNV-1a 64 vectors",
           "[runtime][w2][EN-20-F10]" )
{
  REQUIRE( sicnu::runtime::chunk::tileCheckpointHashInit() == 14695981039346656037ull );
  // Standard FNV-1a 64 of the single byte 'a' — pins interop with external
  // tooling and with the repo's other (standard-basis) FNV families.
  REQUIRE( sicnu::runtime::chunk::tileCheckpointHash( "a", 1 ) == 0xaf63dc4c8601ec8cull );
  REQUIRE( sicnu::runtime::chunk::tileCheckpointHash( "", 0 )
           == sicnu::runtime::chunk::tileCheckpointHashInit() );
}

// ---------------------------------------------------------------------------
// EN-20-F09 — the resumable tile sizing gate is overflow-checked
// ---------------------------------------------------------------------------

TEST_CASE( "EN-20-F09: an adversarial partition hits the checked buffer gate",
           "[runtime][w2][EN-20-F09]" )
{
  sicnu::runtime::chunk::TileSpec bad;
  bad.bufferWidth = 1 << 30;
  bad.bufferHeight = 1 << 30;
  bad.bands = 16;
  REQUIRE_THROWS_AS( bad.bufferElementCountChecked(), std::overflow_error );

  // The claim's partition: 2×2 tiles, halo 536870911, 16 bands — tileSpecAt
  // stays inside the int domain but the element count leaves size_t.
  sicnu::runtime::chunk::TileRunPartition partition;
  partition.rasterWidth = 2;
  partition.rasterHeight = 2;
  partition.tileWidth = 2;
  partition.tileHeight = 2;
  partition.halo = 536870911;
  partition.bands = 16;
  const sicnu::runtime::chunk::TileSpec spec =
    sicnu::runtime::chunk::tileSpecAt( partition, 0 );
  REQUIRE_THROWS_AS( spec.bufferElementCountChecked(), std::overflow_error );
  // The unchecked product silently wrapped — that is the defect shape.
  REQUIRE( spec.bufferElementCount() == 0 );

  // The run-level gate must refuse the wrapped spec, not consume an empty
  // buffer into a disk header with 2^30 spans.
  sicnu::runtime::chunk::TileRunSpec runSpec;
  runSpec.identity.operatorIdentity = 1;
  runSpec.identity.inputIdentity = 2;
  runSpec.identity.partitionDigest = 3;
  runSpec.partition = partition;
  runSpec.output.finalPath = "unused-final-path";
  runSpec.output.kind = "raster";

  sicnu::runtime::chunk::ResumableTileRun::Config config;
  config.scratchRoot = "unused-scratch-root";
  config.statePath = "unused-state-path";

  sicnu::runtime::chunk::ResumableTileRun run( runSpec, config );
  sicnu::runtime::chunk::TileRunCancelSource cancel;
  sicnu::runtime::chunk::ResumableTileRun::Callbacks callbacks;
  callbacks.consume = []( const sicnu::runtime::chunk::TilePayload & ) {};
  callbacks.publish = []() {};
  callbacks.compute = []( const sicnu::runtime::chunk::TileSpec & )
    -> sicnu::runtime::chunk::TilePayload {
    sicnu::runtime::chunk::TilePayload payload;
    payload.pixels = std::make_shared<std::vector<float>>( 1, 1.0f ); // non-empty: reaches the gate
    return payload;
  };
  REQUIRE_THROWS_AS( run.execute( cancel, callbacks ), std::overflow_error );
}

// ---------------------------------------------------------------------------
// EN-21-F06 / EN-38-F02 — ModelSessionPool is not copyable (owning raw
// Impl*); both checklist rows name the same gpu_plane.h copy operations.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-21-F06 / EN-38-F02: the GPU session pool cannot be copied",
           "[runtime][w2][EN-21-F06][EN-38-F02]" )
{
  static_assert(
    !std::is_copy_constructible_v<sicnu::runtime::gpu::ModelSessionPool>,
    "a copied pool would double-delete the owning raw Impl*" );
  static_assert(
    !std::is_copy_assignable_v<sicnu::runtime::gpu::ModelSessionPool>,
    "pool copy assignment must stay deleted" );
  SUCCEED( "type traits pinned" );
}

// ---------------------------------------------------------------------------
// EN-21-F01 — trace directories decode through the UTF-8 path policy
// ---------------------------------------------------------------------------

TEST_CASE( "EN-21-F01: a non-ASCII trace directory is created and written",
           "[runtime][w2][EN-21-F01]" )
{
  QTemporaryDir base;
  const std::string utf8Dir = base.filePath( QStringLiteral( "trace-目录-α" ) ).toStdString();

  {
    sicnu::runtime::observability::trace::FileTraceSink::Options options;
    options.directory = utf8Dir;
    options.baseName = "w2";
    sicnu::runtime::observability::trace::FileTraceSink sink( options );
    sicnu::runtime::observability::trace::TraceEvent event;
    event.run = "w2";
    event.event = "ping";
    sink.write( event );
  } // destructor joins the writer thread and flushes

  const std::filesystem::path created = sicnu::portable::pathFromUtf8( utf8Dir );
  REQUIRE( std::filesystem::exists( created ) );
  bool wrote = false;
  for ( const auto &entry : std::filesystem::directory_iterator( created ) )
  {
    std::error_code ec;
    wrote = wrote || ( entry.is_regular_file( ec ) && entry.file_size( ec ) > 0 );
  }
  REQUIRE( wrote );
}

// ---------------------------------------------------------------------------
// EN-29-F04 — the VRT sweep runs only after the final open gate
// (source-contract pin: the provider file orders the unreadable failure
// branch before the previous-generation sweep; the open failure itself is not
// injectable without inverting the data→runtime dependency)
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F04: VRT provider sweeps only after the final open gate",
           "[runtime][w2][EN-29-F04]" )
{
  const QString providerPath =
    QString( CMAKE_SOURCE_DIR ) + QStringLiteral(
      "/src/data/providers/virtual_raster_source_provider.cpp" );
  QFile file( providerPath );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  const qsizetype unreadable = text.indexOf( QStringLiteral( "virtual_raster.unreadable" ) );
  const qsizetype sweep = text.lastIndexOf(
    QStringLiteral( "sweepStaleWarpIntermediates( source.canonicalSource, liveIntermediates )" ) );
  REQUIRE( unreadable >= 0 );
  REQUIRE( sweep > unreadable );
}

// ---------------------------------------------------------------------------
// R2/R3 source-contract pins — fixed items whose defect triggers (OOM unwind,
// disk-full mid-copy, concurrent reconfiguration, hostile URIs) are not
// injectable in a fast lane. Each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 source contracts: error-propagation guards stay in place",
           "[runtime][w2][contract]" )
{
  auto readSource = []( const char *relative ) {
    QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() );
  };

  // EN-21-F21: the VRAM reservation rolls back if bookkeeping alloc throws.
  const QString gpuPlane = readSource( "/src/runtime/gpu/gpu_plane.cpp" );
  REQUIRE( gpuPlane.contains( "VramRollback" ) );
  REQUIRE( gpuPlane.contains( "rollback.armed = false" ) );

  // EN-23-F02: a stream failure mid-copy fails the plugin package install.
  REQUIRE( readSource( "/src/sdk/exprs/plugin_package.cpp" )
             .contains( "copy failed mid-stream" ) );

  // EN-23-F08: the registry sink/runtime setters are out-of-line and locked.
  REQUIRE( readSource( "/src/sdk/exprs/plugin_registry.cpp" )
             .contains( "void PluginRegistry::setContributionSink" ) );
  REQUIRE( readSource( "/src/sdk/exprs/plugin_registry.h" )
             .contains( "void setContributionSink( PluginContributionSink *sink );" ) );

  // EN-24-F02/EN-24-F05: the host propagates first-owner refusals.
  const QString runtimeHost = readSource( "/src/plugins/framework/plugin_runtime_host.cpp" );
  REQUIRE( runtimeHost.contains(
    "!storePluginModelRuntimeFactory( framework, pluginId, factory )" ) );
  REQUIRE( runtimeHost.contains(
    "return PluginAgentToolProvider::registerExecutor( pluginId, toolId, std::move( tool ) );" ) );

  // EN-19-F10: WMS URIs are redacted before debug logging.
  const QString dataItems = readSource( "/src/providers/wms/qgswmsdataitems.cpp" );
  REQUIRE( dataItems.contains( "redactWmsUriForLog( mUri )" ) );
  REQUIRE( dataItems.contains( "redactWmsUriForLog( mDataSourceUri.encodedUri() )" ) );

  // EN-20-F04: URI zoom bounds are clamped before the matrix math.
  const QString wmsProvider = readSource( "/src/providers/wms/qgswmsprovider.cpp" );
  REQUIRE( wmsProvider.contains( "std::clamp( minZoom, 0, 30 )" ) );
  REQUIRE( wmsProvider.contains( "std::clamp( maxZoom, 0, 30 )" ) );

  // EN-20-F07: statistics mutations funnel through the locked helpers.
  REQUIRE( wmsProvider.contains( "QgsWmsStatistics::recordError( mProviderUri )" ) );
}

TEST_CASE( "wave-2 R4 source contracts: conversion and WMS guards stay in place",
           "[runtime][w2][contract]" )
{
  auto readSource = []( const char *relative ) {
    QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() );
  };

  // EN-16-P3-13: the staging-name reservation precedes GDAL options
  // allocation in all three conversion functions (its throw must not leak).
  const QString rasterConvert = readSource( "/src/geospatial/convert/raster_convert.cpp" );
  {
    const qsizetype translate = rasterConvert.indexOf( "GDALTranslateOptionsNew" );
    const qsizetype warp = rasterConvert.indexOf( "GDALWarpAppOptionsNew" );
    const qsizetype makeCog = rasterConvert.lastIndexOf( "GDALTranslateOptionsNew" );
    const qsizetype reserved1 = rasterConvert.indexOf( "reservedStagedPathFor" );
    const qsizetype reserved2 = rasterConvert.indexOf( "reservedStagedPathFor", reserved1 + 1 );
    const qsizetype reserved3 = rasterConvert.lastIndexOf( "reservedStagedPathFor" );
    REQUIRE( reserved1 < translate );
    REQUIRE( reserved2 < warp );
    REQUIRE( reserved3 < makeCog );
  }

  // X-EN-06-F14: the tiled-handler log paths redact URLs (token query).
  const QString wmsProvider = readSource( "/src/providers/wms/qgswmsprovider.cpp" );
  REQUIRE( wmsProvider.contains(
    "redactLocatorForDisplay( reply->url().toString() ) )" ) );

  // EN-20-F08: the XYZ settings reload must not truncate fractional ratios.
  const QString xyz = readSource( "/src/providers/wms/qgsxyzconnection.cpp" );
  REQUIRE( xyz.contains(
    "conn.tilePixelRatio = QgsXyzConnectionSettings::settingsTilePixelRatio->value( name );" ) );
  REQUIRE( xyz.contains( "static_cast<int>( QgsXyzConnectionSettings::settingsTilePixelRatio" ) == false );
}

TEST_CASE( "wave-2 R5 source contracts: geospatial guards stay in place",
           "[runtime][w2][contract]" )
{
  auto readSource = []( const char *relative ) {
    QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() );
  };

  // EN-17-F04: the CF-unit digit prefix folds stod failures into false.
  REQUIRE( readSource( "/src/geospatial/multidim/multidim_cube.cpp" )
             .contains( "catch ( const std::exception & )\n    {\n      return false;\n    }" ) );
  // EN-17-F05: parseDouble refuses non-finite values.
  REQUIRE( readSource( "/src/geospatial/metadata/canonical_metadata.cpp" )
             .contains( "!std::isfinite( value )" ) );
  // EN-17-F06: the slice budget is checked overflow-free (division guard).
  REQUIRE( readSource( "/src/geospatial/multidim/multidim_view.cpp" )
             .contains( "maxCells / static_cast<std::uint64_t>( rows )" ) );
  // EN-16-P3-14: nodata lists keep full precision (%.17g), not to_string.
  REQUIRE( readSource( "/src/geospatial/convert/raster_convert.cpp" )
             .contains( "formatDouble( nd )" ) );
}
