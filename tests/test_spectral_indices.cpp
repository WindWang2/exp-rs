// tests/test_spectral_indices.cpp — TDD Red phase for spectral index algorithms
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "processing/algorithms/math_utils.h"
#include "processing/algorithms/spectral_indices.h"

#include <vector>
#include <cmath>
#include <limits>

// Helper: create test band data
static std::vector<float> makeBand(const std::vector<float> &values)
{
    return values;
}

// --- NDVI ---

TEST_CASE("NDVI basic calculation", "[spectral][ndvi]")
{
    // NDVI = (NIR - Red) / (NIR + Red)
    std::vector<float> nir = {0.5f, 0.8f, 0.0f, 0.3f};
    std::vector<float> red = {0.1f, 0.2f, 0.0f, 0.3f};
    std::vector<float> out(4);

    bool ok = SpectralIndices::ndvi(nir.data(), red.data(), out.data(), 4);
    REQUIRE(ok);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.4f / 0.6f, 0.001f)); // (0.5-0.1)/(0.5+0.1)
    REQUIRE_THAT(out[1], Catch::Matchers::WithinAbs(0.6f / 1.0f, 0.001f)); // (0.8-0.2)/(0.8+0.2)
}

TEST_CASE("NDVI handles zero denominator (NIR+Red=0)", "[spectral][ndvi]")
{
    std::vector<float> nir = {0.0f, 0.5f};
    std::vector<float> red = {0.0f, 0.1f};
    std::vector<float> out(2);

    SpectralIndices::ndvi(nir.data(), red.data(), out.data(), 2);
    REQUIRE(std::isnan(out[0])); // 0/0 → NaN
    REQUIRE_FALSE(std::isnan(out[1]));
}

TEST_CASE("NDVI handles negative sentinels and non-finite values without producing legitimate zero", "[spectral][ndvi][nodata]")
{
    std::vector<float> nir = {-9999.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 0.5f};
    std::vector<float> red = {-9999.0f, 0.2f, 0.2f, 0.1f};
    std::vector<float> out(4);

    // #1687: the plain kernel rejects only non-finite operands — a finite
    // operand pair (even an identical raw -9999) has a well-defined
    // normalized difference, and production resolves DECLARED sentinels to
    // NaN before this kernel runs. Non-finite operands are still NaN.
    REQUIRE(SpectralIndices::ndvi(nir.data(), red.data(), out.data(), 4));
    REQUIRE(out[0] == 0.0f);            // identical finite values -> exactly 0
    REQUIRE(std::isnan(out[1]));        // +Inf operand
    REQUIRE(std::isnan(out[2]));        // NaN operand
    REQUIRE_FALSE(std::isnan(out[3]));
    REQUIRE_THAT(out[3], Catch::Matchers::WithinAbs(0.4f / 0.6f, 0.001f));

    // The sentinel-aware overload (the declared-NoData contract) still
    // filters the sentinel exactly instead of computing with it.
    std::vector<float> declared(4);
    REQUIRE(MathUtils::normalizedDifference(nir.data(), red.data(), declared.data(), 4,
                                            -9999.0f, -9999.0f));
    REQUIRE(std::isnan(declared[0]));   // declared input sentinel maps to output NoData (NaN)
    REQUIRE_FALSE(std::isnan(declared[3]));
}

TEST_CASE("NDVI rejects null pointers", "[spectral][ndvi]")
{
    std::vector<float> buf(4);
    REQUIRE_FALSE(SpectralIndices::ndvi(nullptr, buf.data(), buf.data(), 4));
    REQUIRE_FALSE(SpectralIndices::ndvi(buf.data(), nullptr, buf.data(), 4));
    REQUIRE_FALSE(SpectralIndices::ndvi(buf.data(), buf.data(), nullptr, 4));
}

TEST_CASE("NDVI rejects zero size", "[spectral][ndvi]")
{
    std::vector<float> buf(4);
    REQUIRE_FALSE(SpectralIndices::ndvi(buf.data(), buf.data(), buf.data(), 0));
}

// --- EVI ---

TEST_CASE("EVI basic calculation", "[spectral][evi]")
{
    // EVI = 2.5 * (NIR - Red) / (NIR + 6*Red - 7.5*Blue + 1)
    std::vector<float> nir = {0.5f};
    std::vector<float> red = {0.1f};
    std::vector<float> blue = {0.05f};
    std::vector<float> out(1);

    bool ok = SpectralIndices::evi(nir.data(), red.data(), blue.data(), out.data(), 1);
    REQUIRE(ok);
    float expected = 2.5f * (0.5f - 0.1f) / (0.5f + 6.0f * 0.1f - 7.5f * 0.05f + 1.0f);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(expected, 0.001f));
}

TEST_CASE("EVI handles zero denominator", "[spectral][evi]")
{
    // Denominator = NIR + 6*Red - 7.5*Blue + 1. Pixel 0 is the positive
    // control (denominator 1); pixel 1 is exactly zero in float arithmetic:
    // 0.5 + 6*1 - 7.5*1 + 1 = 0.
    std::vector<float> nir = {0.0f, 0.5f};
    std::vector<float> red = {0.0f, 1.0f};
    std::vector<float> blue = {0.0f, 1.0f};
    std::vector<float> out(2);

    SpectralIndices::evi(nir.data(), red.data(), blue.data(), out.data(), 2);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.0f, 0.001f));
    REQUIRE(std::isnan(out[1]));
}

// --- SAVI ---

TEST_CASE("SAVI basic calculation", "[spectral][savi]")
{
    // SAVI = (NIR - Red) / (NIR + Red + L) * (1 + L), L=0.5
    std::vector<float> nir = {0.5f};
    std::vector<float> red = {0.1f};
    std::vector<float> out(1);

    bool ok = SpectralIndices::savi(nir.data(), red.data(), out.data(), 1);
    REQUIRE(ok);
    float L = 0.5f;
    float expected = (0.5f - 0.1f) / (0.5f + 0.1f + L) * (1.0f + L);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(expected, 0.001f));
}

// --- NDWI ---

TEST_CASE("NDWI basic calculation", "[spectral][ndwi]")
{
    // NDWI = (Green - NIR) / (Green + NIR)
    std::vector<float> green = {0.4f};
    std::vector<float> nir = {0.2f};
    std::vector<float> out(1);

    bool ok = SpectralIndices::ndwi(green.data(), nir.data(), out.data(), 1);
    REQUIRE(ok);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.2f / 0.6f, 0.001f));
}

// --- NDBI ---

TEST_CASE("NDBI basic calculation", "[spectral][ndbi]")
{
    // NDBI = (SWIR - NIR) / (SWIR + NIR)
    std::vector<float> swir = {0.3f};
    std::vector<float> nir = {0.5f};
    std::vector<float> out(1);

    bool ok = SpectralIndices::ndbi(swir.data(), nir.data(), out.data(), 1);
    REQUIRE(ok);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(-0.2f / 0.8f, 0.001f));
}

// --- MNDWI ---

TEST_CASE("MNDWI basic calculation", "[spectral][mndwi]")
{
    // MNDWI = (Green - SWIR) / (Green + SWIR)
    std::vector<float> green = {0.4f};
    std::vector<float> swir = {0.1f};
    std::vector<float> out(1);

    bool ok = SpectralIndices::mndwi(green.data(), swir.data(), out.data(), 1);
    REQUIRE(ok);
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.3f / 0.5f, 0.001f));
}

// --- Integration with GdalDatasetWrapper ---

#include "processing/gdal/gdal_dataset_wrapper.h"
#include <QTemporaryDir>
#include <gdal.h>

#include <array>

TEST_CASE("NDVI works with GdalDatasetWrapper band data", "[spectral][ndvi][integration]")
{
    // Deterministic four-band fixture: band 3 is red, band 4 is NIR.
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("ndvi_source.tif"));

    constexpr int w = 2;
    constexpr int h = 1;
    const std::array<double, 6> geoTransform = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
    GdalDatasetWrapper writer;
    QString error;
    REQUIRE(writer.create(path, w, h, 4, GDT_Float32, geoTransform, QString(), &error));
    const std::vector<float> zero = { 0.0f, 0.0f };
    const std::vector<float> redValues = { 0.1f, 0.2f };
    const std::vector<float> nirValues = { 0.5f, 0.2f };
    REQUIRE(writer.writeBandWindow(1, 0, 0, w, h, zero.data()));
    REQUIRE(writer.writeBandWindow(2, 0, 0, w, h, zero.data()));
    REQUIRE(writer.writeBandWindow(3, 0, 0, w, h, redValues.data()));
    REQUIRE(writer.writeBandWindow(4, 0, 0, w, h, nirValues.data()));
    REQUIRE(writer.closeWithError(&error));

    GdalDatasetWrapper ds;
    REQUIRE(ds.open(path));
    REQUIRE(ds.width() == w);
    REQUIRE(ds.height() == h);
    REQUIRE(ds.bandCount() == 4);

    constexpr int n = w * h;
    std::vector<float> red(n), nir(n), out(n);
    REQUIRE(ds.readBandData(3, red.data(), w, h));
    REQUIRE(ds.readBandData(4, nir.data(), w, h));
    REQUIRE(red == redValues);
    REQUIRE(nir == nirValues);

    REQUIRE(SpectralIndices::ndvi(nir.data(), red.data(), out.data(), n));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(2.0 / 3.0, 0.001));
    REQUIRE_THAT(out[1], Catch::Matchers::WithinAbs(0.0, 0.001));
}

// --- Foundation 5.0 (Milestone B2) index families ---------------------------
// Every expectation is hand-derived from the formula in the header comment.

TEST_CASE("GNDVI is the NIR/Green normalized difference", "[spectral][gndvi]")
{
    std::vector<float> nir = {0.6f, 0.2f};
    std::vector<float> green = {0.2f, 0.6f};
    std::vector<float> out(2);
    REQUIRE(SpectralIndices::gndvi(nir.data(), green.data(), out.data(), 2));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.5f, 0.001f));
    REQUIRE_THAT(out[1], Catch::Matchers::WithinAbs(-0.5f, 0.001f));
}

TEST_CASE("NDMI is the NIR/SWIR1 normalized difference", "[spectral][ndmi]")
{
    std::vector<float> nir = {0.5f};
    std::vector<float> swir = {0.3f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::ndmi(nir.data(), swir.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.25f, 0.001f)); // 0.2/0.8
}

TEST_CASE("ARVI substitutes RB = 2Red - Blue", "[spectral][arvi]")
{
    // nir=0.5, red=0.2, blue=0.1: RB = 0.3 → (0.5-0.3)/(0.5+0.3) = 0.25.
    std::vector<float> nir = {0.5f};
    std::vector<float> red = {0.2f};
    std::vector<float> blue = {0.1f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::arvi(nir.data(), red.data(), blue.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.25f, 0.001f));

    // NaN in any participating band → NaN.
    blue[0] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(SpectralIndices::arvi(nir.data(), red.data(), blue.data(), out.data(), 1));
    REQUIRE(std::isnan(out[0]));
}

TEST_CASE("MSAVI closed form and DN-scale regime", "[spectral][msavi]")
{
    // nir=0.5, red=0.1: (2·0.5+1)^2 − 8·0.4 = 4 − 3.2 = 0.8 → (2 − √0.8)/2.
    std::vector<float> nir = {0.5f};
    std::vector<float> red = {0.1f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::msavi(nir.data(), red.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs((2.0f - std::sqrt(0.8f)) / 2.0f, 0.001f));

    // DN-scale input (max |v| > 5) falls back to the ÷10000 heuristic and
    // must land on the same [0,1] value as its unit-reflectance twin.
    std::vector<float> nirDn = {5000.0f};
    std::vector<float> redDn = {1000.0f};
    REQUIRE(SpectralIndices::msavi(nirDn.data(), redDn.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs((2.0f - std::sqrt(0.8f)) / 2.0f, 0.001f));
}

TEST_CASE("EVI2 follows the EVI constant-regime rules", "[spectral][evi2]")
{
    // Unit reflectance: 2.5·0.4 / (0.5 + 0.24 + 1) = 1.0/1.74.
    std::vector<float> nir = {0.5f};
    std::vector<float> red = {0.1f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::evi2(nir.data(), red.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(2.5f * 0.4f / 1.74f, 0.001f));

    // DN scale: the additive constant scales to 10000, factors stay.
    std::vector<float> nirDn = {5000.0f};
    std::vector<float> redDn = {1000.0f};
    REQUIRE(SpectralIndices::evi2(nirDn.data(), redDn.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(2.5f * 4000.0f / (5000.0f + 2400.0f + 10000.0f), 0.001f));
}

TEST_CASE("BAI grows as bands approach the burn anchors", "[spectral][bai]")
{
    // red=0.2, nir=0.16: denom = (−0.1)² + (−0.1)² = 0.02 → BAI = 50.
    std::vector<float> red = {0.2f};
    std::vector<float> nir = {0.16f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::bai(red.data(), nir.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(50.0f, 0.01f));

    // Exactly at both anchors: 1/0 → NaN by the safeDiv contract.
    std::vector<float> redA = {0.1f};
    std::vector<float> nirA = {0.06f};
    REQUIRE(SpectralIndices::bai(redA.data(), nirA.data(), out.data(), 1));
    REQUIRE(std::isnan(out[0]));
}

TEST_CASE("UI is the SWIR2/NIR normalized difference", "[spectral][ui]")
{
    std::vector<float> swir2 = {0.4f};
    std::vector<float> nir = {0.2f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::ui(swir2.data(), nir.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(0.2f / 0.6f, 0.001f));
}

TEST_CASE("BUI composes NDBI − NDVI", "[spectral][bui]")
{
    // swir=0.3, nir=0.4, red=0.1: NDBI = −0.1/0.7, NDVI = 0.3/0.5
    // → BUI = −0.142857 − 0.6 = −0.742857.
    std::vector<float> swir = {0.3f};
    std::vector<float> nir = {0.4f};
    std::vector<float> red = {0.1f};
    std::vector<float> out(1);
    REQUIRE(SpectralIndices::bui(swir.data(), nir.data(), red.data(), out.data(), 1));
    REQUIRE_THAT(out[0], Catch::Matchers::WithinAbs(-0.1f / 0.7f - 0.6f, 0.001f));

    // NaN in any participating band → NaN.
    red[0] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(SpectralIndices::bui(swir.data(), nir.data(), red.data(), out.data(), 1));
    REQUIRE(std::isnan(out[0]));
}

// ─── D13 · exp_spectral::SpectralIndices seam ─────────────────────────────
// Independent truths: vegetation endmember reflectances (NIR 0.60, Red 0.10,
// Blue 0.05, Green 0.30, SWIR 0.10) pushed through hand-computed formulas.
#include <cmath>
#include <limits>

#include "processing/algorithms/spectral_indices.h"

namespace
{
constexpr float kNoData = -9999.0f;
}

TEST_CASE("D13 indices vegetation analytical truths", "[spectral][indices][d13]")
{
    const float nir = 0.60f, red = 0.10f, blue = 0.05f;
    float ndviVal = 0.0f, eviVal = 0.0f, saviVal = 0.0f, evi2Val = 0.0f;
    float green = 0.30f, swir = 0.10f;
    float mndwiVal = 0.0f, ndbiVal = 0.0f;

    REQUIRE(exp_spectral::SpectralIndices::ndvi(&nir, &red, &ndviVal, 1));
    REQUIRE(exp_spectral::SpectralIndices::evi(&nir, &red, &blue, &eviVal, 1, true));
    REQUIRE(exp_spectral::SpectralIndices::savi(&nir, &red, &saviVal, 1, 0.5f, true));
    REQUIRE(exp_spectral::SpectralIndices::evi2(&nir, &red, &evi2Val, 1, true));
    REQUIRE(exp_spectral::SpectralIndices::mndwi(&green, &swir, &mndwiVal, 1));
    REQUIRE(exp_spectral::SpectralIndices::ndbi(&swir, &nir, &ndbiVal, 1));

    // (0.6-0.1)/(0.6+0.1) = 5/7
    REQUIRE_THAT(ndviVal, Catch::Matchers::WithinRel(0.71428571f, 1e-6f));
    // 2.5·0.5/(0.6+0.6-0.375+1) = 1.25/1.825 = 50/73
    REQUIRE_THAT(eviVal, Catch::Matchers::WithinRel(0.68493151f, 1e-6f));
    // (0.5/1.2)·1.5 = 0.625
    REQUIRE_THAT(saviVal, Catch::Matchers::WithinRel(0.62500000f, 1e-6f));
    // 2.5·0.5/(0.6+0.24+1) = 1.25/1.84
    REQUIRE_THAT(evi2Val, Catch::Matchers::WithinRel(0.67934783f, 1e-6f));
    // (0.3-0.1)/(0.3+0.1) = 0.5
    REQUIRE_THAT(mndwiVal, Catch::Matchers::WithinRel(0.5f, 1e-6f));
    // (0.1-0.6)/(0.1+0.6) = -5/7
    REQUIRE_THAT(ndbiVal, Catch::Matchers::WithinRel(-0.71428571f, 1e-6f));
}

TEST_CASE("D13 indices zero-division yields NaN, never Inf", "[spectral][indices][d13]")
{
    const float zero = 0.0f, nir = 0.6f;
    float out = 7.0f;
    REQUIRE(exp_spectral::SpectralIndices::ndvi(&zero, &zero, &out, 1));
    REQUIRE(std::isnan(out));

    REQUIRE(exp_spectral::SpectralIndices::mndwi(&zero, &zero, &out, 1));
    REQUIRE(std::isnan(out));
    REQUIRE(exp_spectral::SpectralIndices::ndbi(&zero, &zero, &out, 1));
    REQUIRE(std::isnan(out));

    // Unphysical negative reflectance stays finite (no Inf escape).
    const float red = -0.1f;
    REQUIRE(exp_spectral::SpectralIndices::ndvi(&nir, &red, &out, 1));
    REQUIRE(std::isfinite(out));
}

TEST_CASE("D13 indices scale guard and NoData sentinel", "[spectral][indices][d13]")
{
    // Integer-scaled reflectance (×10⁴): EVI with isScaled=false must match
    // the unit-reflectance EVI of the divided values exactly.
    const float dnNir = 6000.0f, dnRed = 1000.0f, dnBlue = 500.0f;
    const float nir = 0.60f, red = 0.10f, blue = 0.05f;
    float eviDn = 0.0f, eviUnit = 0.0f;
    REQUIRE(exp_spectral::SpectralIndices::evi(&dnNir, &dnRed, &dnBlue, &eviDn, 1, false));
    REQUIRE(exp_spectral::SpectralIndices::evi(&nir, &red, &blue, &eviUnit, 1, true));
    REQUIRE_THAT(eviDn, Catch::Matchers::WithinRel(eviUnit, 1e-5f));

    float saviDn = 0.0f, saviUnit = 0.0f;
    REQUIRE(exp_spectral::SpectralIndices::savi(&dnNir, &dnRed, &saviDn, 1, 0.5f, false));
    REQUIRE(exp_spectral::SpectralIndices::savi(&nir, &red, &saviUnit, 1, 0.5f, true));
    REQUIRE_THAT(saviDn, Catch::Matchers::WithinRel(saviUnit, 1e-5f));

    // NoData passes through untouched (sentinel sits at index 0 of the NIR
    // band; count 1 reads exactly that element).
    float out = 0.0f;
    const float dnNoData = -9999.0f;
    const float blueOk = 500.0f;
    REQUIRE(exp_spectral::SpectralIndices::evi(&dnNoData, &dnNir, &blueOk, &out, 1, false));
    REQUIRE(out == kNoData);
}
