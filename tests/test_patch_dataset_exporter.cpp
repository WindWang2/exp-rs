// tests/test_patch_dataset_exporter.cpp — GeoTIFF+Mask & MS-COCO exporter tests.
#include <catch2/catch_test_macros.hpp>

#include "dataset/patch_generator.h"
#include "processing/algorithms/patch_dataset_exporter.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <array>
#include <vector>

using namespace sicnu::dataset;
using namespace sicnu::processing;

TEST_CASE( "PatchDatasetExporter writes GeoTIFF image/mask chips and MS-COCO JSON",
           "[dataset][processing][coco]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    ensureGdalInit();

    const int W = 16, H = 16;
    const QString imgPath = tmp.filePath( QStringLiteral( "scene.tif" ) );
    const QString maskPath = tmp.filePath( QStringLiteral( "labels.tif" ) );
    const std::array<double, 6> gt = { 500000.0, 10.0, 0.0, 4500000.0, 0.0, -10.0 };

    std::vector<float> b1( W * H, 100.0f );
    std::vector<float> b2( W * H, 200.0f );
    std::vector<float> lbl( W * H, 0.0f );
    // Two distinct foreground components: class 1 in top-left chip, class 2 in bottom-right chip.
    for ( int r = 1; r <= 3; ++r )
        for ( int c = 1; c <= 3; ++c )
            lbl[r * W + c] = 1.0f;
    for ( int r = 10; r <= 12; ++r )
        for ( int c = 10; c <= 13; ++c )
            lbl[r * W + c] = 2.0f;

    QString err;
    REQUIRE( writeGdalOutput( imgPath, W, H, { b1, b2 }, gt, QStringLiteral( "EPSG:32648" ), &err ) );
    REQUIRE( writeGdalOutput( maskPath, W, H, { lbl }, gt, QStringLiteral( "EPSG:32648" ), &err ) );

    PatchGeneratorConfig cfg;
    cfg.strategy = PatchStrategy::FixedGrid;
    cfg.windowWidth = 8;
    cfg.windowHeight = 8;
    cfg.strideX = 8;
    cfg.strideY = 8;
    cfg.borderPolicy = BorderPolicy::Drop;
    cfg.noDataMode = NoDataMode::KeepWithFlag;

    GeoTransform dgt;
    dgt.values = gt;

    const auto generated = PatchGenerator::generate( cfg, W, H, dgt, nullptr );
    REQUIRE( generated.has_value() );
    REQUIRE( generated.value().size() == 4 );

    PatchExportOptions opts;
    opts.sourceRasterPath = imgPath;
    opts.maskRasterPath = maskPath;
    opts.outputDir = tmp.filePath( QStringLiteral( "exported" ) );
    opts.classNames.insert( 1, QStringLiteral( "building" ) );
    opts.classNames.insert( 2, QStringLiteral( "water" ) );

    const PatchExportReport report = PatchDatasetExporter::exportPatches( generated.value(), opts );
    REQUIRE( report.ok );
    REQUIRE( report.exportedPatches == 4 );
    REQUIRE( report.exportedMasks == 4 );
    REQUIRE( report.cocoAnnotations == 2 );
    REQUIRE( QFile::exists( report.cocoJsonPath ) );

    QFile cocoFile( report.cocoJsonPath );
    REQUIRE( cocoFile.open( QIODevice::ReadOnly ) );
    const QJsonObject coco = QJsonDocument::fromJson( cocoFile.readAll() ).object();
    REQUIRE( coco.value( QStringLiteral( "images" ) ).toArray().size() == 4 );
    REQUIRE( coco.value( QStringLiteral( "annotations" ) ).toArray().size() == 2 );
    REQUIRE( coco.value( QStringLiteral( "categories" ) ).toArray().size() == 2 );
}
