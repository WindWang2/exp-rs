// tests/test_data_swarm_w1_15.cpp
//
// Regression corpus for code-review cluster W1-15 (module: data/dataset).
// One TEST_CASE per fixed finding; each case fails on the pre-fix code.
// The provider/VSI findings need a registered network source and are pinned
// through their existing suites; the cases here cover the pure seams
// (fingerprint, manifest, annotation tips, leakage audit, patch generator,
// promotion).

#include <catch2/catch_test_macros.hpp>

#include "dataset/annotation.h"
#include "dataset/dataset_fingerprint.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/label_schema.h"
#include "dataset/leakage_audit.h"
#include "dataset/patch_generator.h"
#include "dataset/sample.h"
#include "dataset/sample_promotion.h"

#include <QDateTime>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>

using namespace sicnu::dataset;

namespace
{

AuditSample auditSampleAt( const QString &id, double centerX, double centerY,
                           SplitRole role = SplitRole::Train )
{
    AuditSample sample;
    sample.input.sampleId = id;
    sample.role = role;
    sample.input.validBounds = true;
    sample.input.minX = centerX - 0.5;
    sample.input.maxX = centerX + 0.5;
    sample.input.minY = centerY - 0.5;
    sample.input.maxY = centerY + 0.5;
    return sample;
}

/// Minimal draft dataset for the annotation/promotion seams.
void makeDraft( DatasetStore &store, const QTemporaryDir &dir, DatasetVersionId *versionOut )
{
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "samples" ) ).has_value() );
    const DatasetVersionId versionId = DatasetVersionId::generate();
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId.toString() );
    manifest.setVersionId( versionId.toString() );
    REQUIRE( store.createDraftVersion( manifest ).has_value() );
    *versionOut = versionId;
}

SampleRecord patchSample( const DatasetVersionId &version )
{
    SampleRecord sample;
    sample.setSampleId( SampleId::generate().toString() );
    sample.setDatasetVersionId( version.toString() );
    sample.setKind( SampleKind::Patch );
    PatchSample payload;
    payload.window = PixelWindow{ 0, 0, 8, 8 };
    payload.borderPolicy = BorderPolicy::Drop;
    payload.noDataMode = NoDataMode::KeepWithFlag;
    payload.generatorConfigHash = QStringLiteral( "cfg" );
    sample.payload() = payload;
    return sample;
}

} // namespace

TEST_CASE( "DatasetFingerprint: created_at_utc is not content identity [F-S-dataset-01-01]",
           "[dataset][fingerprint][w1-15]" )
{
    const QJsonObject first{
        { QLatin1String( "name" ), QLatin1String( "same-content" ) },
        { QLatin1String( "created_at_utc" ), QLatin1String( "2026-01-01T00:00:00.000Z" ) },
    };
    QJsonObject second = first;
    second.insert( QLatin1String( "created_at_utc" ), QLatin1String( "2026-06-01T00:00:00.000Z" ) );
    CHECK( makeDatasetFingerprint( first ) == makeDatasetFingerprint( second ) );

    QJsonObject changed = first;
    changed.insert( QLatin1String( "name" ), QLatin1String( "other-content" ) );
    CHECK( makeDatasetFingerprint( first ) != makeDatasetFingerprint( changed ) );
}

TEST_CASE( "DatasetManifest: present-but-wrong-type strings are refused [F-S-dataset-01-02]",
           "[dataset][manifest][w1-15]" )
{
    DatasetManifest manifest;
    manifest.setDatasetId( DatasetId::generate().toString() );
    manifest.setVersionId( DatasetVersionId::generate().toString() );
    const QJsonObject base = manifest.toJson();
    REQUIRE_FALSE( base.isEmpty() );

    SECTION( "numeric parent_version_id cannot become a root version" )
    {
        QJsonObject json = base;
        json.insert( QLatin1String( "parent_version_id" ), 42 );
        const auto parsed = DatasetManifest::fromJson( json );
        CHECK_FALSE( parsed.has_value() );
        REQUIRE_FALSE( parsed.diagnostics().isEmpty() );
        CHECK( parsed.diagnostics().first().code == QStringLiteral( "dataset.manifest_invalid" ) );
    }
    SECTION( "numeric role is refused instead of defaulted" )
    {
        QJsonObject json = base;
        json.insert( QLatin1String( "role" ), 7 );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    SECTION( "unparseable created_at_utc is refused" )
    {
        QJsonObject json = base;
        json.insert( QLatin1String( "created_at_utc" ), QLatin1String( "not-a-timestamp" ) );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
}

TEST_CASE( "DatasetStore: latestAnnotationTip picks the newest chain tip [F-S-dataset-02-01]",
           "[dataset][annotation][w1-15]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    DatasetVersionId versionId;
    makeDraft( store, dir, &versionId );

    LabelSchema schema;
    schema.setSchemaId( LabelSchemaId::generate().toString() );
    schema.setVersion( 1 );
    auto classOf = []( const QString &code ) {
        LabelClass labelClass;
        labelClass.setStableId( LabelSchemaId::generate().toString() );
        labelClass.setCode( code );
        return labelClass;
    };
    schema.classes() = { classOf( QStringLiteral( "cropland" ) ),
                         classOf( QStringLiteral( "forest" ) ) };
    REQUIRE( store.saveLabelSchema( schema ).has_value() );

    // The versioned annotation contract refuses labels for samples the
    // version does not contain — the fixture must actually enrol it.
    SampleRecord targetSample = patchSample( versionId );
    const QString sampleId = targetSample.sampleId();
    REQUIRE( store.addSamples( { targetSample } ).has_value() );
    auto revisionOne = [ & ]( const QString &annotationId, const QString &classCode,
                              const QDateTime &created ) {
        AnnotationRecord annotation;
        annotation.setAnnotationId( annotationId );
        annotation.setTargetSampleId( sampleId );
        annotation.setDatasetVersionId( versionId.toString() );
        annotation.setRevision( 1 );
        annotation.setSourceType( AnnotationSourceType::Human );
        annotation.setLabelSchemaId( schema.schemaId() );
        annotation.setLabelSchemaVersion( 1 );
        annotation.setClassCode( classCode );
        annotation.setAuthorRole( QStringLiteral( "annotator" ) );
        annotation.setCreatedAtUtc( created );
        return annotation;
    };

    // created_ms is the store's insert clock, so the ids are ordered too:
    // with an equal millisecond the annotation_id DESC tie-break is what
    // decides, and the case must stay deterministic either way.
    const AnnotationRecord older = revisionOne(
        QStringLiteral( "00000000-0000-4000-8000-000000000001" ),
        QStringLiteral( "cropland" ),
        QDateTime( QDate( 2026, 1, 1 ), QTime( 0, 0 ), Qt::UTC ) );
    const AnnotationRecord newer = revisionOne(
        QStringLiteral( "00000000-0000-4000-8000-000000000002" ),
        QStringLiteral( "forest" ),
        QDateTime( QDate( 2026, 2, 1 ), QTime( 0, 0 ), Qt::UTC ) );
    REQUIRE( store.addAnnotation( older ).has_value() );
    REQUIRE( store.addAnnotation( newer ).has_value() );

    // The revision-ascending scan's limit=1 returns the OLDEST chain tip;
    // the current-label API must return the newest.
    const QVector<AnnotationRecord> ascending = store.annotationsOfSample( sampleId, versionId.toString(), 1 );
    REQUIRE( ascending.size() == 1 );
    CHECK( ascending.first().annotationId() == older.annotationId() );

    const std::optional<AnnotationRecord> tip = store.latestAnnotationTip( sampleId, versionId.toString() );
    REQUIRE( tip.has_value() );
    CHECK( tip->annotationId() == newer.annotationId() );
    CHECK( tip->classCode() == QStringLiteral( "forest" ) );
}

TEST_CASE( "LeakageAuditor: a spatial pair is reported once across bucket unions [F-S-dataset-03-01]",
           "[dataset][leakage][w1-15]" )
{
    // Cell size is the distance threshold (10). These two footprints sit on
    // different sides of a cell boundary at distance 9.6, so they are both
    // inside bucket (0,0)'s E+NE union AND inside bucket (1,0)'s self+N
    // union. Pre-fix the all-pairs scan reported them twice.
    const QVector<AuditSample> samples{
        auditSampleAt( QStringLiteral( "origin" ), 0.5, 0.5 ),
        auditSampleAt( QStringLiteral( "east" ), 10.1, 0.5 ),
        auditSampleAt( QStringLiteral( "north-east" ), 10.1, 10.1 ),
    };

    LeakageAuditConfig config;
    config.checks = QStringList{ QStringLiteral( "distance_below_threshold" ) };
    config.distanceThreshold = 10.0;
    config.crossSplitOnly = false;

    const auto report = LeakageAuditor::audit( QStringLiteral( "v" ), QString(), samples, config );
    REQUIRE( report.has_value() );

    int pairCount = 0;
    for ( const LeakageFinding &finding : report->findings() )
    {
        if ( finding.kind != LeakageKind::DistanceBelowThreshold )
            continue;
        const bool pair = ( finding.sampleA == QLatin1String( "east" )
                            && finding.sampleB == QLatin1String( "north-east" ) )
                          || ( finding.sampleA == QLatin1String( "north-east" )
                               && finding.sampleB == QLatin1String( "east" ) );
        if ( pair )
            ++pairCount;
    }
    CHECK( pairCount == 1 );
}

TEST_CASE( "LeakageAuditor: checks without their evidence surface are not audited [F-S-dataset-03-03]",
           "[dataset][leakage][w1-15]" )
{
    QVector<AuditSample> samples;
    for ( int i = 0; i < 2; ++i )
    {
        AuditSample sample;
        sample.input.sampleId = QStringLiteral( "bare-%1" ).arg( i );
        sample.role = i == 0 ? SplitRole::Train : SplitRole::Test;
        sample.input.validBounds = true;
        sample.input.minX = i * 100.0;
        sample.input.maxX = sample.input.minX + 5.0;
        sample.input.minY = 0.0;
        sample.input.maxY = 5.0;
        samples.append( sample );
    }

    const auto report = LeakageAuditor::audit( QStringLiteral( "v" ), QString(), samples,
                                               LeakageAuditConfig{} );
    REQUIRE( report.has_value() );
    // No digests, lineage keys, windows, temporal keys or thresholds: every
    // check is unsupported, so the report must not claim any ran.
    CHECK( report->auditedChecks().isEmpty() );
    CHECK( report->isClean() );
}

TEST_CASE( "PatchGenerator: per-patch NoData modes require a fraction reader [F-S-dataset-04-01]",
           "[dataset][patch][w1-15]" )
{
    GeoTransform transform;
    transform.values = { 0.0, 10.0, 0.0, 100.0, 0.0, -10.0 };

    PatchGeneratorConfig config;
    config.strategy = PatchStrategy::FixedGrid;
    config.windowWidth = 10;
    config.windowHeight = 10;
    config.strideX = 10;
    config.strideY = 10;
    config.borderPolicy = BorderPolicy::Drop;

    for ( const NoDataMode mode : { NoDataMode::Drop, NoDataMode::MinValidFraction,
                                    NoDataMode::MaxNoDataFraction } )
    {
        config.noDataMode = mode;
        config.noDataThreshold = 0.5;
        const auto generated = PatchGenerator::generate(
            config, 100, 100, transform, PatchGenerator::ValidFractionReader() );
        CHECK_FALSE( generated.has_value() );
        REQUIRE_FALSE( generated.diagnostics().isEmpty() );
        CHECK( generated.diagnostics().first().code
               == QStringLiteral( "dataset.patch_config_invalid" ) );
    }
}

TEST_CASE( "PatchGenerator: Drop keeps only fully valid patches [F-S-dataset-04-02]",
           "[dataset][patch][w1-15]" )
{
    GeoTransform transform;
    transform.values = { 0.0, 10.0, 0.0, 100.0, 0.0, -10.0 };

    PatchGeneratorConfig config;
    config.strategy = PatchStrategy::FixedGrid;
    config.windowWidth = 10;
    config.windowHeight = 10;
    config.strideX = 10;
    config.strideY = 10;
    config.borderPolicy = BorderPolicy::Drop;
    config.noDataMode = NoDataMode::Drop;

    const auto partial = PatchGenerator::generate(
        config, 100, 100, transform,
        []( const PixelWindow & ) { return 0.5; } );
    REQUIRE( partial.has_value() );
    CHECK_FALSE( partial->isEmpty() );
    CHECK( std::all_of( partial->cbegin(), partial->cend(),
                        []( const GeneratedPatch &patch ) {
                            return patch.dropped && !patch.validityFlag;
                        } ) );

    const auto full = PatchGenerator::generate(
        config, 100, 100, transform,
        []( const PixelWindow & ) { return 1.0; } );
    REQUIRE( full.has_value() );
    CHECK( std::none_of( full->cbegin(), full->cend(),
                         []( const GeneratedPatch &patch ) { return patch.dropped; } ) );
}

TEST_CASE( "PatchGenerator: random counts obey the batch cap [F-S-dataset-04-09]",
           "[dataset][patch][w1-15]" )
{
    PatchGeneratorConfig random;
    random.strategy = PatchStrategy::Random;
    random.randomCount = int( kDefaultMaxBatchPatches ) + 1;
    CHECK_FALSE( random.validate().isOk() );

    QJsonObject json;
    json.insert( QLatin1String( "strategy" ), QLatin1String( "random" ) );
    json.insert( QLatin1String( "border_policy" ), QLatin1String( "drop" ) );
    json.insert( QLatin1String( "nodata_mode" ), QLatin1String( "keep_with_flag" ) );
    json.insert( QLatin1String( "random_count" ), 1000000 );
    const auto parsed = PatchGeneratorConfig::fromJson( json );
    REQUIRE( parsed.has_value() );
    CHECK( parsed->randomCount == int( kDefaultMaxBatchPatches ) );
}

TEST_CASE( "SamplePromoter: promotePair refuses an invalid source [F-S-dataset-04-03]",
           "[dataset][promotion][w1-15]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    DatasetVersionId versionId;
    makeDraft( store, dir, &versionId );

    const SampleRecord primary = patchSample( versionId );
    const SampleRecord secondary = patchSample( versionId );
    REQUIRE( store.addSamples( QVector<SampleRecord>{ primary, secondary } ).has_value() );

    SamplePromoter promoter( store );
    const PromotionSource invalidSource; // empty assetId
    const auto promoted = promoter.promotePair(
        versionId, invalidSource, primary.sampleId(), secondary.sampleId(),
        QStringLiteral( "pre" ), QStringLiteral( "event-1" ) );
    CHECK_FALSE( promoted.has_value() );
    REQUIRE_FALSE( promoted.diagnostics().isEmpty() );
    CHECK( promoted.diagnostics().first().code
           == QStringLiteral( "dataset.promotion_invalid_source" ) );
}
