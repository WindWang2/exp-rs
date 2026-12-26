// Data Format tests — verify GDAL driver support for RS formats
#include "platform/portable.h"
#include <random>
#include <catch2/catch_test_macros.hpp>

#include <gdal.h>
#include <gdal_priv.h>
#include <cpl_conv.h>

#include <filesystem>
#include <string>
#include <system_error>

class GdalDriverChecker
{
public:
    GdalDriverChecker()
    {
        GDALAllRegister();
    }

    bool hasDriver(const char *driverName) const
    {
        GDALDriverH driver = GDALGetDriverByName(driverName);
        return driver != nullptr;
    }
};

TEST_CASE("GDAL driver availability", "[gdal][drivers]") {
    GdalDriverChecker checker;

    SECTION("GeoTIFF driver available") {
        CHECK(checker.hasDriver("GTiff"));
    }

    SECTION("JPEG2000 driver available") {
        // JP2OpenJPEG or JP2ECW
        bool hasJp2 = checker.hasDriver("JP2OpenJPEG") || checker.hasDriver("JP2ECW");
        CHECK(hasJp2);
    }

    SECTION("HDF5 driver available") {
        bool hasHdf5 = checker.hasDriver("HDF5") || checker.hasDriver("HDF5Image");
        CHECK(hasHdf5);
    }

    SECTION("NetCDF driver available") {
        CHECK(checker.hasDriver("netCDF"));
    }

    SECTION("ENVI driver available") {
        CHECK(checker.hasDriver("ENVI"));
    }

    SECTION("Erdas Imagine driver available") {
        CHECK(checker.hasDriver("HFA"));
    }
}

TEST_CASE("Remote sensing format support", "[gdal][rs]") {
    GdalDriverChecker checker;

    SECTION("Sentinel-2 JP2 support") {
        CHECK(checker.hasDriver("JP2OpenJPEG"));
    }

    SECTION("Landsat GeoTIFF support") {
        CHECK(checker.hasDriver("GTiff"));
    }

    SECTION("MODIS HDF support") {
        bool hasHdf = checker.hasDriver("HDF4") || checker.hasDriver("HDF5");
        CHECK(hasHdf);
    }
}

TEST_CASE("ENVI raster open via synthetic data file", "[gdal][envi]") {
    GdalDriverChecker checker;
    REQUIRE(checker.hasDriver("ENVI"));

    // Hermetic fixture: the ENVI driver writes a tiny raw raster plus its
    // sidecar header in a temporary directory. This does not depend on large
    // optional samples under data/ and therefore exercises the read path on
    // every host.
    struct TempDirGuard
    {
        std::filesystem::path dir;
        TempDirGuard()
        {
            dir = std::filesystem::temp_directory_path() /
                  ( "sicnu_envi_format_test_" + std::to_string( std::random_device{}() ) );
            std::filesystem::create_directories( dir );
        }
        ~TempDirGuard()
        {
            std::error_code ec;
            std::filesystem::remove_all( dir, ec );
        }
    } tempDir; // TE-05-F04
    const std::filesystem::path dir = tempDir.dir;
    const std::filesystem::path dataPath = dir / "synthetic.dat";
    const std::filesystem::path headerPath = dir / "synthetic.hdr";
    std::filesystem::remove(dataPath);
    std::filesystem::remove(headerPath);

    GDALDriverH enviDriver = GDALGetDriverByName("ENVI");
    REQUIRE(enviDriver != nullptr);
    GDALDatasetH created = GDALCreate(enviDriver, sicnu::portable::pathToUtf8( dataPath ).c_str(),
                                      2, 2, 1, GDT_Float32, nullptr);
    REQUIRE(created != nullptr);
    const float pixels[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    REQUIRE(GDALRasterIO(GDALGetRasterBand(created, 1), GF_Write, 0, 0, 2, 2,
                         const_cast<float *>(pixels), 2, 2, GDT_Float32, 0, 0) == CE_None);
    GDALClose(created);

    GDALDatasetH ds = GDALOpen(sicnu::portable::pathToUtf8( dataPath ).c_str(), GA_ReadOnly);
    REQUIRE(ds != nullptr);
    CHECK(GDALGetRasterXSize(ds) == 2);
    CHECK(GDALGetRasterYSize(ds) == 2);
    CHECK(GDALGetRasterCount(ds) == 1);
    const char *driverName = GDALGetDriverShortName(GDALGetDatasetDriver(ds));
    CHECK(std::string(driverName ? driverName : "") == "ENVI");
    float readback[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    REQUIRE(GDALRasterIO(GDALGetRasterBand(ds, 1), GF_Read, 0, 0, 2, 2,
                         readback, 2, 2, GDT_Float32, 0, 0) == CE_None);
    CHECK(readback[0] == 1.0f);
    CHECK(readback[3] == 4.0f);
    GDALClose(ds);

    // The .hdr sidecar is metadata, not the openable raster payload. Require
    // the fixture to have produced one before checking the negative leg.
    REQUIRE(std::filesystem::exists(headerPath));
    GDALDatasetH headerOnly = GDALOpen(sicnu::portable::pathToUtf8( headerPath ).c_str(), GA_ReadOnly);
    CHECK(headerOnly == nullptr);
    if (headerOnly)
        GDALClose(headerOnly);

    std::error_code ec;
    std::filesystem::remove(dataPath, ec);
    std::filesystem::remove(headerPath, ec);
    std::filesystem::remove(dir, ec);
}
