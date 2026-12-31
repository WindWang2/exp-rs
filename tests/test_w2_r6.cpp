// test_w2_r6.cpp — OCR deep-audit P2/P3 wave-2, round 6 (swarm-p2p3-wave2-
// 202612) regression lane: dataset core contract guards (manifest integer
// precision, sample/schema validation, leakage pair budget, split minimum
// test mass, stratified patch budget, store-level pair-reference integrity,
// label QA empty-class gate), the resampled-read allocation budget, and
// source-contract pins for the atomic_fs / STAC / VSI / product-adapter
// fixes whose defect triggers are not injectable in a fast lane.
#include <catch2/catch_test_macros.hpp>

#include "dataset/dataset_ids.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_quality.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/label_schema.h"
#include "dataset/leakage_audit.h"
#include "dataset/patch_generator.h"
#include "dataset/sample.h"
#include "dataset/split.h"

#include <json/json.h>

#include <gdal.h>
#include <gdal_priv.h>

#include "geospatial/common.h"
#include "geospatial/cog/cog_batch.h"
#include "geospatial/doctor/data_doctor.h"
#include "geospatial/doctor/data_doctor_batch.h"
#include "geospatial/doctor/env_doctor.h"
#include "geospatial/fabric/catalog_service.h"
#include "geospatial/products/cn_product_metadata.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace sicnu::dataset;

namespace
{

DatasetManifest makeManifest( const QString &datasetId, const QString &versionId )
{
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId );
    manifest.setVersionId( versionId );
    manifest.setName( QStringLiteral( "Wave-2 R6 Test Dataset" ) );
    manifest.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-12-29T00:00:00.000Z" ), Qt::ISODateWithMs ) );

    SourceAssetRef source;
    source.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
    source.revision = 3;
    source.role = QStringLiteral( "image" );
    manifest.sourceAssets().append( source );

    DatasetEntry entry;
    entry.kind = QStringLiteral( "asset" );
    entry.refId = QStringLiteral( "11111111-2222-4333-8444-5555555555a1" );
    entry.role = QStringLiteral( "image" );
    manifest.entries().append( entry );

    manifest.schema().modality = QStringLiteral( "optical" );
    manifest.schema().crs = QStringLiteral( "EPSG:32650" );
    manifest.schema().resolutionX = 10.0;
    manifest.schema().resolutionY = 10.0;
    return manifest;
}

SampleRecord baseRecord( const QString &versionId, SampleKind kind )
{
    SampleRecord sample;
    sample.setSampleId( SampleId::generate().toString() );
    sample.setDatasetVersionId( versionId );
    sample.setKind( kind );
    sample.setWeight( 1.0 );
    return sample;
}

} // namespace

// ---------------------------------------------------------------------------
// EN-24-F07: manifest revision/version integers are held to the JSON-safe
// (2^53) range. QJsonValue stores every number as a double, so JSON text
// above 2^53 is rounded BEFORE validation — 9007199254740993 arrives as
// ...992 and the old 2^63 gate silently fixated the mutated revision.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-24-F07: manifest revisions beyond 2^53 are refused, not mutated",
           "[dataset][w2][r6][EN-24-F07]" )
{
    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    QJsonObject json = makeManifest( datasetId.toString(), versionId.toString() ).toJson();

    QJsonArray sources = json.value( QStringLiteral( "source_assets" ) ).toArray();
    REQUIRE( !sources.isEmpty() );
    QJsonObject source = sources.at( 0 ).toObject();
    // Authored as 2^53+1; QJsonValue rounds it to 2^53 — the exact
    // silent-mutation window the gate must close.
    source.insert( QStringLiteral( "revision" ), 9007199254740993.0 );
    sources.replace( 0, source );
    json.insert( QStringLiteral( "source_assets" ), sources );

    const auto parsed = DatasetManifest::fromJson( json );
    REQUIRE( !parsed.has_value() );
    bool revisionNamed = false;
    for ( const auto &diagnostic : parsed.diagnostics() )
    {
        if ( diagnostic.message.contains( QStringLiteral( "revision" ) ) )
            revisionNamed = true;
    }
    REQUIRE( revisionNamed );
}

// ---------------------------------------------------------------------------
// EN-25-F02: programmatic payload construction cannot bypass validateSample —
// an Object sample without its segmentation asset, a Polygon sample without
// geometry, or a Temporal observation with an invalid timestamp are refused
// (they used to validate, reach the store, and surface as unreadable rows).
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F02: object/polygon/temporal payloads carry their contract fields",
           "[dataset][w2][r6][EN-25-F02]" )
{
    const QString versionId = DatasetVersionId::generate().toString();

    SampleRecord object = baseRecord( versionId, SampleKind::Object );
    ObjectSample objectPayload;
    objectPayload.objectRef = QStringLiteral( "seg-1" );
    object.payload() = objectPayload;
    const auto objectResult = validateSample( object );
    REQUIRE( !objectResult.has_value() );

    SampleRecord polygon = baseRecord( versionId, SampleKind::Polygon );
    PolygonSample polygonPayload;
    polygonPayload.wkt.clear();
    polygon.payload() = polygonPayload;
    const auto polygonResult = validateSample( polygon );
    REQUIRE( !polygonResult.has_value() );

    SampleRecord temporal = baseRecord( versionId, SampleKind::Temporal );
    TemporalSample temporalPayload;
    TemporalObservation observation;
    observation.timeUtc = QDateTime(); // invalid on purpose
    temporalPayload.observations.append( observation );
    temporal.payload() = temporalPayload;
    const auto temporalResult = validateSample( temporal );
    REQUIRE( !temporalResult.has_value() );

    // Positive control: the same shapes with their contract fields validate.
    objectPayload.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
    object.payload() = objectPayload;
    REQUIRE( validateSample( object ).has_value() );
    polygonPayload.wkt = QStringLiteral( "POLYGON((0 0,4 0,4 4,0 4,0 0))" );
    polygon.payload() = polygonPayload;
    REQUIRE( validateSample( polygon ).has_value() );
    temporalPayload.observations.first().timeUtc =
        QDateTime::fromString( QStringLiteral( "2026-12-29T00:00:00.000Z" ), Qt::ISODateWithMs );
    temporal.payload() = temporalPayload;
    REQUIRE( validateSample( temporal ).has_value() );
}

// ---------------------------------------------------------------------------
// EN-25-F03: LabelSchema::validate() mirrors LabelClass::fromJson() — a
// schema whose class carries an empty code or a non-UUID stable_id cannot
// pass saveLabelSchema() only to become unreadable on the read path.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F03: schema validate rejects the classes fromJson would reject",
           "[dataset][w2][r6][EN-25-F03]" )
{
    LabelSchema schema;
    // validIdText: the schema id itself must be a UUID.
    schema.setSchemaId( QStringLiteral( "1a2b3c4d-1111-4222-8333-444444444444" ) );
    schema.setVersion( 1 );

    LabelClass nameless;
    nameless.setStableId( QStringLiteral( "0f0e0d0c-1111-4222-8333-444444444444" ) );
    schema.classes().append( nameless );
    const auto noCode = schema.validate();
    REQUIRE( !noCode.has_value() );
    REQUIRE( noCode.diagnostics().first().message ==
             QStringLiteral( "class without code" ) );

    LabelClass anonymous;
    anonymous.setCode( QStringLiteral( "water" ) );
    anonymous.setStableId( QStringLiteral( "not-a-uuid" ) );
    schema.classes().clear();
    schema.classes().append( anonymous );
    const auto badStableId = schema.validate();
    REQUIRE( !badStableId.has_value() );
    REQUIRE( badStableId.diagnostics().first().message ==
             QStringLiteral( "class 'water' requires a valid stable_id" ) );

    anonymous.setStableId( QStringLiteral( "0f0e0d0c-1111-4222-8333-444444444444" ) );
    schema.classes().clear();
    schema.classes().append( anonymous );
    REQUIRE( schema.validate().has_value() );
}

// ---------------------------------------------------------------------------
// EN-25-F04: the hash-keyed pair checks are bounded by the comparison
// budget. Under crossSplitOnly a same-side pair is never a finding, so it is
// not enumerated at all: a 7000-patch single-scene group costs O(n) and
// audits clean (the review-corrected shape — counting the skipped n²/2 pairs
// refused a legitimate dataset), while the same group WITHOUT crossSplitOnly
// examines every pair and is refused by the scan cap instead of scanning a
// subset. Real cross-split leakage is still detected, by role and by fold.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F04: same-scene audit is bounded and single-side groups audit clean",
           "[dataset][w2][r6][EN-25-F04]" )
{
    LeakageAuditConfig config;
    config.checks = QStringList{ QStringLiteral( "same_source_scene" ) };
    config.crossSplitOnly = true;

    constexpr int kSamples = 7000; // 7000²/2 = 24.5M pairs > the 20M budget
    QVector<AuditSample> samples;
    samples.reserve( kSamples );
    for ( int i = 0; i < kSamples; ++i )
    {
        AuditSample sample;
        sample.input.sampleId = QStringLiteral( "s%1" ).arg( i );
        sample.sceneId = QStringLiteral( "one-scene" ); // top-level: the audit's evidence key
        sample.role = SplitRole::Train;
        samples.append( sample );
    }
    // Every patch in Train: nothing crosses, so nothing is examined.
    const auto clean = LeakageAuditor::audit(
        QStringLiteral( "v" ), QString(), samples, config );
    REQUIRE( clean.has_value() );
    REQUIRE( clean.value().isClean() );

    // Without crossSplitOnly every pair IS a finding candidate: the scan cap
    // bounds the work (typed refusal, never a scanned subset).
    LeakageAuditConfig allPairs = config;
    allPairs.crossSplitOnly = false;
    const auto refused = LeakageAuditor::audit(
        QStringLiteral( "v" ), QString(), samples, allPairs );
    REQUIRE( !refused.has_value() );
    REQUIRE( refused.diagnostics().first().code ==
             QStringLiteral( "dataset.leakage_pair_cap" ) );

    // Control: the check still detects real cross-split leakage when the
    // evidence is mixed-role (and stays far below every cap).
    QVector<AuditSample> mixed;
    mixed.reserve( 20 );
    for ( int i = 0; i < 20; ++i )
    {
        AuditSample sample;
        sample.input.sampleId = QStringLiteral( "m%1" ).arg( i );
        sample.sceneId = QStringLiteral( "shared-scene" );
        sample.role = i < 10 ? SplitRole::Train : SplitRole::Test;
        mixed.append( sample );
    }
    const auto detected = LeakageAuditor::audit(
        QStringLiteral( "v" ), QString(), mixed, config );
    REQUIRE( detected.has_value() );
    REQUIRE( !detected.value().isClean() );
    // Every Train×Test pair is a finding: 10 × 10.
    REQUIRE( detected.value().findings().size() == 100 );

    // Fold-based manifests cross by fold, not by role: two folds of 10 (all
    // Train) yield 100 findings; a sample without a fold never crosses.
    QVector<AuditSample> folded;
    for ( int i = 0; i < 21; ++i )
    {
        AuditSample sample;
        sample.input.sampleId = QStringLiteral( "f%1" ).arg( i );
        sample.sceneId = QStringLiteral( "folded-scene" );
        sample.role = SplitRole::Train;
        sample.fold = ( i < 20 ) ? ( i % 2 ) : -1;
        folded.append( sample );
    }
    const auto foldDetected = LeakageAuditor::audit(
        QStringLiteral( "v" ), QString(), folded, config );
    REQUIRE( foldDetected.has_value() );
    REQUIRE( foldDetected.value().findings().size() == 100 );
}

// ---------------------------------------------------------------------------
// EN-25-F05: a requested test share must yield at least one test pick —
// floor(0.15 × 6) = 0 used to produce a "successful" split with an empty
// Test role.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F05: spatial-buffer splits keep their minimum test mass",
           "[dataset][w2][r6][EN-25-F05]" )
{
    SplitConfig config;
    config.method = SplitMethod::SpatialBuffer;
    config.trainRatio = 0.7;
    config.validationRatio = 0.15;
    config.testRatio = 0.15;
    config.bufferDistance = 1.0;
    config.seed = 42;

    QVector<SplitInput> inputs;
    for ( int i = 0; i < 6; ++i )
    {
        SplitInput input;
        input.sampleId = QStringLiteral( "p%1" ).arg( i );
        input.minX = 100.0 * i;
        input.maxX = 100.0 * i + 1.0;
        input.minY = 0.0;
        input.maxY = 1.0;
        input.validBounds = true;
        inputs.append( input );
    }
    const auto manifest = SplitEngine::generate(
        config, QStringLiteral( "v" ), inputs );
    REQUIRE( manifest.has_value() );
    int testCount = 0;
    for ( const SplitAssignment &assignment : manifest.value().assignments() )
    {
        if ( assignment.role == SplitRole::Test )
            ++testCount;
    }
    REQUIRE( testCount >= 1 );
}

// ---------------------------------------------------------------------------
// EN-25-F06: the stratified budget check computes the exact expected
// emission. max(1, randomCount/classes) per class used to bypass the batch
// cap: randomCount=1 × 100001 single-anchor classes = 100001 patches.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F06: stratified class-count explosion is refused by the budget",
           "[dataset][w2][r6][EN-25-F06]" )
{
    PatchGeneratorConfig config;
    config.strategy = PatchStrategy::Stratified;
    config.randomCount = 1;
    config.seed = 7;

    GeoTransform transform;
    transform.values = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };

    QVector<PatchAnchor> anchors;
    anchors.reserve( 100001 );
    for ( int i = 0; i < 100001; ++i )
    {
        PatchAnchor anchor;
        anchor.sampleId = QStringLiteral( "a%1" ).arg( i );
        anchor.classCode = QStringLiteral( "class-%1" ).arg( i );
        anchor.centerX = 128.0 + ( i % 99744 );
        anchor.centerY = 128.0 + ( ( i / 99744 ) % 99744 );
        anchors.append( anchor );
    }
    const auto refused = PatchGenerator::generate(
        config, 100000, 100000, transform, nullptr, anchors );
    REQUIRE( !refused.has_value() );
    REQUIRE( refused.diagnostics().first().code ==
             QStringLiteral( "dataset.patch_budget_exceeded" ) );

    // Control: two classes with one anchor each still generate.
    QVector<PatchAnchor> two;
    for ( int i = 0; i < 2; ++i )
    {
        PatchAnchor anchor;
        anchor.sampleId = QStringLiteral( "b%1" ).arg( i );
        anchor.classCode = QStringLiteral( "cls-%1" ).arg( i );
        anchor.centerX = 400.0 + i;
        anchor.centerY = 400.0;
        two.append( anchor );
    }
    const auto ok = PatchGenerator::generate(
        config, 100000, 100000, transform, nullptr, two );
    REQUIRE( ok.has_value() );
    REQUIRE( ok.value().size() == 2 );
}

// ---------------------------------------------------------------------------
// EN-25-F07: the store re-verifies Pair payload references inside the write
// transaction. The promoter's checks run outside it, so a concurrent
// removeSample used to be able to slip between check and commit and leave a
// pair pointing at deleted members.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F07: addSamples refuses pairs whose members are absent",
           "[dataset][w2][r6][EN-25-F07]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "pairs" ) ).has_value() );
    REQUIRE( store.createDraftVersion(
                 makeManifest( datasetId.toString(), versionId.toString() ),
                 QStringLiteral( "initial" ) )
                 .has_value() );

    SampleRecord pair = baseRecord( versionId.toString(), SampleKind::Pair );
    PairSample payload;
    payload.primaryRef = SampleId::generate().toString();
    payload.secondaryRef = SampleId::generate().toString();
    pair.payload() = payload;
    const auto refused = store.addSamples( QVector<SampleRecord>{ pair } );
    REQUIRE( !refused.has_value() );
    REQUIRE( refused.diagnostics().first().code ==
             QStringLiteral( "dataset.sample_not_found" ) );

    // Control: members first, then the pair — accepted.
    SampleRecord primary = baseRecord( versionId.toString(), SampleKind::Point );
    PointSample primaryPayload;
    primaryPayload.x = 1;
    primaryPayload.y = 1;
    primary.payload() = primaryPayload;
    SampleRecord secondary = baseRecord( versionId.toString(), SampleKind::Point );
    PointSample secondaryPayload;
    secondaryPayload.x = 2;
    secondaryPayload.y = 2;
    secondary.payload() = secondaryPayload;
    payload.primaryRef = primary.sampleId();
    payload.secondaryRef = secondary.sampleId();
    pair.payload() = payload;
    REQUIRE( store.addSamples(
                 QVector<SampleRecord>{ primary, secondary, pair } )
                 .has_value() );
}

// ---------------------------------------------------------------------------
// EN-25-F08: the label.no_class warning fires whenever annotations exist but
// none carries a class — an empty/shorter classCodes vector is precisely the
// case it exists for, and an unflagged run recommended Certified.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F08: annotations without any class code are flagged",
           "[dataset][w2][r6][EN-25-F08]" )
{
    LabelSchema schema;
    schema.setSchemaId( QStringLiteral( "1a2b3c4d-1111-4222-8333-444444444444" ) );
    schema.setVersion( 1 );
    LabelClass vegetation;
    vegetation.setCode( QStringLiteral( "veg" ) );
    vegetation.setStableId( QStringLiteral( "0f0e0d0c-1111-4222-8333-444444444444" ) );
    schema.classes().append( vegetation );
    REQUIRE( schema.validate().has_value() );

    LabelQaItem item;
    item.sampleId = QStringLiteral( "s1" );
    item.annotationIds.append( QStringLiteral( "a" ) );
    // classCodes deliberately EMPTY: every annotation lacks its class.
    const QVector<LabelQualityFinding> findings = labelQualityAudit( { item }, schema, {} );
    bool flagged = false;
    for ( const LabelQualityFinding &finding : findings )
    {
        if ( finding.code == QStringLiteral( "label.no_class" ) )
            flagged = true;
    }
    REQUIRE( flagged );
    REQUIRE( recommendQualityLevel( findings ) != DatasetQualityLevel::Certified );

    // Control: a class-carrying annotation stays unflagged.
    LabelQaItem classified;
    classified.sampleId = QStringLiteral( "s2" );
    classified.annotationIds.append( QStringLiteral( "b" ) );
    classified.classCodes.append( QStringLiteral( "veg" ) );
    const QVector<LabelQualityFinding> clean = labelQualityAudit( { classified }, schema, {} );
    for ( const LabelQualityFinding &finding : clean )
        REQUIRE( finding.code != QStringLiteral( "label.no_class" ) );
}

// ---------------------------------------------------------------------------
// EN-18-F08: readWindowResampled holds its allocation to a read budget. A
// legal non-upsampling request (20000-class grids) used to allocate the full
// 9.6 GB vector before GDAL ever answered. A sparse VRT provides the large
// declared extent without writing pixels; the refusal happens before I/O.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-18-F08: resampled reads refuse output past the read budget",
           "[io][raster][w2][r6][EN-18-F08]" )
{
    QTemporaryDir dir;
    const std::string dirPath = dir.path().toStdString();
    const std::string tiny = ( std::filesystem::path( dirPath ) / "tiny.tif" ).string();
    sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
        tiny, 16, 12,
        { sicnu::geo::RasterBandSpec{}, sicnu::geo::RasterBandSpec{},
          sicnu::geo::RasterBandSpec{} },
        {} );
    std::vector<double> values( 16 * 12, 1.0 );
    sicnu::geo::RasterWindow full;
    full.width = 16;
    full.height = 12;
    writer.writeWindow( 1, full, values.data() );
    writer.finalize();

    const std::string vrtPath = ( std::filesystem::path( dirPath ) / "huge.vrt" ).string();
    {
        std::ofstream vrt( vrtPath, std::ios::binary | std::ios::trunc );
        REQUIRE( vrt.is_open() );
        vrt << "<VRTDataset rasterXSize=\"17000\" rasterYSize=\"17000\">";
        for ( int band = 1; band <= 3; ++band )
        {
            vrt << "<VRTRasterBand dataType=\"Float64\" band=\"" << band
                << "\"><SimpleSource><SourceFilename relativeToVRT=\"1\">tiny.tif</SourceFilename>"
                << "<SourceBand>" << band << "</SourceBand>"
                << "<SourceProperties RasterXSize=\"16\" RasterYSize=\"12\" DataType=\"Float64\"/>"
                << "<SrcRect xOff=\"0\" yOff=\"0\" xSize=\"16\" ySize=\"12\"/>"
                << "<DstRect xOff=\"0\" yOff=\"0\" xSize=\"17000\" ySize=\"17000\"/>"
                << "</SimpleSource></VRTRasterBand>";
        }
        vrt << "</VRTDataset>";
    }

    sicnu::geo::RasterReader reader = sicnu::geo::RasterReader::open( vrtPath );
    sicnu::geo::RasterWindow whole;
    whole.width = 17000;
    whole.height = 17000;
    // 17000×17000×3 = 867M doubles (6.9 GB) > the 2^28-element budget.
    bool refusedTyped = false;
    try
    {
        static_cast<void>( reader.readWindowResampled(
            { 1, 2, 3 }, whole, 17000, 17000, 0, sicnu::geo::OverviewPolicy::Nearest,
            "nearest" ) );
    }
    catch ( const sicnu::geo::GeoError &error )
    {
        // A budget refusal is typed ResourceExhausted (review correction),
        // not an argument error.
        refusedTyped = error.code() == sicnu::geo::ErrorCode::ResourceExhausted;
    }
    REQUIRE( refusedTyped );

    // Control: a within-budget resample of the same VRT still works.
    const std::vector<double> small = reader.readWindowResampled(
        { 1 }, { 0, 0, 16, 12 }, 16, 12, 0, sicnu::geo::OverviewPolicy::Nearest, "nearest" );
    REQUIRE( small.size() == 16 * 12 );
}

// ---------------------------------------------------------------------------
// Review-closure regressions (gate 3): fixed items whose first disposition
// had no case naming the id. Behavioural where the trigger is injectable;
// source pins where it is not (Windows code pages, library exceptions).
// ---------------------------------------------------------------------------

TEST_CASE( "EN-18-F02: a zero-band source is refused typed, never dereferenced",
           "[io][raster][w2][r6][EN-18-F02]" )
{
    // A VRT without bands is refused by GDAL at OPEN time (typed OpenFailed),
    // so the empty default-band expansion can never reach front(); the
    // explicit guard in readWindowResampled stays as defence in depth for a
    // provider that ever reports bandCount == 0. Either way: typed, no UB.
    QTemporaryDir dir;
    const std::string vrtPath = ( std::filesystem::path( dir.path().toStdString() ) / "noband.vrt" ).string();
    {
        std::ofstream vrt( vrtPath, std::ios::binary | std::ios::trunc );
        REQUIRE( vrt.is_open() );
        vrt << "<VRTDataset rasterXSize=\"8\" rasterYSize=\"8\"></VRTDataset>";
    }
    bool refusedTyped = false;
    try
    {
        sicnu::geo::RasterReader reader = sicnu::geo::RasterReader::open( vrtPath );
        // If a provider ever opens it, the read must still refuse typed.
        sicnu::geo::RasterWindow whole;
        whole.width = 8;
        whole.height = 8;
        static_cast<void>( reader.readWindowResampled(
            {}, whole, 8, 8, 0, sicnu::geo::OverviewPolicy::Nearest, "nearest" ) );
    }
    catch ( const sicnu::geo::GeoError &error )
    {
        refusedTyped = error.code() == sicnu::geo::ErrorCode::OpenFailed
                       || error.code() == sicnu::geo::ErrorCode::InvalidArgument;
    }
    REQUIRE( refusedTyped );
}

TEST_CASE( "EN-16-P3-8: a throwing COG batch progress callback does not terminate the process",
           "[io][cog][w2][r6][EN-16-P3-8]" )
{
    // Pre-fix the exception escaped a bare std::thread (std::terminate).
    // Nonexistent local paths fail fast, so progress still fires.
    std::atomic<int> progressCalls{ 0 };
    const std::vector<sicnu::geo::CogBatchItem> items = sicnu::geo::validateCogBatch(
        { "/nonexistent/w2-en-16-p3-8-a.tif", "/nonexistent/w2-en-16-p3-8-b.tif" },
        sicnu::geo::CogBatchOptions{}, {},
        [&] ( int, int ) {
            ++progressCalls;
            throw std::runtime_error( "EN-16-P3-8 progress boom" );
        } );
    CHECK( items.size() == 2 );
    CHECK( progressCalls.load() >= 1 );
}

TEST_CASE( "EN-16-P3-5: a cancelled-before-examined doctor item still carries a findings array",
           "[io][doctor][w2][r6][EN-16-P3-5]" )
{
    const std::vector<sicnu::geo::DoctorBatchItem> items = sicnu::geo::runBatch(
        { "/nonexistent/w2-a.tif", "/nonexistent/w2-b.tif" }, sicnu::geo::DoctorBatchOptions{},
        [] ( const std::string & ) { return true; } );
    REQUIRE( items.size() == 2 );
    for ( const sicnu::geo::DoctorBatchItem &item : items )
    {
        CHECK( item.state == "cancelled" );
        // Every other path returns an array; consumers iterate uniformly.
        CHECK( item.report.findings.isArray() );
        CHECK( item.report.findings.empty() );
    }
}

TEST_CASE( "EN-16-P3-15: concurrent environment probes never clean up each other's write probe",
           "[io][doctor][w2][r6][EN-16-P3-15]" )
{
    // Two probeWritable calls in one process used to share one file name
    // (pid only); each removed the other's probe and reported a spurious
    // "temp directory not writable". Pre-fix this failed intermittently.
    std::atomic<int> tempOk{ 0 };
    std::atomic<int> tempError{ 0 };
    std::vector<std::thread> threads;
    for ( int t = 0; t < 4; ++t )
    {
        threads.emplace_back( [&] {
            for ( int round = 0; round < 3; ++round )
            {
                const sicnu::geo::envcheck::EnvDoctorReport report = sicnu::geo::envcheck::runEnvironmentDoctor();
                for ( const Json::Value &finding : report.checks )
                {
                    if ( finding["check"].asString() != "fs.temp" )
                        continue;
                    if ( finding["severity"].asString() == "ok" )
                        ++tempOk;
                    else
                        ++tempError;
                }
            }
        } );
    }
    for ( std::thread &thread : threads )
        thread.join();
    CHECK( tempOk.load() == 12 );
    CHECK( tempError.load() == 0 );

    QFile source( QString( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/geospatial/doctor/env_doctor.cpp" ) );
    REQUIRE( source.open( QIODevice::ReadOnly ) );
    const QString text = QString::fromUtf8( source.readAll() );
    CHECK( text.contains( QStringLiteral( "probeSerial.fetch_add" ) ) );
}

TEST_CASE( "EN-16-P3-4: aliasing a cancel predicate while workers poll it stays well-defined",
           "[io][fabric][w2][r6][EN-16-P3-4]" )
{
    // Pre-fix the shared_ptr swap raced the worker's raw read of mPredicate
    // (a torn pointer under TSAN); the smoke runs the interleaving.
    sicnu::geo::CancelToken token;
    std::atomic<bool> stop{ false };
    std::thread worker( [&] {
        while ( !stop.load() )
            static_cast<void>( token.cancelled() );
    } );
    for ( int i = 0; i < 2000; ++i )
    {
        token.aliasPredicate( [i] { return i % 2 == 0; } );
        static_cast<void>( token.cancelled() );
    }
    stop.store( true );
    worker.join();
    token.aliasPredicate( [] { return true; } );
    REQUIRE( token.cancelled() );
    token.aliasPredicate( [] { return false; } );
    REQUIRE_FALSE( token.cancelled() );
    token.cancel();
    REQUIRE( token.cancelled() );

    QFile source( QString( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/geospatial/fabric/catalog_service.h" ) );
    REQUIRE( source.open( QIODevice::ReadOnly ) );
    const QString text = QString::fromUtf8( source.readAll() );
    CHECK( text.contains( QStringLiteral( "std::atomic_store( &mPredicate" ) ) );
    CHECK( text.contains( QStringLiteral( "std::atomic_load( &mPredicate )" ) ) );
}

TEST_CASE( "EN-16-P3-7: a Classification-role band without a palette is a resampling risk — that band only",
           "[io][doctor][w2][r6][EN-16-P3-7]" )
{
    // The canonical classifier (resamplingCategoryFor) counts the
    // "Classification" role as categorical; the retired inline heuristic
    // (palette / QA / SceneClassification) did not — the doctor stayed silent.
    // The classifier is dataset-level, so the per-band finding must ask it
    // about one band at a time: a mixed raster used to flag every band.
    QTemporaryDir dir;
    const std::string tif = ( std::filesystem::path( dir.path().toStdString() ) / "mixed.tif" ).string();
    GDALAllRegister(); // the case must stand alone (ctest runs it filtered)
    GDALDatasetH ds = GDALCreate( GDALGetDriverByName( "GTiff" ), tif.c_str(), 16, 16, 3, GDT_Byte, nullptr );
    REQUIRE( ds != nullptr );
    GDALSetMetadataItem( GDALGetRasterBand( ds, 2 ), "SICNU_BAND_ROLE", "Classification", nullptr );
    std::vector<unsigned char> row( 16, 3 );
    for ( int b = 1; b <= 3; ++b )
        for ( int r = 0; r < 16; ++r )
            REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, b ), GF_Write, 0, r, 16, 1, row.data(), 16, 1,
                                   GDT_Byte, 0, 0 ) == CE_None );
    GDALClose( ds );

    const sicnu::geo::DoctorReport report = sicnu::geo::runDoctor( tif );
    std::vector<std::string> flagged;
    for ( const Json::Value &finding : report.findings )
        if ( finding["check"].asString() == "resampling_risk" )
            flagged.push_back( finding["message"].asString() );
    REQUIRE( flagged.size() == 1 );
    CHECK( flagged.front().rfind( "Band 2 is categorical", 0 ) == 0 );
}

TEST_CASE( "EN-17-F09: a bare relative image name finds its co-located RPC sibling",
           "[io][products][w2][r6][EN-17-F09]" )
{
    // Pre-fix the sibling probe bailed out on a name without a parent.
    QTemporaryDir dir;
    const QString rpb = dir.filePath( QStringLiteral( "img.rpb" ) );
    {
        QFile f( rpb );
        REQUIRE( f.open( QIODevice::WriteOnly ) );
        f.write( "rpc", 3 );
    }
    const QString previousCwd = QDir::currentPath();
    REQUIRE( QDir::setCurrent( dir.path() ) );
    const std::string located = sicnu::geo::cnLocateRpcFile( "", "img.tif" );
    REQUIRE( QDir::setCurrent( previousCwd ) );
    CHECK( located == rpb.toStdString() );
}

TEST_CASE( "EN-39-F07: the exprs package re-exports model() in __all__",
           "[python][sdk][w2][r6][EN-39-F07]" )
{
    // `from exprs import *` and `exprs.model` must both work — model() was
    // public API (documented in models.py) but never re-exported.
    QString python;
    for ( const char *candidate : { "python3", "python" } )
    {
        QProcess probe;
        probe.start( candidate, { QStringLiteral( "-c" ), QStringLiteral( "import sys" ) } );
        if ( probe.waitForStarted( 5000 ) && probe.waitForFinished( 5000 ) && probe.exitStatus() == QProcess::NormalExit )
        {
            python = QString::fromUtf8( candidate );
            break;
        }
    }
    if ( python.isEmpty() )
    {
        SKIP( "no python interpreter on this host" );
    }
    QProcess process;
    process.setProcessChannelMode( QProcess::MergedChannels );
    const QString script = QStringLiteral(
        "import sys; sys.path.insert(0, r'%1'); import exprs; "
        "assert 'model' in exprs.__all__, exprs.__all__; "
        "assert callable(exprs.model); ns = {}; exec('from exprs import *', ns); "
        "assert callable(ns['model']); print('EN-39-F07 ok')" )
                               .arg( QString::fromUtf8( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/python/sdk" ) );
    process.start( python, { QStringLiteral( "-I" ), QStringLiteral( "-c" ), script } );
    REQUIRE( process.waitForStarted( 5000 ) );
    REQUIRE( process.waitForFinished( 30000 ) );
    INFO( QString::fromUtf8( process.readAll() ).toStdString() );
    CHECK( process.exitStatus() == QProcess::NormalExit );
    CHECK( process.exitCode() == 0 );
}

TEST_CASE( "wave-2 review contracts: geospatial guards from the closure pass stay in place",
           "[io][w2][r6][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-16-P3-2: the write-only timeIndices vector is gone (orphan cleanup).
    const QString chunkPlan = readSource( "/src/geospatial/fabric/chunk_plan.cpp" );
    CHECK_FALSE( chunkPlan.contains( QStringLiteral( "timeIndices" ) ) );

    // EN-17-F03: jsoncpp's own depth guard is folded into (false, error).
    const QString finalize = readSource( "/src/geospatial/io/finalize_manifest.cpp" );
    CHECK( finalize.contains( QStringLiteral( "catch ( const Json::Exception &e )" ) ) );

    // EN-17-F10: the GDAL nodata out-param is a success flag, not a boolean.
    const QString profiles = readSource( "/src/geospatial/formats/format_profiles.cpp" );
    CHECK( profiles.contains( QStringLiteral( "if ( hasNoData == 1 )" ) ) );

    // EN-18-F03: non-Geo library exceptions from a truncated manifest.safe
    // still yield the one usable report per product.
    const QString registry = readSource( "/src/geospatial/products/product_registry.cpp" );
    CHECK( registry.contains( QStringLiteral( "EN-18-F03" ) ) );
    CHECK( registry.contains( QStringLiteral( "catch ( const std::exception &error )" ) ) );

    // EN-18-F05: Content-Length / range totals parse digit-only bytes.
    const QString validator = readSource( "/src/geospatial/remote/remote_source_validator.cpp" );
    CHECK( validator.count( QStringLiteral( "find_first_not_of( \"0123456789\" )" ) ) == 2 );

    // EN-18-F06: the cwd is narrowed UTF-8 end to end (no ANSI code page).
    const QString sensor = readSource( "/src/geospatial/products/sensor_profile.cpp" );
    CHECK( sensor.contains( QStringLiteral( "pathToUtf8( fs::current_path( cwdEc ) )" ) ) );
}

// ---------------------------------------------------------------------------
// R6 source-contract pins — fixed items whose defect triggers (Windows code
// pages, hostile header values, crash-window durability) are not injectable
// in a fast lane. Each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place",
           "[io][w2][r6][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-19-F01: an unreadable staged asset must not publish with an empty
    // sha256 — the writer skips the entry instead.
    const QString stacWriter = readSource( "/src/geospatial/stac/publish/stac_item_writer.cpp" );
    REQUIRE( stacWriter.contains( "cannot hash the staged asset" ) );

    // EN-19-F03: a failed journal recovery keeps the journal + backups for a
    // retry instead of consuming the only rollback record.
    const QString atomicFs = readSource( "/src/geospatial/util/atomic_fs.cpp" );
    REQUIRE( atomicFs.contains( "fullyRecovered" ) );
    REQUIRE( atomicFs.contains( "if ( !fullyRecovered )\n        return false;" ) );

    // EN-19-F05: same-device renames fsync the staged member before the
    // name flips (power-cut contract).
    REQUIRE( atomicFs.contains( "fsyncFile( stagedPath );" ) );

    // EN-38-F03: Content-Length parsing rejects signed/partial numeric
    // garbage before the size is trusted.
    const QString vsiIdentity = readSource( "/src/geospatial/remote/vsi_object_identity.cpp" );
    REQUIRE( vsiIdentity.contains( "find_first_not_of( \"0123456789\" )" ) );

    // X-EN-02-F07: cloudy_pixel_percentage rejects non-finite literals like
    // the quantification path already does.
    const QString productAdapters = readSource( "/src/geospatial/products/product_adapters.cpp" );
    REQUIRE( productAdapters.contains(
                 "X-EN-02-F07: std::stod accepts \"nan\"/\"inf\" as valid literals" ) );

    // EN-38-F05: the readTemporalOrLevelSlice contract documents the actual
    // pin-to-zero behavior (the "extra dims are an error" claim is gone).
    const QString multidimView = readSource( "/src/geospatial/multidim/multidim_view.h" );
    REQUIRE( !multidimView.contains( "Extra dims beyond one are an error" ) );
    REQUIRE( multidimView.contains( "EN-38-F05" ) );
}
