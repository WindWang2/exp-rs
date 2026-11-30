// dataset_types.cpp — vocabulary string round-trips.
#include "dataset_types.h"

#include <QHash>

namespace sicnu::dataset
{

namespace
{

/// Shared bidirectional table: one lookup structure for toString and
/// fromString, so the two can never drift apart (a vocabulary pair added on
/// one side only is a classic silent-corruption bug).
template <typename Enum>
class Vocabulary
{
  public:
    struct Pair
    {
        Enum value;
        const char *text;
    };

    explicit Vocabulary( std::initializer_list<Pair> pairs )
    {
        for ( const Pair &pair : pairs )
        {
            // Scoped enums never implicitly convert to int — be explicit at
            // the table boundary so both directions share one key type.
            m_toString.insert( static_cast<int>( pair.value ), QString::fromLatin1( pair.text ) );
            m_fromString.insert( QString::fromLatin1( pair.text ), pair.value );
        }
    }

    QString toString( Enum value ) const
    {
        return m_toString.value( static_cast<int>( value ) );
    }

    std::optional<Enum> fromString( const QString &text ) const
    {
        const auto it = m_fromString.constFind( text );
        if ( it == m_fromString.constEnd() )
            return std::nullopt;
        return *it;
    }

  private:
    QHash<int, QString> m_toString;
    QHash<QString, Enum> m_fromString;
};

/// Immortal vocabulary table (#2233): leaked on purpose, never destroyed.
///
/// A function-local `static const Vocabulary` is destroyed at process exit in
/// reverse construction order. Detached worker threads in this codebase (the
/// JobEngine watchdog, the ExperimentStudioDock live-study reaper) can still
/// be running at that point and read these tables — ASan caught exactly that
/// as a heap-use-after-free in runStatusFromString (issue #2233, reproduced
/// with a 40-line minimal case whose signature matches the CI report byte for
/// byte). The destruction window is nanoseconds, which is why it only shows up
/// under CI's parallelism and never in a single local run.
///
/// A read-only lookup table has no destruction requirement: nothing owns it,
/// nothing observes its teardown. Leaking one pointer per table is therefore
/// strictly safer than freeing it, and it closes the whole class rather than
/// one call site.
template <typename Enum>
const Vocabulary<Enum> &immortalVocabulary( std::initializer_list<typename Vocabulary<Enum>::Pair> pairs )
{
    // The POINTER is the function-local static (thread-safe initialisation,
    // C++11 magic statics); what it points at is never deleted. Destroying the
    // pointer at exit is a no-op — deleting a pointer does not touch the
    // pointee — so the table outlives every thread that might still read it.
    static const Vocabulary<Enum> *const table = new Vocabulary<Enum>( pairs );
    return *table;
}

const Vocabulary<DatasetVersionStatus> &versionStatusVocabulary()
{
    return immortalVocabulary<DatasetVersionStatus>( {
        { DatasetVersionStatus::Draft, "draft" },
        { DatasetVersionStatus::Committed, "committed" },
        { DatasetVersionStatus::Deprecated, "deprecated" },
    } );
}

const Vocabulary<DatasetQualityLevel> &qualityLevelVocabulary()
{
    return immortalVocabulary<DatasetQualityLevel>( {
        { DatasetQualityLevel::Unassessed, "unassessed" },
        { DatasetQualityLevel::Draft, "draft_quality" },
        { DatasetQualityLevel::Valid, "valid" },
        { DatasetQualityLevel::Certified, "certified" },
    } );
}

const Vocabulary<SampleKind> &sampleKindVocabulary()
{
    return immortalVocabulary<SampleKind>( {
        { SampleKind::Point, "point" },
        { SampleKind::Pixel, "pixel" },
        { SampleKind::Window, "window" },
        { SampleKind::Patch, "patch" },
        { SampleKind::Polygon, "polygon" },
        { SampleKind::Object, "object" },
        { SampleKind::Pair, "pair" },
        { SampleKind::Temporal, "temporal" },
        { SampleKind::MultiModal, "multimodal" },
    } );
}

const Vocabulary<AnnotationSourceType> &annotationSourceVocabulary()
{
    return immortalVocabulary<AnnotationSourceType>( {
        { AnnotationSourceType::Human, "human" },
        { AnnotationSourceType::FieldSurvey, "field_survey" },
        { AnnotationSourceType::ExistingMap, "existing_map" },
        { AnnotationSourceType::ManualInterpretation, "manual_interpretation" },
        { AnnotationSourceType::ModelAssisted, "model_assisted" },
        { AnnotationSourceType::Weak, "weak" },
        { AnnotationSourceType::Pseudo, "pseudo" },
        { AnnotationSourceType::ExternalDataset, "external_dataset" },
    } );
}

const Vocabulary<AnnotationReviewStatus> &reviewStatusVocabulary()
{
    return immortalVocabulary<AnnotationReviewStatus>( {
        { AnnotationReviewStatus::Pending, "pending" },
        { AnnotationReviewStatus::Approved, "approved" },
        { AnnotationReviewStatus::Rejected, "rejected" },
    } );
}

const Vocabulary<BorderPolicy> &borderPolicyVocabulary()
{
    return immortalVocabulary<BorderPolicy>( {
        { BorderPolicy::Drop, "drop" },
        { BorderPolicy::Clip, "clip" },
        { BorderPolicy::Pad, "pad" },
        { BorderPolicy::Reflect, "reflect" },
        { BorderPolicy::Constant, "constant" },
    } );
}

const Vocabulary<NoDataMode> &noDataModeVocabulary()
{
    return immortalVocabulary<NoDataMode>( {
        { NoDataMode::Drop, "drop" },
        { NoDataMode::KeepWithFlag, "keep_with_flag" },
        { NoDataMode::MinValidFraction, "min_valid_fraction" },
        { NoDataMode::MaxNoDataFraction, "max_nodata_fraction" },
    } );
}

const Vocabulary<SplitMethod> &splitMethodVocabulary()
{
    return immortalVocabulary<SplitMethod>( {
        { SplitMethod::Random, "random" },
        { SplitMethod::Stratified, "stratified" },
        { SplitMethod::Grouped, "grouped" },
        { SplitMethod::SpatialBlock, "spatial_block" },
        { SplitMethod::SpatialBuffer, "spatial_buffer" },
        { SplitMethod::Temporal, "temporal" },
        { SplitMethod::LeaveOneRegionOut, "leave_one_region_out" },
        { SplitMethod::LeaveOneSceneOut, "leave_one_scene_out" },
        { SplitMethod::LeaveOneYearOut, "leave_one_year_out" },
        { SplitMethod::KFold, "k_fold" },
        { SplitMethod::SpatialKFold, "spatial_k_fold" },
        { SplitMethod::GroupKFold, "group_k_fold" },
        { SplitMethod::SpatioTemporalBlock, "spatiotemporal_block" },
    } );
}

const Vocabulary<SplitRole> &splitRoleVocabulary()
{
    return immortalVocabulary<SplitRole>( {
        { SplitRole::Train, "train" },
        { SplitRole::Validation, "validation" },
        { SplitRole::Test, "test" },
        { SplitRole::Unassigned, "unassigned" },
    } );
}

const Vocabulary<DeterminismGrade> &determinismVocabulary()
{
    return immortalVocabulary<DeterminismGrade>( {
        { DeterminismGrade::Strict, "strict" },
        { DeterminismGrade::BestEffort, "best_effort" },
        { DeterminismGrade::NonDeterministic, "non_deterministic" },
    } );
}

const Vocabulary<LeakageKind> &leakageKindVocabulary()
{
    return immortalVocabulary<LeakageKind>( {
        { LeakageKind::ExactDuplicate, "exact_duplicate" },
        { LeakageKind::OverlappingPatch, "overlapping_patch" },
        { LeakageKind::SameParentPolygon, "same_parent_polygon" },
        { LeakageKind::SameSourceObject, "same_source_object" },
        { LeakageKind::SameSourceScene, "same_source_scene" },
        { LeakageKind::DistanceBelowThreshold, "distance_below_threshold" },
        { LeakageKind::BufferOverlap, "buffer_overlap" },
        { LeakageKind::AugmentationParentLeakage, "augmentation_parent_leakage" },
        { LeakageKind::PseudoLabelParentLeakage, "pseudo_label_parent_leakage" },
        { LeakageKind::TemporalFutureLeakage, "temporal_future_leakage" },
        { LeakageKind::SameEventCrossing, "same_event_crossing" },
        { LeakageKind::SameTemporalGroupCrossing, "same_temporal_group_crossing" },
        { LeakageKind::PrePostPairLeakage, "pre_post_pair_leakage" },
    } );
}

const Vocabulary<RunStatus> &runStatusVocabulary()
{
    return immortalVocabulary<RunStatus>( {
        { RunStatus::Created, "created" },
        { RunStatus::Running, "running" },
        { RunStatus::Interrupted, "interrupted" },
        { RunStatus::Cancelling, "cancelling" },
        { RunStatus::Cancelled, "cancelled" },
        { RunStatus::Failed, "failed" },
        { RunStatus::Completed, "completed" },
    } );
}

const Vocabulary<DatasetRole> &datasetRoleVocabulary()
{
    return immortalVocabulary<DatasetRole>( {
        { DatasetRole::Unspecified, "unspecified" },
        { DatasetRole::Source, "source" },
        { DatasetRole::Derived, "derived" },
        { DatasetRole::Training, "training" },
        { DatasetRole::Benchmark, "benchmark" },
        { DatasetRole::Evaluation, "evaluation" },
    } );
}

const Vocabulary<AuditVerdict> &auditVerdictVocabulary()
{
    return immortalVocabulary<AuditVerdict>( {
        { AuditVerdict::Pass, "pass" },
        { AuditVerdict::Warn, "warn" },
        { AuditVerdict::Fail, "fail" },
        { AuditVerdict::Unknown, "unknown" },
    } );
}

const Vocabulary<BenchmarkTaskFamily> &benchmarkTaskFamilyVocabulary()
{
    return immortalVocabulary<BenchmarkTaskFamily>( {
        { BenchmarkTaskFamily::Classification, "classification" },
        { BenchmarkTaskFamily::Segmentation, "segmentation" },
        { BenchmarkTaskFamily::ChangeDetection, "change_detection" },
        { BenchmarkTaskFamily::ObjectDetection, "object_detection" },
        { BenchmarkTaskFamily::Regression, "regression" },
        { BenchmarkTaskFamily::TemporalPrediction, "temporal_prediction" },
        { BenchmarkTaskFamily::SpectralMatching, "spectral_matching" },
    } );
}

const Vocabulary<ReproductionLevel> &reproductionLevelVocabulary()
{
    return immortalVocabulary<ReproductionLevel>( {
        { ReproductionLevel::Exact, "exact" },
        { ReproductionLevel::Compatible, "compatible" },
        { ReproductionLevel::BestEffort, "best_effort" },
        { ReproductionLevel::Impossible, "impossible" },
    } );
}

} // namespace

QString datasetVersionStatusToString( DatasetVersionStatus status )
{
    return versionStatusVocabulary().toString( status );
}

std::optional<DatasetVersionStatus> datasetVersionStatusFromString( const QString &text )
{
    return versionStatusVocabulary().fromString( text );
}

QString datasetQualityLevelToString( DatasetQualityLevel level )
{
    return qualityLevelVocabulary().toString( level );
}

std::optional<DatasetQualityLevel> datasetQualityLevelFromString( const QString &text )
{
    return qualityLevelVocabulary().fromString( text );
}

QString sampleKindToString( SampleKind kind )
{
    return sampleKindVocabulary().toString( kind );
}

std::optional<SampleKind> sampleKindFromString( const QString &text )
{
    return sampleKindVocabulary().fromString( text );
}

QString annotationSourceTypeToString( AnnotationSourceType type )
{
    return annotationSourceVocabulary().toString( type );
}

std::optional<AnnotationSourceType> annotationSourceTypeFromString( const QString &text )
{
    return annotationSourceVocabulary().fromString( text );
}

QString annotationReviewStatusToString( AnnotationReviewStatus status )
{
    return reviewStatusVocabulary().toString( status );
}

std::optional<AnnotationReviewStatus> annotationReviewStatusFromString( const QString &text )
{
    return reviewStatusVocabulary().fromString( text );
}

QString borderPolicyToString( BorderPolicy policy )
{
    return borderPolicyVocabulary().toString( policy );
}

std::optional<BorderPolicy> borderPolicyFromString( const QString &text )
{
    return borderPolicyVocabulary().fromString( text );
}

QString noDataModeToString( NoDataMode mode )
{
    return noDataModeVocabulary().toString( mode );
}

std::optional<NoDataMode> noDataModeFromString( const QString &text )
{
    return noDataModeVocabulary().fromString( text );
}

QString splitMethodToString( SplitMethod method )
{
    return splitMethodVocabulary().toString( method );
}

std::optional<SplitMethod> splitMethodFromString( const QString &text )
{
    return splitMethodVocabulary().fromString( text );
}

QString splitRoleToString( SplitRole role )
{
    return splitRoleVocabulary().toString( role );
}

std::optional<SplitRole> splitRoleFromString( const QString &text )
{
    return splitRoleVocabulary().fromString( text );
}

QString determinismGradeToString( DeterminismGrade grade )
{
    return determinismVocabulary().toString( grade );
}

std::optional<DeterminismGrade> determinismGradeFromString( const QString &text )
{
    return determinismVocabulary().fromString( text );
}

QString leakageKindToString( LeakageKind kind )
{
    return leakageKindVocabulary().toString( kind );
}

std::optional<LeakageKind> leakageKindFromString( const QString &text )
{
    return leakageKindVocabulary().fromString( text );
}

QString runStatusToString( RunStatus status )
{
    return runStatusVocabulary().toString( status );
}

std::optional<RunStatus> runStatusFromString( const QString &text )
{
    return runStatusVocabulary().fromString( text );
}

QString reproductionLevelToString( ReproductionLevel level )
{
    return reproductionLevelVocabulary().toString( level );
}

std::optional<ReproductionLevel> reproductionLevelFromString( const QString &text )
{
    return reproductionLevelVocabulary().fromString( text );
}

QString datasetRoleToString( DatasetRole role )
{
    return datasetRoleVocabulary().toString( role );
}

std::optional<DatasetRole> datasetRoleFromString( const QString &text )
{
    return datasetRoleVocabulary().fromString( text );
}

QString auditVerdictToString( AuditVerdict verdict )
{
    return auditVerdictVocabulary().toString( verdict );
}

std::optional<AuditVerdict> auditVerdictFromString( const QString &text )
{
    return auditVerdictVocabulary().fromString( text );
}

QString benchmarkTaskFamilyToString( BenchmarkTaskFamily family )
{
    return benchmarkTaskFamilyVocabulary().toString( family );
}

std::optional<BenchmarkTaskFamily> benchmarkTaskFamilyFromString( const QString &text )
{
    return benchmarkTaskFamilyVocabulary().fromString( text );
}

} // namespace sicnu::dataset
