// tests/test_roi_io.cpp — Phase 10A Task 10.1: RsRoiIO shapefile + sidecar JSON round-trip
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "rs_roi_io.h"
#include "rs_roi_collection.h"
#include "rs_class_def.h"
#include "qgscoordinatereferencesystem.h"
#include "qgsgeometry.h"
#include "qgspointxy.h"

using Catch::Approx;

TEST_CASE( "RoiIO: write+read shapefile preserves class id and sidecar JSON", "[classify][roi][io]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString path = tmp.path() + QStringLiteral( "/rois.shp" );

  RsRoiCollection orig;
  orig.setClassDef( RsClassDef( 1, QStringLiteral( "Forest" ), QColor( "#2da44e" ) ) );
  orig.setClassDef( RsClassDef( 2, QStringLiteral( "Water" ), QColor( "#0969da" ) ) );
  // The FRESH RsRoi objects built here carry pixel indices; the LOADED ROIs
  // will have empty pixelIndices() because raster-coordinate–dependent pixel
  // sets are not persisted by the shapefile (see RsRoiIO::save header comment).
  orig.appendRoi( RsRoi( 1,
                         QgsGeometry::fromWkt( QStringLiteral( "POLYGON((0 0,10 0,10 10,0 10,0 0))" ) ),
                         QVector<quint64>{ 1, 2, 3, 4 } ) );
  orig.appendRoi( RsRoi( 2,
                         QgsGeometry::fromWkt( QStringLiteral( "POLYGON((20 20,30 20,30 30,20 30,20 20))" ) ),
                         QVector<quint64>{ 10, 11 } ) );

  REQUIRE( RsRoiIO::save( path, orig ) );
  REQUIRE( QFile::exists( path ) );
  REQUIRE( QFile::exists( tmp.path() + QStringLiteral( "/rois.classes.json" ) ) );

  RsRoiCollection loaded;
  REQUIRE( RsRoiIO::load( path, loaded ) );
  REQUIRE( loaded.size() == 2 );
  REQUIRE( loaded.at( 0 ).classId() == 1 );
  REQUIRE( loaded.at( 1 ).classId() == 2 );
  // Geometry preserved.
  REQUIRE_FALSE( loaded.at( 0 ).geometry().isNull() );
  REQUIRE_FALSE( loaded.at( 1 ).geometry().isNull() );
  // Pixel indices are intentionally NOT round-tripped — caller recomputes.
  REQUIRE( loaded.at( 0 ).pixelIndices().isEmpty() );
  REQUIRE( loaded.at( 1 ).pixelIndices().isEmpty() );

  // Sidecar JSON brought class defs back.
  REQUIRE( loaded.classDefs().size() == 2 );
  REQUIRE( loaded.classDef( 1 ).name() == QStringLiteral( "Forest" ) );
  REQUIRE( loaded.classDef( 2 ).color() == QColor( "#0969da" ) );
}

TEST_CASE( "RoiIO: load returns false on invalid path", "[classify][roi][io]" )
{
  RsRoiCollection col;
  REQUIRE_FALSE( RsRoiIO::load( QStringLiteral( "/does/not/exist.shp" ), col ) );
  REQUIRE( col.size() == 0 );
}

TEST_CASE( "RoiIO: UTM source CRS round-trip preserves meters", "[classify][roi][io]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString path = tmp.path() + QStringLiteral( "/rois_utm.shp" );

  // UTM zone 50N (WGS 84) — typical Chinese RS lab scene CRS.
  const QgsCoordinateReferenceSystem utm(
    QStringLiteral( "EPSG:32650" ) );
  REQUIRE( utm.isValid() );

  // Square around a realistic UTM easting/northing (meters).
  const QString wkt = QStringLiteral(
    "POLYGON((500000 3500000,500100 3500000,500100 3500100,500000 3500100,500000 3500000))" );

  RsRoiCollection orig;
  orig.setClassDef( RsClassDef( 1, QStringLiteral( "Forest" ), QColor( "#2da44e" ) ) );
  orig.appendRoi( RsRoi( 1, QgsGeometry::fromWkt( wkt ), QVector<quint64>{ 1, 2 } ) );

  REQUIRE( RsRoiIO::save( path, orig, utm ) );
  REQUIRE( QFile::exists( path ) );

  RsRoiCollection loaded;
  REQUIRE( RsRoiIO::load( path, loaded, utm ) );
  REQUIRE( loaded.size() == 1 );
  REQUIRE( loaded.at( 0 ).classId() == 1 );

  const QgsRectangle bb = loaded.at( 0 ).geometry().boundingBox();
  REQUIRE( bb.xMinimum() == Approx( 500000.0 ).margin( 1e-3 ) );
  REQUIRE( bb.yMinimum() == Approx( 3500000.0 ).margin( 1e-3 ) );
  REQUIRE( bb.xMaximum() == Approx( 500100.0 ).margin( 1e-3 ) );
  REQUIRE( bb.yMaximum() == Approx( 3500100.0 ).margin( 1e-3 ) );
}

TEST_CASE( "RoiIO: re-export over an existing group stays consistent and leaves no staged debris (#2792)",
           "[classify][roi][io][p0-2792]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString path = tmp.path() + QStringLiteral( "/rois.shp" );

  RsRoiCollection first;
  first.setClassDef( RsClassDef( 1, QStringLiteral( "Forest" ), QColor( "#2da44e" ) ) );
  first.appendRoi( RsRoi( 1,
                          QgsGeometry::fromWkt( QStringLiteral( "POLYGON((0 0,10 0,10 10,0 10,0 0))" ) ),
                          QVector<quint64>{} ) );
  REQUIRE( RsRoiIO::save( path, first ) );

  // Second generation: different classes, different geometry count. Before
  // the transactional export the overwrite truncated the old group in place
  // — any mid-write failure destroyed the restorable set.
  RsRoiCollection second;
  second.setClassDef( RsClassDef( 7, QStringLiteral( "Urban" ), QColor( "#cf222e" ) ) );
  second.appendRoi( RsRoi( 7,
                           QgsGeometry::fromWkt( QStringLiteral( "POLYGON((20 20,30 20,30 30,20 30,20 20))" ) ),
                           QVector<quint64>{} ) );
  second.appendRoi( RsRoi( 7,
                           QgsGeometry::fromWkt( QStringLiteral( "POLYGON((40 40,50 40,50 50,40 50,40 40))" ) ),
                           QVector<quint64>{} ) );
  REQUIRE( RsRoiIO::save( path, second ) );

  RsRoiCollection loaded;
  REQUIRE( RsRoiIO::load( path, loaded ) );
  REQUIRE( loaded.size() == 2 );
  REQUIRE( loaded.at( 0 ).classId() == 7 );
  REQUIRE( loaded.classDefs().size() == 1 );
  REQUIRE( loaded.classDef( 7 ).name() == QStringLiteral( "Urban" ) );

  // The transactional staging must clean up after itself: no ".tmp" staged
  // siblings may survive a successful publish.
  const QStringList entries = QDir( tmp.path() ).entryList( QDir::Files );
  for ( const QString &entry : entries )
    REQUIRE_FALSE( entry.contains( QStringLiteral( ".tmp" ) ) );
}

TEST_CASE( "RoiIO: last-good recovery tracks the latest committed generation (#2969)",
           "[classify][roi][io][p2-2969]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString path = tmp.path() + QStringLiteral( "/rois.shp" );

  // Generation 1: class "Forest".
  RsRoiCollection first;
  first.setClassDef( RsClassDef( 1, QStringLiteral( "Forest" ), QColor( "#2da44e" ) ) );
  first.appendRoi( RsRoi( 1,
                          QgsGeometry::fromWkt( QStringLiteral( "POLYGON((0 0,10 0,10 10,0 10,0 0))" ) ),
                          QVector<quint64>{} ) );
  REQUIRE( RsRoiIO::save( path, first ) );
  // The rotation channel must exist from the first committed generation on.
  REQUIRE( QFile::exists( tmp.path() + QStringLiteral( "/rois.classes.json.last-good" ) ) );

  // Generation 2: different class definitions overwrite the same shapefile.
  RsRoiCollection second;
  second.setClassDef( RsClassDef( 7, QStringLiteral( "Urban" ), QColor( "#cf222e" ) ) );
  second.appendRoi( RsRoi( 7,
                           QgsGeometry::fromWkt( QStringLiteral( "POLYGON((20 20,30 20,30 30,20 30,20 20))" ) ),
                           QVector<quint64>{} ) );
  REQUIRE( RsRoiIO::save( path, second ) );

  // Main sidecar lost (torn write / user deletion): recovery must surface the
  // LATEST committed generation — class 7 "Urban", not the frozen first
  // generation "Forest" that an un-rotated last-good would resurrect.
  REQUIRE( QFile::remove( tmp.path() + QStringLiteral( "/rois.classes.json" ) ) );

  RsRoiCollection recovered;
  REQUIRE( RsRoiIO::load( path, recovered ) );
  REQUIRE( recovered.classDefs().size() == 1 );
  REQUIRE( recovered.classDef( 7 ).name() == QStringLiteral( "Urban" ) );
  REQUIRE_FALSE( recovered.classDefs().contains( 1 ) );
}
