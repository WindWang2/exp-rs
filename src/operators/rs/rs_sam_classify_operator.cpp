/***************************************************************************
 * rs_sam_classify_operator.cpp  —  Spectral Angle Mapper classification
 ***************************************************************************/
#include "rs_sam_classify_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/spectral_classification.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/gdal/gdal_multiband_block_stream.h"
#include "rs_spectral_reference_input.h"

#include <QString>

#include <cmath>
#include <memory>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

Json::Value RsSamClassifyOperator::schema() const {
    using namespace schema;
    Json::Value props( Json::objectValue );
    props["input"] = makeRasterParam( "input", "Multi-band raster to classify" );
    props["output"] = makeOutputParam( "output", "Classified raster (class id per pixel)", "tif" );
    // Reference inputs: exactly one of refs (inline), refsRef (table/library
    // artifact path) or libraryPath (+libraryMaterials) — one shared seam.
    const Json::Value referenceProps = referenceInputSchemaProps(
        "refs", "refsRef", "Reference spectra: array of arrays of band-count floats" );
    for ( const auto &key : referenceProps.getMemberNames() )
        props[key] = referenceProps[key];
    // F-S-operators-rs-07-01 (#2159): parseBands() reads an ARRAY; declaring
    // an integer made a schema-validating agent's band selection silently
    // ignored (all-bands classification) — declare the real shape.
    {
        Json::Value bandsDecl( Json::objectValue );
        bandsDecl["type"] = "array";
        bandsDecl["description"] = "1-based band subset (default: all bands)";
        bandsDecl["items"]["type"] = "integer";
        bandsDecl["required"] = false;
        props["bands"] = bandsDecl;
    }
    props["metric"] = makeEnumParam( "metric", "Spectral matching metric",
                                     { "sam", "sid" }, "sam" );
    props["angleOut"] = makeOutputParam( "angleOut", "Optional per-pixel minimum-angle/divergence raster", "tif" );

    Json::Value outputs( Json::objectValue );
    outputs["output"] = makeRasterParam( "output", "Classified raster path" );
    outputs["bands"] = makeIntegerParam( "bands", "Number of bands used", 0 );
    outputs["classes"] = makeIntegerParam( "classes", "Number of reference classes", 0 );

    Json::Value root = makeRootSchema( displayName(), description(), props, outputs );
    root["required"] = makeRequired( { "input", "output" } );
    return root;
}

Json::Value RsSamClassifyOperator::metadata() const {
    Json::Value meta( Json::objectValue );
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append( "classification" );
    meta["tags"].append( "hyperspectral" );
    meta["tags"].append( "spectral-angle" );
    meta["purpose"] = "Label each pixel to the reference spectrum with the smallest "
                      "spectral distance (SAM angle or Spectral Information Divergence).";
    meta["prerequisites"].append( "Reference spectra must use the same band order and units as the input raster." );
    meta["workflowHints"].append( "SAM is illumination-invariant and well-suited to hyperspectral mapping; "
                                  "SID additionally captures spectral brightness differences." );
    meta["workflowHints"].append( "In workflows, reference spectra can flow as artifacts: "
                                  "rs:endmember_extraction with endmembersOut -> refsRef; "
                                  "or libraryPath (+libraryMaterials) selects from a "
                                  "validated spectral library, resampled onto the input "
                                  "band grid when wavelength metadata is present." );
    meta["limitations"].append( "SID requires non-negative reflectance-like spectra (a zero or negative "
                                "band invalidates the pair)." );
    meta["limitations"].append( "Bands without a declared NoData are matched on non-finite values only "
                                "(NaN-only policy): a -9999 sample in an undeclared band is treated as "
                                "data, not a void. This deliberately differs from rs:spectral_similarity's "
                                "family fallback (-9999 voids when no band declares a sentinel) — declare "
                                "NoData explicitly to unify both paths." );
    return meta;
}

Json::Value RsSamClassifyOperator::executionEstimate() const
{
    // Streaming: one 256x256 BIP tile window + per-tile labels/angles/output
    // buffers. The tile window scales with the raster's band count
    // (tilePixels*bands*sizeof(float) + output buffers), so the estimate is
    // formula-based, not a fixed constant — see RxAnomalyOperator for the same
    // rationale. Nominal 30 bands → ~7.9 MiB tile; RSS watermark backstops.
    constexpr double kTileW = 256, kTileH = 256;
    constexpr double kNominalBands = 30;
    const double tileBytes = kTileW * kTileH * kNominalBands * sizeof( float );
    const double outputBuffers = kTileW * kTileH * 2 * sizeof( float ); // labels + angles
    Json::Value est( Json::objectValue );
    est["tileWidth"] = static_cast<Json::Int64>( kTileW );
    est["tileHeight"] = static_cast<Json::Int64>( kTileH );
    est["estimatedRamBytes"] =
        static_cast<Json::UInt64>( tileBytes + outputBuffers ); // ~9.2 MiB @ 30 bands
    return est;
}

Json::Value RsSamClassifyOperator::run( const Json::Value &params, RSOperatorContext &context ) {
    if ( !params.isObject() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object" );

    const std::string inputPath = requireString( params, "input" );
    const std::string outputPath = requireString( params, "output" );
    if ( !fileExists( inputPath ) )
        throw RSOperatorError( ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath );

    ensureGdalInit();

    GdalDatasetWrapper ds;
    if ( !ds.open( QString::fromStdString( inputPath ) ) )
        throw RSOperatorError( ErrorCode::GdalError,
                              "Failed to open input raster: " + inputPath );

    const int width = ds.width();
    const int height = ds.height();
    const int bandCount = ds.bandCount();
    if ( bandCount < 1 )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                              "Input raster has no bands" );

    const std::vector<int> bands = parseBands( params, bandCount );
    const int nBands = static_cast<int>( bands.size() );

    // Shared reference seam: inline refs / refsRef artifact / libraryPath.
    QString gridError;
    const RasterWavelengthGrid inputGrid = RasterWavelengthGrid::read( ds, bands, &gridError );
    if ( !gridError.isEmpty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, gridError.toStdString() );
    const ResolvedSpectralReference refsResolved =
        resolveSpectralReference( params, "refs", "refsRef", ds, bands, inputGrid );
    std::vector<float> refs = refsResolved.flat;
    const int refCount = refsResolved.count;
    if ( refCount < 1 )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                              "At least one reference spectrum is required" );

    const std::string metric = getEnum( params, "metric", { "sam", "sid" }, "sam" );

    context.logInfo( std::string( metric == "sid" ? "SID" : "SAM" ) + " classify: " +
                     std::to_string( width ) + "x" +
                     std::to_string( height ) + ", " + std::to_string( nBands ) +
                     " bands, " + std::to_string( refCount ) + " classes" );

    // Per-band declared sentinels (R14-A, mirroring rs_spectral_similarity):
    // each used band's own declaration is washed to NaN per tile before the
    // kernel, so heterogeneous per-band NoData is honored — the previous
    // first-band-only sentinel let another band's void pass as data. Bands
    // without a declaration keep the historical NaN-only matching (a
    // declared-policy change would silently alter existing outputs).
    std::vector<float> bandSentinels( static_cast<size_t>( nBands ),
                                      std::numeric_limits<float>::quiet_NaN() );
    for ( size_t bi = 0; bi < bands.size(); ++bi )
    {
        bool has = false;
        const double nd = ds.bandNoDataValue( bands[bi], &has );
        if ( has && std::isfinite( nd ) )
            bandSentinels[bi] = static_cast<float>( nd );
    }
    const float nodata = std::numeric_limits<float>::quiet_NaN();
    // Reference spectra live in the raster's units: a ref sample equal to a
    // band's declared sentinel is absent data, not a measurement — wash it
    // against the same per-band table so the kernel rejects that reference
    // uniformly instead of classifying against the sentinel (review round-1 F3).
    for ( size_t i = 0; i < refs.size(); ++i )
    {
        if ( refs[i] == bandSentinels[i % static_cast<size_t>( nBands )] )
            refs[i] = std::numeric_limits<float>::quiet_NaN();
    }

    // Single-pass streaming (perf goal §2c): stream the selected bands tile-by-
    // tile as a BIP window, classify per-tile (the kernel is per-pixel), and
    // stream labels + optional angles out. The whole raster is never resident.
    constexpr int kTile = 256;
    GdalMultibandBlockStream stream( ds, bands, kTile, kTile );
    const int totalTiles = stream.tileCount();
    const double perTileProgress = totalTiles > 0 ? 1.0 / totalTiles : 0.0;

    // Output nodata is fixed (-9999) — distinct from the input-resolved nodata
    // (labels are class ids in [0, refCount) and never collide with -9999).
    constexpr float outputNodata = -9999.0f;
    GdalStreamingOutput labelOut( QString::fromStdString( outputPath ), width, height, 1,
                                  GDT_Float32, ds.geoTransform(), ds.projection() );
    if ( !labelOut.isOpen() )
        throw RSOperatorError( ErrorCode::FileNotWritable,
                              "Failed to create classified raster: " + outputPath );
    labelOut.setNoDataValue( outputNodata );

    const std::string anglePath = getString( params, "angleOut", "" );
    std::unique_ptr<GdalStreamingOutput> angleOut;
    if ( !anglePath.empty() )
    {
        angleOut = std::make_unique<GdalStreamingOutput>(
            QString::fromStdString( anglePath ), width, height, 1, GDT_Float32,
            ds.geoTransform(), ds.projection() );
        if ( !angleOut->isOpen() )
            throw RSOperatorError( ErrorCode::FileNotWritable,
                                  "Failed to create angle raster: " + anglePath );
        angleOut->setNoDataValue( outputNodata );
    }

    int tilesSeen = 0;
    std::vector<int> tileLabels;
    std::vector<float> tileAngles;
    std::vector<float> tileLabelBand;
    std::vector<float> tileAngleBand;
    std::vector<float> washed; // sentinel-washed copy of the tile's BIP buffer
    if ( !stream.forEach( [&]( const GdalMultibandBlockStream::Tile &tile, const float *bip ) {
            // Per-tile cancellation: a single-pass scan over a large raster must
            // stay responsive to user cancel, not just between passes.
            context.throwIfCancelled();
            const size_t tilePixels = static_cast<size_t>( tile.width ) * tile.height;
            washed.assign( bip, bip + tilePixels * static_cast<size_t>( nBands ) );
            for ( size_t p = 0; p < tilePixels; ++p )
            {
                float *pixel = washed.data() + p * static_cast<size_t>( nBands );
                for ( int b = 0; b < nBands; ++b )
                {
                    const float v = pixel[b];
                    if ( v == bandSentinels[static_cast<size_t>( b )] || !std::isfinite( v ) )
                        pixel[b] = std::numeric_limits<float>::quiet_NaN();
                }
            }
            tileLabels.assign( tilePixels, 0 );
            tileAngles.assign( tilePixels, 0.0f );
            const bool ok = ( metric == "sid" )
                ? SpectralClassification::sidClassify( washed.data(), tilePixels, nBands,
                                                       refs.data(), refCount,
                                                       tileLabels.data(), tileAngles.data(), nodata )
                : SpectralClassification::samClassify( washed.data(), tilePixels, nBands,
                                                       refs.data(), refCount,
                                                       tileLabels.data(), tileAngles.data(), nodata );
            if ( !ok )
                return false;
            tileLabelBand.assign( tilePixels, outputNodata );
            for ( size_t p = 0; p < tilePixels; ++p )
                if ( tileLabels[p] >= 0 )
                    tileLabelBand[p] = static_cast<float>( tileLabels[p] );
            if ( !labelOut.writeTile( 1, tile, tileLabelBand.data() ) )
                return false;
            if ( angleOut )
            {
                tileAngleBand.assign( tilePixels, outputNodata );
                for ( size_t p = 0; p < tilePixels; ++p )
                    if ( std::isfinite( tileAngles[p] ) )
                        tileAngleBand[p] = tileAngles[p];
                if ( !angleOut->writeTile( 1, tile, tileAngleBand.data() ) )
                    return false;
            }
            context.reportProgress( ( ++tilesSeen ) * perTileProgress, "Classifying" );
            return true;
        } ) )
        throw RSOperatorError( ErrorCode::ComputationError,
                              "Spectral classification kernel failed" );

    // swarm-review OPS-R1-1: plain close() only qWarnings a flush failure, so a
    // truncated raster used to be delivered as success. closeWithError surfaces
    // ENOSPC/trailer errors; remove the partial file instead of publishing it.
    QString closeError;
    if ( !labelOut.closeWithError( &closeError ) )
    {
        labelOut.removeOutput();
        if ( angleOut )
            angleOut->removeOutput();
        throw RSOperatorError( ErrorCode::GdalError,
                               "output flush failed (disk full?): " + closeError.toStdString() );
    }
    if ( angleOut )
    {
        QString angleError;
        if ( !angleOut->closeWithError( &angleError ) )
        {
            angleOut->removeOutput();
            throw RSOperatorError( ErrorCode::GdalError,
                                   "angle output flush failed (disk full?): "
                                       + angleError.toStdString() );
        }
    }

    ds.close();
    context.reportProgress( 1.0, "SAM classification complete" );

    Json::Value result( Json::objectValue );
    result["output"] = outputPath;
    result["bands"] = nBands;
    result["classes"] = refCount;
    result["metric"] = metric;
    // Reference provenance echo (library/table identity, resampling, license).
    result["reference"] = refsResolved.sourceDescription.toStdString();
    if ( refsResolved.resampled )
        result["referenceResampled"] = true;
    if ( !refsResolved.license.isEmpty() )
        result["referenceLicense"] = refsResolved.license.toStdString();
    if ( !refsResolved.synthetic )
        result["referenceMeasured"] = true;
    return result;
}

} // namespace sicnu::operators::rs
