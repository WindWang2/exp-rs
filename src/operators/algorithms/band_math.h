// src/operators/algorithms/band_math.h
#pragma once

#include "operators/algorithms/band_math_ast.h"
#include "operators/algorithms/band_math_simd.h"

#include <QString>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

/**
 * Band math engine: evaluate arbitrary expressions on multi-band raster data.
 *
 * Expression syntax:
 *   - Band references: b1, b2, ..., bN (1-based)
 *   - Constants: 42, 3.14, -1.5, 1e-6 (scientific notation supported)
 *   - Arithmetic operators: +, -, *, /, %, ^ (precedence: ^ before * / % before + -)
 *   - Comparison operators: <, >, <=, >=, ==, != (return 1.0 / 0.0, NaN on non-finite)
 *   - Logical operators: &&, ||, ! (non-zero = true)
 *   - Conditional: cond ? true_expr : false_expr or if(cond, true_val, false_val)
 *   - Parentheses: (expr)
 *   - Functions:
 *       Single-arg: sin, cos, tan, asin, acos, atan, sqrt, cbrt, exp, ln(log), log10, abs, ceil, floor, round
 *       Two-arg:    pow(base, exp), min(a, b), max(a, b), std::min(a, b), std::max(a, b), atan2(y, x)
 *       Three-arg:  clamp(x, lo, hi), if(cond, true_val, false_val)
 *       Zero-arg:   pi()
 *       Macros:     ndvi(nir, red), ndwi(green, nir), mndwi(green, swir), evi(nir, red, blue),
 *                   savi(nir, red, L), nbr(nir, swir2), bsi(swir, red, nir, blue)
 *
 * Macro lowering is limited to 65536 cloned AST nodes per expression;
 * exceeding this budget is a parse error, independent of syntax depth.
 *
 * Operator precedence (low -> high):
 *   ?: -> || -> && -> comparison -> + - -> * / % -> unary - ! -> ^ -> primary
 *   ('^' binds tighter than unary minus: -b2^2 == -(b2^2); 2^-3 is a negative
 *   exponent. Use parentheses for (-b2)^2.)
 */
namespace BandMath
{
    /**
     * Output pixel statistics from processFile (R28-T01 WP10): a divide-by-
     * zero or masked input silently produces NaN pixels — the counters make
     * that visible in operator results without a re-read of the output.
     */
    struct OutputStats
    {
        uint64_t totalPixels = 0;      ///< W × H actually evaluated.
        uint64_t validPixels = 0;      ///< finite output values.
        uint64_t nonFinitePixels = 0;  ///< NaN/Inf output (incl. NoData propagation — output NoData is NaN).
    };

    /**
     * Evaluate an expression over multi-band pixel data using SIMD execution kernels.
     *
     * @param expression  The math expression string (e.g., "(b1 - b2) / (b1 + b2)")
     * @param bands       Map of band number -> pixel data (each must have >= count elements)
     * @param out         Output buffer (pre-allocated, size >= count)
     * @param count       Number of pixels to process
     * @return true on success, false on invalid arguments or parse error
     *
     * Division by zero produces NaN. Missing band references return false.
     */
    bool evaluate(const QString &expression, const BandData &bands, float *out, size_t count);

    /**
     * Evaluate an expression using scalar execution path for differential oracle verification.
     */
    bool evaluateScalar(const QString &expression, const BandData &bands, float *out, size_t count);

    /**
     * Read a multi-band GeoTIFF, evaluate an expression via bounded tile streaming (<64MB RAM),
     * and write a single-band output GeoTIFF.
     * @param isCancelled polled once per streamed tile; returning true aborts
     *   with errorMessage "Cancelled" and removes the partial output.
     * @param stats optional per-pixel output counters (may be null).
     * @return true on success; optional errorMessage receives failure reason.
     */
    bool processFile(const QString &sourcePath, const QString &outputPath,
                     const QString &expression, QString *errorMessage = nullptr,
                     const std::function<bool()> &isCancelled = {},
                     OutputStats *stats = nullptr);

    /// Return sorted unique band numbers referenced by @a expression (e.g. "b1+b3" -> {1,3}).
    /// Returns empty vector on parse error.
    std::vector<int> referencedBands(const QString &expression);
}
