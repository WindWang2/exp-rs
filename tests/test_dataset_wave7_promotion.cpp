// test_dataset_wave7_promotion.cpp — #2865 platform7 regression companion.
//
// The upstream regression report (#2865) suspected a product defect in
// SamplePromoter::promoteClassification/promoteAnnotations ("requireDraftVersion
// rejects a valid draft"). Root cause found on this track: the product contract
// is correct — validateAnnotation (src/dataset/annotation.cpp:150-188, header
// comment cites goal §44) refuses weak/pseudo/model-assisted annotations whose
// sourceDetail lacks a non-empty generation_config, and the committed test
// fixture in test_platform7_library.cpp predates that contract (its
// DraftFixture::source() records model_id/model_digest/threshold but no
// generation_config).
//
// This target pins the CURRENT contract from the product side so the fixture
// drift stays visible and the promotion path itself is regression-protected:
//   1. a contract-valid source promotes classification and annotations,
//   2. the same source without generation_config is refused with a typed
//      diagnostic naming the field,
//   3. the suspected requireDraftVersion path passes for a real draft version.
// The committed test file is owned by open PR #2869 (fixture update deferred
// to it, tracked in the track PR_BODY deferred table).
#include <catch2/catch_test_macros.hpp>

#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/label_schema.h"
#include "dataset/sample_promotion.h"

#include <QJsonObject>
#include <QTemporaryDir>

using namespace sicnu::dataset;

namespace
{

LabelSchema twoClassSchema()
{
    LabelSchema schema;
    schema.setSchemaId( QStringLiteral( "11111111-1111-4111-8111-111111111111" ) );
    schema.setVersion( 1 );
    LabelClass water;
    water.setStableId( QStringLiteral( "22222222-2222-4222-8222-222222222222" ) );
    water.setCode( QStringLiteral( "water" ) );
    LabelClass forest;
    forest.setStableId( QStringLiteral( "33333333-3333-4333-8333-333333333333" ) );
    forest.setCode( QStringLiteral( "forest" ) );
    schema.classes().append( water );
    schema.classes().append( forest );
    REQUIRE( schema.validate().has_value() );
    return schema;
}

/// Minimal draft store mirroring the platform7 fixture's shape: one dataset,
/// one draft version, two point samples available as annotation targets.
struct DraftFixture
{
    QTemporaryDir dir;
    DatasetStore store;
    DatasetId datasetId;
    DatasetVersionId versionId;
    QVector<SampleRecord> samples;

    DraftFixture()
    {
        REQUIRE( store.open( dir.filePath( QStringLiteral( "ds.db" ) ) ) );
        datasetId = DatasetId::generate();
        REQUIRE( store.createDataset( datasetId, QStringLiteral( "wave7" ) ).has_value() );
        versionId = DatasetVersionId::generate();
        DatasetManifest manifest;
        manifest.setDatasetId( datasetId.toString() );
        manifest.setVersionId( versionId.toString() );
        manifest.setName( QStringLiteral( "wave7" ) );
        manifest.setCreatedAtUtc( QDateTime::fromString(
            QStringLiteral( "2026-12-25T00:00:00.000Z" ), Qt::ISODateWithMs ) );
        REQUIRE( store.createDraftVersion( manifest ).has_value() );

        for ( int i = 0; i < 2; ++i )
        {
            SampleRecord sample;
            sample.setSampleId( SampleId::generate().toString() );
            sample.setDatasetVersionId( versionId.toString() );
            sample.setKind( SampleKind::Point );
            sample.setGroupId( QStringLiteral( "scene-%1" ).arg( i ) );
            PointSample point;
            point.x = i;
            point.y = i;
            sample.payload() = point;
            samples.append( sample );
        }
        REQUIRE( store.addSamples( samples ).has_value() );
    }

    PromotionSource source( bool withGenerationConfig ) const
    {
        PromotionSource s;
        s.assetId = QStringLiteral( "aaaaaaaa-0000-4000-8000-000000000009" );
        s.revision = 1;
        s.annotationSource = AnnotationSourceType::ModelAssisted;
        s.sourceDetail = QJsonObject{
            { QStringLiteral( "model_id" ), QStringLiteral( "segformer" ) },
            { QStringLiteral( "model_digest" ), QStringLiteral( "deadbeef" ) },
            { QStringLiteral( "threshold" ), 0.5 },
        };
        if ( withGenerationConfig )
        {
            s.sourceDetail.insert(
                QStringLiteral( "generation_config" ),
                QJsonObject{ { QStringLiteral( "mode" ), QStringLiteral( "wave7-fixture" ) } } );
        }
        s.workflowProvenance =
            QJsonObject{ { QStringLiteral( "operator" ), QStringLiteral( "rs:classify" ) } };
        return s;
    }
};

QVector<ClassifiedRegion> twoRegions()
{
    QVector<ClassifiedRegion> regions;
    ClassifiedRegion a;
    a.rawValue = 7;
    a.geometryWkt = QStringLiteral( "POLYGON((0 0, 4 0, 4 4, 0 4, 0 0))" );
    a.groupId = QStringLiteral( "scene-1" );
    regions.append( a );
    ClassifiedRegion b;
    b.rawValue = 9;
    b.geometryWkt = QStringLiteral( "POLYGON((10 10, 14 10, 14 14, 10 14, 10 10))" );
    regions.append( b );
    return regions;
}

} // namespace

TEST_CASE( "classification promotion succeeds for a contract-valid model-assisted source (#2865)",
           "[wave7][promotion][classification]" )
{
    DraftFixture fx;
    SamplePromoter promoter( fx.store );
    const auto schema = twoClassSchema();
    QVector<ClassCodeRule> rules = {
        { 7, QStringLiteral( "water" ) },
        { 9, QStringLiteral( "forest" ) },
    };

    const auto promoted =
        promoter.promoteClassification( fx.versionId, fx.source( true ), rules, twoRegions(), &schema );
    REQUIRE( promoted.has_value() );
    CHECK( promoted.value().samplesWritten == 2 );
    CHECK( promoted.value().annotationsWritten == 2 );

    // The stored annotations resolve against the governing schema: identity
    // survived the promotion pipeline end to end.
    const auto page = fx.store.samplesPage( fx.versionId, 0, 500 );
    REQUIRE( page.has_value() );
    qint64 polygonSamples = 0;
    for ( const auto &sample : page.value().second )
    {
        if ( sample.kind() != SampleKind::Polygon )
            continue;
        ++polygonSamples;
        const auto tips = fx.store.annotationsOfSample( sample.sampleId() );
        REQUIRE( tips.size() == 1 );
        CHECK( tips.first().labelSchemaId() == schema.schemaId() );
    }
    CHECK( polygonSamples == 2 );
}

TEST_CASE( "model-assisted promotion without generation_config is refused with a typed diagnostic (#2865)",
           "[wave7][promotion][classification]" )
{
    DraftFixture fx;
    SamplePromoter promoter( fx.store );
    const auto schema = twoClassSchema();
    // Both regions map: the ONLY thing wrong with this source is the absent
    // generation_config, so the refusal has to come from the annotation
    // contract (a single rule would trip promotion_unmapped_values first).
    QVector<ClassCodeRule> rules = {
        { 7, QStringLiteral( "water" ) },
        { 9, QStringLiteral( "forest" ) },
    };

    const auto refused =
        promoter.promoteClassification( fx.versionId, fx.source( false ), rules, twoRegions(), &schema );
    REQUIRE( !refused.has_value() );
    const auto diagnostics = refused.diagnostics();
    REQUIRE( !diagnostics.isEmpty() );
    CHECK( diagnostics.first().message.contains( QStringLiteral( "generation_config" ) ) );
    bool reportsPartialWrite = false;
    for ( const auto &diagnostic : diagnostics )
        reportsPartialWrite =
            reportsPartialWrite || diagnostic.code == QStringLiteral( "dataset.promotion_partial" );
    CHECK( reportsPartialWrite );

    // The refusal is reported truthfully as a partial write (the documented
    // #1702 doctrine: samples commit first, the annotation failure carries
    // the committed counts) — the polygon samples exist but carry NO
    // annotation, so no mis-attributed label can be consumed downstream.
    const auto page = fx.store.samplesPage( fx.versionId, 0, 500 );
    REQUIRE( page.has_value() );
    qint64 polygonSamples = 0;
    for ( const auto &sample : page.value().second )
    {
        if ( sample.kind() != SampleKind::Polygon )
            continue;
        ++polygonSamples;
        CHECK( fx.store.annotationsOfSample( sample.sampleId() ).isEmpty() );
    }
    CHECK( polygonSamples == 2 );
}

TEST_CASE( "annotation promotion enforces the same generation_config contract (#2865)",
           "[wave7][promotion][annotations]" )
{
    DraftFixture fx;
    SamplePromoter promoter( fx.store );
    const auto schema = twoClassSchema();

    // Contract-valid source: a class-coded tip annotation on the first sample.
    AnnotationPromotion valid;
    valid.targetSampleId = fx.samples.first().sampleId();
    valid.classCode = QStringLiteral( "water" );
    const auto promoted =
        promoter.promoteAnnotations( fx.versionId, fx.source( true ), { valid }, &schema );
    REQUIRE( promoted.has_value() );
    CHECK( promoted.value().annotationsWritten == 1 );

    // The same source without generation_config is refused on the second
    // (untouched) sample with a diagnostic naming the missing field.
    AnnotationPromotion refusedCase;
    refusedCase.targetSampleId = fx.samples.last().sampleId();
    refusedCase.classCode = QStringLiteral( "water" );
    const auto refused =
        promoter.promoteAnnotations( fx.versionId, fx.source( false ), { refusedCase }, &schema );
    REQUIRE( !refused.has_value() );
    const auto diagnostics = refused.diagnostics();
    REQUIRE( !diagnostics.isEmpty() );
    CHECK( diagnostics.first().message.contains( QStringLiteral( "generation_config" ) ) );
}
