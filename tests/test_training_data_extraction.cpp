// ADR 0019 slice S1 — RsTrainingDataExtraction tests.
//
// Exercises the unified extraction module through both entry points
// (in-memory geometry list, OGR vector + classField fallback) on small
// synthetic fixtures built programmatically with GDAL.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

#include <gdal_priv.h>
#include <ogr_api.h>
#include <ogr_spatialref.h>

#include <cmath>
#include <functional>
#include <vector>

#include "rs_pixel_rasterizer.h"
#include "rs_training_data_extraction.h"

namespace
{

/// Write a Float32 GeoTIFF; valueFn(b, r, c) gives band b (0-based) values.
/// GT is {0,1,0,H,0,-1} so pixel (r,c) center maps to (c+0.5, H-r-0.5).
void createRaster( const QString &path, int W, int H, int nBands,
                   const std::function<float( int, int, int )> &valueFn,
                   bool setNodata = false, double nodata = -9999.0 )
{
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( drv != nullptr );
  GDALDataset *ds = drv->Create( path.toUtf8().constData(),
                                 W, H, nBands, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );

  std::vector<float> band( static_cast<size_t>( W ) * static_cast<size_t>( H ) );
  for ( int b = 0; b < nBands; ++b )
  {
    for ( int r = 0; r < H; ++r )
      for ( int c = 0; c < W; ++c )
        band[static_cast<size_t>( r * W + c )] = valueFn( b, r, c );
    GDALRasterBand *rb = ds->GetRasterBand( b + 1 );
    rb->RasterIO( GF_Write, 0, 0, W, H, band.data(), W, H, GDT_Float32, 0, 0 );
    if ( setNodata )
      rb->SetNoDataValue( nodata );
  }
  double gt[6] = { 0, 1, 0, static_cast<double>( H ), 0, -1 };
  ds->SetGeoTransform( gt );
  GDALClose( ds );
}

/// Axis-aligned square in map coordinates: cols [c0,c1), rows [r0,r1) of a
/// raster with GT {0,1,0,H,0,-1}.
QgsGeometry squareGeom( double x0, double y0, double x1, double y1 )
{
  QgsPolygonXY polygon;
  polygon.append( { QgsPointXY( x0, y0 ), QgsPointXY( x1, y0 ),
                    QgsPointXY( x1, y1 ), QgsPointXY( x0, y1 ),
                    QgsPointXY( x0, y0 ) } );
  return QgsGeometry::fromPolygonXY( polygon );
}

RsTrainingGeometry roi( int classId, const QgsGeometry &geom,
                        const QVector<quint64> &pixelIndices = {} )
{
  RsTrainingGeometry tg;
  tg.classId = classId;
  tg.geometry = geom;
  tg.pixelIndices = pixelIndices;
  return tg;
}

/// Create a single-layer GPKG with one integer field and one square feature.
void createVector( const QString &path, const QString &fieldName, int classId,
                   double x0, double y0, double x1, double y1 )
{
  GDALDriverH drv = GDALGetDriverByName( "GPKG" );
  REQUIRE( drv != nullptr );
  GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(),
                                0, 0, 0, GDT_Unknown, nullptr );
  REQUIRE( ds != nullptr );
  OGRLayerH lyr = GDALDatasetCreateLayer( ds, "training", nullptr,
                                          wkbPolygon, nullptr );
  REQUIRE( lyr != nullptr );

  OGRFieldDefnH fld = OGR_Fld_Create( fieldName.toUtf8().constData(), OFTInteger );
  REQUIRE( OGR_L_CreateField( lyr, fld, true ) == OGRERR_NONE );
  OGR_Fld_Destroy( fld );

  OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
  OGR_G_AddPoint_2D( ring, x0, y0 );
  OGR_G_AddPoint_2D( ring, x1, y0 );
  OGR_G_AddPoint_2D( ring, x1, y1 );
  OGR_G_AddPoint_2D( ring, x0, y1 );
  OGR_G_AddPoint_2D( ring, x0, y0 );
  OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
  REQUIRE( OGR_G_AddGeometryDirectly( poly, ring ) == OGRERR_NONE );

  OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
  OGR_F_SetFieldInteger( feat, 0, classId );
  REQUIRE( OGR_F_SetGeometryDirectly( feat, poly ) == OGRERR_NONE );
  REQUIRE( OGR_L_CreateFeature( lyr, feat ) == OGRERR_NONE );
  OGR_F_Destroy( feat );
  GDALClose( ds );
}

} // namespace

TEST_CASE(
  "Training extraction: overlapping geometry list, last class wins",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  // band0 = pixel index (r*16+c), band1 = row → scanline reads must agree.
  createRaster( raster, 16, 16, 2,
                []( int b, int r, int c ) {
                  return b == 0 ? static_cast<float>( r * 16 + c )
                                : static_cast<float>( r );
                } );

  // Class 1: rows 0-7, cols 0-7. Class 2: rows 4-11, cols 4-11 (overlap 4x4).
  const QVector<RsTrainingGeometry> geoms = {
    roi( 1, squareGeom( 0, 16, 8, 8 ) ),
    roi( 2, squareGeom( 4, 12, 12, 4 ) ),
  };

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1, 2 }, geoms );
  REQUIRE( res.ok );
  REQUIRE( res.X.rows == 112 ); // 64 + 64 - 16 overlap
  REQUIRE( res.X.cols == 2 );
  REQUIRE( res.y.rows == 112 );
  REQUIRE( res.classCounts.value( 1 ) == 48 );
  REQUIRE( res.classCounts.value( 2 ) == 64 );

  for ( int s = 0; s < res.X.rows; ++s )
  {
    const float pix = res.X.at<float>( s, 0 );
    const float row = res.X.at<float>( s, 1 );
    const int r = static_cast<int>( pix ) / 16;
    const int c = static_cast<int>( pix ) % 16;
    // Scanline read correctness: band0 encodes pixel index; band1 is an
    // independent row oracle rather than the same equation substituted back.
    REQUIRE( static_cast<int>( row ) == r );
    REQUIRE( static_cast<int>( pix ) == r * 16 + c );
    REQUIRE( c >= 0 );
    REQUIRE( c < 16 );
    const int cls = res.y.at<int>( s, 0 );
    if ( r >= 4 && r < 8 && c >= 4 && c < 8 )
      REQUIRE( cls == 2 ); // overlap → last class wins
    else if ( r < 8 && c < 8 )
      REQUIRE( cls == 1 );
    else
      REQUIRE( cls == 2 );
  }
}

TEST_CASE(
  "Training extraction: pre-computed pixel indices are honored",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );

  // Geometry covers rows 0-7/cols 0-7; the cached indices for class 3 hit
  // pixel 0 (inside class-1 region, last wins) and pixel 15 (outside).
  const QVector<RsTrainingGeometry> geoms = {
    roi( 1, squareGeom( 0, 16, 8, 8 ) ),
    roi( 3, QgsGeometry(), { 0, 15 } ),
  };

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms );
  REQUIRE( res.ok );
  REQUIRE( res.classCounts.value( 1 ) == 63 ); // pixel 0 stolen by class 3
  REQUIRE( res.classCounts.value( 3 ) == 2 );

  for ( int s = 0; s < res.X.rows; ++s )
  {
    const int p = static_cast<int>( res.X.at<float>( s, 0 ) );
    if ( p == 0 || p == 15 )
      REQUIRE( res.y.at<int>( s, 0 ) == 3 );
    else
      REQUIRE( res.y.at<int>( s, 0 ) == 1 );
  }
}

TEST_CASE(
  "Training extraction: band index out of range fails",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 8, 8, 2, []( int, int, int ) { return 1.0f; } );

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 3 }, { roi( 1, squareGeom( 0, 8, 8, 0 ) ) } );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsTrainingDataResult::Error::InvalidBand );
}

TEST_CASE(
  "Training extraction: OGR vector path with classField fallback",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();
  OGRRegisterAll();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );

  SECTION( "falls back to 'class' field" )
  {
    const QString vec = tmp.path() + "/train_class.gpkg";
    createVector( vec, QStringLiteral( "class" ), 2, 0, 16, 8, 8 );

    const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
      raster, { 1 }, vec, QStringLiteral( "class_id" ) );
    REQUIRE( res.ok );
    REQUIRE( res.featuresRead == 1 );
    REQUIRE( res.X.rows == 64 );
    REQUIRE( res.classCounts.value( 2 ) == 64 );
  }

  SECTION( "falls back to 'id' field" )
  {
    const QString vec = tmp.path() + "/train_id.gpkg";
    createVector( vec, QStringLiteral( "id" ), 5, 8, 8, 16, 0 );

    const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
      raster, { 1 }, vec, QStringLiteral( "class_id" ) );
    REQUIRE( res.ok );
    REQUIRE( res.classCounts.value( 5 ) == 64 );
  }

  SECTION( "exact classField match wins" )
  {
    const QString vec = tmp.path() + "/train_exact.gpkg";
    createVector( vec, QStringLiteral( "class_id" ), 7, 0, 8, 8, 0 );

    const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
      raster, { 1 }, vec, QStringLiteral( "class_id" ) );
    REQUIRE( res.ok );
    REQUIRE( res.classCounts.value( 7 ) == 64 );
  }

  SECTION( "missing class field reports ClassFieldNotFound" )
  {
    const QString vec = tmp.path() + "/train_none.gpkg";
    createVector( vec, QStringLiteral( "other" ), 1, 0, 8, 8, 0 );

    const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
      raster, { 1 }, vec, QStringLiteral( "class_id" ) );
    REQUIRE( !res.ok );
    REQUIRE( res.error == RsTrainingDataResult::Error::ClassFieldNotFound );
  }

  SECTION( "unreadable vector reports VectorOpenFailed" )
  {
    const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
      raster, { 1 }, tmp.path() + "/missing.gpkg", QStringLiteral( "class_id" ) );
    REQUIRE( !res.ok );
    REQUIRE( res.error == RsTrainingDataResult::Error::VectorOpenFailed );
  }
}

TEST_CASE(
  "Training extraction: NoData and ignore-value filtering",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  // 8x8, all 50 except column 0 which is NoData (-9999).
  createRaster( raster, 8, 8, 1,
                []( int, int, int c ) { return c == 0 ? -9999.0f : 50.0f; },
                true, -9999.0 );

  const QVector<RsTrainingGeometry> geoms = { roi( 1, squareGeom( 0, 8, 8, 0 ) ) };

  SECTION( "source NoData pixels are dropped by default" )
  {
    const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
      raster, { 1 }, geoms );
    REQUIRE( res.ok );
    REQUIRE( res.X.rows == 56 );
    REQUIRE( res.classCounts.value( 1 ) == 56 );
    for ( int s = 0; s < res.X.rows; ++s )
      REQUIRE( res.X.at<float>( s, 0 ) == 50.0f );
  }

  SECTION( "useSourceNodata=false keeps them" )
  {
    RsTrainingDataExtraction::Options options;
    options.ignore.useSourceNodata = false;
    const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
      raster, { 1 }, geoms, options );
    REQUIRE( res.ok );
    REQUIRE( res.X.rows == 64 );
  }

  SECTION( "user ignore values can drain all samples" )
  {
    RsTrainingDataExtraction::Options options;
    options.ignore.ignoreValues = { 50.0 }; // NoData col dropped + all 50s
    const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
      raster, { 1 }, geoms, options );
    REQUIRE( !res.ok );
    REQUIRE( res.error == RsTrainingDataResult::Error::NoValidPixels );
  }

  SECTION( "minSamples policy" )
  {
    RsTrainingDataExtraction::Options options;
    options.minSamples = 100;
    const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
      raster, { 1 }, geoms, options );
    REQUIRE( !res.ok );
    REQUIRE( res.error == RsTrainingDataResult::Error::InsufficientSamples );

    options.minSamples = 56;
    const RsTrainingDataResult res2 = RsTrainingDataExtraction::extract(
      raster, { 1 }, geoms, options );
    REQUIRE( res2.ok );
    REQUIRE( res2.X.rows == 56 );
  }
}

TEST_CASE(
  "Training extraction: maxSamplesPerClass deterministic subsampling",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );

  const QVector<RsTrainingGeometry> geoms = {
    roi( 1, squareGeom( 0, 16, 16, 0 ) ), // all 256 pixels
    roi( 2, squareGeom( 0, 4, 4, 0 ) ),   // 16 pixels (rows 12-15, cols 0-3)
  };

  RsTrainingDataExtraction::Options options;
  options.maxSamplesPerClass = 10;

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms, options );
  REQUIRE( res.ok );
  REQUIRE( res.X.rows == 20 );
  REQUIRE( res.classCounts.value( 1 ) == 10 );
  REQUIRE( res.classCounts.value( 2 ) == 10 );

  // Same inputs → identical selection (mt19937(42) + shuffle).
  const RsTrainingDataResult res2 = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms, options );
  REQUIRE( res2.ok );
  REQUIRE( res2.X.rows == res.X.rows );
  for ( int s = 0; s < res.X.rows; ++s )
  {
    REQUIRE( res2.X.at<float>( s, 0 ) == res.X.at<float>( s, 0 ) );
    REQUIRE( res2.y.at<int>( s, 0 ) == res.y.at<int>( s, 0 ) );
  }

  // Unlimited keeps everything.
  const RsTrainingDataResult full = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms );
  REQUIRE( full.ok );
  REQUIRE( full.X.rows == 256 );
}

TEST_CASE(
  "Training extraction: progress sink can cancel",
  "[classification][training-data]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 8, 8, 1, []( int, int, int ) { return 1.0f; } );

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1 }, { roi( 1, squareGeom( 0, 8, 8, 0 ) ) },
    RsTrainingDataExtraction::Options(),
    []( double, const QString & ) { return false; } );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsTrainingDataResult::Error::Cancelled );
}

TEST_CASE(
  "Training extraction: uncapped sample order is deterministic (sorted by class then pixel)",
  "[classification][training-data]" )
{
  // #284 - the no-cap path must not emit samples in QHash iteration order
  // (per-process random seed): row order feeds the seeded train/test shuffle,
  // so unordered output makes GUI runs non-reproducible. The contract is
  // ascending (classId, pixelIdx) regardless of hash layout.
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );

  // Two classes with scattered (non-sorted) precomputed indices; geometry
  // empty so collectPixels relies purely on the index sets.
  const QVector<quint64> class2 = { 200, 5, 255, 17, 130 };
  const QVector<quint64> class1 = { 99, 3, 64, 40 };
  const QVector<RsTrainingGeometry> geoms = {
    roi( 2, QgsGeometry(), class2 ),
    roi( 1, QgsGeometry(), class1 ),
  };

  RsTrainingDataExtraction::Options options; // maxSamplesPerClass == 0
  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms, options );
  REQUIRE( res.ok );
  REQUIRE( res.X.rows == 9 );

  int prevClass = -1;
  int prevPixel = -1;
  for ( int s = 0; s < res.X.rows; ++s )
  {
    const int cls = res.y.at<int>( s, 0 );
    const int pix = static_cast<int>( res.X.at<float>( s, 0 ) );
    REQUIRE( ( cls > prevClass || ( cls == prevClass && pix > prevPixel ) ) );
    prevClass = cls;
    prevPixel = pix;
  }
  // First 4 rows are class 1, last 5 are class 2.
  REQUIRE( res.y.at<int>( 0, 0 ) == 1 );
  REQUIRE( static_cast<int>( res.X.at<float>( 0, 0 ) ) == 3 );
  REQUIRE( res.y.at<int>( 4, 0 ) == 2 );
  REQUIRE( static_cast<int>( res.X.at<float>( 4, 0 ) ) == 5 );
}

TEST_CASE(
  "Training extraction: forced rasterization failure fails closed",
  "[classification][training-data][fail-closed]" )
{
  // #1056 — a rasterize API failure used to be indistinguishable from empty
  // coverage, silently dropping the geometry from the training set. It must
  // now surface as a typed RasterizeFailed error instead of a false success.
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src.tif";
  createRaster( raster, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );

  // Geometry without a cached pixel-index set → goes through the rasterizer.
  const QVector<RsTrainingGeometry> geoms = {
    roi( 1, squareGeom( 0, 16, 8, 8 ) ),
  };

  struct HookGuard
  {
    ~HookGuard() { RsPixelRasterizer::sForceRasterizeGeometriesFailure = nullptr; }
  } guard;
  RsPixelRasterizer::sForceRasterizeGeometriesFailure = []() { return true; };

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    raster, { 1 }, geoms );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsTrainingDataResult::Error::RasterizeFailed );
  REQUIRE( res.X.empty() );
  REQUIRE( res.y.empty() );

  // Failure must propagate from the vector path too.
  const QString vectorPath = tmp.path() + "/training.gpkg";
  createVector( vectorPath, QStringLiteral( "class_id" ), 1, 0.0, 16.0, 8.0, 8.0 );

  RsPixelRasterizer::sForceRasterizeGeometriesFailure = []() { return true; };
  const RsTrainingDataResult resVec = RsTrainingDataExtraction::extractFromVector(
    raster, { 1 }, vectorPath, QStringLiteral( "class_id" ) );
  REQUIRE( !resVec.ok );
  REQUIRE( resVec.error == RsTrainingDataResult::Error::RasterizeFailed );
}

TEST_CASE(
  "Training extraction: vector layer with failing coordinate reprojection fails closed",
  "[classification][training-data][crs]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString raster = tmp.path() + "/src_utm.tif";
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( drv != nullptr );
  GDALDataset *ds = drv->Create( raster.toUtf8().constData(), 16, 16, 1, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 500000.0, 30.0, 0.0, 4500000.0, 0.0, -30.0 };
  ds->SetGeoTransform( gt );
  OGRSpatialReference utmSrs;
  utmSrs.importFromEPSG( 32648 );
  char *wkt = nullptr;
  utmSrs.exportToWkt( &wkt );
  ds->SetProjection( wkt );
  CPLFree( wkt );
  std::vector<float> band( 16 * 16, 10.0f );
  ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 16, 16, band.data(), 16, 16, GDT_Float32, 0, 0 );
  GDALClose( ds );

  const QString vectorPath = tmp.path() + "/training_bad_crs.gpkg";
  GDALDriverH vdrv = GDALGetDriverByName( "GPKG" );
  REQUIRE( vdrv != nullptr );
  GDALDatasetH vds = GDALCreate( vdrv, vectorPath.toUtf8().constData(), 0, 0, 0, GDT_Unknown, nullptr );
  REQUIRE( vds != nullptr );
  OGRSpatialReferenceH geoSrs = OSRNewSpatialReference( nullptr );
  OSRImportFromEPSG( geoSrs, 4326 );
  OGRLayerH lyr = GDALDatasetCreateLayer( vds, "training", geoSrs, wkbPolygon, nullptr );
  OSRDestroySpatialReference( geoSrs );
  REQUIRE( lyr != nullptr );
  OGRFieldDefnH fld = OGR_Fld_Create( "class_id", OFTInteger );
  OGR_L_CreateField( lyr, fld, true );
  OGR_Fld_Destroy( fld );

  OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
  OGR_G_AddPoint_2D( ring, 250.0, 100.0 );
  OGR_G_AddPoint_2D( ring, 260.0, 100.0 );
  OGR_G_AddPoint_2D( ring, 260.0, 110.0 );
  OGR_G_AddPoint_2D( ring, 250.0, 110.0 );
  OGR_G_AddPoint_2D( ring, 250.0, 100.0 );
  OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
  OGR_G_AddGeometryDirectly( poly, ring );
  OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
  OGR_F_SetFieldInteger( feat, 0, 1 );
  OGR_F_SetGeometryDirectly( feat, poly );
  OGR_L_CreateFeature( lyr, feat );
  OGR_F_Destroy( feat );
  GDALClose( vds );

  const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
    raster, { 1 }, vectorPath, QStringLiteral( "class_id" ) );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsTrainingDataResult::Error::NoValidPixels );
  REQUIRE( res.errorMessage.contains( "transformFailed" ) );
}

namespace
{

/// Well-formed WKT2 engineering CRS: parses cleanly, but PROJ has no
/// coordinate operation from an engineering datum to a geodetic one, so
/// OCTNewCoordinateTransformation must return null against any UTM raster
/// (verified with GDAL 3.13 / PROJ 9.x: "Cannot find coordinate operations").
const char kEngCrsWkt[] =
  "ENGCRS[\"Pseudo X-Y\",EDATUM[\"Arbitrary datum\"],CS[Cartesian,2],"
  "AXIS[\"x (X)\",east,ORDER[1]],AXIS[\"y (Y)\",north,ORDER[2]],"
  "LENGTHUNIT[\"metre\",1]]";

/// 16x16 Float32 UTM 33N GeoTIFF, GT {500000,30,0,4500000,0,-30}, no NoData.
QString createUtmRaster( const QString &path )
{
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( drv != nullptr );
  GDALDataset *ds = drv->Create( path.toUtf8().constData(), 16, 16, 1, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 500000.0, 30.0, 0.0, 4500000.0, 0.0, -30.0 };
  ds->SetGeoTransform( gt );
  OGRSpatialReference utmSrs;
  utmSrs.importFromEPSG( 32633 );
  char *wkt = nullptr;
  utmSrs.exportToWkt( &wkt );
  ds->SetProjection( wkt );
  CPLFree( wkt );
  std::vector<float> band( 16 * 16, 10.0f );
  ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 16, 16, band.data(), 16, 16,
                                    GDT_Float32, 0, 0 );
  GDALClose( ds );
  return path;
}

/// Single-feature GPKG training layer declaring \a srsWkt as its CRS.
void createVectorWithCrs( const QString &path, const char *srsWkt, int classId,
                          double x0, double y0, double x1, double y1 )
{
  GDALDriverH drv = GDALGetDriverByName( "GPKG" );
  REQUIRE( drv != nullptr );
  GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(), 0, 0, 0, GDT_Unknown, nullptr );
  REQUIRE( ds != nullptr );
  OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
  REQUIRE( OSRImportFromWkt( srs, const_cast<char **>( &srsWkt ) ) == OGRERR_NONE );
  OGRLayerH lyr = GDALDatasetCreateLayer( ds, "training", srs, wkbPolygon, nullptr );
  OSRDestroySpatialReference( srs );
  REQUIRE( lyr != nullptr );
  OGRFieldDefnH fld = OGR_Fld_Create( "class_id", OFTInteger );
  REQUIRE( OGR_L_CreateField( lyr, fld, true ) == OGRERR_NONE );
  OGR_Fld_Destroy( fld );

  OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
  OGR_G_AddPoint_2D( ring, x0, y0 );
  OGR_G_AddPoint_2D( ring, x1, y0 );
  OGR_G_AddPoint_2D( ring, x1, y1 );
  OGR_G_AddPoint_2D( ring, x0, y1 );
  OGR_G_AddPoint_2D( ring, x0, y0 );
  OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
  OGR_G_AddGeometryDirectly( poly, ring );
  OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
  OGR_F_SetFieldInteger( feat, 0, classId );
  OGR_F_SetGeometryDirectly( feat, poly );
  REQUIRE( OGR_L_CreateFeature( lyr, feat ) == OGRERR_NONE );
  OGR_F_Destroy( feat );
  GDALClose( ds );
}

} // namespace

TEST_CASE(
  "Training extraction: CRS establishment state machine (#2114)",
  "[classification][training-data][crs]" )
{
  using CE = RsTrainingDataExtraction::CrsEstablishment;

  OGRSpatialReferenceH utm = OSRNewSpatialReference( nullptr );
  REQUIRE( OSRImportFromEPSG( utm, 32633 ) == OGRERR_NONE );
  OGRSpatialReferenceH geo = OSRNewSpatialReference( nullptr );
  REQUIRE( OSRImportFromEPSG( geo, 4326 ) == OGRERR_NONE );
  char *utmWkt = nullptr;
  OSRExportToWkt( utm, &utmWkt );

  // CRS-less raster (empty WKT) → historical as-is rule, no transform claimed.
  {
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( "", utm );
    REQUIRE( r.state == CE::AssumeRasterSpace );
    REQUIRE( r.transform == nullptr );
  }
  // CRS-less vector (null SRS) → same historical as-is rule.
  {
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( utmWkt, nullptr );
    REQUIRE( r.state == CE::AssumeRasterSpace );
    REQUIRE( r.transform == nullptr );
  }
  // Present-but-unparseable raster WKT → typed failure (the old code fell
  // through to raw coordinates here).
  {
    const char *garbage = "NOT_A_VALID_WKT STRING";
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( garbage, geo );
    REQUIRE( r.state == CE::Failed );
    REQUIRE( !r.errorMessage.isEmpty() );
  }
  // Same CRS → no transform needed, raw coordinates valid.
  {
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( utmWkt, utm );
    REQUIRE( r.state == CE::NoTransformNeeded );
    REQUIRE( r.transform == nullptr );
  }
  // Differing but reconcilable CRSs → usable transform (4326 → UTM 33N
  // maps (15°E, 0°N) onto the false origin (500000, 0)).
  {
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( utmWkt, geo );
    REQUIRE( r.state == CE::TransformReady );
    REQUIRE( r.transform != nullptr );
    double x = 15.0, y = 0.0, z = 0.0;
    REQUIRE( OCTTransform( r.transform, 1, &x, &y, &z ) );
    REQUIRE( std::abs( x - 500000.0 ) < 1.0 );
    REQUIRE( std::abs( y ) < 1.0 );
    OCTDestroyCoordinateTransformation( r.transform );
  }
  // Declared pair with no coordinate operation (engineering CRS) → typed
  // failure instead of a null handle that silently means "use raw coords".
  {
    OGRSpatialReferenceH eng = OSRNewSpatialReference( nullptr );
    const char *engWkt = kEngCrsWkt;
    REQUIRE( OSRImportFromWkt( eng, const_cast<char **>( &engWkt ) ) == OGRERR_NONE );
    const auto r = RsTrainingDataExtraction::establishVectorToRasterTransform( utmWkt, eng );
    REQUIRE( r.state == CE::Failed );
    REQUIRE( r.transform == nullptr );
    REQUIRE( r.errorMessage.contains( "coordinate operation" ) );
    OSRDestroySpatialReference( eng );
  }

  CPLFree( utmWkt );
  OSRDestroySpatialReference( utm );
  OSRDestroySpatialReference( geo );
}

TEST_CASE(
  "Training extraction: unbuildable vector-to-raster CRS refuses before sampling (#2114)",
  "[classification][training-data][crs]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();
  OGRRegisterAll();

  const QString raster = createUtmRaster( tmp.path() + "/src_utm33.tif" );
  // Engineering-CRS training layer whose raw coordinates happen to overlap
  // the raster footprint: before #2114 the null OCT handle made these
  // "extract successfully" with fully fabricated sample locations.
  const QString vectorPath = tmp.path() + "/training_engcrs.gpkg";
  createVectorWithCrs( vectorPath, kEngCrsWkt, 1,
                       500000.0, 4500000.0, 500300.0, 4500300.0 );

  const RsTrainingDataResult res = RsTrainingDataExtraction::extractFromVector(
    raster, { 1 }, vectorPath, QStringLiteral( "class_id" ) );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsTrainingDataResult::Error::CrsEstablishFailed );
  REQUIRE( res.errorMessage.contains( "coordinate operation" ) );
  // Refusal happened before any feature was read: no training matrix, no
  // labels, no misleading sample statistics.
  REQUIRE( res.X.empty() );
  REQUIRE( res.y.empty() );
  REQUIRE( res.classCounts.isEmpty() );
  REQUIRE( res.featuresRead == 0 );

  // Same-domain historical shape must keep working: CRS-less raster +
  // GPKG without a declared SRS (undefined geographic srs_id 0) uses the
  // coordinates as raster map coordinates, as before.
  const QString rasterNoCrs = tmp.path() + "/src_nocrs.tif";
  createRaster( rasterNoCrs, 16, 16, 1,
                []( int, int r, int c ) { return static_cast<float>( r * 16 + c ); } );
  const QString vectorNoSrs = tmp.path() + "/training_nosrs.gpkg";
  createVector( vectorNoSrs, QStringLiteral( "class_id" ), 1, 0.0, 16.0, 8.0, 8.0 );
  const RsTrainingDataResult legacy =
    RsTrainingDataExtraction::extractFromVector( rasterNoCrs, { 1 }, vectorNoSrs,
                                                 QStringLiteral( "class_id" ) );
  REQUIRE( legacy.ok );
  REQUIRE( legacy.X.rows == 64 );
}
