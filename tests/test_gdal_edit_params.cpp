// tests/test_gdal_edit_params.cpp — TDD for GDAL edit/pct2rgb/rgb2pct/gdal2xyz buildArgs
#include <catch2/catch_test_macros.hpp>
#include "processing/providers/gdal_tools/algorithms/gdal_edit.h"
#include "processing/providers/gdal_tools/algorithms/pct2rgb.h"
#include "processing/providers/gdal_tools/algorithms/rgb2pct.h"
#include "processing/providers/gdal_tools/algorithms/gdal2xyz.h"
#include "processing/providers/gdal_tools/algorithms/gdal_retile.h"
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingparameters.h>

class TestableGdalRetile : public GdalRetileAlgorithm {
public:
    TestableGdalRetile() { initAlgorithm(); }
    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

class TestableGdalEdit : public GdalEditAlgorithm {
public:
    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

class TestablePct2Rgb : public Pct2RgbAlgorithm {
public:
    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

class TestableRgb2Pct : public Rgb2PctAlgorithm {
public:
    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

class TestableGdal2Xyz : public Gdal2XyzAlgorithm {
public:
    QStringList testBuildArgs(const QVariantMap &p) {
        QgsProcessingContext ctx;
        return buildArgs(p, ctx, nullptr);
    }
};

TEST_CASE("GDAL wrapper buildArgs", "[gdal][processing]") {
    SECTION("gdal_edit: metadata flags") {
        TestableGdalEdit algo;
        QVariantMap p;
        p["INPUT"] = "/data/in.tif";
        p["TARGET_CRS"] = "EPSG:4326";
        p["NODATA"] = -9999.0;
        QStringList args = algo.testBuildArgs(p);
        CHECK(args.contains("/data/in.tif"));
        const int srsIndex = args.indexOf("-a_srs");
        REQUIRE(srsIndex >= 0);
        CHECK(args.value(srsIndex + 1) == QStringLiteral("EPSG:4326"));
        const int nodataIndex = args.indexOf("-a_nodata");
        REQUIRE(nodataIndex >= 0);
        CHECK(args.value(nodataIndex + 1) == QStringLiteral("-9999"));
        CHECK(args.last() == QStringLiteral("/data/in.tif"));

        // An empty CRS value means "do not edit the SRS"; it must not emit a
        // valueless -a_srs switch that GDAL would parse as consuming the input
        // path.
        p["TARGET_CRS"] = QString();
        args = algo.testBuildArgs(p);
        CHECK_FALSE(args.contains(QStringLiteral("-a_srs")));
        CHECK(args.last() == QStringLiteral("/data/in.tif"));
    }

    SECTION("pct2rgb: palette to RGB") {
        TestablePct2Rgb algo;
        QVariantMap p;
        p["INPUT"] = "/data/palette.tif";
        p["OUTPUT"] = "/data/rgb.tif";
        p["FORMAT"] = "GTiff";
        p["RGBA"] = true;
        QStringList args = algo.testBuildArgs(p);
        CHECK(args.contains("/data/palette.tif"));
        CHECK(args.contains("/data/rgb.tif"));
        CHECK(args.indexOf("-of") >= 0);
        CHECK(args.contains("-rgba"));
    }

    SECTION("rgb2pct: RGB to palette") {
        TestableRgb2Pct algo;
        QVariantMap p;
        p["INPUT"] = "/data/rgb.tif";
        p["OUTPUT"] = "/data/palette.tif";
        p["COLORS"] = 128;
        QStringList args = algo.testBuildArgs(p);
        CHECK(args.contains("/data/rgb.tif"));
        CHECK(args.contains("/data/palette.tif"));
        CHECK(args.indexOf("-n") >= 0);
        CHECK(args.contains("128"));
    }

    SECTION("gdal2xyz: raster to XYZ") {
        TestableGdal2Xyz algo;
        QVariantMap p;
        p["INPUT"] = "/data/dem.tif";
        p["OUTPUT"] = "/data/dem.xyz";
        p["CSV"] = true;
        p["SKIPNODATA"] = true;
        QStringList args = algo.testBuildArgs(p);
        CHECK(args.contains("/data/dem.tif"));
        CHECK(args.contains("/data/dem.xyz"));
        CHECK(args.contains("-csv"));
        CHECK(args.contains("-skipnodata"));
    }

    SECTION("gdal_retile: folder destination parameter and args (#334)") {
        TestableGdalRetile algo;
        const auto *param = algo.parameterDefinition("OUTPUT_DIR");
        REQUIRE(param != nullptr);
        CHECK(param->type() == QgsProcessingParameterFolderDestination::typeName());

        QVariantMap p;
        p["INPUT"] = "/data/raster.tif";
        p["TILE_SIZE"] = "512x512";
        p["OUTPUT_DIR"] = "/data/tiles";
        QStringList args = algo.testBuildArgs(p);
        CHECK(args.contains("-targetDir"));
        CHECK(args.contains("/data/tiles"));
        CHECK(args.contains("-ps"));
        CHECK(args.contains("512"));
    }
}