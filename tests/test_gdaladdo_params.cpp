// tests/test_gdaladdo_params.cpp — TDD for GDAL Addo wrapper buildArgs
#include <catch2/catch_test_macros.hpp>
#include "processing/providers/gdal_tools/algorithms/gdaladdo.h"
#include <processing/qgsprocessingcontext.h>

class TestableGdalAddo : public GdalAddoAlgorithm {
public:
    TestableGdalAddo() { initAlgorithm(); }

    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

TEST_CASE("GDAL Addo: buildArgs", "[gdal][processing]") {
    TestableGdalAddo algo;
    QVariantMap p;
    p["INPUT"] = "/data/in.tif";
    p["LEVELS"] = 5;
    // gdaladdo edits the input raster's overview list in place; OUTPUT is
    // deliberately not part of the declared parameter contract.
    QStringList args = algo.testBuildArgs(p);
    CHECK(args == QStringList({ QStringLiteral("-r"), QStringLiteral("nearest"),
                                QStringLiteral("/data/in.tif"), QStringLiteral("5") }));

    p["RESAMPLING"] = 2;
    args = algo.testBuildArgs(p);
    CHECK(args == QStringList({ QStringLiteral("-r"), QStringLiteral("bilinear"),
                                QStringLiteral("/data/in.tif"), QStringLiteral("5") }));

    // The declared overview count is bounded [1, 1024]. Keep this pinned at
    // the parameter-definition layer, not merely implied by the happy-path
    // integer above: zero or an overlarge count must never reach gdaladdo.
    const QgsProcessingParameterDefinition *levels = algo.parameterDefinition(QStringLiteral("LEVELS"));
    REQUIRE(levels != nullptr);
    QgsProcessingContext validationContext;
    CHECK_FALSE(levels->checkValueIsAcceptable(0, &validationContext));
    CHECK_FALSE(levels->checkValueIsAcceptable(1025, &validationContext));
    CHECK(levels->checkValueIsAcceptable(1, &validationContext));
    CHECK(levels->checkValueIsAcceptable(1024, &validationContext));
}
