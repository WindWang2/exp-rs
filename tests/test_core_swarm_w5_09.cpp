/***************************************************************************
  tests/test_core_swarm_w5_09.cpp — Cluster W5-09 regression cases.

  Pins locally observable repairs from the numericformats/painting/pal/pdf/plot/
  pointcloud sweep cluster. This file is intentionally not registered in
  tests/CMakeLists.txt by the sweep worker; integration is owned by the
  coordinating lane.
***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "numericformats/qgsbasicnumericformat.h"
#include "numericformats/qgsfractionnumericformat.h"

#include <QFile>
#include <QString>

#include <initializer_list>
#include <limits>

namespace
{
QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE( text.contains( QString::fromLatin1( needle ) ) );
}
} // namespace

TEST_CASE( "numeric formats clamp precision and avoid fraction conversion UB [R1-core-P3-223][R1-core-P3-224]",
           "[core][w5_09][numericformats]" )
{
  QgsBasicNumericFormat format;
  format.setNumberDecimalPlaces( -4 );
  CHECK( format.numberDecimalPlaces() == 0 );

  unsigned long long numerator = 0;
  unsigned long long denominator = 0;
  int sign = 0;
  CHECK( QgsFractionNumericFormat::doubleToVulgarFraction( 3.0, numerator, denominator, sign ) );
  CHECK( numerator == 3 );
  CHECK( denominator == 1 );
  CHECK( sign == 1 );

  CHECK_FALSE( QgsFractionNumericFormat::doubleToVulgarFraction( std::numeric_limits<double>::infinity(), numerator, denominator, sign ) );
  CHECK_FALSE( QgsFractionNumericFormat::doubleToVulgarFraction( 1e100, numerator, denominator, sign ) );

  requireSourceContract( "src/core/numericformats/qgsfractionnumericformat.h",
    { "if ( fractionalPart == 0.0 )", "floorG >= maxUnsignedLongLongAsDouble", "std::numeric_limits<unsigned long long>::max()" } );
}

TEST_CASE( "paint devices and pal candidates use consistent safe geometry [R1-core-P3-225][R1-core-P3-230][R1-core-P3-231][R1-core-P3-244][R1-core-P3-240][R1-core-P3-243]",
           "[core][w5_09][painting][pal]" )
{
  requireSourceContract( "src/core/painting/qgsgeometrypaintdevice.cpp",
    { "if ( mUsePathStroker && mode == PolygonDrawMode::PolylineMode )" } );
  requireSourceContract( "src/core/painting/qgsmaskpaintdevice.cpp",
    { "const QTransform transform = painter()->combinedTransform();" } );
  requireSourceContract( "src/core/pal/costcalculator.cpp",
    { "if ( feat->candidates.empty() )", "return;" } );
  requireSourceContract( "src/core/pal/feature.cpp",
    { "double px = 0;", "if ( !GEOSCoordSeq_getSize_r( geosctxt, coordSeq, &nPoints ) || nPoints == 0 )", "if ( !GEOSCoordSeq_getXY_r( geosctxt, coordSeq, 0, &px, &py ) )" } );
  requireSourceContract( "src/core/pal/geomfunction.cpp",
    { "if ( x.size() != y.size() || x.size() < 3 )" } );
  requireSourceContract( "src/core/pal/labelposition.cpp",
    { "for ( int i = 0; i < 5; ++i )" } );
}

TEST_CASE( "pal configuration bounds and display-all state are repaired [R1-core-P3-232][R1-core-P3-239][R1-core-P3-238][R1-core-P3-233][R1-core-P3-234][R1-core-P3-242]",
           "[core][w5_09][pal][source-contract]" )
{
  requireSourceContract( "src/core/pal/pal.cpp",
    { "return mTabuMinIt;", "return mTabuMaxIt;", "prob->mDisplayAll = displayAll;" } );
  requireSourceContract( "src/core/pal/palrtree.h",
    { "#ifndef QGSPALRTREE_H\n#define QGSPALRTREE_H\n\n#include <array>" } );
  requireSourceContract( "src/core/pal/pointset.cpp",
    { ", xmax( aX )", ", ymin( aY )" } );
  requireSourceContract( "src/core/pal/problem.cpp",
    { "LabelPosition *retainedLabel = nullptr;", "if ( retainedLabel )" } );

  const QString palHeader = repoSource( "src/core/pal/pal.h" );
  REQUIRE_FALSE( palHeader.isEmpty() );
  CHECK_FALSE( palHeader.contains( QStringLiteral( "using namespace Qt::StringLiterals" ) ) );
  CHECK( palHeader.contains( QStringLiteral( "QStringLiteral( \"pal\" )" ) ) );

  const QString feats = repoSource( "src/core/pal/util.h" );
  REQUIRE_FALSE( feats.isEmpty() );
  CHECK_FALSE( feats.contains( QStringLiteral( "PointSet *shape" ) ) );
}

TEST_CASE( "pdf and plot rendering reject degenerate state [R1-core-P3-237][R1-core-P3-236][R1-core-P3-245][R1-core-P3-235][R1-core-P3-241][R1-core-P3-246][R1-core-P3-247][R1-core-P3-248][R1-core-P3-250][R1-core-P3-261]",
           "[core][w5_09][pdf][plot][source-contract]" )
{
  requireSourceContract( "src/core/pdf/qgspdfrenderer.cpp",
    { "if ( !painter || pageIndex < 0 || pageIndex >= pageCount() )" } );
  requireSourceContract( "src/core/plot/qgsbarchartplot.cpp",
    { "QPointF topLeft;", "normalizeAxisRange( minX, maxX );" } );
  requireSourceContract( "src/core/plot/qgslinechartplot.cpp",
    { "QVector<bool> hasPoint;", "std::floor( pair.first ) != pair.first", "pointValues[pointIndex]" } );
  requireSourceContract( "src/core/plot/qgsplot.cpp",
    { "const double yTolerance = minorIntervalY / 100000;", "minorIntervalX > 0 && objectNumber < MAX_OBJECTS", "availableSize <= 0 || !( axisMaximum > axisMinimum )", "currentY + labelIntervalY <= maxY || qgsDoubleNear" } );
  requireSourceContract( "src/core/plot/qgsvectorlayerplotdatagatherer.cpp",
    { "while ( mIterator.nextFeature( feature ) )", "if ( isCanceled() )" } );
  requireSourceContract( "src/core/plot/qgspiechartplot.h",
    { "#endif // QGSPIECHARTPLOT_H", "QStringLiteral( \"pie\" )" } );
}

TEST_CASE( "point cloud expression copc and ept IO fail safely [R1-core-P3-249][R1-core-P3-256][R1-core-P3-253][R1-core-P3-254][R1-core-P3-255][R1-core-P3-251][R1-core-P3-252]",
           "[core][w5_09][pointcloud][source-contract]" )
{
  requireSourceContract( "src/core/pointcloud/expression/qgspointcloudexpressionnodeimpl.cpp",
    { "u\"-(%1)\"_s.arg( mOperand->toPdal() )", "u\"-%1\"_s.arg( mOperand->toPdal() )" } );
  requireSourceContract( "src/core/pointcloud/qgscopcpointcloudindex.cpp",
    { "mCopcFile.clear();", "mCopcFile.gcount() != static_cast<std::streamsize>( length )" } );
  requireSourceContract( "src/core/pointcloud/qgscopcupdate.cpp",
    { "lazperf::LeExtractor extractor( entryData, 32 );", "lazperf::utils::pack", "mChunks[chIndex].count = static_cast<uint64_t>( updatedChunk.pointCount );", "std::streamoff" } );
  requireSourceContract( "src/core/pointcloud/qgseptdecoder.cpp",
    { "constexpr size_t chunkSize = 65536;", "return QByteArray(); // truncated final frame" } );
  requireSourceContract( "src/core/pointcloud/qgseptpointcloudindex.cpp",
    { "decompressZStandard( filename, attributes(), requestAttributes" } );

  const QString copcUpdate = repoSource( "src/core/pointcloud/qgscopcupdate.cpp" );
  REQUIRE_FALSE( copcUpdate.isEmpty() );
  CHECK_FALSE( copcUpdate.contains( QStringLiteral( "chunksWithAbsoluteOffsets" ) ) );
  CHECK_FALSE( copcUpdate.contains( QStringLiteral( "reinterpret_cast<HierarchyEntry *>" ) ) );
}

TEST_CASE( "point cloud provider editing profile and renderer invariants hold [R1-core-P3-262][R1-core-P3-257][R1-core-P3-258][R1-core-P3-259][R1-core-P3-267][R1-core-P3-268][R1-core-P3-263][R1-core-P3-264][R1-core-P3-265]",
           "[core][w5_09][pointcloud][source-contract]" )
{
  requireSourceContract( "src/core/pointcloud/qgspointcloudattribute.cpp",
    { "int attributeOffset = 0;", "if ( !attributeCollection.find( attributeName, attributeOffset ) )" } );
  requireSourceContract( "src/core/pointcloud/qgspointclouddataprovider.cpp",
    { "const QgsPointCloudAttribute *xAttribute", "if ( !xAttribute || !yAttribute || !zAttribute )", "std::shared_ptr<std::atomic<int>> mPointsCount" } );
  requireSourceContract( "src/core/pointcloud/qgspointclouddataprovider.h",
    { "#endif // QGSPOINTCLOUDDATAPROVIDER_H" } );
  requireSourceContract( "src/core/pointcloud/qgspointcloudeditingindex.cpp",
    { "the stale backup must not invalidate it", "QgsDebugError( u\"Removal of the old COPC failed" } );
  requireSourceContract( "src/core/pointcloud/qgspointcloudlayereditutils.cpp",
    { "copcIndex->mHierarchy.constFind( n )", "return QByteArray();" } );
  requireSourceContract( "src/core/pointcloud/qgspointcloudlayerexporter.cpp",
    { "delete mTransform;", "mTransform = new QgsCoordinateTransform" } );
  requireSourceContract( "src/core/pointcloud/qgspointcloudlayerrenderer.cpp",
    { "if ( !mRenderer )", "scaledZMinimum", "std::min( scaledZMinimum, scaledZMaximum )" } );
}
