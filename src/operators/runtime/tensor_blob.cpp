// src/operators/runtime/tensor_blob.cpp — TensorBlob implementation.
#include "operators/runtime/tensor_blob.h"

#include <cstring>
#include <limits>
#include <stdexcept>

namespace sicnu::operators::runtime {

const char *tensorDTypeToken( TensorDType dtype )
{
    switch ( dtype )
    {
        case TensorDType::Float32: return "float32";
        case TensorDType::Float64: return "float64";
        case TensorDType::Int32: return "int32";
        case TensorDType::Int64: return "int64";
        case TensorDType::UInt8: return "uint8";
        case TensorDType::Int8: return "int8";
        case TensorDType::Float16: return "float16";
    }
    return "float32";
}

bool tensorDTypeFromToken( const std::string &token, TensorDType *out )
{
    TensorDType parsed = TensorDType::Float32;
    if ( token == "float32" || token == "float" || token == "fp32" )
        parsed = TensorDType::Float32;
    else if ( token == "float64" || token == "double" || token == "fp64" )
        parsed = TensorDType::Float64;
    else if ( token == "int32" || token == "int" )
        parsed = TensorDType::Int32;
    else if ( token == "int64" || token == "long" )
        parsed = TensorDType::Int64;
    else if ( token == "uint8" )
        parsed = TensorDType::UInt8;
    else if ( token == "int8" )
        parsed = TensorDType::Int8;
    else if ( token == "float16" || token == "half" || token == "fp16" )
        parsed = TensorDType::Float16;
    else
        return false;
    if ( out )
        *out = parsed;
    return true;
}

std::size_t tensorDTypeSize( TensorDType dtype )
{
    switch ( dtype )
    {
        case TensorDType::Float32: return 4;
        case TensorDType::Float64: return 8;
        case TensorDType::Int32: return 4;
        case TensorDType::Int64: return 8;
        case TensorDType::UInt8: return 1;
        case TensorDType::Int8: return 1;
        case TensorDType::Float16: return 2;
    }
    return 4;
}

int tensorDTypeCvDepth( TensorDType dtype )
{
    switch ( dtype )
    {
        case TensorDType::Float32: return CV_32F;
        case TensorDType::Float64: return CV_64F;
        case TensorDType::Int32: return CV_32S;
        case TensorDType::UInt8: return CV_8U;
        case TensorDType::Int8: return CV_8S;
        case TensorDType::Int64: return -1; // no exact cv depth — refuse, never bit-cast
        case TensorDType::Float16: return -1;
    }
    return -1;
}

bool TensorBlob::isValid() const
{
    if ( shape.empty() || shape.size() > 6 )
        return false;
    for ( std::int64_t d : shape )
        if ( d <= 0 )
            return false;
    // Overflow-checked product: elementCount() multiplies unchecked size_t and
    // a hostile wire document (e.g. shape {2^32, 2^32, 4}) wraps the product
    // to 0 — matching an empty payload and validating as a "zero-element
    // tensor". countOrZero() answers 0 for the same shape and the mismatch
    // refuses it, like every other corrupt contract.
    const std::int64_t count = countOrZero();
    if ( count == 0 )
        return false;
    // R32-T02 WP13 (C01): the ELEMENT count fitting int64 is not enough —
    // expectedByteCount() multiplies by the dtype size in size_t, so a shape
    // like {2^62} float32 wraps the byte product to 2^64 ≡ 0 and an EMPTY
    // payload validated as structurally sound (the exact wrap countOrZero
    // cannot see: 2^62 fits int64). The byte capacity is checked in the SAME
    // 64-bit domain; a shape whose payload cannot be represented is invalid.
    const std::size_t dtypeSize = tensorDTypeSize( dtype );
    if ( static_cast<std::uint64_t>( count )
         > std::numeric_limits<std::size_t>::max() / dtypeSize )
        return false;
    return bytes.size() == static_cast<std::size_t>( count ) * dtypeSize;
}

std::int64_t TensorBlob::countOrZero() const
{
    std::int64_t n = 1;
    for ( std::int64_t d : shape )
    {
        if ( d <= 0 )
            return 0;
        // Overflow guard: a declared shape whose product overflows int64 is
        // a corrupt contract, reported as zero rather than wrapped garbage.
        if ( n > std::numeric_limits<std::int64_t>::max() / d )
            return 0;
        n *= d;
    }
    return n;
}

const float *TensorBlob::dataFloat32() const
{
    if ( dtype != TensorDType::Float32 )
        throw std::runtime_error( std::string( "tensor dtype is " ) + tensorDTypeToken( dtype )
                                  + ", float32 view refused" );
    if ( !isValid() )
        throw std::runtime_error( "tensor blob is structurally invalid (shape/bytes mismatch)" );
    return reinterpret_cast<const float *>( bytes.data() );
}

TensorBlob TensorBlob::fromFloat32( std::vector<std::int64_t> shape, const float *data,
                                    std::size_t count )
{
    // R32-T02 WP13 (C01 parity): the factory shares the checked element→byte
    // capacity — a count whose float32 payload wraps size_t is a typed
    // refusal, never a truncated buffer under a huge declared shape.
    if ( count > std::numeric_limits<std::size_t>::max() / sizeof( float ) )
        throw std::runtime_error( "float32 payload of "
                                  + std::to_string( count )
                                    + " elements overflows the byte-count domain" );
    TensorBlob blob;
    blob.shape = std::move( shape );
    blob.dtype = TensorDType::Float32;
    blob.bytes.resize( count * sizeof( float ) );
    if ( count > 0 )
        std::memcpy( blob.bytes.data(), data, count * sizeof( float ) );
    return blob;
}

TensorBlob TensorBlob::zeros( std::vector<std::int64_t> shape, TensorDType dtype )
{
    TensorBlob blob;
    blob.shape = std::move( shape );
    blob.dtype = dtype;
    // Overflow/zero-dim guard: an absurd declared shape stays a DECLARED but
    // structurally invalid blob (no bytes) instead of a wrapped allocation.
    // R32-T02 WP13 (C01 parity): the allocation size uses the SAME checked
    // element→byte capacity as isValid() — {2^62} float32 used to wrap the
    // assign() size to 0 bytes just like the validity check it defeats.
    const std::int64_t count = blob.countOrZero();
    if ( count > 0 )
    {
        const std::size_t dtypeSize = tensorDTypeSize( dtype );
        if ( static_cast<std::uint64_t>( count )
             <= std::numeric_limits<std::size_t>::max() / dtypeSize )
            blob.bytes.assign( static_cast<std::size_t>( count ) * dtypeSize, 0 );
    }
    return blob;
}

TensorBlob TensorBlob::fromMat( const cv::Mat &mat )
{
    if ( mat.empty() )
        throw std::runtime_error( "cannot build a tensor from an empty cv::Mat" );
    TensorDType dtype = TensorDType::Float32;
    switch ( mat.depth() )
    {
        case CV_32F: dtype = TensorDType::Float32; break;
        case CV_64F: dtype = TensorDType::Float64; break;
        case CV_32S: dtype = TensorDType::Int32; break;
        case CV_8U: dtype = TensorDType::UInt8; break;
        case CV_8S: dtype = TensorDType::Int8; break;
        default:
            throw std::runtime_error( "cv::Mat depth has no exact tensor dtype (bit-casting "
                                      "refused)" );
    }
    TensorBlob blob;
    blob.dtype = dtype;
    // Multi-channel Mats carry their channels OUTSIDE size.p (a 2-D Mat's
    // {rows, cols} — but equally a CV_MAKETYPE(depth, C) ND header, whose
    // channels() is NOT folded into the last dim) while total()*elemSize()
    // includes them — the blob would then hold rows*cols*C values under a
    // channel-less shape and fail isValid() with a misleading "shape/bytes
    // mismatch" (or worse, validate when the sizes accidentally multiply
    // out). Append the channel axis whenever the TYPE is multi-channel, for
    // every dimensionality: the copy order below is channel-innermost
    // interleaved, which is exactly what appending C as the innermost axis
    // declares. (ND Mats built by folding channels into an explicit final
    // dim are single-channel typed, so they correctly skip this branch.)
    if ( mat.channels() > 1 )
    {
        blob.shape.assign( mat.size.p, mat.size.p + mat.dims );
        blob.shape.push_back( mat.channels() );
    }
    else
        blob.shape.assign( mat.size.p, mat.size.p + mat.dims );
    const std::size_t total = static_cast<std::size_t>( mat.total() ) * mat.elemSize();
    // F-OPS-2: the row-range fallback iterated mat.rows, which is -1 for
    // dims > 2 — the loop body never ran and the blob stayed all-zero while
    // reporting a valid byte count. Non-continuous ND Mats now take one
    // clone() (contiguous, single allocation) through the same memcpy path
    // as continuous input; 2-D Mats keep the row-range copy.
    if ( mat.dims > 2 && !mat.isContinuous() )
        return fromMat( mat.clone() );
    blob.bytes.resize( total );
    if ( mat.isContinuous() )
        std::memcpy( blob.bytes.data(), mat.ptr<const std::uint8_t>(), total );
    else
    {
        // Non-continuous (ROI'd) Mats — 2-D or ND. The historical per-row loop
        // was only meaningful for 2-D: ND headers report rows == -1, the loop
        // copied NOTHING and the blob stayed all-valid (byte count matched)
        // but uninitialized (F-OPS-2). clone() of an ROI yields a fresh
        // CONTIGUOUS matrix of identical shape/bytes for every dimensionality,
        // so one contiguous copy from it is exact.
        const cv::Mat contiguous = mat.clone();
        std::memcpy( blob.bytes.data(), contiguous.ptr<const std::uint8_t>(), total );
    }
    return blob;
}

cv::Mat TensorBlob::toMat() const
{
    const int depth = tensorDTypeCvDepth( dtype );
    if ( depth < 0 )
        throw std::runtime_error( std::string( "tensor dtype " ) + tensorDTypeToken( dtype )
                                  + " has no exact cv::Mat representation (bit-casting refused)" );
    if ( !isValid() )
        throw std::runtime_error( "tensor blob is structurally invalid (shape/bytes mismatch)" );
    // R32-T02 WP13: cv::Mat dimensions are int — a valid blob whose declared
    // dim exceeds INT_MAX cannot be represented and refuses with a typed
    // error instead of silently narrowing to garbage dimensions.
    for ( std::int64_t d : shape )
        if ( d > std::numeric_limits<int>::max() )
            throw std::runtime_error( "tensor shape dim " + std::to_string( d )
                                      + " exceeds the cv::Mat int dimension range" );
    std::vector<int> dims( shape.begin(), shape.end() );
    cv::Mat mat( static_cast<int>( dims.size() ), dims.data(), depth );
    // cv::Mat allocates continuous storage; multi-dim Mats expose rows as the
    // flattened tail, so a single contiguous copy of total()*elemSize() is
    // exact for freshly-allocated headers.
    const std::size_t total = static_cast<std::size_t>( mat.total() ) * mat.elemSize();
    if ( total != bytes.size() )
        throw std::runtime_error( "tensor/cv byte-count disagreement (internal contract bug)" );
    std::memcpy( mat.ptr<std::uint8_t>(), bytes.data(), total );
    return mat;
}

} // namespace sicnu::operators::runtime
