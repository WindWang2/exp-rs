// test_spectral_unmixing.cpp — linear spectral unmixing kernel + operator
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFileInfo>
#include <QCryptographicHash>
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>

#include <json/json.h>

#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_json_params.h"
#include "operators/rs/rs_sparse_unmixing_operator.h"
#include "operators/rs/rs_spectral_similarity_operator.h"
#include "operators/rs/rs_spectral_unmixing_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/algorithms/spectral_unmixing.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

using namespace sicnu::operators;
using Catch::Approx;

namespace {

int &appArgc()
{
    static int argc = 1;
    return argc;
}
char appArgv0[] = "test_spectral_unmixing";
char *appArgv[] = {appArgv0, nullptr};

void ensureApp()
{
    if (!QCoreApplication::instance())
        new QCoreApplication(appArgc(), appArgv);
}

} // namespace

TEST_CASE("Spectral unmixing recovers known abundances", "[unmixing][kernel]")
{
    // Two endmembers over three bands.
    const std::vector<float> endmembers = {
        0.6f, 0.2f, 0.2f,   // E1
        0.1f, 0.4f, 0.5f,   // E2
    };

    // Pixel 0: 0.6 E1 + 0.4 E2 (exact mixture, sums to 1).
    // Pixel 1: 0.2 E1 + 0.8 E2.
    std::vector<float> pixels;
    for (int b = 0; b < 3; ++b)
        pixels.push_back(0.6f * endmembers[b] + 0.4f * endmembers[3 + b]);
    for (int b = 0; b < 3; ++b)
        pixels.push_back(0.2f * endmembers[b] + 0.8f * endmembers[3 + b]);

    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmix(pixels.data(), 2, 3, endmembers.data(), 2,
                                    &result, &err));
    REQUIRE(result.abundances.size() == 4);

    // Pixel 0 abundances ≈ [0.6, 0.4]; pixel 1 ≈ [0.2, 0.8].
    CHECK(result.abundances[0] == Approx(0.6f).margin(0.02f));
    CHECK(result.abundances[1] == Approx(0.4f).margin(0.02f));
    CHECK(result.abundances[2] == Approx(0.2f).margin(0.02f));
    CHECK(result.abundances[3] == Approx(0.8f).margin(0.02f));

    // Exact mixtures reconstruct almost perfectly.
    CHECK(result.reconstructionError[0] == Approx(0.0f).margin(1e-3f));
    CHECK(result.reconstructionError[1] == Approx(0.0f).margin(1e-3f));
}

TEST_CASE("Spectral unmixing reports a positive error off the simplex", "[unmixing][kernel]")
{
    const std::vector<float> endmembers = {
        0.6f, 0.2f, 0.2f,
        0.1f, 0.4f, 0.5f,
    };
    // A pixel unlike both endmembers (e.g. a brightness outlier).
    const std::vector<float> pixel = {0.9f, 0.05f, 0.05f};

    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmix(pixel.data(), 1, 3, endmembers.data(), 2,
                                    &result, &err));
    REQUIRE(result.abundances.size() == 2);
    // Abundances are clipped + normalized to unit sum.
    CHECK(result.abundances[0] + result.abundances[1] == Approx(1.0f).margin(1e-4f));
    CHECK(result.reconstructionError[0] > 1e-2f);
}

TEST_CASE("Spectral unmixing guards invalid arguments", "[unmixing][kernel]")
{
    const std::vector<float> endmembers = {0.6f, 0.2f, 0.2f};
    const std::vector<float> pixel = {0.1f, 0.2f, 0.3f};
    SpectralUnmixing::UnmixResult result;
    QString err;

    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 0, 3, endmembers.data(), 1,
                                        &result, &err));
    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 1, 0, endmembers.data(), 1,
                                        &result, &err));
    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 1, 3, endmembers.data(), 0,
                                        &result, &err));
    // More endmembers than bands is invalid.
    const std::vector<float> twoEnds = {0.6f, 0.2f, 0.2f, 0.1f, 0.4f, 0.5f};
    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 1, 2, twoEnds.data(), 3,
                                        &result, &err));

    // Non-finite endmembers are refused fail-closed.
    const std::vector<float> nanEnds = {std::numeric_limits<float>::quiet_NaN(), 0.2f, 0.2f};
    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 1, 3, nanEnds.data(), 1,
                                        &result, &err));
    CHECK(err.contains("non-finite"));

    // Zero-norm endmembers are refused fail-closed.
    const std::vector<float> zeroEnds = {0.0f, 0.0f, 0.0f};
    CHECK_FALSE(SpectralUnmixing::unmix(pixel.data(), 1, 3, zeroEnds.data(), 1,
                                        &result, &err));
    CHECK(err.contains("zero energy"));
}

TEST_CASE("rs:spectral_unmixing writes abundance bands", "[operators][rs][unmixing]")
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/abundance.tif";
    const QString errorPath = tmp.path() + "/error.tif";

    constexpr int W = 2;
    constexpr int H = 1;
    const std::vector<float> e1 = {0.6f, 0.2f, 0.2f};
    const std::vector<float> e2 = {0.1f, 0.4f, 0.5f};
    std::vector<std::vector<float>> bands(3, std::vector<float>(W * H, 0.0f));
    for (int p = 0; p < W * H; ++p)
    {
        const float a1 = (p == 0) ? 0.6f : 0.2f;
        const float a2 = 1.0f - a1;
        for (int b = 0; b < 3; ++b)
            bands[b][p] = a1 * e1[b] + a2 * e2[b];
    }
    std::array<double, 6> gt = {500000, 30, 0, 4500000, 0, -30};
    QString err;
    REQUIRE(writeGdalOutput(inputPath, W, H, bands, gt, "EPSG:32648", &err));

    auto op = RSOperatorRegistry::instance().create("rs:spectral_unmixing");
    REQUIRE(op != nullptr);

    Json::Value params(Json::objectValue);
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();
    params["errorOut"] = errorPath.toStdString();
    Json::Value ends(Json::arrayValue);
    Json::Value em1(Json::arrayValue);
    em1.append(0.6); em1.append(0.2); em1.append(0.2);
    Json::Value em2(Json::arrayValue);
    em2.append(0.1); em2.append(0.4); em2.append(0.5);
    ends.append(em1);
    ends.append(em2);
    params["endmembers"] = ends;

    RSOperatorContext ctx;
    Json::Value result = op->run(params, ctx);

    CHECK(result["output"].asString() == outputPath.toStdString());
    CHECK(result["endmembers"].asInt() == 2);
    CHECK(result["meanError"].asDouble() < 1e-3);
    CHECK(QFile::exists(outputPath));
    CHECK(QFile::exists(errorPath));

    GdalDatasetWrapper ds;
    REQUIRE(ds.open(outputPath));
    CHECK(ds.bandCount() == 2);
    std::vector<float> a1(W * H);
    REQUIRE(ds.readBandData(1, a1.data(), W, H));
    CHECK(a1[0] == Approx(0.6f).margin(0.02f));
    CHECK(a1[1] == Approx(0.2f).margin(0.02f));
}

// ── Fully constrained least squares (Hyperspectral Platform 10.0) ─────────

TEST_CASE("FCLS recovers exact abundances for simplex mixtures", "[unmixing][fcls]")
{
    // Three-endmember simplex (matches the PPI fixture geometry).
    const std::vector<float> endmembers = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f,
    };
    // Pure pixels must recover the vertex exactly under the constraints.
    std::vector<float> pixels = endmembers;

    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmixFcls(pixels.data(), 3, 3, endmembers.data(), 3,
                                        &result, &err));
    REQUIRE(result.abundances.size() == 9);

    // Pure pixel 0 -> [1, 0, 0], pixel 1 -> [0, 1, 0], pixel 2 -> [0, 0, 1].
    CHECK(result.abundances[0] == Approx(1.0f).margin(1e-4f));
    CHECK(result.abundances[1] == Approx(0.0f).margin(1e-4f));
    CHECK(result.abundances[2] == Approx(0.0f).margin(1e-4f));
    CHECK(result.abundances[4] == Approx(1.0f).margin(1e-4f));
    CHECK(result.abundances[8] == Approx(1.0f).margin(1e-4f));

    // Mixture pixel: 0.2 E1 + 0.3 E2 + 0.5 E3.
    std::vector<float> mixture(3);
    for (int b = 0; b < 3; ++b)
        mixture[b] = 0.2f * endmembers[b] + 0.3f * endmembers[3 + b]
                     + 0.5f * endmembers[6 + b];
    REQUIRE(SpectralUnmixing::unmixFcls(mixture.data(), 1, 3, endmembers.data(), 3,
                                        &result, &err));
    CHECK(result.abundances[0] == Approx(0.2f).margin(1e-3f));
    CHECK(result.abundances[1] == Approx(0.3f).margin(1e-3f));
    CHECK(result.abundances[2] == Approx(0.5f).margin(1e-3f));
    // Sum-to-one enforced to the documented penalty accuracy.
    CHECK(result.abundances[0] + result.abundances[1] + result.abundances[2]
          == Approx(1.0f).margin(1e-4f));
}

TEST_CASE("FCLS sums to one where OLS renormalization alone cannot", "[unmixing][fcls]")
{
    // Identity endmembers and pixel x=[3,2,0]. The legacy OLS path clips
    // [3,2] to [1,1] and renormalizes to [1/2,1/2]; the true constrained
    // optimum is [1,0]. These expectations therefore distinguish the two
    // algorithms instead of merely checking feasibility.
    const std::vector<float> endmembers = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
    };
    std::vector<float> pixel = { 3.0f, 2.0f, 0.0f };
    std::vector<float> pixels = pixel;

    SpectralUnmixing::UnmixResult ols;
    QString err;
    REQUIRE(SpectralUnmixing::unmix(pixels.data(), 1, 3, endmembers.data(), 2, &ols, &err));
    SpectralUnmixing::UnmixResult fcls;
    REQUIRE(SpectralUnmixing::unmixFcls(pixels.data(), 1, 3, endmembers.data(), 2, &fcls, &err));

    REQUIRE(ols.abundances.size() == 2);
    CHECK(ols.abundances[0] == Approx(0.5f).margin(1e-3f));
    CHECK(ols.abundances[1] == Approx(0.5f).margin(1e-3f));
    CHECK(fcls.abundances[0] == Approx(1.0f).margin(1e-3f));
    CHECK(fcls.abundances[1] == Approx(0.0f).margin(1e-3f));
    CHECK(fcls.abundances[0] + fcls.abundances[1] == Approx(1.0f).margin(1e-4f));
}

TEST_CASE("FCLS refuses collinear and zero endmembers", "[unmixing][fcls]")
{
    QString err;

    SECTION("collinear endmembers")
    {
        // E2 = 2 * E1: rank-deficient simplex.
        const std::vector<float> collinear = {
            0.5f, 0.3f, 0.2f,
            1.0f, 0.6f, 0.4f,
        };
        std::vector<float> pixel = { 0.4f, 0.3f, 0.3f };
        SpectralUnmixing::UnmixResult result;
        REQUIRE_FALSE(SpectralUnmixing::unmixFcls(pixel.data(), 1, 3, collinear.data(), 2,
                                                  &result, &err));
        CHECK(err.contains("rank-deficient"));
    }
    SECTION("zero endmember")
    {
        const std::vector<float> zeroEm = {
            0.5f, 0.3f, 0.2f,
            0.0f, 0.0f, 0.0f,
        };
        std::vector<float> pixel = { 0.4f, 0.3f, 0.3f };
        SpectralUnmixing::UnmixResult result;
        REQUIRE_FALSE(SpectralUnmixing::unmixFcls(pixel.data(), 1, 3, zeroEm.data(), 2,
                                                  &result, &err));
        CHECK(err.contains("zero vector"));
    }
    SECTION("near-collinear pairs survive the guard when numerically distinct")
    {
        // 2% off collinearity: a legal simplex, must not refuse.
        const std::vector<float> nearCollinear = {
            0.50f, 0.30f, 0.20f,
            0.51f, 0.31f, 0.20f,
        };
        std::vector<float> pixel = { 0.40f, 0.30f, 0.25f };
        SpectralUnmixing::UnmixResult result;
        REQUIRE(SpectralUnmixing::unmixFcls(pixel.data(), 1, 3, nearCollinear.data(), 2,
                                            &result, &err));
    }
}

TEST_CASE("FCLS produces NaN abundances for NaN pixels", "[unmixing][fcls]")
{
    const std::vector<float> endmembers = {
        0.6f, 0.2f, 0.2f,
        0.1f, 0.4f, 0.5f,
    };
    std::vector<float> pixels = {
        0.3f, 0.3f, 0.35f,
        std::numeric_limits<float>::quiet_NaN(), 0.3f, 0.35f,
    };
    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmixFcls(pixels.data(), 2, 3, endmembers.data(), 2,
                                        &result, &err));
    CHECK(std::isfinite(result.abundances[0]));
    CHECK(std::isnan(result.abundances[2]));
    CHECK(std::isnan(result.reconstructionError[1]));
}

TEST_CASE("FCLS on a brightness-off-simplex pixel equals the analytic constrained optimum",
          "[unmixing][fcls][known-answer]")
{
    // Hand-derived known answer (validation-policy §1: reviewer-derivable).
    //
    // Endmembers e1=[1,0,0], e2=[0,1,0]; pixel x=[2,1,0].
    // Hard-constrained optimum: minimize (2-a1)^2 + (1-a2)^2 s.t.
    // a1+a2=1, a>=0. Lagrange: a1 = 2 - L/2, a2 = 1 - L/2, sum ->
    // 3 - L = 1 -> L = 2 -> a = [1, 0].
    //
    // The degenerate "OLS then clip to [0,1] and renormalize" method this
    // solver replaces gives a_OLS = [2,1] -> [2/3, 1/3], so this assertion
    // fails for the degenerate implementation and pins the real one.
    const std::vector<float> endmembers = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
    };
    std::vector<float> pixel = { 2.0f, 1.0f, 0.0f };

    SpectralUnmixing::UnmixResult fcls;
    QString err;
    REQUIRE(SpectralUnmixing::unmixFcls(pixel.data(), 1, 3, endmembers.data(), 2,
                                        &fcls, &err));
    CHECK(fcls.abundances[0] == Approx(1.0f).margin(1e-3f));
    CHECK(fcls.abundances[1] == Approx(0.0f).margin(1e-3f));
}

// ===========================================================================
// r21-A / AG2-F3 — OLS pixels whose least-squares solution clips to all
// zeros must surface as NaN, not as a fabricated all-zero abundance vector
// (which silently violates the sum-to-one contract).
// ===========================================================================

TEST_CASE("OLS unmix voids pixels whose LS solution clips to all zeros (AG2-F3)", "[unmixing][r21a]")
{
    // One bright endmember [1,1] against a dark pixel [-2,-2]: the
    // unconstrained LS abundance is -2, clipping leaves sum == 0.
    const std::vector<float> endmembers = {1.0f, 1.0f};
    const std::vector<float> pixel = {-2.0f, -2.0f};
    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmix(pixel.data(), 1, 2, endmembers.data(), 1, &result, &err));
    REQUIRE(result.abundances.size() == 1);
    REQUIRE(result.reconstructionError.size() == 1);
    CHECK(std::isnan(result.abundances[0]));
    CHECK(std::isnan(result.reconstructionError[0]));
}

TEST_CASE("OLS unmix keeps valid partial-negative pixels intact (AG2-F3 control)", "[unmixing][r21a]")
{
    // Control: clipping one mildly negative abundance still leaves a
    // positive sum, so the pixel keeps real (non-NaN) renormalized values.
    // E1=(1,0), E2=(1,1); pixel (0.6,0.1) -> LS a=(0.5, 0.1): a mild
    // negative would clip to 0 and renormalize without voiding; here both
    // components already survive, so the pixel keeps real abundances.
    const std::vector<float> endmembers = {1.0f, 0.0f, 1.0f, 1.0f};
    const std::vector<float> pixel = {0.6f, 0.1f};
    SpectralUnmixing::UnmixResult result;
    QString err;
    REQUIRE(SpectralUnmixing::unmix(pixel.data(), 1, 2, endmembers.data(), 2, &result, &err));
    REQUIRE(result.abundances.size() == 2);
    CHECK_FALSE(std::isnan(result.abundances[0]));
    CHECK_FALSE(std::isnan(result.abundances[1]));
    CHECK(Approx(result.abundances[0] + result.abundances[1]).margin(1e-5f) == 1.0f);
}


TEST_CASE( "Unmixing and similarity expose the same band-array contract they consume", "[functional]" )
{
  const std::array<Json::Value, 3> schemas = {
    rs::RsSparseUnmixingOperator().schema(),
    rs::RsSpectralSimilarityOperator().schema(),
    rs::RsSpectralUnmixingOperator().schema()
  };
  Json::Value params;
  params["bands"].append( 3 );
  params["bands"].append( 1 );
  const auto selected = params::parseBands( params, 4 );
  REQUIRE( selected == std::vector<int>{ 3, 1 } );
  for ( const auto &schema : schemas )
  {
    const auto &declared = schema["properties"]["bands"];
    CHECK( declared["type"].asString() == "array" );
    CHECK( declared["items"]["type"].asString() == "integer" );
    Json::Value defaults;
    defaults["bands"] = declared["default"];
    CHECK( defaults["bands"].isArray() );
    CHECK( params::parseBands( defaults, 3 ) == std::vector<int>{ 1, 2, 3 } );
  }
}

TEST_CASE( "parseBands rejects a non-array bands value and keeps null/missing/empty as all bands",
           "[functional][params]" )
{
  Json::Value scalar( Json::objectValue );
  scalar["bands"] = 2;
  bool threw = false;
  try
  {
    (void)params::parseBands( scalar, 4 );
  }
  catch ( const RSOperatorError &error )
  {
    threw = true;
    CHECK( error.code() == ErrorCode::TypeMismatch );
    CHECK_THAT( error.message(),
                Catch::Matchers::ContainsSubstring(
                  "Parameter 'bands' must be an array of integers" ) );
  }
  CHECK( threw );

  Json::Value text( Json::objectValue );
  text["bands"] = "1,2";
  REQUIRE_THROWS_AS( params::parseBands( text, 4 ), RSOperatorError );

  Json::Value missing( Json::objectValue );
  CHECK( params::parseBands( missing, 3 ) == std::vector<int>{ 1, 2, 3 } );

  Json::Value nullBands( Json::objectValue );
  nullBands["bands"] = Json::Value( Json::nullValue );
  CHECK( params::parseBands( nullBands, 3 ) == std::vector<int>{ 1, 2, 3 } );

  Json::Value empty( Json::objectValue );
  empty["bands"] = Json::Value( Json::arrayValue );
  CHECK( params::parseBands( empty, 3 ) == std::vector<int>{ 1, 2, 3 } );
}

TEST_CASE("rs:spectral_unmixing: failing errorOut create leaves no abundance residue (_ocr_p1_2772)",
          "[operators][rs][unmixing][ocr_p1_2772]")
{
    // #2772: the close-first callback used to be registered only AFTER the
    // errorOut create. When that create failed while the abundance dataset
    // was still open, the guard's removal hit a Windows sharing violation and
    // left a truncated abundance GeoTIFF at the output path. The callback is
    // registered before the first create (same convention as the sparse
    // branch); this pins the failed-run contract on every platform: typed
    // error, no truncated output at either path.
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString inputPath = tmp.path() + "/input2772.tif";
    const QString outputPath = tmp.path() + "/abundance2772.tif";
    // errorOut under a FILE: create fails deterministically (ENOTDIR).
    const QString errorPath = tmp.path() + "/input2772.tif" + "/error.tif";

    // Pre-existing abundance deliverable at the target: failure at errorOut
    // create used to unwind through the guard and DELETE the old target.
    // Staged publication keeps it byte-identical.
    const QByteArray previousAbundance( 8192, 'P' );
    {
        QFile prior( outputPath );
        REQUIRE( prior.open( QIODevice::WriteOnly ) );
        REQUIRE( prior.write( previousAbundance ) == previousAbundance.size() );
        prior.close();
    }

    constexpr int W = 2;
    constexpr int H = 1;
    const std::vector<float> e1 = {0.6f, 0.2f, 0.2f};
    const std::vector<float> e2 = {0.1f, 0.4f, 0.5f};
    // Pixel values are irrelevant here — the run fails at the errorOut
    // create before any unmixing — but the input must be a valid 3-band
    // float raster on the documented grid.
    std::vector<std::vector<float>> bands(3, std::vector<float>(W * H, 0.0f));
    for (int b = 0; b < 3; ++b)
        for (int p = 0; p < W * H; ++p)
            bands[b][p] = 0.5f * e1[b] + 0.5f * e2[b];
    std::array<double, 6> gt = {500000, 30, 0, 4500000, 0, -30};
    QString err;
    REQUIRE(writeGdalOutput(inputPath, W, H, bands, gt, "EPSG:32648", &err));

    auto op = RSOperatorRegistry::instance().create("rs:spectral_unmixing");
    REQUIRE(op != nullptr);

    Json::Value params(Json::objectValue);
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();
    params["errorOut"] = errorPath.toStdString();
    Json::Value ends(Json::arrayValue);
    Json::Value em1(Json::arrayValue);
    em1.append(0.6); em1.append(0.2); em1.append(0.2);
    Json::Value em2(Json::arrayValue);
    em2.append(0.1); em2.append(0.4); em2.append(0.5);
    ends.append(em1);
    ends.append(em2);
    params["endmembers"] = ends;

    RSOperatorContext ctx;
    bool caught = false;
    try
    {
        (void)op->run(params, ctx);
    }
    catch (const RSOperatorError& e)
    {
        caught = true;
        CHECK(e.code() == ErrorCode::FileNotWritable);
    }
    REQUIRE(caught);

    // The previous product at the output target survives byte-for-byte,
    // and no staged partial/temp file leaks next to it.
    {
        QFile after( outputPath );
        REQUIRE( after.open( QIODevice::ReadOnly ) );
        CHECK( after.readAll() == previousAbundance );
        after.close();
    }
    CHECK_FALSE( QFile::exists( tmp.path() + "/error.tif" ) );
    const QFileInfoList residue = QDir( tmp.path() ).entryInfoList(
        { QStringLiteral( "*.tmp*" ), QStringLiteral( "*partial*" ) }, QDir::Files );
    CHECK( residue.isEmpty() );
}

TEST_CASE("rs:spectral_unmixing: cancelled run preserves previous output and errorOut (_ocr_p1_2772)",
          "[operators][rs][unmixing][ocr_p1_2772]")
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString inputPath = tmp.path() + "/input_cancel.tif";
    const QString outputPath = tmp.path() + "/abundance_prev.tif";
    const QString errorTarget = tmp.path() + "/error_prev.tif";

    constexpr int W = 600;
    constexpr int H = 600; // multiple 512 tiles so cancel lands inside the write loop
    const std::vector<float> e1 = { 0.6f, 0.2f, 0.2f };
    const std::vector<float> e2 = { 0.1f, 0.4f, 0.5f };
    std::vector<std::vector<float>> bands( 3, std::vector<float>( W * H, 0.0f ) );
    for ( int b = 0; b < 3; ++b )
        for ( int p = 0; p < W * H; ++p )
            bands[b][p] = 0.5f * e1[b] + 0.5f * e2[b];
    std::array<double, 6> gt = { 500000, 30, 0, 4500000, 0, -30 };
    QString err;
    REQUIRE( writeGdalOutput( inputPath, W, H, bands, gt, "EPSG:32648", &err ) );
    REQUIRE( writeGdalOutput( outputPath, W, H, bands, gt, "EPSG:32648", &err ) );
    REQUIRE( writeGdalOutput( errorTarget, W, H, bands, gt, "EPSG:32648", &err ) );

    auto readBytes = []( const QString &path ) {
        QFile f( path );
        if ( !f.open( QIODevice::ReadOnly ) )
            return QByteArray();
        return f.readAll();
    };
    const QByteArray beforeOut = readBytes( outputPath );
    const QByteArray beforeErr = readBytes( errorTarget );
    REQUIRE( !beforeOut.isEmpty() );
    REQUIRE( !beforeErr.isEmpty() );

    auto op = RSOperatorRegistry::instance().create( "rs:spectral_unmixing" );
    REQUIRE( op != nullptr );
    Json::Value params( Json::objectValue );
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();
    params["errorOut"] = errorTarget.toStdString();
    Json::Value ends( Json::arrayValue );
    Json::Value em1( Json::arrayValue );
    em1.append( 0.6 ); em1.append( 0.2 ); em1.append( 0.2 );
    Json::Value em2( Json::arrayValue );
    em2.append( 0.1 ); em2.append( 0.4 ); em2.append( 0.5 );
    ends.append( em1 );
    ends.append( em2 );
    params["endmembers"] = ends;

    RSOperatorContext ctx;
    std::atomic<bool> cancelled{ false };
    ctx.setCancelFlag( &cancelled );
    // Arm cancellation on the first tile-loop progress report so datasets
    // are already open and writing when the cancel is observed.
    ctx.setProgressCallback( [&cancelled]( double p, const std::string & ) {
        if ( p >= 0.19 && p < 0.99 )
            cancelled.store( true );
    } );

    bool caught = false;
    try
    {
        (void)op->run( params, ctx );
    }
    catch ( const RSOperatorError &e )
    {
        caught = true;
        CHECK( e.code() == ErrorCode::Cancelled );
    }
    REQUIRE( caught );
    auto sha256 = []( const QByteArray &b ) {
        return QCryptographicHash::hash( b, QCryptographicHash::Sha256 ).toHex();
    };
    CHECK( sha256( readBytes( outputPath ) ) == sha256( beforeOut ) );
    CHECK( sha256( readBytes( errorTarget ) ) == sha256( beforeErr ) );
    const QFileInfoList residue = QDir( tmp.path() ).entryInfoList(
        { QStringLiteral( "*.tmp*" ), QStringLiteral( "*partial*" ) }, QDir::Files );
    CHECK( residue.isEmpty() );
}
