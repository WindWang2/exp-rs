// src/verify_adapters/gdal_grid_probe.cpp
#include "verify_adapters/gdal_grid_probe.h"

#include "geospatial/gdal_guard.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/raster/raster_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace sicnu::verify_adapters
{

GdalGridProbe::GdalGridProbe( const int samplingAxis ) : mSamplingAxis( samplingAxis )
{
    sicnu::geo::ensureGdalRegistered();
}

namespace
{

/// Up to three distinct window origins per axis {0, middle, end}, deduped
/// for rasters smaller than two windows.
std::vector<int> windowOrigins( const int extent, const int window )
{
    std::vector<int> origins{ 0, ( extent - window ) / 2, extent - window };
    std::sort( origins.begin(), origins.end() );
    origins.erase( std::unique( origins.begin(), origins.end() ), origins.end() );
    return origins;
}

} // namespace

std::optional<sicnu::verify::GridInfo> GdalGridProbe::grid( const std::string &path )
{
    if ( path.empty() || mSamplingAxis <= 0 )
        return std::nullopt;

    sicnu::geo::RasterReader reader;
    try
    {
        reader = sicnu::geo::RasterReader::open( path );
    }
    catch ( ... )
    {
        // Open failure is the probe's declared "cannot answer": missing
        // file, foreign/remote source, VRT with dead sources — the engine
        // renders it Indeterminate, never a guess.
        return std::nullopt;
    }
    if ( !reader.isOpen() )
        return std::nullopt;

    const sicnu::geo::RasterMetadata &metadata = reader.metadata();
    sicnu::verify::GridInfo info;
    info.width = metadata.width;
    info.height = metadata.height;
    info.bandCount = metadata.bandCount;
    // Stable cross-platform identity only: the authority code ("EPSG:4326").
    // WKT text varies across GDAL/PROJ versions and would destabilize every
    // report digest that carried it; an authority-less CRS projects "".
    info.crs = metadata.crs.valid ? metadata.crs.authid : std::string{};
    info.hasGeotransform = metadata.hasGeotransform;
    info.geotransform = metadata.geotransform;

    if ( metadata.width <= 0 || metadata.height <= 0 || metadata.bandCount <= 0 )
    {
        // A degenerate but openable grid: structural facts are real; the
        // fractions have no pixels to speak of and stay at 0.
        return info;
    }

    if ( metadata.bands.empty() )
        return std::nullopt; // inconsistent metadata: bandCount positive but no band records
    const sicnu::geo::BandInfo &band = metadata.bands.front();
    const int windowW = std::min( metadata.width, mSamplingAxis );
    const int windowH = std::min( metadata.height, mSamplingAxis );

    std::size_t sampled = 0;
    std::size_t nodata = 0;
    std::size_t nonFinite = 0;
    std::size_t finite = 0;
    for ( const int yOff : windowOrigins( metadata.height, windowH ) )
    {
        for ( const int xOff : windowOrigins( metadata.width, windowW ) )
        {
            const sicnu::geo::RasterWindow window{ xOff, yOff, windowW, windowH };
            try
            {
                const std::vector<double> values = reader.readWindow( { 1 }, window );
                for ( const double value : values )
                {
                    ++sampled;
                    // The NoData authority first: a band declaring NaN as its
                    // NoData sentinel matched bandSentinelMatches, but the old
                    // non-finite-first branch counted it as nonFinite instead,
                    // so nodataFraction stayed 0 and maxNodataFraction always
                    // passed for NaN-NoData rasters.
                    if ( sicnu::geo::bandSentinelMatches( band, value ) )
                        ++nodata;
                    else if ( !std::isfinite( value ) )
                        ++nonFinite;
                    if ( std::isfinite( value ) )
                        ++finite;
                }
            }
            catch ( ... )
            {
                // Sampling is the probe's contract; a grid whose band-1
                // window cannot be read (complex types, VRT window failure)
                // cannot answer with fractions — and a NaN fraction would
                // poison the report's canonical digest. Refuse loudly.
                return std::nullopt;
            }
        }
    }

    if ( sampled == 0 )
        return std::nullopt;
    info.nodataFraction = static_cast<double>( nodata ) / static_cast<double>( sampled );
    info.finiteFraction = static_cast<double>( finite ) / static_cast<double>( sampled );
    // #1600 (R20-05): stamp the estimate as an estimate. The lattice is a
    // CENSUS only when it covered every pixel, i.e. each axis is tiled
    // contiguously (windowOrigins {0, (e-w)/2, e-w} leaves gaps unless
    // extent <= 3*window — an elongated raster whose short axis is fully
    // oversampled can read >= width*height pixels while long-axis columns
    // in between are never read; comparing pixel counts would then claim a
    // census over unread columns). Contiguous-but-overlapping lattices
    // re-read some pixels; coverage, not weight uniformity, defines the
    // census claim, and every such pixel was still read at least once.
    const bool xAxisContiguous = metadata.width <= 3 * windowW;
    const bool yAxisContiguous = metadata.height <= 3 * windowH;
    if ( !( xAxisContiguous && yAxisContiguous ) )
    {
        info.fractionsFromSample = true;
        info.sampledPixels = sampled;
    }
    return info;
}

} // namespace sicnu::verify_adapters
