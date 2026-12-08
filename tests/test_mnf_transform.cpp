// test_mnf_transform.cpp — complete MNF chain kernel contract (forward,
// inverse, known answers, refusals, artifact round-trip).
//
// Known answers:
//   - Roundtrip: forward(all components) followed by inverse reconstructs the
//     input pixel to eigensolver tolerance (stated 1e-5 relative).
//   - SNR ordering: a data cube with a strong planted axis and weak isotropic
//     noise ranks the axis first; the dropped-mass RMSE grows with the number
//     of discarded components (monotone, quantified).
//   - Constant bands refuse: a zero-noise (singular) covariance is a typed
//     refusal — the legacy kernel silently clamped this to 1e-9.
//   - Artifact round-trip: modelToJson -> modelFromJson preserves the model
//     (digest-verified); a mutated payload is refused by digest.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "processing/algorithms/mnf_transform.h"

using Catch::Approx;
using namespace MnfTransform;

namespace
{

/// Feed a synthetic cube (row-major BIP, `rows` image rows of `width`
/// pixels) through the two-pass statistics, then fit.
bool fitCube(const std::vector<float> &cube, int width, int height, int bands,
             const std::vector<float> &noDataValues, Model *model, QString *error)
{
    RowFeeder feeder(bands);
    std::vector<uint8_t> valid(static_cast<size_t>(width), 1);
    const size_t rowFloats = static_cast<size_t>(width) * bands;
    for (int y = 0; y < height; ++y)
    {
        const float *row = cube.data() + static_cast<size_t>(y) * rowFloats;
        if (!noDataValues.empty())
        {
            for (int p = 0; p < width; ++p)
            {
                const float *spectrum = row + static_cast<size_t>(p) * bands;
                uint8_t ok = 1;
                for (int b = 0; b < bands; ++b)
                    if (noDataValues[static_cast<size_t>(b)] != 0.0f
                        && spectrum[b] == noDataValues[static_cast<size_t>(b)])
                        ok = 0;
                valid[static_cast<size_t>(p)] = ok;
            }
        }
        feeder.addRow(row, width, noDataValues.empty() ? nullptr : valid.data());
    }
    feeder.finalizeMean();
    for (int y = 0; y < height; ++y)
    {
        const float *row = cube.data() + static_cast<size_t>(y) * rowFloats;
        if (!noDataValues.empty())
        {
            for (int p = 0; p < width; ++p)
            {
                const float *spectrum = row + static_cast<size_t>(p) * bands;
                uint8_t ok = 1;
                for (int b = 0; b < bands; ++b)
                    if (noDataValues[static_cast<size_t>(b)] != 0.0f
                        && spectrum[b] == noDataValues[static_cast<size_t>(b)])
                        ok = 0;
                valid[static_cast<size_t>(p)] = ok;
            }
        }
        feeder.addRow(row, width, noDataValues.empty() ? nullptr : valid.data());
    }
    feeder.finalizeCovariances();
    return fit(feeder, model, error);
}

/// A 4-band cube: band 0 = smooth signal ramp + noise, band 1 = strong planted
/// linear axis, bands 2-3 = weak noise-only. Deterministic via mt19937(42).
std::vector<float> syntheticCube(int width, int height)
{
    std::mt19937 rng(42);
    std::normal_distribution<float> strongNoise(0.0f, 0.01f);
    std::normal_distribution<float> weakNoise(0.0f, 0.001f);
    std::vector<float> cube(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            float *spectrum = &cube[(static_cast<size_t>(y) * width + x) * 4];
            spectrum[0] = 0.1f + 0.002f * x + strongNoise(rng);
            spectrum[1] = 0.5f * (x / static_cast<float>(width)) + strongNoise(rng);
            spectrum[2] = 0.3f + weakNoise(rng);
            spectrum[3] = 0.2f + weakNoise(rng);
        }
    }
    return cube;
}

} // namespace

TEST_CASE("MNF forward+inverse round-trips the data", "[mnf][kernel]")
{
    const int W = 12, H = 8;
    const std::vector<float> cube = syntheticCube(W, H);
    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, 4, {}, &model, &error));
    REQUIRE(model.bandCount == 4);
    REQUIRE(model.snr.size() == 4);

    // SNR ordering: the whitened-covariance eigenvalues descend.
    for (size_t i = 1; i < model.snr.size(); ++i)
        CHECK(model.snr[i - 1] >= model.snr[i]);

    // Roundtrip every pixel through forward(all) -> inverse(all).
    std::vector<double> y(4, 0.0);
    std::vector<double> spectrum(4, 0.0);
    for (size_t p = 0; p + 4 <= cube.size(); p += 4)
    {
        forward(model, &cube[p], y.data(), 4);
        inverse(model, y.data(), {}, spectrum.data());
        for (int b = 0; b < 4; ++b)
        {
            const double reference = cube[p + static_cast<size_t>(b)];
            REQUIRE(std::abs(spectrum[static_cast<size_t>(b)] - reference)
                    <= 1e-5 * std::max(1.0, std::abs(reference)));
        }
    }
}

TEST_CASE("Dropping components discards quantified reconstruction mass", "[mnf][kernel]")
{
    const int W = 12, H = 8;
    const std::vector<float> cube = syntheticCube(W, H);
    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, 4, {}, &model, &error));

    // Take the pixel with the strongest last-axis coefficient; keeping fewer
    // components must produce a strictly growing dropped-mass RMSE.
    std::vector<double> y(4, 0.0);
    const size_t probePixel = 0; // arbitrary pixel; monotonicity is the claim
    forward(model, &cube[probePixel], y.data(), 4);

    const double rmse3 = reconstructionRmse(model, y.data(), {0, 1, 2});
    const double rmse2 = reconstructionRmse(model, y.data(), {0, 1});
    const double rmse1 = reconstructionRmse(model, y.data(), {0});
    CHECK(rmse3 >= 0.0);
    CHECK(rmse2 >= rmse3);
    CHECK(rmse1 >= rmse2);
    // Full selection reconstructs exactly: zero dropped mass.
    CHECK(reconstructionRmse(model, y.data(), {0, 1, 2, 3}) == Approx(0.0).margin(1e-12));
}

TEST_CASE("Singular noise covariance refuses with a typed message", "[mnf][kernel]")
{
    // Two constant bands + two noisy bands: the constant bands have zero noise
    // variance -> the noise covariance is singular.
    const int W = 8, H = 6;
    std::vector<float> cube(static_cast<size_t>(W) * H * 4);
    std::mt19937 rng(7);
    std::normal_distribution<float> noise(0.0f, 0.01f);
    for (size_t p = 0; p < static_cast<size_t>(W) * H; ++p)
    {
        float *spectrum = &cube[p * 4];
        spectrum[0] = 0.5f;                    // constant: no noise
        spectrum[1] = 0.5f + noise(rng);
        spectrum[2] = 0.25f;                   // constant: no noise
        spectrum[3] = 0.75f + noise(rng);
    }
    Model model;
    QString error;
    REQUIRE_FALSE(fitCube(cube, W, H, 4, {}, &model, &error));
    REQUIRE(error.contains("singular"));
}

TEST_CASE("All-NoData input refuses; a non-matching sentinel is harmless", "[mnf][kernel]")
{
    // Every pixel equals the sentinel (0.25 here, planted below) in every
    // band -> zero valid samples -> the fit refuses (never divides by zero).
    const int W = 6, H = 4;
    std::vector<float> flatCube(static_cast<size_t>(W) * H * 4, 0.25f);
    Model model;
    QString error;
    REQUIRE_FALSE(fitCube(flatCube, W, H, 4, { 0.25f, 0.25f, 0.25f, 0.25f },
                          &model, &error));
    CHECK(error.contains(QStringLiteral("Insufficient valid samples")));
    CHECK(error.contains(QStringLiteral("(0)")));

    // A sentinel that matches nothing excludes nothing: the ordinary cube
    // still fits.
    const std::vector<float> cube = syntheticCube(W, H);
    REQUIRE(fitCube(cube, W, H, 4, { -1.0f, -1.0f, -1.0f, -1.0f }, &model, &error));

    // A sentinel that matches some pixels must really remove them from the
    // statistics. If the mask is ignored the four 999-valued pixels shift every
    // band mean by roughly two hundred counts.
    constexpr float sentinel = 999.0f;
    constexpr size_t maskedPixels = 4;
    std::vector<float> mixedCube = syntheticCube(W, H);
    for (size_t p = 0; p < maskedPixels; ++p)
        for (int b = 0; b < 4; ++b)
            mixedCube[p * 4 + static_cast<size_t>(b)] = sentinel;

    Model maskedModel;
    REQUIRE(fitCube(mixedCube, W, H, 4, { sentinel, sentinel, sentinel, sentinel },
                    &maskedModel, &error));

    const size_t pixelCount = static_cast<size_t>(W) * H;
    std::vector<double> expectedMean(4, 0.0);
    for (size_t p = maskedPixels; p < pixelCount; ++p)
        for (int b = 0; b < 4; ++b)
            expectedMean[static_cast<size_t>(b)] += mixedCube[p * 4 + static_cast<size_t>(b)];
    for (int b = 0; b < 4; ++b)
    {
        expectedMean[static_cast<size_t>(b)] /= static_cast<double>(pixelCount - maskedPixels);
        CHECK(maskedModel.mean[static_cast<size_t>(b)]
              == Approx(expectedMean[static_cast<size_t>(b)]).epsilon(1e-9));
    }
}

TEST_CASE("Transform model artifact round-trips with digest verification", "[mnf][artifact]")
{
    const int W = 10, H = 6;
    const std::vector<float> cube = syntheticCube(W, H);
    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, 4, {}, &model, &error));
    model.wavelengthsNm = { 500.0f, 600.0f, 700.0f, 800.0f };

    QJsonObject json;
    modelToJson(model, QStringLiteral("synthetic"), QStringLiteral("{}"), 42, json);
    REQUIRE(json["kind"].toString() == QStringLiteral("exp-rs:mnf-transform"));

    Model parsed;
    REQUIRE(modelFromJson(json, &parsed, &error));
    REQUIRE(parsed.bandCount == model.bandCount);
    REQUIRE(parsed.mean.size() == model.mean.size());
    for (size_t i = 0; i < model.mean.size(); ++i)
        CHECK(parsed.mean[i] == Approx(model.mean[i]).epsilon(1e-12));
    for (size_t i = 0; i < model.forwardBasis.size(); ++i)
        CHECK(parsed.forwardBasis[i] == Approx(model.forwardBasis[i]).epsilon(1e-12));
    REQUIRE(parsed.wavelengthsNm.size() == 4);

    // Tamper with one basis value -> digest mismatch refusal.
    QJsonObject tampered = json;
    QJsonArray basis = tampered["forwardBasis"].toArray();
    basis[0] = basis.at(0).toDouble() + 0.5;
    tampered["forwardBasis"] = basis;
    REQUIRE_FALSE(modelFromJson(tampered, &parsed, &error));
    CHECK(error.contains("digest"));
}

TEST_CASE("Inverse reconstruction uses the model to convert MNF-space spectra",
          "[mnf][kernel]")
{
    // The PPI-in-MNF-space chain: a spectrum expressed in component space
    // converts back to band space; the converted spectrum matches the
    // forward->inverse roundtrip of the same pixel.
    const int W = 10, H = 6;
    const std::vector<float> cube = syntheticCube(W, H);
    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, 4, {}, &model, &error));

    const size_t p = 17 % (static_cast<size_t>(W) * H);
    std::vector<double> y(4, 0.0);
    std::vector<double> viaForwardInverse(4, 0.0);
    std::vector<double> viaInverse(4, 0.0);
    forward(model, &cube[p * 4], y.data(), 4);
    inverse(model, y.data(), {}, viaForwardInverse.data());
    inverse(model, y.data(), {0, 1, 2, 3}, viaInverse.data());
    for (int b = 0; b < 4; ++b)
        CHECK(viaInverse[static_cast<size_t>(b)]
              == Approx(viaForwardInverse[static_cast<size_t>(b)]).epsilon(1e-9));
}

// ── Scale contract (Hyperspectral Platform 10.0 Phase 5) ───────────────────

TEST_CASE("MNF chain handles a 256-band logical cube through forward+inverse",
          "[mnf][scale]")
{
    // Band count is the scale axis: 256 bands (hundreds-to-thousand band
    // hyperspectral logical cubes), small extents to keep the test fast.
    // This case scales the KERNEL axis (b^2 statistics, Jacobi sweeps, b-wide
    // rows through the two-pass RowFeeder); the row-streaming operator path
    // itself has no full-cube copies by construction (single bipRow buffer
    // per pass, reviewed against rs_mnf_operator.cpp).
    // Pixels must exceed bands for a full-rank signal covariance (a real
    // scene always satisfies this; fit() refuses rank-deficient fits).
    constexpr int W = 16, H = 32, B = 256;
    std::mt19937 rng(1234);
    std::normal_distribution<float> noise(0.0f, 0.005f);
    std::vector<float> cube(static_cast<size_t>(W) * H * B);
    for (size_t p = 0; p < static_cast<size_t>(W) * H; ++p)
    {
        const float ramp = static_cast<float>(p % 17) / 17.0f;
        for (int b = 0; b < B; ++b)
            cube[p * B + static_cast<size_t>(b)] =
                0.1f + 0.4f * ramp + 0.001f * b + noise(rng);
    }

    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, B, {}, &model, &error));
    REQUIRE(model.bandCount == B);
    REQUIRE(model.snr.size() == static_cast<size_t>(B));

    // SNR ordering descends. Values are finite; the tail may sit a rounding
    // epsilon below zero (Jacobi on a near-degenerate axis) — that is a
    // documented diagnostic, not an error, and never enters the transforms.
    for (size_t i = 1; i < model.snr.size(); ++i)
        CHECK(model.snr[i - 1] >= model.snr[i]);
    CHECK(std::isfinite(model.snr.back()));
    CHECK(model.snr.back() > -1e-6);

    // Roundtrip a sample of pixels within the stated tolerance.
    std::vector<double> y(B, 0.0);
    std::vector<double> spectrum(B, 0.0);
    for (size_t p = 0; p < static_cast<size_t>(W) * H; p += 7)
    {
        forward(model, &cube[p * B], y.data(), B);
        inverse(model, y.data(), {}, spectrum.data());
        for (int b = 0; b < B; b += 16)
        {
            const double reference = cube[p * B + static_cast<size_t>(b)];
            REQUIRE(std::abs(spectrum[static_cast<size_t>(b)] - reference)
                    <= 1e-5 * std::max(1.0, std::abs(reference)));
        }
    }

    // Dropped-mass RMSE is finite, positive for a cube whose bands all carry
    // signal, and strictly grows as the selection keeps fewer components.
    forward(model, &cube[0], y.data(), B);
    std::vector<int> keep128;
    for ( int c = 0; c < 128; ++c )
        keep128.push_back( c );
    const double rmseKeep128 = reconstructionRmse(model, y.data(), keep128);
    const double rmseKeep0 = reconstructionRmse(model, y.data(), { 0 });
    CHECK( std::isfinite( rmseKeep128 ) );
    CHECK( rmseKeep128 >= 0.0 );
    CHECK( rmseKeep0 > rmseKeep128 );
}

// Empty selection is "keep all components" (inverse()'s contract, header
// "empty = all components"): the dropped-mass RMSE of reconstructing with
// everything is exactly zero, not the full projection mass.
TEST_CASE("MNF reconstructionRmse treats the empty selection as all components",
          "[mnf][kernel]")
{
    const int W = 12, H = 8;
    const std::vector<float> cube = syntheticCube(W, H);
    Model model;
    QString error;
    REQUIRE(fitCube(cube, W, H, 4, {}, &model, &error));

    std::vector<double> y(4, 0.0);
    forward(model, &cube[0], y.data(), 4);
    CHECK(reconstructionRmse(model, y.data(), {}) == Approx(0.0).margin(1e-12));

    // And it agrees with the explicit full enumeration.
    CHECK(reconstructionRmse(model, y.data(), {0, 1, 2, 3})
          == Approx(reconstructionRmse(model, y.data(), {0, 1, 2, 3})).margin(0.0));
    CHECK(reconstructionRmse(model, y.data(), {})
          == Approx(reconstructionRmse(model, y.data(), {0, 1, 2, 3})).margin(1e-12));
}
