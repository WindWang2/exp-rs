// spectral_classification.cpp — SAM + Continuum Removal kernels.
#include "operators/algorithms/spectral_classification.h"
#include "operators/algorithms/nodata_utils.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SpectralClassification
{

double spectralAngle( const float *t, const float *r, size_t bands, float nodata )
{
    if ( !t || !r || bands == 0 )
        return std::numeric_limits<double>::quiet_NaN();

    double dot = 0.0, normT = 0.0, normR = 0.0;
    for ( size_t b = 0; b < bands; ++b )
    {
        if ( t[b] == nodata || r[b] == nodata ||
             !std::isfinite( t[b] ) || !std::isfinite( r[b] ) )
            return std::numeric_limits<double>::quiet_NaN();
        double tv = static_cast<double>( t[b] );
        double rv = static_cast<double>( r[b] );
        dot += tv * rv;
        normT += tv * tv;
        normR += rv * rv;
    }

    if ( normT <= 0.0 || normR <= 0.0 )
        return std::numeric_limits<double>::quiet_NaN();

    double denom = std::sqrt( normT ) * std::sqrt( normR );
    // Clamp to [-1, 1] to guard against FP overshoot of arccos domain.
    double cosTheta = std::clamp( dot / denom, -1.0, 1.0 );
    return std::acos( cosTheta );
}

double spectralDivergence( const float *t, const float *r, size_t bands, float nodata )
{
    if ( !t || !r || bands == 0 )
        return std::numeric_limits<double>::quiet_NaN();

    double sumT = 0.0, sumR = 0.0;
    for ( size_t b = 0; b < bands; ++b )
    {
        if ( t[b] == nodata || r[b] == nodata ||
             !std::isfinite( t[b] ) || !std::isfinite( r[b] ) )
            return std::numeric_limits<double>::quiet_NaN();
        if ( t[b] < 0.0f || r[b] < 0.0f )
            return std::numeric_limits<double>::quiet_NaN(); // not reflectance-like
        sumT += t[b];
        sumR += r[b];
    }
    if ( sumT <= 0.0 || sumR <= 0.0 )
        return std::numeric_limits<double>::quiet_NaN();

    // Symmetric KL divergence over the normalized (probability) spectra.
    // Zero bands are treated as "no observation" (their terms contribute 0,
    // the pinned partial-overlap contract) — but when the supports are
    // fully DISJOINT there is no shared observation at all and the
    // divergence is +inf, the information-theoretic limit. The pre-R25-A
    // loop skipped every term and returned 0.0, the value that means
    // "spectrally identical": a disjoint-support spectrum tied with real
    // matches in sidClassify and won by lowest reference index (R25-A DEF-5).
    double sid = 0.0;
    bool anyShared = false;
    for ( size_t b = 0; b < bands; ++b )
    {
        const double p = static_cast<double>( t[b] ) / sumT;
        const double q = static_cast<double>( r[b] ) / sumR;
        if ( p > 0.0 && q > 0.0 )
        {
            anyShared = true;
            sid += p * std::log( p / q ) + q * std::log( q / p );
        }
    }
    if ( !anyShared )
        return std::numeric_limits<double>::infinity();
    return sid;
}

bool sidClassify( const float *pixels, size_t count, int bands,
                  const float *refs, int refCount,
                  int *labels, float *divergences, float nodata )
{
    if ( !pixels || !refs || !labels || count == 0 || bands <= 0 || refCount <= 0 )
        return false;

    // Precompute reference probabilities and log probabilities.
    std::vector<bool> refValid( refCount, false );
    std::vector<double> refProb( static_cast<size_t>( refCount ) * bands, 0.0 );
    std::vector<double> refLogProb( static_cast<size_t>( refCount ) * bands, 0.0 );

    for ( int c = 0; c < refCount; ++c )
    {
        const float *r = refs + static_cast<size_t>( c ) * bands;
        double sumR = 0.0;
        bool valid = true;
        for ( int b = 0; b < bands; ++b )
        {
            if ( sicnu::rs::isNoDataValue( r[b], nodata ) || r[b] < 0.0f )
            {
                valid = false;
                break;
            }
            sumR += static_cast<double>( r[b] );
        }
        if ( !valid || sumR <= 0.0 )
            continue;

        refValid[c] = true;
        for ( int b = 0; b < bands; ++b )
        {
            const double q = static_cast<double>( r[b] ) / sumR;
            refProb[static_cast<size_t>( c ) * bands + b] = q;
            refLogProb[static_cast<size_t>( c ) * bands + b] = ( q > 0.0 ) ? std::log( q ) : 0.0;
        }
    }

    std::vector<double> pProb( bands );
    std::vector<double> pLog( bands );

    for ( size_t p = 0; p < count; ++p )
    {
        const float *t = pixels + p * static_cast<size_t>( bands );

        bool pixelValid = true;
        double sumT = 0.0;
        for ( int b = 0; b < bands; ++b )
        {
            if ( sicnu::rs::isNoDataValue( t[b], nodata ) || t[b] < 0.0f )
            {
                pixelValid = false;
                break;
            }
            sumT += static_cast<double>( t[b] );
        }
        if ( sumT <= 0.0 )
            pixelValid = false;

        int best = -1;
        double bestDiv = std::numeric_limits<double>::infinity();
        if ( pixelValid )
        {
            const double invSumT = 1.0 / sumT;
            for ( int b = 0; b < bands; ++b )
            {
                const double pb = static_cast<double>( t[b] ) * invSumT;
                pProb[b] = pb;
                pLog[b] = ( pb > 0.0 ) ? std::log( pb ) : 0.0;
            }

            for ( int c = 0; c < refCount; ++c )
            {
                if ( !refValid[c] )
                    continue;
                const double *q = &refProb[static_cast<size_t>( c ) * bands];
                const double *logQ = &refLogProb[static_cast<size_t>( c ) * bands];

                double div = 0.0;
                bool anyShared = false;
                for ( int b = 0; b < bands; ++b )
                {
                    const double pb = pProb[b];
                    const double qb = q[b];
                    if ( pb > 0.0 && qb > 0.0 )
                    {
                        anyShared = true;
                        const double diffLog = pLog[b] - logQ[b];
                        div += ( pb - qb ) * diffLog;
                    }
                }
                // Fully disjoint supports: maximal divergence (never a
                // candidate for best match), same ruling as
                // spectralDivergence (R25-A DEF-5).
                if ( !anyShared )
                    div = std::numeric_limits<double>::infinity();
                if ( div < bestDiv )
                {
                    bestDiv = div;
                    best = c;
                }
            }
        }
        labels[p] = best;
        if ( divergences )
            divergences[p] = std::isfinite( bestDiv ) ? static_cast<float>( bestDiv )
                                                      : std::numeric_limits<float>::quiet_NaN();
    }
    return true;
}

bool samClassify( const float *pixels, size_t count, int bands,
                  const float *refs, int refCount,
                  int *labels, float *angles, float nodata )
{
    if ( !pixels || !refs || !labels || count == 0 || bands <= 0 || refCount <= 0 )
        return false;

    // Precompute reference norms and validate reference spectra once.
    std::vector<double> invNormR( refCount, 0.0 );
    std::vector<bool> refValid( refCount, false );

    for ( int c = 0; c < refCount; ++c )
    {
        const float *r = refs + static_cast<size_t>( c ) * bands;
        double normR = 0.0;
        bool valid = true;
        for ( int b = 0; b < bands; ++b )
        {
            if ( sicnu::rs::isNoDataValue( r[b], nodata ) )
            {
                valid = false;
                break;
            }
            const double rv = static_cast<double>( r[b] );
            normR += rv * rv;
        }
        if ( valid && normR > 0.0 )
        {
            refValid[c] = true;
            invNormR[c] = 1.0 / std::sqrt( normR );
        }
    }

    for ( size_t p = 0; p < count; ++p )
    {
        const float *t = pixels + p * static_cast<size_t>( bands );

        bool pixelValid = true;
        double normT = 0.0;
        for ( int b = 0; b < bands; ++b )
        {
            if ( sicnu::rs::isNoDataValue( t[b], nodata ) )
            {
                pixelValid = false;
                break;
            }
            const double tv = static_cast<double>( t[b] );
            normT += tv * tv;
        }
        if ( normT <= 0.0 )
            pixelValid = false;

        int best = -1;
        double bestCos = -2.0; // Cosine similarity in [-1, 1]; higher is smaller angle
        if ( pixelValid )
        {
            const double invNormT = 1.0 / std::sqrt( normT );
            for ( int c = 0; c < refCount; ++c )
            {
                if ( !refValid[c] )
                    continue;

                const float *r = refs + static_cast<size_t>( c ) * bands;
                double dot = 0.0;
                for ( int b = 0; b < bands; ++b )
                    dot += static_cast<double>( t[b] ) * static_cast<double>( r[b] );

                const double cosTheta = ( dot * invNormR[c] ) * invNormT;
                if ( cosTheta > bestCos )
                {
                    bestCos = cosTheta;
                    best = c;
                }
            }
        }

        labels[p] = best;
        if ( angles )
        {
            if ( best >= 0 )
            {
                const double clampedCos = std::clamp( bestCos, -1.0, 1.0 );
                angles[p] = static_cast<float>( std::acos( clampedCos ) );
            }
            else
            {
                angles[p] = std::numeric_limits<float>::quiet_NaN();
            }
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Continuum removal via upper convex hull.
//
// Treats each sample as a point (x=i, y=spectrum[i]) and computes the upper
// convex hull with a monotone-deque Andrew/Graham scan. The continuum at each
// band is then obtained by linearly interpolating the hull tie-line that spans
// that band.
// ---------------------------------------------------------------------------

// 2-D cross product of OA and OB vectors (O first):
//   > 0  -> O->A->B is a left turn (counterclockwise)
//   == 0 -> collinear
//   < 0  -> right turn (clockwise)
static double crossTurn( double ox, double oy, double ax, double ay, double bx, double by )
{
    return ( ax - ox ) * ( by - oy ) - ( ay - oy ) * ( bx - ox );
}

bool continuumRemoval( const float *spectrum, float *out, int bands, float nodata )
{
    return continuumRemoval( spectrum, nullptr, out, bands, nodata );
}

bool continuumRemoval( const float *spectrum, const float *wavelengths, float *out, int bands, float nodata )
{
    if ( !spectrum || !out || bands <= 0 )
        return false;

    // Reject if any nodata sample.
    for ( int i = 0; i < bands; ++i )
        if ( sicnu::rs::isNoDataValue( spectrum[i], nodata ) )
        {
            for ( int j = 0; j < bands; ++j )
                out[j] = nodata;
            return false;
        }

    if ( bands == 1 )
    {
        out[0] = 1.0f;
        return true;
    }

    auto xOf = [&]( int idx ) -> double {
        return wavelengths ? static_cast<double>( wavelengths[idx] ) : static_cast<double>( idx );
    };

    // Upper convex hull (indices into spectrum). Andrew's monotone chain:
    // walk left→right; for the UPPER hull we keep vertices where the turn is a
    // right turn (clockwise), popping vertices that make a left turn.
    std::vector<int> hull;
    hull.reserve( static_cast<size_t>( bands ) );
    for ( int i = 0; i < bands; ++i )
    {
        double ix = xOf( i );
        double iy = static_cast<double>( spectrum[i] );
        while ( hull.size() >= 2 )
        {
            int a = hull[hull.size() - 2];
            int b = hull[hull.size() - 1];
            // For upper hull we remove b while a->b->i is NOT a right turn,
            // i.e. while crossTurn(a,b,i) >= 0 (collinear or left turn).
            if ( crossTurn( xOf( a ), spectrum[a],
                            xOf( b ), spectrum[b],
                            ix, iy ) >= 0.0 )
            {
                hull.pop_back();
            }
            else
            {
                break;
            }
        }
        hull.push_back( i );
    }

    // Linearly interpolate the continuum across each segment and divide.
    // Segment k spans bands [hull[k], hull[k+1]].
    size_t seg = 0;
    for ( int i = 0; i < bands; ++i )
    {
        // Advance segment until i falls within [hull[seg], hull[seg+1]].
        while ( seg + 1 < hull.size() && i > hull[seg + 1] )
            ++seg;

        double continuum;
        if ( seg + 1 >= hull.size() || i == hull[seg] )
        {
            continuum = static_cast<double>( spectrum[hull[seg]] );
        }
        else
        {
            int x0 = hull[seg], x1 = hull[seg + 1];
            double y0 = static_cast<double>( spectrum[x0] );
            double y1 = static_cast<double>( spectrum[x1] );
            double wx0 = xOf( x0 ), wx1 = xOf( x1 ), wxi = xOf( i );
            double denom = wx1 - wx0;
            double t = ( std::abs( denom ) > 1e-12 ) ? ( ( wxi - wx0 ) / denom ) : 0.0;
            continuum = y0 + t * ( y1 - y0 );
        }

        double v = static_cast<double>( spectrum[i] );
        // Guard against a zero continuum (e.g. zero-spectrum endpoints). A
        // 0/0 ratio is undefined, not "on continuum": emitting 1.0 here used
        // to fabricate data for zero-reflectance (black) targets. Void the
        // band with the caller's sentinel — same discipline as the analysis
        // kernel (src/analysis/hyperspectral/continuum_removal.cpp).
        out[i] = ( std::abs( continuum ) > 1e-12 )
                     ? static_cast<float>( v / continuum )
                     : nodata;
    }

    return true;
}

} // namespace SpectralClassification
