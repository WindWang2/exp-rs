// test_processing_swarm_p2_vector.cpp — regression cases for two vector
// algorithm geometry-type P2 findings (issue #2160, goal-01 R6):
//   F-S-processing-12-04 — convexhull inherited the INPUT layer's WKB type for
//                     its sink: point/line inputs produced a Point/LineString
//                     sink that cannot carry the Polygon hulls.
//   F-S-processing-14-03 — vector_multipart_to_singlepart inherited the
//                     Multi* source type for its sink, so file writers
//                     re-wrapped every single part into a multipart geometry.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_translate_exception.hpp>

#include "processing/providers/qgis_algorithms/algorithms/native/native_convex_hull.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_multipart_to_singlepart.h"

#include <qgsexception.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsfeature.h>
#include <qgsvectorlayer.h>
#include <qgswkbtypes.h>

#include <memory>

// QgsException is not a std::exception: without a translator Catch hides the
// message as "Unknown exception".
CATCH_TRANSLATE_EXCEPTION( const QgsException &e )
{
    return e.what().toStdString();
}

namespace
{

// QgsProcessingAlgorithm::processAlgorithm is protected; re-expose it.
template <typename A>
class RunnableAlg : public A
{
  public:
    using A::processAlgorithm;
};

QgsVectorLayer *createMultiPointLayer()
{
    // One MULTIPOINT feature whose hull is a real polygon: the defect is that
    // the sink inherited the MultiPoint type and the writer rejected the hull.
    auto *layer = new QgsVectorLayer( QStringLiteral( "MultiPoint?crs=EPSG:4326&field=name:string" ),
                                      QStringLiteral( "mpts" ), QStringLiteral( "memory" ) );
    QgsFeature f( layer->fields() );
    f.setAttribute( 0, QStringLiteral( "cloud" ) );
    f.setGeometry( QgsGeometry::fromWkt(
        QStringLiteral( "MULTIPOINT((0 0),(10 0),(10 10),(0 10),(5 5))" ) ) );
    QgsFeatureList features{ f };
    layer->dataProvider()->addFeatures( features );
    layer->updateExtents();
    return layer;
}

QgsVectorLayer *createMultiPolygonLayer()
{
    auto *layer = new QgsVectorLayer(
        QStringLiteral( "MultiPolygon?crs=EPSG:4326&field=name:string" ),
        QStringLiteral( "multi" ), QStringLiteral( "memory" ) );
    QgsFeature f( layer->fields() );
    f.setAttribute( 0, QStringLiteral( "m0" ) );
    f.setGeometry( QgsGeometry::fromWkt(
        QStringLiteral( "MULTIPOLYGON(((0 0,1 0,1 1,0 1,0 0)),((5 5,6 5,6 6,5 6,5 5)))" ) ) );
    QgsFeatureList features{ f };
    layer->dataProvider()->addFeatures( features );
    layer->updateExtents();
    return layer;
}

} // namespace

TEST_CASE( "F-S-processing-12-04: convex hull writes into a Polygon-typed sink",
           "[processing][swarm_p2][vector]" )
{
    std::unique_ptr<QgsVectorLayer> input( createMultiPointLayer() );
    REQUIRE( input->isValid() );

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;

    RunnableAlg<QgsConvexHullAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg( proto.create() );
    QVariantMap params;
    params[QStringLiteral( "INPUT" )] = QVariant::fromValue( static_cast<QgsMapLayer *>( input.get() ) );
    params[QStringLiteral( "OUTPUT" )] = QStringLiteral( "memory:" );

    bool ok = false;
    const QVariantMap results = alg->run( params, context, &feedback, &ok, QVariantMap(),
                                          /*catchExceptions=*/false );
    REQUIRE( ok );

    REQUIRE( results.contains( QStringLiteral( "OUTPUT" ) ) );
    auto *out = qobject_cast<QgsVectorLayer *>(
        context.getMapLayer( results.value( QStringLiteral( "OUTPUT" ) ).toString() ) );
    REQUIRE( out != nullptr );
    // Master behavior (red): the output layer is POINT-typed (inherited) while
    // the hull geometry is a polygon. Fixed: a Polygon sink.
    CHECK( QgsWkbTypes::geometryType( out->wkbType() ) == Qgis::GeometryType::Polygon );
}

TEST_CASE( "F-S-processing-14-03: multipart-to-singlepart writes single geometries",
           "[processing][swarm_p2][vector]" )
{
    std::unique_ptr<QgsVectorLayer> input( createMultiPolygonLayer() );
    REQUIRE( input->isValid() );

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;

    RunnableAlg<VectorMultipartToSinglepartAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg( proto.create() );
    QVariantMap params;
    params[QStringLiteral( "INPUT" )] = QVariant::fromValue( static_cast<QgsMapLayer *>( input.get() ) );
    params[QStringLiteral( "OUTPUT" )] = QStringLiteral( "memory:" );

    bool ok = false;
    const QVariantMap results = alg->run( params, context, &feedback, &ok, QVariantMap(),
                                          /*catchExceptions=*/false );
    REQUIRE( ok );

    REQUIRE( results.contains( QStringLiteral( "OUTPUT" ) ) );
    auto *out = qobject_cast<QgsVectorLayer *>(
        context.getMapLayer( results.value( QStringLiteral( "OUTPUT" ) ).toString() ) );
    REQUIRE( out != nullptr );
    // Master behavior (red): the sink keeps MULTIPOLYGON type, so parts get
    // re-wrapped. Fixed: a single-type sink.
    CHECK_FALSE( QgsWkbTypes::isMultiType( out->wkbType() ) );
    CHECK( out->wkbType() == Qgis::WkbType::Polygon );
}
