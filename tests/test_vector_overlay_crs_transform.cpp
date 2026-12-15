// tests/test_vector_overlay_crs_transform.cpp
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_translate_exception.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <qgsapplication.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsgeometry.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgsexception.h>
#include <qgswkbtypes.h>


#include "processing/providers/qgis_algorithms/algorithms/native/native_difference.h"
#include "processing/providers/qgis_algorithms/algorithms/native/native_intersection.h"
#include "processing/providers/qgis_algorithms/algorithms/native/native_union.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_difference.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_dissolve.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_symmetrical_difference.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_spatial_query.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_select_by_location.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.h"
#include "processing/providers/qgis_algorithms/algorithms/vector/vector_merge.h"

namespace {

QgsVectorLayer *createLayer4326(const QString &wktGeom)
{
    auto *layer = new QgsVectorLayer("Polygon?crs=EPSG:4326&field=name:string", "layer_4326", "memory");
    QgsFeature feat(layer->fields());
    feat.setAttribute("name", "feat_4326");
    feat.setGeometry(QgsGeometry::fromWkt(wktGeom));
    QgsFeatureList flist = {feat};
    layer->dataProvider()->addFeatures(flist);
    layer->updateExtents();
    return layer;
}

QgsVectorLayer *createLayer3857(const QString &wktGeom)
{
    auto *layer = new QgsVectorLayer("Polygon?crs=EPSG:3857&field=name:string", "layer_3857", "memory");
    QgsFeature feat(layer->fields());
    feat.setAttribute("name", "feat_3857");
    feat.setGeometry(QgsGeometry::fromWkt(wktGeom));
    QgsFeatureList flist = {feat};
    layer->dataProvider()->addFeatures(flist);
    layer->updateExtents();
    return layer;
}

} // namespace

// QgsProcessingAlgorithm::processAlgorithm is protected in QGIS, and the
// provider subclasses override it without widening access. This wrapper
// re-exposes it so tests can execute an algorithm synchronously.
template <typename A>
class RunnableAlg : public A {
  public:
    using A::processAlgorithm;
};

// QgsException is not a std::exception: without a translator Catch reports
// an escaping processing error as "Unknown exception" and hides the message.
CATCH_TRANSLATE_EXCEPTION( const QgsException &e )
{
  return e.what().toStdString();
}

// Executes a CREATED algorithm instance through the public
// QgsProcessingAlgorithm::run() (prepare -> process -> postProcess). The
// instance must come from create(): that is what runs initAlgorithm(), so
// the parameter definitions exist — calling processAlgorithm() directly on
// an uninitialized prototype threw (no parameter definitions) before any
// geometry work ran. catchExceptions=false: run() swallows
// QgsProcessingException by default; the #1043 contract test observes the
// typed exception, the other cases assert on the ok flag.
static void runProcessingAlgorithm( QgsProcessingAlgorithm &alg, const QVariantMap &params,
                                    QgsProcessingContext &context, QgsProcessingFeedback *feedback,
                                    QVariantMap &results, bool &ok )
{
  ok = false;
  results = alg.run( params, context, feedback, &ok, QVariantMap(), /*catchExceptions=*/false );
}

// Runs a by-location algorithm pair (INPUT/INTERSECT/PREDICATE/OUTPUT shape,
// shared by the spatial-query/select-by-location/extract-by-location family)
// and returns the output feature count.
static long locationOutputCount( QgsProcessingAlgorithm &alg, QgsMapLayer *input, QgsMapLayer *intersect )
{
  QgsProcessingContext context;
  QgsProcessingFeedback feedback;
  QVariantMap params;
  params[QStringLiteral("INPUT")] = QVariant::fromValue( input );
  params[QStringLiteral("INTERSECT")] = QVariant::fromValue( intersect );
  params[QStringLiteral("PREDICATE")] = 0; // intersects
  params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");
  bool ok = false;
  QVariantMap res;
  runProcessingAlgorithm( alg, params, context, &feedback, res, ok );
  REQUIRE( ok );
  REQUIRE( res.contains( QStringLiteral("OUTPUT") ) );
  auto *outLayer = qobject_cast<QgsVectorLayer *>( context.getMapLayer( res[QStringLiteral("OUTPUT")].toString() ) );
  REQUIRE( outLayer != nullptr );
  return static_cast<long>( outLayer->featureCount() );
}

TEST_CASE("Vector overlay algorithms transform geometries across different CRSs (#304)", "[processing][vector][crs]") {
    // Layer 1: EPSG:4326 covering (0,0) to (1,1)
    // In EPSG:3857, (0,0) to (1,1) is approx (0,0) to (111319.49, 111325.14)
    std::unique_ptr<QgsVectorLayer> in4326(createLayer4326("POLYGON((0 0, 1 0, 1 1, 0 1, 0 0))"));
    REQUIRE(in4326->isValid());

    // Layer 2: EPSG:3857 covering (0,0) to (50000, 50000)
    // This is roughly (0,0) to (0.449, 0.449) in EPSG:4326, which overlaps the bottom-left quarter of in4326.
    std::unique_ptr<QgsVectorLayer> ov3857(createLayer3857("POLYGON((0 0, 50000 0, 50000 50000, 0 50000, 0 0))"));
    REQUIRE(ov3857->isValid());

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;

    SECTION("QgsDifferenceAlgorithm with differing CRSs") {
        RunnableAlg<QgsDifferenceAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        QVariantMap params;
        params[QStringLiteral("INPUT")] = QVariant::fromValue(static_cast<QgsMapLayer *>(in4326.get()));
        params[QStringLiteral("OVERLAY")] = QVariant::fromValue(static_cast<QgsMapLayer *>(ov3857.get()));
        params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

        bool ok = false;
        QVariantMap res;
        runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
        REQUIRE(ok);
        REQUIRE(res.contains(QStringLiteral("OUTPUT")));
        auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
        REQUIRE(outLayer != nullptr);
        REQUIRE(outLayer->featureCount() == 1);
        QgsFeature outFeat;
        QgsFeatureIterator it = outLayer->getFeatures();
        REQUIRE(it.nextFeature(outFeat));
        // The original area was 1.0 sq degrees. Difference should subtract the transformed ~0.2 sq degrees.
        CHECK(outFeat.geometry().area() < 0.95);
        CHECK(outFeat.geometry().area() > 0.5);
    }

    SECTION("QgsIntersectionAlgorithm with differing CRSs") {
        RunnableAlg<QgsIntersectionAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        QVariantMap params;
        params[QStringLiteral("INPUT")] = QVariant::fromValue(static_cast<QgsMapLayer *>(in4326.get()));
        params[QStringLiteral("OVERLAY")] = QVariant::fromValue(static_cast<QgsMapLayer *>(ov3857.get()));
        params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

        bool ok = false;
        QVariantMap res;
        runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
        REQUIRE(ok);
        REQUIRE(res.contains(QStringLiteral("OUTPUT")));
        auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
        REQUIRE(outLayer != nullptr);
        REQUIRE(outLayer->featureCount() == 1);
        QgsFeature outFeat;
        QgsFeatureIterator it = outLayer->getFeatures();
        REQUIRE(it.nextFeature(outFeat));
        CHECK(outFeat.geometry().area() > 0.1);
        CHECK(outFeat.geometry().area() < 0.3);
    }

    SECTION("VectorDifferenceAlgorithm with differing CRSs") {
        RunnableAlg<VectorDifferenceAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        QVariantMap params;
        params[QStringLiteral("INPUT")] = QVariant::fromValue(static_cast<QgsMapLayer *>(in4326.get()));
        params[QStringLiteral("OVERLAY")] = QVariant::fromValue(static_cast<QgsMapLayer *>(ov3857.get()));
        params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

        bool ok = false;
        QVariantMap res;
        runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
        REQUIRE(ok);
        REQUIRE(res.contains(QStringLiteral("OUTPUT")));
        auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
        REQUIRE(outLayer != nullptr);
        REQUIRE(outLayer->featureCount() == 1);
        QgsFeature outFeat;
        QgsFeatureIterator it = outLayer->getFeatures();
        REQUIRE(it.nextFeature(outFeat));
        CHECK(outFeat.geometry().area() < 0.95);
        CHECK(outFeat.geometry().area() > 0.5);
    }

    // The by-location sections below use their own discriminating fixtures
    // instead of in4326/ov3857: the shared pair intersects in RAW coordinates
    // too ([0,1] vs [0,50000] overlap), so dropping the reprojection still
    // counted 1 feature and the regression was invisible. The discriminating
    // input sits at [5,6]deg x [5,6]deg, away from the origin.
    SECTION("VectorSpatialQueryAlgorithm with differing CRSs") {
        RunnableAlg<VectorSpatialQueryAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        std::unique_ptr<QgsVectorLayer> input(createLayer4326("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(input->isValid());
        // Raw-DISJOINT but strictly inside the input once reprojected
        // (x 560000..660000 m = lon 5.03..5.93 deg, y 560000..665000 m = lat
        // 5.02..5.98 deg): correct reprojection must intersect.
        std::unique_ptr<QgsVectorLayer> ovReprojectedOnly(createLayer3857(
            "POLYGON((560000 560000, 660000 560000, 660000 665000, 560000 665000, 560000 560000))"));
        REQUIRE(ovReprojectedOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovReprojectedOnly.get()) == 1);

        // Raw-INTERSECTING (the same [5,6] numbers in meters) but disjoint
        // after reprojection (the overlay lands within meters of the origin):
        // dropping the reprojection inflates the count to 1.
        std::unique_ptr<QgsVectorLayer> ovRawOnly(createLayer3857("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(ovRawOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovRawOnly.get()) == 0);
    }

    SECTION("VectorSelectByLocationAlgorithm with differing CRSs") {
        RunnableAlg<VectorSelectByLocationAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        std::unique_ptr<QgsVectorLayer> input(createLayer4326("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(input->isValid());
        std::unique_ptr<QgsVectorLayer> ovReprojectedOnly(createLayer3857(
            "POLYGON((560000 560000, 660000 560000, 660000 665000, 560000 665000, 560000 560000))"));
        REQUIRE(ovReprojectedOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovReprojectedOnly.get()) == 1);

        std::unique_ptr<QgsVectorLayer> ovRawOnly(createLayer3857("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(ovRawOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovRawOnly.get()) == 0);
    }

    SECTION("VectorExtractByLocationAlgorithm with differing CRSs") {
        RunnableAlg<VectorExtractByLocationAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        std::unique_ptr<QgsVectorLayer> input(createLayer4326("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(input->isValid());
        std::unique_ptr<QgsVectorLayer> ovReprojectedOnly(createLayer3857(
            "POLYGON((560000 560000, 660000 560000, 660000 665000, 560000 665000, 560000 560000))"));
        REQUIRE(ovReprojectedOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovReprojectedOnly.get()) == 1);

        std::unique_ptr<QgsVectorLayer> ovRawOnly(createLayer3857("POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"));
        REQUIRE(ovRawOnly->isValid());
        CHECK(locationOutputCount(*alg, input.get(), ovRawOnly.get()) == 0);
    }

    SECTION("VectorMergeAlgorithm with differing CRSs") {
        RunnableAlg<VectorMergeAlgorithm> proto;
        std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

        QVariantMap params;
        QVariantList mapLayers = {
            QVariant::fromValue(static_cast<QgsMapLayer *>(in4326.get())),
            QVariant::fromValue(static_cast<QgsMapLayer *>(ov3857.get()))
        };
        params[QStringLiteral("INPUT_LAYERS")] = mapLayers;
        params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

        bool ok = false;
        QVariantMap res;
        runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
        REQUIRE(ok);
        REQUIRE(res.contains(QStringLiteral("OUTPUT")));
        auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
        REQUIRE(outLayer != nullptr);
        REQUIRE(outLayer->featureCount() == 2);

        // Both features should now be in EPSG:4326 space (extents between -180 and 180 deg)
        QgsFeatureIterator it = outLayer->getFeatures();
        QgsFeature f1, f2;
        REQUIRE(it.nextFeature(f1));
        REQUIRE(it.nextFeature(f2));
        CHECK(f1.geometry().boundingBox().xMaximum() <= 1.01);
        CHECK(f2.geometry().boundingBox().xMaximum() <= 1.01);
    }
}

TEST_CASE("VectorMergeAlgorithm refuses unwritable features instead of dropping them (#1043)",
          "[processing][vector][merge]") {
    // The sink is typed from the FIRST layer's wkbType while INPUT_LAYERS
    // accepts VectorAnyGeometry: merging a Point layer with a Polygon layer
    // used to silently drop every non-converting feature while the task
    // reported success. The addFeature() check (#1043) turns that into a
    // loud QgsProcessingException.
    std::unique_ptr<QgsVectorLayer> pointLayer(new QgsVectorLayer(
        "Point?crs=EPSG:4326&field=name:string", "merge_pt", "memory"));
    REQUIRE(pointLayer->isValid());
    QgsFeature pt(pointLayer->fields());
    pt.setAttribute("name", "pt");
    pt.setGeometry(QgsGeometry::fromWkt("POINT(0 0)"));
    QgsFeatureList ptList = {pt};
    REQUIRE(pointLayer->dataProvider()->addFeatures(ptList));

    std::unique_ptr<QgsVectorLayer> polyLayer(new QgsVectorLayer(
        "Polygon?crs=EPSG:4326&field=name:string", "merge_poly", "memory"));
    REQUIRE(polyLayer->isValid());
    QgsFeature pg(polyLayer->fields());
    pg.setAttribute("name", "pg");
    pg.setGeometry(QgsGeometry::fromWkt("POLYGON((0 0, 1 0, 1 1, 0 1, 0 0))"));
    QgsFeatureList pgList = {pg};
    REQUIRE(polyLayer->dataProvider()->addFeatures(pgList));

    RunnableAlg<VectorMergeAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    QVariantMap params;
    QVariantList mapLayers = {
        QVariant::fromValue(static_cast<QgsMapLayer *>(pointLayer.get())),
        QVariant::fromValue(static_cast<QgsMapLayer *>(polyLayer.get()))
    };
    params[QStringLiteral("INPUT_LAYERS")] = mapLayers;
    params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

    bool ok = true;
    try {
        // catchExceptions=false: run() swallows QgsProcessingException by
        // default (logging it and setting *ok=false); the #1043 contract is
        // that the algorithm REFUSES unwritable features with the typed
        // exception, so this test observes it through the documented knob.
        {
            QVariantMap ignored;
            runProcessingAlgorithm(*alg, params, context, &feedback, ignored, ok);
        }
        FAIL("expected QgsProcessingException for features the sink cannot store");
    } catch (const QgsProcessingException &e) {
        const QString message = e.what();
        CHECK(message.contains(QStringLiteral("Could not write feature"), Qt::CaseInsensitive));
        CHECK(message.contains(QStringLiteral("geometry type"), Qt::CaseInsensitive));
    }
    CHECK_FALSE(ok);

    // Same-type merges still succeed (the guard must not reject valid work).
    std::unique_ptr<QgsVectorLayer> pointLayer2(new QgsVectorLayer(
        "Point?crs=EPSG:4326&field=name:string", "merge_pt2", "memory"));
    REQUIRE(pointLayer2->isValid());
    QgsFeature pt2(pointLayer2->fields());
    pt2.setAttribute("name", "pt2");
    pt2.setGeometry(QgsGeometry::fromWkt("POINT(2 2)"));
    QgsFeatureList pt2List = {pt2};
    REQUIRE(pointLayer2->dataProvider()->addFeatures(pt2List));

    QVariantMap params2;
    QVariantList mapLayers2 = {
        QVariant::fromValue(static_cast<QgsMapLayer *>(pointLayer.get())),
        QVariant::fromValue(static_cast<QgsMapLayer *>(pointLayer2.get()))
    };
    params2[QStringLiteral("INPUT_LAYERS")] = mapLayers2;
    params2[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");
    bool ok2 = false;
    QVariantMap res2;
    runProcessingAlgorithm(*alg, params2, context, &feedback, res2, ok2);
    REQUIRE(ok2);
    auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res2[QStringLiteral("OUTPUT")].toString()));
    REQUIRE(outLayer != nullptr);
    CHECK(outLayer->featureCount() == 2);
}

TEST_CASE("VectorMergeAlgorithm unions input fields and promotes type conflicts",
          "[processing][vector][merge]") {
    std::unique_ptr<QgsVectorLayer> firstLayer(new QgsVectorLayer(
        "Point?crs=EPSG:4326&field=shared:integer&field=a:string", "merge_fields_first", "memory"));
    REQUIRE(firstLayer->isValid());
    QgsFeature first(firstLayer->fields());
    first.setAttribute("shared", 42);
    first.setAttribute("a", "alpha");
    first.setGeometry(QgsGeometry::fromWkt("POINT(0 0)"));
    QgsFeatureList firstList{first};
    REQUIRE(firstLayer->dataProvider()->addFeatures(firstList));

    std::unique_ptr<QgsVectorLayer> secondLayer(new QgsVectorLayer(
        "Point?crs=EPSG:4326&field=shared:string&field=b:integer", "merge_fields_second", "memory"));
    REQUIRE(secondLayer->isValid());
    QgsFeature second(secondLayer->fields());
    second.setAttribute("shared", "beta");
    second.setAttribute("b", 7);
    second.setGeometry(QgsGeometry::fromWkt("POINT(1 1)"));
    QgsFeatureList secondList{second};
    REQUIRE(secondLayer->dataProvider()->addFeatures(secondList));

    RunnableAlg<VectorMergeAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    QVariantMap params;
    QVariantList mapLayers = {
        QVariant::fromValue(static_cast<QgsMapLayer *>(firstLayer.get())),
        QVariant::fromValue(static_cast<QgsMapLayer *>(secondLayer.get()))
    };
    params[QStringLiteral("INPUT_LAYERS")] = mapLayers;
    params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

    bool ok = false;
    QVariantMap res;
    runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
    REQUIRE(ok);
    auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
    REQUIRE(outLayer != nullptr);
    REQUIRE(outLayer->featureCount() == 2);

    CHECK(outLayer->fields().count() == 3);
    const int sharedIdx = outLayer->fields().lookupField(QStringLiteral("shared"));
    const int aIdx = outLayer->fields().lookupField(QStringLiteral("a"));
    const int bIdx = outLayer->fields().lookupField(QStringLiteral("b"));
    REQUIRE(sharedIdx >= 0);
    REQUIRE(aIdx >= 0);
    REQUIRE(bIdx >= 0);
    CHECK(outLayer->fields().at(sharedIdx).type() == QMetaType::Type::QString);

    bool sawFirst = false;
    bool sawSecond = false;
    QgsFeatureIterator it = outLayer->getFeatures();
    QgsFeature out;
    while (it.nextFeature(out)) {
        if (out.attribute(sharedIdx).toString() == QStringLiteral("42")) {
            sawFirst = true;
            CHECK(out.attribute(aIdx).toString() == QStringLiteral("alpha"));
            CHECK(out.attribute(bIdx).isNull());
        } else if (out.attribute(sharedIdx).toString() == QStringLiteral("beta")) {
            sawSecond = true;
            CHECK(out.attribute(aIdx).isNull());
            CHECK(out.attribute(bIdx).toInt() == 7);
        }
    }
    CHECK(sawFirst);
    CHECK(sawSecond);
}

TEST_CASE("VectorDissolveAlgorithm keeps every group and the union area (#1056)",
          "[processing][vector][dissolve]") {
    // Two adjacent squares share the edge x=1; dissolving by the group field
    // must yield ONE feature per group with the correct union geometry. The
    // historical implementation re-copied the accumulated geometry on every
    // feature (O(group²)); the refactor collects parts and unions once.
    std::unique_ptr<QgsVectorLayer> layer(new QgsVectorLayer(
        "Polygon?crs=EPSG:4326&field=grp:string", "dissolve_in", "memory"));
    REQUIRE(layer->isValid());
    QgsFeatureList feats;
    const char *groups[3] = {"a", "a", "b"};
    const char *wkts[3] = {
        "POLYGON((0 0, 1 0, 1 1, 0 1, 0 0))",
        "POLYGON((1 0, 2 0, 2 1, 1 1, 1 0))",
        "POLYGON((5 5, 6 5, 6 6, 5 6, 5 5))"
    };
    for (int i = 0; i < 3; ++i) {
        QgsFeature f(layer->fields());
        f.setAttribute("grp", QString::fromUtf8(groups[i]));
        f.setGeometry(QgsGeometry::fromWkt(wkts[i]));
        feats.append(f);
    }
    REQUIRE(layer->dataProvider()->addFeatures(feats));

    RunnableAlg<VectorDissolveAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    QVariantMap params;
    params[QStringLiteral("INPUT")] = QVariant::fromValue(static_cast<QgsMapLayer *>(layer.get()));
    params[QStringLiteral("FIELD")] = QStringLiteral("grp");
    params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

    bool ok = false;
    QVariantMap res;
    runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
    REQUIRE(ok);
    auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
    REQUIRE(outLayer != nullptr);
    // Group "a" (two adjacent squares) and group "b" (one square).
    REQUIRE(outLayer->featureCount() == 2);

    double areaA = -1.0;
    double areaB = -1.0;
    QgsFeatureIterator it = outLayer->getFeatures();
    QgsFeature of;
    while (it.nextFeature(of)) {
        const double area = of.geometry().area();
        if (of.attribute("grp").toString() == QStringLiteral("a"))
            areaA = area;
        else
            areaB = area;
    }
    CHECK_THAT(areaA, Catch::Matchers::WithinAbs(2.0, 1e-6));
    CHECK_THAT(areaB, Catch::Matchers::WithinAbs(1.0, 1e-6));
}

TEST_CASE("VectorMergeAlgorithm accepts every geometry class into an Unknown-class sink",
          "[processing][vector][merge]") {
    // Review P2: the #1043 class guard must not fire when the FIRST layer
    // types the sink as Unknown (Geometry-typed memory layer, generic GPKG
    // geometry table) — such sinks legally store every class, and master
    // accepted this merge before the guard existed.
    //
    // A memory layer can never be Unknown-TYPED (QgsMemoryProvider::isValid
    // is mWkbType != Unknown, so "Geometry?..." yields an invalid layer), but
    // a GeometryCollection layer is valid and its geometry CLASS is Unknown
    // (QgsWkbTypes::geometryType(GeometryCollection) == Unknown) — exactly
    // the exempt sink class the #1043 guard must let through.
    std::unique_ptr<QgsVectorLayer> anyLayer(new QgsVectorLayer(
        "GeometryCollection?crs=EPSG:4326&field=name:string", "merge_any", "memory"));
    REQUIRE(anyLayer->isValid());
    QgsFeature pg(anyLayer->fields());
    pg.setAttribute("name", "pg");
    pg.setGeometry(QgsGeometry::fromWkt("GEOMETRYCOLLECTION(POLYGON((0 0, 1 0, 1 1, 0 1, 0 0)))"));
    QgsFeatureList pgList{pg};
    REQUIRE(anyLayer->dataProvider()->addFeatures(pgList));
    REQUIRE(QgsWkbTypes::geometryType(anyLayer->wkbType()) == Qgis::GeometryType::Unknown);

    std::unique_ptr<QgsVectorLayer> pointLayer(new QgsVectorLayer(
        "Point?crs=EPSG:4326&field=name:string", "merge_pt3", "memory"));
    REQUIRE(pointLayer->isValid());
    QgsFeature pt(pointLayer->fields());
    pt.setAttribute("name", "pt");
    pt.setGeometry(QgsGeometry::fromWkt("POINT(2 2)"));
    QgsFeatureList ptList{pt};
    REQUIRE(pointLayer->dataProvider()->addFeatures(ptList));

    RunnableAlg<VectorMergeAlgorithm> proto;
    std::unique_ptr<QgsProcessingAlgorithm> alg(proto.create());

    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    QVariantMap params;
    QVariantList mapLayers = {
        QVariant::fromValue(static_cast<QgsMapLayer *>(anyLayer.get())),
        QVariant::fromValue(static_cast<QgsMapLayer *>(pointLayer.get()))
    };
    params[QStringLiteral("INPUT_LAYERS")] = mapLayers;
    params[QStringLiteral("OUTPUT")] = QStringLiteral("memory:");

    bool ok = false;
    QVariantMap res;
    runProcessingAlgorithm(*alg, params, context, &feedback, res, ok);
    REQUIRE(ok);
    auto *outLayer = qobject_cast<QgsVectorLayer *>(context.getMapLayer(res[QStringLiteral("OUTPUT")].toString()));
    REQUIRE(outLayer != nullptr);
    CHECK(outLayer->featureCount() == 2);
}
