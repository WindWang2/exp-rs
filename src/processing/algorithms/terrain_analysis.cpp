// terrain_analysis.cpp — Phase 11.2
#include "operators/algorithms/terrain_analysis.h"
#include "operators/algorithms/nodata_utils.h"
#include "operators/algorithms/math_utils.h"
#include "core/sicnu_logging.h"
#include "framework/input_validator.h"

#include <cmath>
#include <algorithm>
#include <cstring>

// ---------------------------------------------------------------------------
// Helper
// ---------------------------------------------------------------------------

void TerrainAnalysis::Grid::mapGradient( float &col, float &row ) const
{
    const float east = static_cast<float>( eastCol * col + eastRow * row );
    row = static_cast<float>( southCol * col + southRow * row );
    col = east;
}

float TerrainAnalysis::getCell( const float *dem, int width, int height,
                                int row, int col, float nodata )
{
    if ( row < 0 || row >= height || col < 0 || col >= width )
        return nodata;
    return dem[static_cast<size_t>( row ) * width + col];
}

// ---------------------------------------------------------------------------
// Optimized slope — separate interior/border processing
// ---------------------------------------------------------------------------

bool TerrainAnalysis::slope( const float *dem, float *out, int width, int height,
                             float cellSizeX, float cellSizeY, float nodata )
{
    return slope( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata );
}

bool TerrainAnalysis::slope( const float *dem, float *out, int width, int height,
                             const Grid &grid, float nodata )
{
    const float cellSizeX = grid.cellSizeX;
    const float cellSizeY = grid.cellSizeY;
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "slope: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }
    if ( cellSizeX <= 0 || cellSizeY <= 0 ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, QString("slope: invalid cellSize x=%1 y=%2").arg(cellSizeX).arg(cellSizeY));
        return false;
    }

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "Computing slope: %1x%2, cellSizeX=%3, cellSizeY=%4" )
        .arg( width ).arg( height ).arg( cellSizeX ).arg( cellSizeY ) );

    const float invCsX = 1.0f / cellSizeX;
    const float invCsY = 1.0f / cellSizeY;
    const float invCs2X = 1.0f / ( 2.0f * cellSizeX );
    const float invCs2Y = 1.0f / ( 2.0f * cellSizeY );
    const float inv8csX = 1.0f / ( 8.0f * cellSizeX );
    const float inv8csY = 1.0f / ( 8.0f * cellSizeY );

    auto isInvalid = [nodata]( float v ) { return sicnu::rs::isNoDataValue( v, nodata ); };

    // swarm-review PROC-A2-4: a valid centre pixel whose E/W (resp. N/S)
    // neighbours are ALL NoData used to fall through to dzdx = 0 (resp.
    // dzdy = 0), which fabricates a perfectly flat cell — slope 0°, aspect
    // -1 and a fully lit hillshade — from pixels the surface says nothing
    // about. GDAL/ArcGIS emit NoData there instead: with no gradient
    // evidence on an axis, that pixel has no derivable slope. The
    // partial-availability policy (use whichever side is valid) is kept.
    auto noHorizontalGradient = []( bool validF, bool validD ) { return !validF && !validD; };
    auto noVerticalGradient = []( bool validH, bool validB ) { return !validH && !validB; };

    // Border pixels: use getCell with bounds checking
    auto processBorder = [&]( int r, int c ) {
        const size_t idx = static_cast<size_t>( r ) * width + c;
        const float z = dem[idx];
        if ( isInvalid( z ) ) { out[idx] = nodata; return; }

        const float a = getCell( dem, width, height, r - 1, c - 1, nodata );
        const float b = getCell( dem, width, height, r - 1, c, nodata );
        const float c2 = getCell( dem, width, height, r - 1, c + 1, nodata );
        const float d = getCell( dem, width, height, r, c - 1, nodata );
        const float f = getCell( dem, width, height, r, c + 1, nodata );
        const float g = getCell( dem, width, height, r + 1, c - 1, nodata );
        const float h = getCell( dem, width, height, r + 1, c, nodata );
        const float i = getCell( dem, width, height, r + 1, c + 1, nodata );

        bool hasNodata = ( isInvalid( a ) || isInvalid( b ) || isInvalid( c2 ) ||
                           isInvalid( d ) || isInvalid( f ) || isInvalid( g ) || isInvalid( h ) || isInvalid( i ) );
        float dzdx, dzdy;
        if ( hasNodata ) {
            const bool validF = !isInvalid( f );
            const bool validD = !isInvalid( d );
            const bool validH = !isInvalid( h );
            const bool validB = !isInvalid( b );
            if ( noHorizontalGradient( validF, validD ) || noVerticalGradient( validH, validB ) )
            {
                out[idx] = nodata; // PROC-A2-4: no gradient evidence
                return;
            }
            if ( validF && validD ) {
                dzdx = ( f - d ) * invCs2X;
            } else if ( validF ) {
                dzdx = ( f - z ) * invCsX;
            } else {
                dzdx = ( z - d ) * invCsX;
            }

            if ( validH && validB ) {
                dzdy = ( h - b ) * invCs2Y;
            } else if ( validH ) {
                dzdy = ( h - z ) * invCsY;
            } else {
                dzdy = ( z - b ) * invCsY;
            }
        } else {
            dzdx = ( ( c2 + 2.0f * f + i ) - ( a + 2.0f * d + g ) ) * inv8csX;
            dzdy = ( ( g + 2.0f * h + i ) - ( a + 2.0f * b + c2 ) ) * inv8csY;
        }
        grid.mapGradient( dzdx, dzdy );
        out[idx] = std::atan( std::sqrt( dzdx * dzdx + dzdy * dzdy ) ) * 180.0f / static_cast<float>( M_PI );
    };

    // Interior pixels: direct array access, no bounds checks
    auto processInterior = [&]( int r, int c ) {
        const size_t w = static_cast<size_t>( width );
        const size_t idx = static_cast<size_t>( r ) * w + static_cast<size_t>( c );
        const float z = dem[idx];
        if ( isInvalid( z ) ) { out[idx] = nodata; return; }

        const float a = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
        const float b = dem[( static_cast<size_t>( r ) - 1 ) * w + static_cast<size_t>( c )];
        const float c2 = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) + 1 )];
        const float d = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) - 1 )];
        const float f = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) + 1 )];
        const float g = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
        const float h = dem[( static_cast<size_t>( r ) + 1 ) * w + static_cast<size_t>( c )];
        const float i = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) + 1 )];

        bool hasNodata = ( isInvalid( a ) || isInvalid( b ) || isInvalid( c2 ) ||
                           isInvalid( d ) || isInvalid( f ) || isInvalid( g ) || isInvalid( h ) || isInvalid( i ) );
        float dzdx, dzdy;
        if ( hasNodata ) {
            const bool validF = !isInvalid( f );
            const bool validD = !isInvalid( d );
            const bool validH = !isInvalid( h );
            const bool validB = !isInvalid( b );
            if ( noHorizontalGradient( validF, validD ) || noVerticalGradient( validH, validB ) )
            {
                out[idx] = nodata; // PROC-A2-4: no gradient evidence
                return;
            }
            if ( validF && validD ) {
                dzdx = ( f - d ) * invCs2X;
            } else if ( validF ) {
                dzdx = ( f - z ) * invCsX;
            } else {
                dzdx = ( z - d ) * invCsX;
            }

            if ( validH && validB ) {
                dzdy = ( h - b ) * invCs2Y;
            } else if ( validH ) {
                dzdy = ( h - z ) * invCsY;
            } else {
                dzdy = ( z - b ) * invCsY;
            }
        } else {
            dzdx = ( ( c2 + 2.0f * f + i ) - ( a + 2.0f * d + g ) ) * inv8csX;
            dzdy = ( ( g + 2.0f * h + i ) - ( a + 2.0f * b + c2 ) ) * inv8csY;
        }
        grid.mapGradient( dzdx, dzdy );
        out[idx] = std::atan( std::sqrt( dzdx * dzdx + dzdy * dzdy ) ) * 180.0f / static_cast<float>( M_PI );
    };

    // First row
    for ( int c = 0; c < width; ++c ) processBorder( 0, c );
    // Interior rows
    for ( int r = 1; r < height - 1; ++r ) {
        processBorder( r, 0 );
        for ( int c = 1; c < width - 1; ++c ) processInterior( r, c );
        processBorder( r, width - 1 );
    }
    // Last row (if height > 1)
    if ( height > 1 )
        for ( int c = 0; c < width; ++c ) processBorder( height - 1, c );

    return true;
}


// ---------------------------------------------------------------------------
// Single-cellSize compatibility overloads (#612): isotropic pixels
// ---------------------------------------------------------------------------

bool TerrainAnalysis::slope( const float *dem, float *out, int width, int height,
                             float cellSize, float nodata )
{
    return slope( dem, out, width, height, cellSize, cellSize, nodata );
}

bool TerrainAnalysis::aspect( const float *dem, float *out, int width, int height,
                              float cellSize, float nodata )
{
    return aspect( dem, out, width, height, cellSize, cellSize, nodata );
}

bool TerrainAnalysis::hillshade( const float *dem, float *out, int width, int height,
                                 float cellSize, float nodata,
                                 float sunAzimuth, float sunElevation )
{
    return hillshade( dem, out, width, height, cellSize, cellSize, nodata,
                      sunAzimuth, sunElevation );
}

// ---------------------------------------------------------------------------
// Aspect (Horn 1981)
// ---------------------------------------------------------------------------

bool TerrainAnalysis::aspect( const float *dem, float *out, int width, int height,
                              float cellSizeX, float cellSizeY, float nodata )
{
    return aspect( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata );
}

bool TerrainAnalysis::aspect( const float *dem, float *out, int width, int height,
                              const Grid &grid, float nodata )
{
    const float cellSizeX = grid.cellSizeX;
    const float cellSizeY = grid.cellSizeY;
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "aspect: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }
    if ( cellSizeX <= 0 || cellSizeY <= 0 ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, QString("aspect: invalid cellSize x=%1 y=%2").arg(cellSizeX).arg(cellSizeY));
        return false;
    }

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "Computing aspect: %1x%2" ).arg( width ).arg( height ) );

    const float invCsX = 1.0f / cellSizeX;
    const float invCsY = 1.0f / cellSizeY;
    const float invCs2X = 1.0f / ( 2.0f * cellSizeX );
    const float invCs2Y = 1.0f / ( 2.0f * cellSizeY );
    const float inv8csX = 1.0f / ( 8.0f * cellSizeX );
    const float inv8csY = 1.0f / ( 8.0f * cellSizeY );
    const float toDeg = 180.0f / static_cast<float>( M_PI );

    auto isInvalid = [nodata]( float v ) { return sicnu::rs::isNoDataValue( v, nodata ); };

    // swarm-review PROC-A2-4: see slope() above — with all E/W (or all N/S)
    // neighbours NoData there is no gradient evidence on that axis, so the
    // pixel is NoData rather than a fabricated flat cell.
    auto noHorizontalGradient = []( bool validF, bool validD ) { return !validF && !validD; };
    auto noVerticalGradient = []( bool validH, bool validB ) { return !validH && !validB; };

    auto computeAspect = [&]( int r, int c, bool useBounds ) {
        const size_t idx = static_cast<size_t>( r ) * width + c;
        const float z = dem[idx];
        if ( isInvalid( z ) ) { out[idx] = nodata; return; }

        float a, b, c2, d, f, g, h, i;
        if ( useBounds ) {
            a = getCell( dem, width, height, r - 1, c - 1, nodata );
            b = getCell( dem, width, height, r - 1, c, nodata );
            c2 = getCell( dem, width, height, r - 1, c + 1, nodata );
            d = getCell( dem, width, height, r, c - 1, nodata );
            f = getCell( dem, width, height, r, c + 1, nodata );
            g = getCell( dem, width, height, r + 1, c - 1, nodata );
            h = getCell( dem, width, height, r + 1, c, nodata );
            i = getCell( dem, width, height, r + 1, c + 1, nodata );
        } else {
            const size_t w = static_cast<size_t>( width );
            a = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
            b = dem[( static_cast<size_t>( r ) - 1 ) * w + static_cast<size_t>( c )];
            c2 = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) + 1 )];
            d = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) - 1 )];
            f = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) + 1 )];
            g = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
            h = dem[( static_cast<size_t>( r ) + 1 ) * w + static_cast<size_t>( c )];
            i = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) + 1 )];
        }

        bool hasNodata = ( isInvalid( a ) || isInvalid( b ) || isInvalid( c2 ) ||
                           isInvalid( d ) || isInvalid( f ) || isInvalid( g ) || isInvalid( h ) || isInvalid( i ) );
        float dzdx, dzdy;
        if ( hasNodata ) {
            const bool validF = !isInvalid( f );
            const bool validD = !isInvalid( d );
            const bool validH = !isInvalid( h );
            const bool validB = !isInvalid( b );
            if ( noHorizontalGradient( validF, validD ) || noVerticalGradient( validH, validB ) )
            {
                out[idx] = nodata; // PROC-A2-4: no gradient evidence
                return;
            }
            if ( validF && validD ) {
                dzdx = ( f - d ) * invCs2X;
            } else if ( validF ) {
                dzdx = ( f - z ) * invCsX;
            } else {
                dzdx = ( z - d ) * invCsX;
            }

            if ( validH && validB ) {
                dzdy = ( h - b ) * invCs2Y;
            } else if ( validH ) {
                dzdy = ( h - z ) * invCsY;
            } else {
                dzdy = ( z - b ) * invCsY;
            }
        } else {
            dzdx = ( ( c2 + 2.0f * f + i ) - ( a + 2.0f * d + g ) ) * inv8csX;
            dzdy = ( ( g + 2.0f * h + i ) - ( a + 2.0f * b + c2 ) ) * inv8csY;
        }

        grid.mapGradient( dzdx, dzdy );
        if ( std::abs( dzdx ) < 1e-10f && std::abs( dzdy ) < 1e-10f ) { out[idx] = -1.0f; return; }
        float angle = std::atan2( -dzdx, dzdy ) * toDeg;
        if ( angle < 0 ) angle += 360.0f;
        out[idx] = angle;
    };

    for ( int c = 0; c < width; ++c ) computeAspect( 0, c, true );
    for ( int r = 1; r < height - 1; ++r ) {
        computeAspect( r, 0, true );
        for ( int c = 1; c < width - 1; ++c ) computeAspect( r, c, false );
        computeAspect( r, width - 1, true );
    }
    if ( height > 1 )
        for ( int c = 0; c < width; ++c ) computeAspect( height - 1, c, true );

    return true;
}

// ---------------------------------------------------------------------------
// Hillshade
// ---------------------------------------------------------------------------

bool TerrainAnalysis::hillshade( const float *dem, float *out, int width, int height,
                                 float cellSizeX, float cellSizeY, float nodata,
                                 float sunAzimuth, float sunElevation )
{
    return hillshade( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata, sunAzimuth, sunElevation );
}

bool TerrainAnalysis::hillshade( const float *dem, float *out, int width, int height,
                                 const Grid &grid, float nodata,
                                 float sunAzimuth, float sunElevation )
{
    const float cellSizeX = grid.cellSizeX;
    const float cellSizeY = grid.cellSizeY;
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "hillshade: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }
    if ( cellSizeX <= 0 || cellSizeY <= 0 ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, QString("hillshade: invalid cellSize x=%1 y=%2").arg(cellSizeX).arg(cellSizeY));
        return false;
    }

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "Computing hillshade: %1x%2, azimuth=%3, elevation=%4" )
        .arg( width ).arg( height ).arg( sunAzimuth ).arg( sunElevation ) );

    const float zenRad = ( 90.0f - sunElevation ) * static_cast<float>( M_PI ) / 180.0f;
    const float azRad = sunAzimuth * static_cast<float>( M_PI ) / 180.0f;
    const float cosZen = std::cos( zenRad );
    const float sinZen = std::sin( zenRad );
    const float invCsX = 1.0f / cellSizeX;
    const float invCsY = 1.0f / cellSizeY;
    const float invCs2X = 1.0f / ( 2.0f * cellSizeX );
    const float invCs2Y = 1.0f / ( 2.0f * cellSizeY );
    const float inv8csX = 1.0f / ( 8.0f * cellSizeX );
    const float inv8csY = 1.0f / ( 8.0f * cellSizeY );

    // isfinite (not isnan): ±Inf neighbours are as invalid as NaN (R26 class).
    auto isInvalid = [nodata]( float v ) { return sicnu::rs::isNoDataValue( v, nodata ); };

    // swarm-review PROC-A2-4: see slope() above — with all E/W (or all N/S)
    // neighbours NoData there is no gradient evidence on that axis, so the
    // pixel is NoData instead of a fabricated fully-lit cell.
    auto noHorizontalGradient = []( bool validF, bool validD ) { return !validF && !validD; };
    auto noVerticalGradient = []( bool validH, bool validB ) { return !validH && !validB; };

    auto computeHillshade = [&]( int r, int c, bool useBounds ) {
        const size_t idx = static_cast<size_t>( r ) * width + c;
        const float z = dem[idx];
        if ( isInvalid( z ) ) { out[idx] = nodata; return; }

        float a, b, c2, d, f, g, h, i;
        if ( useBounds ) {
            a = getCell( dem, width, height, r - 1, c - 1, nodata );
            b = getCell( dem, width, height, r - 1, c, nodata );
            c2 = getCell( dem, width, height, r - 1, c + 1, nodata );
            d = getCell( dem, width, height, r, c - 1, nodata );
            f = getCell( dem, width, height, r, c + 1, nodata );
            g = getCell( dem, width, height, r + 1, c - 1, nodata );
            h = getCell( dem, width, height, r + 1, c, nodata );
            i = getCell( dem, width, height, r + 1, c + 1, nodata );
        } else {
            const size_t w = static_cast<size_t>( width );
            a = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
            b = dem[( static_cast<size_t>( r ) - 1 ) * w + static_cast<size_t>( c )];
            c2 = dem[( static_cast<size_t>( r ) - 1 ) * w + ( static_cast<size_t>( c ) + 1 )];
            d = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) - 1 )];
            f = dem[static_cast<size_t>( r ) * w + ( static_cast<size_t>( c ) + 1 )];
            g = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) - 1 )];
            h = dem[( static_cast<size_t>( r ) + 1 ) * w + static_cast<size_t>( c )];
            i = dem[( static_cast<size_t>( r ) + 1 ) * w + ( static_cast<size_t>( c ) + 1 )];
        }

        bool hasNodata = ( isInvalid( a ) || isInvalid( b ) || isInvalid( c2 ) ||
                           isInvalid( d ) || isInvalid( f ) || isInvalid( g ) || isInvalid( h ) || isInvalid( i ) );
        float dzdx, dzdy;
        if ( hasNodata ) {
            const bool validF = !isInvalid( f );
            const bool validD = !isInvalid( d );
            const bool validH = !isInvalid( h );
            const bool validB = !isInvalid( b );
            if ( noHorizontalGradient( validF, validD ) || noVerticalGradient( validH, validB ) )
            {
                out[idx] = nodata; // PROC-A2-4: no gradient evidence
                return;
            }
            if ( validF && validD ) {
                dzdx = ( f - d ) * invCs2X;
            } else if ( validF ) {
                dzdx = ( f - z ) * invCsX;
            } else {
                dzdx = ( z - d ) * invCsX;
            }

            if ( validH && validB ) {
                dzdy = ( h - b ) * invCs2Y;
            } else if ( validH ) {
                dzdy = ( h - z ) * invCsY;
            } else {
                dzdy = ( z - b ) * invCsY;
            }
        } else {
            dzdx = ( ( c2 + 2.0f * f + i ) - ( a + 2.0f * d + g ) ) * inv8csX;
            dzdy = ( ( g + 2.0f * h + i ) - ( a + 2.0f * b + c2 ) ) * inv8csY;
        }

        grid.mapGradient( dzdx, dzdy );
        const float slopeRad = std::atan( std::sqrt( dzdx * dzdx + dzdy * dzdy ) );
        float aspectRad = ( std::abs( dzdx ) < 1e-10f && std::abs( dzdy ) < 1e-10f )
                          ? 0.0f : std::atan2( -dzdx, dzdy );
        if ( aspectRad < 0.0f ) aspectRad += static_cast<float>( 2.0 * M_PI );
        const float hs = cosZen * std::cos( slopeRad )
                         + sinZen * std::sin( slopeRad ) * std::cos( azRad - aspectRad );
        out[idx] = std::clamp( hs, 0.0f, 1.0f );
    };

    for ( int c = 0; c < width; ++c ) computeHillshade( 0, c, true );
    for ( int r = 1; r < height - 1; ++r ) {
        computeHillshade( r, 0, true );
        for ( int c = 1; c < width - 1; ++c ) computeHillshade( r, c, false );
        computeHillshade( r, width - 1, true );
    }
    if ( height > 1 )
        for ( int c = 0; c < width; ++c ) computeHillshade( height - 1, c, true );

    return true;
}

// ---------------------------------------------------------------------------
// Roughness (max-min in 3x3 window)
// ---------------------------------------------------------------------------

bool TerrainAnalysis::roughness( const float *dem, float *out, int width, int height,
                                 float nodata )
{
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "roughness: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }

    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            const float z = dem[idx];

            if ( sicnu::rs::isNoDataValue( z, nodata ) )
            {
                out[idx] = nodata;
                continue;
            }

            float zmin = z, zmax = z;
            for ( int dr = -1; dr <= 1; ++dr )
            {
                for ( int dc = -1; dc <= 1; ++dc )
                {
                    if ( dr == 0 && dc == 0 )
                        continue;
                    const float v = getCell( dem, width, height, r + dr, c + dc, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) )
                        continue;
                    zmin = std::min( zmin, v );
                    zmax = std::max( zmax, v );
                }
            }
            out[idx] = zmax - zmin;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// TRI (Terrain Ruggedness Index)
// ---------------------------------------------------------------------------

bool TerrainAnalysis::tri( const float *dem, float *out, int width, int height,
                           float nodata )
{
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "tri: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }

    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            const float z = dem[idx];

            if ( sicnu::rs::isNoDataValue( z, nodata ) )
            {
                out[idx] = nodata;
                continue;
            }

            // Riley et al. (1999) TRI: sqrt( sum of squared elevation
            // differences over the 8 neighbours ). The previous mean |dz|
            // was not comparable with GDAL/ArcGIS/GRASS "TRI" (#700).
            double sumSqDiff = 0.0;
            int count = 0;
            for ( int dr = -1; dr <= 1; ++dr )
            {
                for ( int dc = -1; dc <= 1; ++dc )
                {
                    if ( dr == 0 && dc == 0 )
                        continue;
                    const float v = getCell( dem, width, height, r + dr, c + dc, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) )
                        continue;
                    const double d = static_cast<double>( z ) - v;
                    sumSqDiff += d * d;
                    count++;
                }
            }
            // Guard preserves the historical 0.0 for cells with no valid
            // neighbors (the safeDivDouble zero-denominator contract is NaN,
            // #634 — zero is the correct "no relief information" value here).
            out[idx] = count > 0 ? static_cast<float>( std::sqrt( sumSqDiff ) ) : 0.0f;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// TPI (Topographic Position Index)
// ---------------------------------------------------------------------------

bool TerrainAnalysis::tpi( const float *dem, float *out, int width, int height,
                           float nodata )
{
    if ( !dem || !out ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, "tpi: null pointer argument");
        return false;
    }
    QString error;
    if ( !InputValidator::validateRasterDimensions( width, height, error ) ) {
        SICNU_LOG_ERROR(SicnuLogTags::Algorithms, error);
        return false;
    }

    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            const float z = dem[idx];

            if ( sicnu::rs::isNoDataValue( z, nodata ) )
            {
                out[idx] = nodata;
                continue;
            }

            float sum = 0;
            int count = 0;
            for ( int dr = -1; dr <= 1; ++dr )
            {
                for ( int dc = -1; dc <= 1; ++dc )
                {
                    if ( dr == 0 && dc == 0 )
                        continue;
                    const float v = getCell( dem, width, height, r + dr, c + dc, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) )
                        continue;
                    sum += v;
                    count++;
                }
            }
            const float mean = count > 0 ? static_cast<float>(MathUtils::safeDivDouble(sum, count)) : z;
            out[idx] = z - mean;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Foundation 5.0 (Milestone F): curvature, multidirectional hillshade, relief
// ---------------------------------------------------------------------------

namespace {

/// Zevenbergen-Thorne surface-fit derivatives over one 3x3 stencil
/// (a b c / d e f / g h i, row-major). See terrain_analysis.h for formulas.
struct ZtDerivatives
{
    double zxx = 0.0;
    double zyy = 0.0;
    double zxy = 0.0;
    double zx = 0.0;
    double zy = 0.0;
};

ZtDerivatives ztDerivatives( const float k9[9], const TerrainAnalysis::Grid &grid )
{
    const double csx = grid.cellSizeX, csy = grid.cellSizeY;
    const double a = k9[0], b = k9[1], c = k9[2];
    const double d = k9[3], e = k9[4], f = k9[5];
    const double g = k9[6], h = k9[7], i = k9[8];
    ZtDerivatives z;
    z.zxx = ( d + f - 2 * e ) / ( csx * csx );
    z.zyy = ( b + h - 2 * e ) / ( csy * csy );
    // (a + i - c - g): the mixed partial d2z/dxdy is the x-difference of
    // the y-slopes — [(i - c) - (g - a)] / (4 csx csy). The previous
    // (g + i - a - c) combination is symmetric under an x-flip and cannot
    // be a mixed partial; it doubled the saddle value of z = x·y.
    z.zxy = ( a + i - c - g ) / ( 4 * csx * csy );
    z.zx = ( f - d ) / ( 2 * csx );
    z.zy = ( h - b ) / ( 2 * csy );

    // For a sheared grid the curvature tensor changes basis too: Hmap = M Hgrid Mᵀ.
    const double ex = grid.eastCol, ey = grid.eastRow;
    const double sx = grid.southCol, sy = grid.southRow;
    ZtDerivatives mapped;
    mapped.zx = ex * z.zx + ey * z.zy;
    mapped.zy = sx * z.zx + sy * z.zy;
    mapped.zxx = ex * ex * z.zxx + 2 * ex * ey * z.zxy + ey * ey * z.zyy;
    mapped.zyy = sx * sx * z.zxx + 2 * sx * sy * z.zxy + sy * sy * z.zyy;
    mapped.zxy = ex * sx * z.zxx + ( ex * sy + ey * sx ) * z.zxy + ey * sy * z.zyy;
    return mapped;
}

} // namespace

bool TerrainAnalysis::curvatureProfile( const float *dem, float *out, int width, int height,
                                        float cellSizeX, float cellSizeY, float nodata )
{
    return curvatureProfile( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata );
}

bool TerrainAnalysis::curvatureProfile( const float *dem, float *out, int width, int height,
                                        const Grid &grid, float nodata )
{
    if ( !dem || !out || width <= 0 || height <= 0 || grid.cellSizeX <= 0 || grid.cellSizeY <= 0 )
        return false;
    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            float k9[9];
            bool anyInvalid = false;
            for ( int dy = -1; dy <= 1 && !anyInvalid; ++dy )
                for ( int dx = -1; dx <= 1; ++dx )
                {
                    const float v = getCell( dem, width, height, r + dy, c + dx, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) ) { anyInvalid = true; break; }
                    k9[( dy + 1 ) * 3 + ( dx + 1 )] = v;
                }
            if ( anyInvalid ) { out[idx] = nodata; continue; }
            const ZtDerivatives z = ztDerivatives( k9, grid );
            const double grad2 = z.zx * z.zx + z.zy * z.zy;
            if ( grad2 <= 0.0 ) { out[idx] = 0.0f; continue; } // flat: no slope line
            const double profile =
                ( z.zx * z.zx * z.zxx + 2 * z.zx * z.zy * z.zxy + z.zy * z.zy * z.zyy ) / grad2;
            out[idx] = static_cast<float>( profile );
        }
    }
    return true;
}

bool TerrainAnalysis::curvaturePlan( const float *dem, float *out, int width, int height,
                                     float cellSizeX, float cellSizeY, float nodata )
{
    return curvaturePlan( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata );
}

bool TerrainAnalysis::curvaturePlan( const float *dem, float *out, int width, int height,
                                     const Grid &grid, float nodata )
{
    if ( !dem || !out || width <= 0 || height <= 0 || grid.cellSizeX <= 0 || grid.cellSizeY <= 0 )
        return false;
    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            float k9[9];
            bool anyInvalid = false;
            for ( int dy = -1; dy <= 1 && !anyInvalid; ++dy )
                for ( int dx = -1; dx <= 1; ++dx )
                {
                    const float v = getCell( dem, width, height, r + dy, c + dx, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) ) { anyInvalid = true; break; }
                    k9[( dy + 1 ) * 3 + ( dx + 1 )] = v;
                }
            if ( anyInvalid ) { out[idx] = nodata; continue; }
            const ZtDerivatives z = ztDerivatives( k9, grid );
            const double grad2 = z.zx * z.zx + z.zy * z.zy;
            if ( grad2 <= 0.0 ) { out[idx] = 0.0f; continue; }
            const double plan =
                ( z.zy * z.zy * z.zxx - 2 * z.zx * z.zy * z.zxy + z.zx * z.zx * z.zyy ) / grad2;
            out[idx] = static_cast<float>( plan );
        }
    }
    return true;
}

bool TerrainAnalysis::curvatureTotal( const float *dem, float *out, int width, int height,
                                      float cellSizeX, float cellSizeY, float nodata )
{
    return curvatureTotal( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata );
}

bool TerrainAnalysis::curvatureTotal( const float *dem, float *out, int width, int height,
                                      const Grid &grid, float nodata )
{
    if ( !dem || !out || width <= 0 || height <= 0 || grid.cellSizeX <= 0 || grid.cellSizeY <= 0 )
        return false;
    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            float k9[9];
            bool anyInvalid = false;
            for ( int dy = -1; dy <= 1 && !anyInvalid; ++dy )
                for ( int dx = -1; dx <= 1; ++dx )
                {
                    const float v = getCell( dem, width, height, r + dy, c + dx, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) ) { anyInvalid = true; break; }
                    k9[( dy + 1 ) * 3 + ( dx + 1 )] = v;
                }
            if ( anyInvalid ) { out[idx] = nodata; continue; }
            const ZtDerivatives z = ztDerivatives( k9, grid );
            out[idx] = static_cast<float>( ( z.zxx + z.zyy ) / 2.0 );
        }
    }
    return true;
}

bool TerrainAnalysis::hillshadeMultidirectional( const float *dem, float *out, int width, int height,
                                                 float cellSizeX, float cellSizeY, float nodata,
                                                 float sunElevation )
{
    return hillshadeMultidirectional( dem, out, width, height, Grid{ cellSizeX, cellSizeY }, nodata, sunElevation );
}

bool TerrainAnalysis::hillshadeMultidirectional( const float *dem, float *out, int width, int height,
                                                 const Grid &grid, float nodata,
                                                 float sunElevation )
{
    if ( !dem || !out || width <= 0 || height <= 0 )
        return false;
    const size_t n = static_cast<size_t>( width ) * height;
    std::vector<float> shade( n, 0.0f );
    // Per-pixel validity (#2094): a finite sentinel must not ride through the
    // /8 accumulations — float32 cannot represent e.g. -99999.9/8 exactly, so
    // accumulated copies drift off the sentinel and the NoData pixel
    // resurfaces as a huge "valid" shade. hillshade() answers nodata for a
    // nodata centre and for a centre without gradient evidence on either axis
    // (both horizontal or both vertical neighbours nodata, PROC-A2-4) — a
    // condition that depends on the DEM alone and is therefore the same for
    // every azimuth. Evaluating it here instead of comparing shade values
    // against nodata keeps legitimate shades that equal nodata (e.g. the
    // shadow 0 with nodata = 0) as evidence.
    std::vector<unsigned char> valid( n, 1 );
    for ( int r = 0; r < height; ++r )
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            if ( sicnu::rs::isNoDataValue( dem[idx], nodata ) )
            {
                valid[idx] = 0;
                continue;
            }
            const bool validF = !sicnu::rs::isNoDataValue( getCell( dem, width, height, r, c + 1, nodata ), nodata );
            const bool validD = !sicnu::rs::isNoDataValue( getCell( dem, width, height, r, c - 1, nodata ), nodata );
            const bool validH = !sicnu::rs::isNoDataValue( getCell( dem, width, height, r + 1, c, nodata ), nodata );
            const bool validB = !sicnu::rs::isNoDataValue( getCell( dem, width, height, r - 1, c, nodata ), nodata );
            if ( ( !validF && !validD ) || ( !validH && !validB ) )
                valid[idx] = 0;
        }
    // Accumulating mean: the output must start from zero — streaming callers
    // reuse one product buffer across tiles, so a pre-zeroed assumption would
    // silently mix previous tiles into the result.
    std::fill( out, out + n, 0.0f );
    for ( int k = 0; k < 8; ++k )
    {
        const float azimuth = 45.0f * k;
        if ( !hillshade( dem, shade.data(), width, height, grid, nodata,
                         azimuth, sunElevation ) )
            return false;
        for ( size_t i = 0; i < n; ++i )
            if ( valid[i] )
                out[i] += shade[i] / 8.0f;
    }
    for ( size_t i = 0; i < n; ++i )
        if ( !valid[i] )
            out[i] = nodata;
    return true;
}

bool TerrainAnalysis::localRelief( const float *dem, float *out, int width, int height,
                                   float nodata )
{
    if ( !dem || !out || width <= 0 || height <= 0 )
        return false;
    for ( int r = 0; r < height; ++r )
    {
        for ( int c = 0; c < width; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * width + c;
            if ( sicnu::rs::isNoDataValue( dem[idx], nodata ) ) { out[idx] = nodata; continue; }
            float lo = dem[idx];
            float hi = dem[idx];
            for ( int dy = -1; dy <= 1; ++dy )
                for ( int dx = -1; dx <= 1; ++dx )
                {
                    const float v = getCell( dem, width, height, r + dy, c + dx, nodata );
                    if ( sicnu::rs::isNoDataValue( v, nodata ) )
                        continue;
                    lo = std::min( lo, v );
                    hi = std::max( hi, v );
                }
            out[idx] = hi - lo;
        }
    }
    return true;
}
