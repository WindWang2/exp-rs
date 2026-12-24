// test_data_swarm_w4_28.cpp — regression coverage for the W4-28 dataset
// issue-sweep cluster. Each case pins the contract named by one finding id.
#include <catch2/catch_test_macros.hpp>

#include "dataset/annotation.h"
#include "dataset/dataset_ids.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_qa_report.h"
#include "dataset/dataset_quality.h"
#include "dataset/dataset_store.h"
#include "dataset/feature_table.h"
#include "dataset/label_schema.h"
#include "dataset/patch_generator.h"
#include "dataset/sample.h"
#include "dataset/sample_promotion.h"
#include "dataset/split.h"
#include "dataset/wkt.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <sqlite3.h>

#include <cmath>
#include <limits>

using namespace sicnu::dataset;

namespace
{

const QString kUuidA = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
const QString kUuidB = QStringLiteral( "1b1b1b1b-2222-4333-8444-555555555555" );
const QString kUuidC = QStringLiteral( "2c2c2c2c-3333-4444-8555-666666666666" );

QJsonObject minimalManifestJson()
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), 1 );
    json.insert( QStringLiteral( "dataset_id" ), kUuidA );
    json.insert( QStringLiteral( "version_id" ), kUuidB );
    return json;
}

AnnotationRecord makeAnnotation( AnnotationSourceType type )
{
    AnnotationRecord annotation;
    annotation.setAnnotationId( AnnotationId::generate().toString() );
    annotation.setTargetSampleId( SampleId::generate().toString() );
    annotation.setDatasetVersionId( DatasetVersionId::generate().toString() );
    annotation.setRevision( 1 );
    annotation.setParentRevision( 0 );
    annotation.setSourceType( type );
    return annotation;
}

QJsonObject completeModelDetail()
{
    QJsonObject detail;
    detail.insert( QStringLiteral( "model_id" ), QStringLiteral( "landcover@v3" ) );
    detail.insert( QStringLiteral( "model_digest" ), QStringLiteral( "deadbeef" ) );
    detail.insert( QStringLiteral( "threshold" ), 0.5 );
    detail.insert( QStringLiteral( "generation_config" ),
                   QJsonObject{ { QStringLiteral( "temperature" ), 0.7 } } );
    return detail;
}

/// Opens a store with one draft version; returns the version id.
QString makeStoreWithDraft( DatasetStore &store, const QTemporaryDir &dir )
{
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "w4-28" ) ).has_value() );
    const DatasetVersionId versionId = DatasetVersionId::generate();
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId.toString() );
    manifest.setVersionId( versionId.toString() );
    REQUIRE( store.createDraftVersion( manifest ).has_value() );
    return versionId.toString();
}

SampleRecord makePointSample( const QString &versionId, const QString &groupId = QString() )
{
    SampleRecord sample;
    sample.setSampleId( SampleId::generate().toString() );
    sample.setDatasetVersionId( versionId );
    sample.setKind( SampleKind::Point );
    sample.setGroupId( groupId );
    PointSample point;
    point.x = 1.0;
    point.y = 2.0;
    sample.payload() = point;
    return sample;
}

void execOnDb( const QString &dbPath, const char *sql )
{
    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw,
                              SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
    sqlite3_busy_timeout( raw, 5000 );
    char *error = nullptr;
    const int rc = sqlite3_exec( raw, sql, nullptr, nullptr, &error );
    if ( error )
        sqlite3_free( error );
    sqlite3_close( raw );
    REQUIRE( rc == SQLITE_OK );
}

} // namespace

TEST_CASE( "annotation provenance: weak and model-generated labels require the complete model block [F-S-dataset-01-07]" )
{
    // Control: human annotations need no model block at all.
    CHECK( validateAnnotation( makeAnnotation( AnnotationSourceType::Human ) ).has_value() );

    for ( const AnnotationSourceType type :
          { AnnotationSourceType::Weak, AnnotationSourceType::Pseudo, AnnotationSourceType::ModelAssisted } )
    {
        // Complete block passes for every model-generated source type.
        AnnotationRecord complete = makeAnnotation( type );
        complete.sourceDetail() = completeModelDetail();
        CHECK( validateAnnotation( complete ).has_value() );

        // No block at all fails on model_id (Weak used to skip the gate entirely).
        const auto bare = validateAnnotation( makeAnnotation( type ) );
        REQUIRE_FALSE( bare.has_value() );
        CHECK( bare.diagnostics().first().message.contains( QStringLiteral( "model_id" ) ) );

        // id+digest alone is not enough: threshold is mandatory and finite in [0,1].
        AnnotationRecord noThreshold = makeAnnotation( type );
        QJsonObject partial = completeModelDetail();
        partial.remove( QStringLiteral( "threshold" ) );
        noThreshold.sourceDetail() = partial;
        const auto thresholdResult = validateAnnotation( noThreshold );
        REQUIRE_FALSE( thresholdResult.has_value() );
        CHECK( thresholdResult.diagnostics().first().message.contains( QStringLiteral( "threshold" ) ) );

        AnnotationRecord badThreshold = makeAnnotation( type );
        QJsonObject high = completeModelDetail();
        high.insert( QStringLiteral( "threshold" ), 1.5 );
        badThreshold.sourceDetail() = high;
        CHECK_FALSE( validateAnnotation( badThreshold ).has_value() );

        // generation_config must be a non-empty object or string.
        AnnotationRecord noConfig = makeAnnotation( type );
        QJsonObject empty = completeModelDetail();
        empty.insert( QStringLiteral( "generation_config" ), QJsonObject{} );
        noConfig.sourceDetail() = empty;
        const auto configResult = validateAnnotation( noConfig );
        REQUIRE_FALSE( configResult.has_value() );
        CHECK( configResult.diagnostics().first().message.contains( QStringLiteral( "generation_config" ) ) );
    }
}

TEST_CASE( "dataset manifest: schema_version rejects out-of-range integers before conversion [F-S-dataset-01-03]" )
{
    REQUIRE( DatasetManifest::fromJson( minimalManifestJson() ).has_value() );

    for ( const double bad : { 1e300, 9223372036854775808.0, -5.0, 1.5 } )
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "schema_version" ), bad );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.manifest_version" ) );
    }
}

TEST_CASE( "dataset manifest: spatial and temporal extents must be complete and ordered [F-S-dataset-01-04]" )
{
    // Incomplete spatial extent is a typed failure, not a zero-filled box.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "spatial_extent" ),
                     QJsonObject{ { QStringLiteral( "min_x" ), 10.0 } } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.manifest_invalid" ) );
    }
    // Inverted box refused.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "spatial_extent" ),
                     QJsonObject{ { QStringLiteral( "min_x" ), 10.0 }, { QStringLiteral( "min_y" ), 0.0 },
                                  { QStringLiteral( "max_x" ), 5.0 }, { QStringLiteral( "max_y" ), 1.0 } } );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    // Unknown-keys-only object stays ignored (valid=false), not a fabricated box.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "spatial_extent" ),
                     QJsonObject{ { QStringLiteral( "crs_note" ), QStringLiteral( "forward-compat" ) } } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE( result.has_value() );
        CHECK_FALSE( result->spatialExtent().valid );
    }
    // Complete ordered box passes.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "spatial_extent" ),
                     QJsonObject{ { QStringLiteral( "min_x" ), 0.0 }, { QStringLiteral( "min_y" ), 0.0 },
                                  { QStringLiteral( "max_x" ), 5.0 }, { QStringLiteral( "max_y" ), 1.0 } } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE( result.has_value() );
        CHECK( result->spatialExtent().valid );
    }
    // Temporal: start after end refused; missing end refused; ordered passes.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "temporal_extent" ),
                     QJsonObject{ { QStringLiteral( "start_utc" ), QStringLiteral( "2026-01-02T00:00:00.000Z" ) },
                                  { QStringLiteral( "end_utc" ), QStringLiteral( "2026-01-01T00:00:00.000Z" ) } } );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "temporal_extent" ),
                     QJsonObject{ { QStringLiteral( "start_utc" ), QStringLiteral( "2026-01-01T00:00:00.000Z" ) } } );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "temporal_extent" ),
                     QJsonObject{ { QStringLiteral( "start_utc" ), QStringLiteral( "2026-01-01T00:00:00.000Z" ) },
                                  { QStringLiteral( "end_utc" ), QStringLiteral( "2026-01-02T00:00:00.000Z" ) } } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE( result.has_value() );
        CHECK( result->temporalExtent().valid );
    }
}

TEST_CASE( "dataset manifest: entry and split manifest ids are validated and canonicalized [F-S-dataset-01-05]" )
{
    const QString canonicalUpper = QStringLiteral( "{%1}" ).arg( QString( kUuidC ).toUpper() );

    // Non-UUID ref_id refused.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "entries" ),
                     QJsonArray{ QJsonObject{ { QStringLiteral( "kind" ), QStringLiteral( "asset" ) },
                                              { QStringLiteral( "ref_id" ), QStringLiteral( "asset-a" ) } } } );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    // Braced uppercase UUID accepted and canonicalized to lowercase without braces.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "entries" ),
                     QJsonArray{ QJsonObject{ { QStringLiteral( "kind" ), QStringLiteral( "asset" ) },
                                              { QStringLiteral( "ref_id" ), canonicalUpper } } } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE( result.has_value() );
        REQUIRE( result->entries().size() == 1 );
        CHECK( result->entries().first().refId == kUuidC );
    }
    // split_manifests: junk refused, braced uppercase canonicalized.
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "split_manifests" ), QJsonArray{ QStringLiteral( "junk" ) } );
        CHECK_FALSE( DatasetManifest::fromJson( json ).has_value() );
    }
    {
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "split_manifests" ), QJsonArray{ canonicalUpper } );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE( result.has_value() );
        REQUIRE( result->splitManifestIds().size() == 1 );
        CHECK( result->splitManifestIds().first() == kUuidC );
    }
}

TEST_CASE( "dataset manifest: label schema references require a real ontology version [F-S-dataset-01-06]" )
{
    // version 0 (or omitted) is an unresolvable pin.
    for ( const bool omit : { true, false } )
    {
        QJsonObject labelSchema;
        labelSchema.insert( QStringLiteral( "schema_id" ), kUuidC );
        if ( !omit )
            labelSchema.insert( QStringLiteral( "version" ), 0 );
        QJsonObject json = minimalManifestJson();
        json.insert( QStringLiteral( "label_schema" ), labelSchema );
        const auto result = DatasetManifest::fromJson( json );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.manifest_invalid" ) );
    }
    // version >= 1 passes.
    QJsonObject labelSchema;
    labelSchema.insert( QStringLiteral( "schema_id" ), kUuidC );
    labelSchema.insert( QStringLiteral( "version" ), 2 );
    QJsonObject json = minimalManifestJson();
    json.insert( QStringLiteral( "label_schema" ), labelSchema );
    CHECK( DatasetManifest::fromJson( json ).has_value() );
}

TEST_CASE( "dataset QA report: malformed containers and diagnostic severity fail closed [F-S-dataset-01-08]" )
{
    auto validReportJson = [] {
        QJsonObject diag;
        diag.insert( QStringLiteral( "code" ), QStringLiteral( "label.test" ) );
        diag.insert( QStringLiteral( "message" ), QStringLiteral( "m" ) );
        diag.insert( QStringLiteral( "severity" ), QStringLiteral( "warning" ) );
        QJsonObject category;
        category.insert( QStringLiteral( "name" ), QStringLiteral( "labels" ) );
        category.insert( QStringLiteral( "verdict" ), QStringLiteral( "pass" ) );
        category.insert( QStringLiteral( "diagnostics" ), QJsonArray{ diag } );
        QJsonObject json;
        json.insert( QStringLiteral( "schema_version" ), 1 );
        json.insert( QStringLiteral( "dataset_version_id" ), kUuidB );
        json.insert( QStringLiteral( "categories" ), QJsonArray{ category } );
        return json;
    };
    REQUIRE( DatasetQaReport::fromJson( validReportJson() ).has_value() );

    // categories as a non-array used to decode as an empty (Unknown) report.
    {
        QJsonObject json = validReportJson();
        json.insert( QStringLiteral( "categories" ), QJsonObject{} );
        const auto result = DatasetQaReport::fromJson( json );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.qa_invalid" ) );
    }
    // Unknown severity used to fold into Info.
    {
        QJsonObject json = validReportJson();
        QJsonArray categories = json.value( QStringLiteral( "categories" ) ).toArray();
        QJsonObject category = categories.first().toObject();
        QJsonArray diags = category.value( QStringLiteral( "diagnostics" ) ).toArray();
        QJsonObject diag = diags.first().toObject();
        diag.insert( QStringLiteral( "severity" ), QStringLiteral( "fatal" ) );
        diags[0] = diag;
        category.insert( QStringLiteral( "diagnostics" ), diags );
        categories[0] = category;
        json.insert( QStringLiteral( "categories" ), categories );
        CHECK_FALSE( DatasetQaReport::fromJson( json ).has_value() );
    }
}

TEST_CASE( "label QA: class-only duplicate annotations are warnings [F-S-dataset-01-09]" )
{
    LabelSchema schema;
    schema.setSchemaId( LabelSchemaId::generate().toString() );
    schema.setVersion( 1 );
    LabelClass water;
    water.setStableId( LabelSchemaId::generate().toString() );
    water.setCode( QStringLiteral( "water" ) );
    schema.classes().append( water );

    LabelQaItem item;
    item.sampleId = QStringLiteral( "sample-1" );
    item.annotationIds = { QStringLiteral( "ann-1" ), QStringLiteral( "ann-2" ) };
    item.classCodes = { QStringLiteral( "water" ), QStringLiteral( "water" ) };
    item.geometryWkts = { QString(), QString() }; // class-only: no geometry at all

    const auto findings = labelQualityAudit( { item }, schema );
    bool sawDuplicate = false;
    for ( const LabelQualityFinding &finding : findings )
        sawDuplicate = sawDuplicate || finding.code == QStringLiteral( "label.duplicate_annotation" );
    CHECK( sawDuplicate );

    // Control: a single class-only annotation produces no duplicate warning.
    LabelQaItem single = item;
    single.annotationIds = { QStringLiteral( "ann-1" ) };
    single.classCodes = { QStringLiteral( "water" ) };
    single.geometryWkts = { QString() };
    const auto cleanFindings = labelQualityAudit( { single }, schema );
    for ( const LabelQualityFinding &finding : cleanFindings )
        CHECK( finding.code != QStringLiteral( "label.duplicate_annotation" ) );
}

TEST_CASE( "dataset store: non-constraint sample insert failures are storage errors [F-S-dataset-02-03]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    const QString versionId = makeStoreWithDraft( store, dir );

    // A trigger raising a plain SQLITE_ERROR is deterministic proof that
    // non-constraint insert failures must not masquerade as duplicates.
    execOnDb( dir.filePath( QStringLiteral( "datasets.db" ) ),
              "CREATE TRIGGER sabotage_samples BEFORE INSERT ON samples"
              " BEGIN SELECT RAISE(FAIL, 'triggered storage failure'); END" );

    const auto result = store.addSamples( { makePointSample( versionId ) } );
    REQUIRE_FALSE( result.has_value() );
    CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.store_write_failed" ) );
    CHECK( result.diagnostics().first().code != QStringLiteral( "dataset.conflict" ) );
}

TEST_CASE( "dataset store: annotations require same-version targets and protect referenced samples [F-S-dataset-02-04]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    const QString versionId = makeStoreWithDraft( store, dir );
    const SampleRecord sample = makePointSample( versionId );
    REQUIRE( store.addSamples( { sample } ).has_value() );

    // Class-free annotations: the store refuses class codes without a stored
    // label schema, and none of these cases exercise ontology resolution.
    auto humanAnnotation = [&]( const QString &targetSample, const QString &version ) {
        AnnotationRecord annotation = makeAnnotation( AnnotationSourceType::Human );
        annotation.setTargetSampleId( targetSample );
        annotation.setDatasetVersionId( version );
        return annotation;
    };

    // Annotation for a sample that does not exist in the version is refused.
    {
        const auto ghost = store.addAnnotation(
            humanAnnotation( SampleId::generate().toString(), versionId ) );
        REQUIRE_FALSE( ghost.has_value() );
        CHECK( ghost.diagnostics().first().code == QStringLiteral( "dataset.sample_not_found" ) );
    }
    // A real target accepts — then the sample cannot be removed underneath it.
    {
        const auto ok = store.addAnnotation( humanAnnotation( sample.sampleId(), versionId ) );
        REQUIRE( ok.has_value() );
        const auto removal = store.removeSample( DatasetVersionId::fromString( versionId ).value(),
                                                 SampleId::fromString( sample.sampleId() ).value() );
        REQUIRE_FALSE( removal.has_value() );
        CHECK( removal.diagnostics().first().code == QStringLiteral( "dataset.sample_has_annotations" ) );
    }
}

TEST_CASE( "dataset store: corrupt annotation rows surface through scanError [F-S-dataset-02-05]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    const QString versionId = makeStoreWithDraft( store, dir );
    const SampleRecord sample = makePointSample( versionId );
    REQUIRE( store.addSamples( { sample } ).has_value() );

    AnnotationRecord annotation = makeAnnotation( AnnotationSourceType::Human );
    annotation.setTargetSampleId( sample.sampleId() );
    annotation.setDatasetVersionId( versionId );
    REQUIRE( store.addAnnotation( annotation ).has_value() );

    execOnDb( dir.filePath( QStringLiteral( "datasets.db" ) ),
              "UPDATE annotations SET json='corrupt-not-json'" );

    QString historyError;
    const auto history = store.annotationHistory( annotation.annotationId(), &historyError );
    CHECK( history.isEmpty() );
    CHECK_FALSE( historyError.isEmpty() );

    QString tipsError;
    const auto tips = store.annotationsOfSample( sample.sampleId(), versionId, 100, &tipsError );
    CHECK( tips.isEmpty() );
    CHECK_FALSE( tipsError.isEmpty() );

    QString tipError;
    const auto tip = store.latestAnnotationTip( sample.sampleId(), versionId, &tipError );
    CHECK_FALSE( tip.has_value() );
    CHECK_FALSE( tipError.isEmpty() );
}

TEST_CASE( "feature join: numeric custom sample keys retain their deterministic text form [F-S-dataset-03-08]" )
{
    FeatureSet featureSet;
    featureSet.setFeatureSetId( QStringLiteral( "fs-1" ) );
    featureSet.setSampleKey( QStringLiteral( "plot_no" ) );
    FeatureColumn column;
    column.name = QStringLiteral( "ndvi" );
    column.dtype = QStringLiteral( "float64" );
    column.required = false;
    featureSet.columns().append( column );

    FeatureRow row;
    row.values.insert( QStringLiteral( "plot_no" ), 42.0 );
    row.values.insert( QStringLiteral( "ndvi" ), 0.6 );

    const FeatureJoinResult result =
        joinFeaturesBySampleId( featureSet, { row }, { QStringLiteral( "42" ) } );
    CHECK( result.matched == 1 );
    CHECK( result.missing == 0 );
    for ( const FeatureJoinFinding &finding : result.findings )
        CHECK( finding.status != FeatureJoinStatus::MissingKey );
}

TEST_CASE( "label mapping: covers requires rules for internal classes too [F-S-dataset-03-06]" )
{
    LabelSchema schema;
    schema.setSchemaId( LabelSchemaId::generate().toString() );
    schema.setVersion( 1 );
    LabelClass vegetation;
    vegetation.setStableId( LabelSchemaId::generate().toString() );
    vegetation.setCode( QStringLiteral( "vegetation" ) );
    LabelClass forest;
    forest.setStableId( LabelSchemaId::generate().toString() );
    forest.setCode( QStringLiteral( "forest" ) );
    forest.setParentCode( QStringLiteral( "vegetation" ) );
    schema.classes().append( vegetation );
    schema.classes().append( forest );
    REQUIRE( schema.validate().has_value() );

    // Only the leaf is mapped — the internal parent must be reported unmapped.
    QJsonObject rule;
    rule.insert( QStringLiteral( "from" ), QStringLiteral( "forest" ) );
    rule.insert( QStringLiteral( "to" ), QStringLiteral( "tree" ) );
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), 1 );
    json.insert( QStringLiteral( "from_schema_id" ), schema.schemaId() );
    json.insert( QStringLiteral( "from_schema_version" ), 1 );
    json.insert( QStringLiteral( "to_schema_id" ), LabelSchemaId::generate().toString() );
    json.insert( QStringLiteral( "to_schema_version" ), 1 );
    json.insert( QStringLiteral( "rules" ), QJsonArray{ rule } );
    const auto mapping = LabelMapping::fromJson( json );
    REQUIRE( mapping.has_value() );

    const auto unmapped = mapping->covers( schema );
    REQUIRE( unmapped.has_value() );
    CHECK( unmapped->contains( QStringLiteral( "vegetation" ) ) );
    CHECK_FALSE( unmapped->contains( QStringLiteral( "forest" ) ) );
}

TEST_CASE( "label mapping: duplicate source rules are rejected with all conflicts named [F-S-dataset-03-07]" )
{
    auto rule = []( const QString &from, const QString &to ) {
        QJsonObject item;
        item.insert( QStringLiteral( "from" ), from );
        item.insert( QStringLiteral( "to" ), to );
        return item;
    };
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), 1 );
    json.insert( QStringLiteral( "from_schema_id" ), LabelSchemaId::generate().toString() );
    json.insert( QStringLiteral( "from_schema_version" ), 1 );
    json.insert( QStringLiteral( "to_schema_id" ), LabelSchemaId::generate().toString() );
    json.insert( QStringLiteral( "to_schema_version" ), 1 );
    json.insert( QStringLiteral( "rules" ),
                 QJsonArray{ rule( QStringLiteral( "forest" ), QStringLiteral( "tree" ) ),
                             rule( QStringLiteral( "forest" ), QStringLiteral( "wood" ) ) } );
    const auto result = LabelMapping::fromJson( json );
    REQUIRE_FALSE( result.has_value() );
    CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.label_mapping_invalid" ) );
    CHECK( result.diagnostics().first().message.contains( QStringLiteral( "forest" ) ) );
    CHECK( result.diagnostics().first().message.contains( QStringLiteral( "tree" ) ) );
    CHECK( result.diagnostics().first().message.contains( QStringLiteral( "wood" ) ) );

    // Control: unique source codes pass.
    json.insert( QStringLiteral( "rules" ),
                 QJsonArray{ rule( QStringLiteral( "forest" ), QStringLiteral( "tree" ) ),
                             rule( QStringLiteral( "water" ), QStringLiteral( "lake" ) ) } );
    CHECK( LabelMapping::fromJson( json ).has_value() );
}

TEST_CASE( "patch generator: non-finite anchors are refused before pixel conversion [F-S-dataset-04-12]" )
{
    PatchGeneratorConfig config;
    config.strategy = PatchStrategy::RoiCentered;
    GeoTransform transform;
    transform.values = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };

    for ( const double bad : { std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity(), 1e300 } )
    {
        PatchAnchor anchor;
        anchor.sampleId = QStringLiteral( "roi-1" );
        anchor.centerX = bad;
        anchor.centerY = 5.0;
        const auto result = PatchGenerator::generate( config, 256, 256, transform, {}, { anchor } );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.patch_config_invalid" ) );
    }

    // Control: a finite in-range anchor generates.
    PatchAnchor anchor;
    anchor.sampleId = QStringLiteral( "roi-1" );
    anchor.centerX = 128.0;
    anchor.centerY = -128.0;
    CHECK( PatchGenerator::generate( config, 256, 256, transform, {}, { anchor } ).has_value() );
}

TEST_CASE( "sample decoding: absent valid_fraction and observation quality keep the unknown sentinel [F-S-dataset-04-05]" )
{
    // Patch payload without valid_fraction decodes to -1, not a fake 0.0.
    SampleRecord patchSample = makePointSample( QStringLiteral( "version-1" ) );
    patchSample.setKind( SampleKind::Patch );
    PatchSample patch;
    patch.window = PixelWindow{ 0, 0, 64, 64 };
    patchSample.payload() = patch;
    QJsonObject json = patchSample.toJson();
    QJsonObject payload = json.value( QStringLiteral( "payload" ) ).toObject();
    payload.remove( QStringLiteral( "valid_fraction" ) );
    json.insert( QStringLiteral( "payload" ), payload );
    const auto parsedPatch = SampleRecord::fromJson( json );
    REQUIRE( parsedPatch.has_value() );
    CHECK( std::get<PatchSample>( parsedPatch->payload() ).validFraction == -1.0 );

    // Temporal observation without quality decodes to -1, not a fake 0.0.
    SampleRecord temporalSample = makePointSample( QStringLiteral( "version-1" ) );
    temporalSample.setKind( SampleKind::Temporal );
    TemporalSample temporal;
    TemporalObservation observation;
    observation.timeUtc = QDateTime::fromString( QStringLiteral( "2026-01-01T00:00:00.000Z" ),
                                                 Qt::ISODateWithMs );
    observation.assetId = kUuidA;
    temporal.observations.append( observation );
    temporalSample.payload() = temporal;
    QJsonObject temporalJson = temporalSample.toJson();
    QJsonObject temporalPayload = temporalJson.value( QStringLiteral( "payload" ) ).toObject();
    QJsonArray observations = temporalPayload.value( QStringLiteral( "observations" ) ).toArray();
    QJsonObject first = observations.first().toObject();
    first.remove( QStringLiteral( "quality" ) );
    observations[0] = first;
    temporalPayload.insert( QStringLiteral( "observations" ), observations );
    temporalJson.insert( QStringLiteral( "payload" ), temporalPayload );
    const auto parsedTemporal = SampleRecord::fromJson( temporalJson );
    REQUIRE( parsedTemporal.has_value() );
    const auto &decoded = std::get<TemporalSample>( parsedTemporal->payload() );
    REQUIRE( decoded.observations.size() == 1 );
    CHECK( decoded.observations.first().quality == -1.0 );
}

TEST_CASE( "sample decoding: unparseable time fields are typed failures [F-S-dataset-04-06]" )
{
    const QJsonObject base = makePointSample( QStringLiteral( "version-1" ) ).toJson();

    // Garbage in a present time key is a refusal, never a silently dropped time.
    for ( const char *key : { "time_utc", "valid_from_utc", "valid_until_utc" } )
    {
        QJsonObject json = base;
        json.insert( QString::fromUtf8( key ), QStringLiteral( "not-a-timestamp" ) );
        const auto result = SampleRecord::fromJson( json );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.sample_invalid" ) );
    }

    // Valid timestamps round-trip; absent keys stay absent.
    QJsonObject valid = base;
    valid.insert( QStringLiteral( "time_utc" ), QStringLiteral( "2026-01-01T00:00:00.000Z" ) );
    const auto parsed = SampleRecord::fromJson( valid );
    REQUIRE( parsed.has_value() );
    CHECK( parsed->timeUtc().isValid() );
    CHECK_FALSE( parsed->validFromUtc().isValid() );
}

TEST_CASE( "promoteTemporal: member grouping is order-independent and lookups are checked [F-S-dataset-04-08][F-S-dataset-04-11]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    const QString versionId = makeStoreWithDraft( store, dir );
    const DatasetVersionId version = DatasetVersionId::fromString( versionId ).value();

    const SampleRecord grouped = makePointSample( versionId, QStringLiteral( "group-a" ) );
    const SampleRecord ungrouped = makePointSample( versionId, QString() );
    const SampleRecord otherGroup = makePointSample( versionId, QStringLiteral( "group-b" ) );
    REQUIRE( store.addSamples( { grouped, ungrouped, otherGroup } ).has_value() );

    SamplePromoter promoter( store );
    PromotionSource source;
    source.assetId = kUuidA;
    source.revision = 1;
    const QDateTime time = QDateTime::fromString( QStringLiteral( "2026-01-01T00:00:00.000Z" ),
                                                  Qt::ISODateWithMs );
    auto member = [&]( const SampleRecord &sample ) {
        TemporalMember m;
        m.memberSampleId = sample.sampleId();
        m.timeUtc = time;
        return m;
    };

    // [ungrouped, grouped] and [grouped, ungrouped] must produce the same
    // group key — empty member groups never adopt nor reset the shared key.
    const auto forward = promoter.promoteTemporal( version, source,
                                                   { member( ungrouped ), member( grouped ) }, time );
    const auto backward = promoter.promoteTemporal( version, source,
                                                    { member( grouped ), member( ungrouped ) }, time );
    REQUIRE( forward.has_value() );
    REQUIRE( backward.has_value() );
    const auto forwardSample = store.sampleById( version, SampleId::fromString( forward.value() ).value() );
    const auto backwardSample = store.sampleById( version, SampleId::fromString( backward.value() ).value() );
    REQUIRE( forwardSample.has_value() );
    REQUIRE( backwardSample.has_value() );
    CHECK( forwardSample->groupId() == QStringLiteral( "group-a" ) );
    CHECK( backwardSample->groupId() == forwardSample->groupId() );

    // Two distinct non-empty groups conflict regardless of order.
    CHECK_FALSE( promoter.promoteTemporal( version, source,
                                           { member( grouped ), member( otherGroup ) }, time ).has_value() );
    CHECK_FALSE( promoter.promoteTemporal( version, source,
                                           { member( otherGroup ), member( grouped ) }, time ).has_value() );

    // A member id that is not in the version is a typed refusal, never UB.
    TemporalMember ghost;
    ghost.memberSampleId = SampleId::generate().toString();
    ghost.timeUtc = time;
    const auto missing = promoter.promoteTemporal( version, source, { ghost }, time );
    REQUIRE_FALSE( missing.has_value() );
    CHECK( missing.diagnostics().first().code == QStringLiteral( "dataset.sample_not_found" ) );
}

TEST_CASE( "split: leave-one-out falls back to per-sample keys for ungrouped samples [F-S-dataset-04-07]" )
{
    SplitConfig config;
    config.method = SplitMethod::LeaveOneSceneOut;

    auto input = []( const QString &id ) {
        SplitInput in;
        in.sampleId = id;
        return in; // groupId + sceneId both empty: ungrouped
    };
    const QVector<SplitInput> inputs{ input( QStringLiteral( "s1" ) ),
                                      input( QStringLiteral( "s2" ) ),
                                      input( QStringLiteral( "s3" ) ) };
    const auto result = SplitEngine::generate( config, QStringLiteral( "version-1" ), inputs );
    REQUIRE( result.has_value() );
    CHECK( result->assignments().size() == 3 );
    // Every ungrouped sample is its own fold.
    QSet<int> folds;
    for ( const SplitAssignment &assignment : result->assignments() )
        folds.insert( assignment.fold );
    CHECK( folds.size() == 3 );

    // The year requirement stays a hard check: missing year is absent data.
    SplitConfig yearConfig;
    yearConfig.method = SplitMethod::LeaveOneYearOut;
    const auto refused = SplitEngine::generate( yearConfig, QStringLiteral( "version-1" ), inputs );
    REQUIRE_FALSE( refused.has_value() );
    CHECK( refused.diagnostics().first().message.contains( QStringLiteral( "year" ) ) );
}

TEST_CASE( "wkt: non-finite coordinates are parse failures [F-S-dataset-05-01]" )
{
    for ( const QString &wkt : {
              QStringLiteral( "POLYGON((nan 0, 1 0, 1 1, nan 0))" ),
              QStringLiteral( "POLYGON((0 0, inf 0, 1 1, 0 0))" ),
              QStringLiteral( "POLYGON((0 0, 1e999 0, 1 1, 0 0))" ),
          } )
    {
        const auto result = parseWktPolygon( wkt );
        REQUIRE_FALSE( result.has_value() );
        CHECK( result.diagnostics().first().code == QStringLiteral( "dataset.wkt_invalid" ) );
    }
    CHECK_FALSE( parseWktPoint( QStringLiteral( "POINT(-inf 5)" ) ).has_value() );
    CHECK_FALSE( parseWktPoint( QStringLiteral( "POINT(nan nan)" ) ).has_value() );

    // Control: finite geometry still parses.
    const auto polygon = parseWktPolygon( QStringLiteral( "POLYGON((0 0, 4 0, 4 4, 0 4, 0 0))" ) );
    REQUIRE( polygon.has_value() );
    CHECK( polygon->contains( QPointF( 2.0, 2.0 ) ) );
    CHECK( parseWktPoint( QStringLiteral( "POINT(1.5 -2.5)" ) ).has_value() );
}
