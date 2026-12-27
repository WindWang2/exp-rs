// src/processing/algorithms/endmember_extraction.cpp — PPI endmember extraction
#include "operators/algorithms/endmember_extraction.h"

#include "operators/algorithms/portable_random.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace EndmemberExtraction
{

bool pixelPurityIndex( const float *pixels, size_t count, int bands,
                       int nEndmembers, int projections,
                       EndmemberResult *result, QString *errorMessage )
{
    if ( !pixels || !result || count == 0 || bands <= 0
         || nEndmembers < 1 || static_cast<size_t>( nEndmembers ) > count
         || projections < 16 )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Invalid PPI arguments" );
        return false;
    }

    auto isValidPixel = [&]( size_t p ) {
        for ( int b = 0; b < bands; ++b )
        {
            const float v = pixels[p * static_cast<size_t>( bands ) + b];
            if ( !std::isfinite( v ) )
                return false;
        }
        return true;
    };

    // Mean-center the data (PPI operates on centered extremes) and track
    // per-band extrema to enforce the header's zero-variance refusal contract.
    std::vector<double> mean( bands, 0.0 );
    std::vector<float> bandMin( bands, 0.0f );
    std::vector<float> bandMax( bands, 0.0f );
    size_t validCount = 0;
    for ( size_t p = 0; p < count; ++p )
    {
        if ( !isValidPixel( p ) )
            continue;
        for ( int b = 0; b < bands; ++b )
        {
            const float v = pixels[p * static_cast<size_t>( bands ) + b];
            const size_t bi = static_cast<size_t>( b );
            mean[bi] += v;
            if ( validCount == 0 )
            {
                bandMin[bi] = v;
                bandMax[bi] = v;
            }
            else
            {
                if ( v < bandMin[bi] )
                    bandMin[bi] = v;
                if ( v > bandMax[bi] )
                    bandMax[bi] = v;
            }
        }
        ++validCount;
    }
    if ( validCount == 0 )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "No valid pixels found for PPI" );
        return false;
    }
    bool hasVariance = false;
    for ( int b = 0; b < bands; ++b )
    {
        if ( bandMax[static_cast<size_t>( b )] > bandMin[static_cast<size_t>( b )] )
        {
            hasVariance = true;
            break;
        }
    }
    if ( !hasVariance )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Zero-variance input: cannot extract endmembers" );
        return false;
    }
    for ( int b = 0; b < bands; ++b )
        mean[static_cast<size_t>( b )] /= static_cast<double>( validCount );

    // Reproducible randomness: fixed seed. normal01 is the portable
    // Box-Muller draw (#1685) — std::normal_distribution's algorithm is
    // implementation-defined, so the PPI projection vectors would differ
    // across STLs for the same seed 42.
    std::mt19937 rng( 42 );

    std::vector<int> extremeCounts( count, 0 );
    for ( int proj = 0; proj < projections; ++proj )
    {
        // Random unit vector.
        std::vector<double> direction( bands );
        double norm = 0.0;
        for ( int b = 0; b < bands; ++b )
        {
            direction[static_cast<size_t>( b )] = rs::algorithms::portable::normal01( rng );
            norm += direction[static_cast<size_t>( b )] * direction[static_cast<size_t>( b )];
        }
        norm = std::sqrt( norm );
        if ( norm < 1e-12 )
            continue;
        for ( double &v : direction )
            v /= norm;

        // Track the min and max projection extremes.
        size_t minP = 0, maxP = 0;
        double minV = 0.0, maxV = 0.0;
        bool foundValid = false;
        for ( size_t p = 0; p < count; ++p )
        {
            if ( !isValidPixel( p ) )
                continue;
            double v = 0.0;
            for ( int b = 0; b < bands; ++b )
                v += direction[static_cast<size_t>( b )]
                     * ( pixels[p * static_cast<size_t>( bands ) + b] - mean[static_cast<size_t>( b )] );
            if ( !foundValid || v < minV )
            {
                minV = v;
                minP = p;
            }
            if ( !foundValid || v > maxV )
            {
                maxV = v;
                maxP = p;
            }
            foundValid = true;
        }
        if ( foundValid )
        {
            ++extremeCounts[minP];
            ++extremeCounts[maxP];
        }
    }

    // Rank valid pixels only by PPI count, tie-broken by index for determinism.
    // Invalid pixels (extremeCounts=0 but non-finite) are excluded from tail selection.
    std::vector<size_t> validOrder;
    validOrder.reserve( validCount );
    for ( size_t i = 0; i < count; ++i )
        if ( isValidPixel( i ) )
            validOrder.push_back( i );
    std::sort( validOrder.begin(), validOrder.end(), [&]( size_t a, size_t b ) {
        if ( extremeCounts[a] != extremeCounts[b] )
            return extremeCounts[a] > extremeCounts[b];
        return a < b;
    } );

    const int take = std::min( nEndmembers, static_cast<int>( validOrder.size() ) );
    result->endmembers.resize( static_cast<size_t>( take ) * bands );
    result->endmemberIndices.resize( take );
    result->ppiCounts = std::move( extremeCounts );
    for ( int e = 0; e < take; ++e )
    {
        const size_t pixel = validOrder[static_cast<size_t>( e )];
        result->endmemberIndices[static_cast<size_t>( e )] = static_cast<int>( pixel );
        for ( int b = 0; b < bands; ++b )
            result->endmembers[static_cast<size_t>( e ) * bands + b] =
                pixels[pixel * static_cast<size_t>( bands ) + b];
    }
    return true;
}

} // namespace EndmemberExtraction
