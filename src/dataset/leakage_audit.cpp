// leakage_audit.cpp — leakage check implementations.
#include "leakage_audit.h"

#include <QHash>
#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <functional>

namespace sicnu::dataset
{

namespace
{

constexpr const char *kAllChecks[] = {
    "exact_duplicate",         "overlapping_patch",       "same_parent_polygon",
    "same_source_object",      "same_source_scene",       "distance_below_threshold",
    "buffer_overlap",          "augmentation_parent_leakage",
    "pseudo_label_parent_leakage", "temporal_future_leakage",
    "same_event_crossing",     "same_temporal_group_crossing", "pre_post_pair_leakage",
};

bool isKnownLeakageCheck( const QString &name )
{
    for ( const char *candidate : kAllChecks )
    {
        if ( name == QLatin1String( candidate ) )
            return true;
    }
    return false;
}

bool checkEnabled( const LeakageAuditConfig &config, const QString &name,
                   const QStringList &audited )
{
    if ( !config.checks.isEmpty() )
        return config.checks.contains( name );
    return audited.contains( name );
}

/// Grid bucketing for spatial pair checks: bucket index along one axis for
/// the caller-chosen reach-consistent cell size. Checked (R24-B): the
/// `qint64(floor(...))` cast is undefined behavior for quotients outside
/// the integer range — an extreme-but-parseable WKT coordinate (1e19)
/// wrapped to INT64_MIN on x64, so extreme samples collapsed into one
/// garbage bucket and the spatial pair checks silently NEVER compared them
/// ("clean" with the check listed as run). Same guard as split.cpp's
/// blockIndexValid (#875): the caller must exclude and count what cannot
/// be bucketed.
constexpr double kMaxBucketIndex = 4611686018427387904.0; // 2^62

/// Hard cap on pairwise findings from the hash-keyed checks. A shared key
/// over n samples is n*(n-1)/2 findings; past this the audit refuses instead
/// of returning a truncated report that can still read as clean.
constexpr int kMaxLeakagePairFindings = 10000;

/// Hard cap on pair COMPARISONS in the quadratic temporal/spatial scans.
/// The findings cap alone bounds the report, not the work: a group whose
/// pairs mostly fail the role/evidence gates still costs n² comparisons and
/// can stall the audit on a dense bucket. Past this the audit refuses
/// (fail-closed) instead of silently scanning a subset.
constexpr qint64 kMaxLeakagePairComparisons = 20'000'000;

bool bucketOf( double x, double cell, qint64 &bucket )
{
    const double quotient = x / cell;
    if ( !std::isfinite( quotient ) || std::fabs( quotient ) >= kMaxBucketIndex )
        return false;
    bucket = qint64( std::floor( quotient ) );
    return true;
}

void addFinding( LeakageReport &report, LeakageKind kind, const AuditSample &a,
                 const AuditSample &b, const QJsonObject &evidence, bool foldBased )
{
    LeakageFinding finding;
    finding.kind = kind;
    // Findings are data-integrity errors; the reporter may downgrade via
    // evidence inspection later. Severity here: pseudo-label and temporal
    // future leakage are errors; overlap/distance are warnings when the
    // pair still shares a class (evidence carries classCode).
    finding.severity = DiagnosticSeverity::Error;
    if ( kind == LeakageKind::OverlappingPatch || kind == LeakageKind::DistanceBelowThreshold ||
         kind == LeakageKind::BufferOverlap || kind == LeakageKind::SameSourceScene )
    {
        finding.severity = a.input.classCode == b.input.classCode
                               ? DiagnosticSeverity::Error
                               : DiagnosticSeverity::Warning;
    }
    finding.sampleA = a.input.sampleId < b.input.sampleId ? a.input.sampleId : b.input.sampleId;
    finding.sampleB = a.input.sampleId < b.input.sampleId ? b.input.sampleId : a.input.sampleId;
    // The evidence must follow the ID-SORTED pair, not the enumeration
    // order: bucket scans can hand the same unordered pair in either
    // argument order, and role_a/role_b (or fold_a/fold_b) attached to the
    // wrong side would make the report bytes depend on container iteration
    // order even though the findings sequence is sorted below.
    const bool aIsFirst = a.input.sampleId <= b.input.sampleId;
    const AuditSample &first = aIsFirst ? a : b;
    const AuditSample &second = aIsFirst ? b : a;
    QJsonObject proof = evidence;
    if ( foldBased )
    {
        proof.insert( QStringLiteral( "fold_a" ), first.fold );
        proof.insert( QStringLiteral( "fold_b" ), second.fold );
    }
    else
    {
        proof.insert( QStringLiteral( "role_a" ), splitRoleToString( first.role ) );
        proof.insert( QStringLiteral( "role_b" ), splitRoleToString( second.role ) );
    }
    finding.evidence = proof;
    report.findings().append( finding );
}

} // namespace

QJsonObject LeakageAuditConfig::toJson() const
{
    QJsonObject json;
    if ( !checks.isEmpty() )
        json.insert( QStringLiteral( "checks" ), QJsonArray::fromStringList( checks ) );
    if ( distanceThreshold != 0.0 )
        json.insert( QStringLiteral( "distance_threshold" ), distanceThreshold );
    if ( overlapFractionThreshold != 0.0 )
        json.insert( QStringLiteral( "overlap_fraction_threshold" ), overlapFractionThreshold );
    if ( bufferDistance != 0.0 )
        json.insert( QStringLiteral( "buffer_distance" ), bufferDistance );
    json.insert( QStringLiteral( "cross_split_only" ), crossSplitOnly );
    return json;
}

sicnu::data::Result<LeakageAuditConfig> LeakageAuditConfig::fromJson( const QJsonObject &json )
{
    using Result = sicnu::data::Result<LeakageAuditConfig>;
    LeakageAuditConfig config;
    config.checks = json.value( QStringLiteral( "checks" ) ).toVariant().toStringList();
    for ( const QString &name : config.checks )
    {
        if ( !leakageKindFromString( name ).has_value() )
        {
            return Result::failure( Diagnostic{
                QStringLiteral( "dataset.leakage_unknown_check" ),
                QStringLiteral( "unknown leakage check '%1'" ).arg( name ),
                DiagnosticSeverity::Error } );
        }
    }
    config.distanceThreshold = json.value( QStringLiteral( "distance_threshold" ) ).toDouble();
    config.overlapFractionThreshold =
        json.value( QStringLiteral( "overlap_fraction_threshold" ) ).toDouble();
    config.bufferDistance = json.value( QStringLiteral( "buffer_distance" ) ).toDouble();
    config.crossSplitOnly = json.value( QStringLiteral( "cross_split_only" ) ).toBool( true );
    return Result::success( config );
}

QJsonObject LeakageFinding::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "kind" ), leakageKindToString( kind ) );
    json.insert( QStringLiteral( "severity" ),
                 severity == DiagnosticSeverity::Error
                     ? QStringLiteral( "error" )
                     : ( severity == DiagnosticSeverity::Warning ? QStringLiteral( "warning" )
                                                                 : QStringLiteral( "info" ) ) );
    json.insert( QStringLiteral( "sample_a" ), sampleA );
    json.insert( QStringLiteral( "sample_b" ), sampleB );
    json.insert( QStringLiteral( "evidence" ), evidence );
    return json;
}

sicnu::data::Result<LeakageFinding> LeakageFinding::fromJson( const QJsonObject &json )
{
    using Result = sicnu::data::Result<LeakageFinding>;
    LeakageFinding finding;
    const auto kind = leakageKindFromString( json.value( QStringLiteral( "kind" ) ).toString() );
    if ( !kind )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.leakage_corrupt" ),
                                            QStringLiteral( "finding kind unknown" ),
                                            DiagnosticSeverity::Error } );
    finding.kind = *kind;
    const QString severity = json.value( QStringLiteral( "severity" ) ).toString();
    finding.severity = severity == QStringLiteral( "warning" )
                           ? DiagnosticSeverity::Warning
                           : ( severity == QStringLiteral( "info" ) ? DiagnosticSeverity::Info
                                                                    : DiagnosticSeverity::Error );
    finding.sampleA = json.value( QStringLiteral( "sample_a" ) ).toString();
    finding.sampleB = json.value( QStringLiteral( "sample_b" ) ).toString();
    finding.evidence = json.value( QStringLiteral( "evidence" ) ).toObject();
    if ( finding.sampleA.isEmpty() || finding.sampleB.isEmpty() )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.leakage_corrupt" ),
                                            QStringLiteral( "finding without sample refs" ),
                                            DiagnosticSeverity::Error } );
    return Result::success( finding );
}

QJsonObject LeakageReport::summary() const
{
    QJsonObject summary;
    summary.insert( QStringLiteral( "clean" ), isClean() );
    summary.insert( QStringLiteral( "finding_count" ), qint64( m_findings.size() ) );
    summary.insert( QStringLiteral( "audited_checks" ),
                    QJsonArray::fromStringList( m_auditedChecks ) );
    if ( m_sampleCount > 0 && m_digestUnknownCount >= 0 )
        summary.insert( QStringLiteral( "digest_unknown_count" ), m_digestUnknownCount );
    if ( m_unbucketedCount > 0 )
        summary.insert( QStringLiteral( "unbucketed_count" ), m_unbucketedCount );
    QJsonObject byKind;
    QJsonObject bySeverity;
    for ( const LeakageFinding &finding : m_findings )
    {
        const QString kind = leakageKindToString( finding.kind );
        byKind.insert( kind, byKind.value( kind ).toInteger() + 1 );
        const QString severity =
            finding.severity == DiagnosticSeverity::Error
                ? QStringLiteral( "error" )
                : ( finding.severity == DiagnosticSeverity::Warning
                        ? QStringLiteral( "warning" )
                        : QStringLiteral( "info" ) );
        bySeverity.insert( severity, bySeverity.value( severity ).toInteger() + 1 );
    }
    summary.insert( QStringLiteral( "by_kind" ), byKind );
    summary.insert( QStringLiteral( "by_severity" ), bySeverity );
    return summary;
}

QJsonObject LeakageReport::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), kLeakageReportSerializationVersion );
    json.insert( QStringLiteral( "dataset_version_id" ), m_datasetVersionId );
    json.insert( QStringLiteral( "split_manifest_id" ), m_splitManifestId );
    json.insert( QStringLiteral( "audited_checks" ),
                QJsonArray::fromStringList( m_auditedChecks ) );
    QJsonArray findingArray;
    for ( const LeakageFinding &finding : m_findings )
        findingArray.append( finding.toJson() );
    json.insert( QStringLiteral( "findings" ), findingArray );
    json.insert( QStringLiteral( "summary" ), summary() );
    json.insert( QStringLiteral( "sample_count" ), m_sampleCount );
    if ( m_digestUnknownCount >= 0 )
        json.insert( QStringLiteral( "digest_unknown_count" ), m_digestUnknownCount );
    if ( m_unbucketedCount >= 0 )
        json.insert( QStringLiteral( "unbucketed_count" ), m_unbucketedCount );
    return json;
}

sicnu::data::Result<LeakageReport> LeakageReport::fromJson( const QJsonObject &json )
{
    using Result = sicnu::data::Result<LeakageReport>;
    const qint64 schemaVersion = json.value( QStringLiteral( "schema_version" ) ).toInteger();
    if ( schemaVersion != kLeakageReportSerializationVersion )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.leakage_version" ),
            QStringLiteral( "leakage report version %1 not supported (expected %2)" )
                .arg( schemaVersion )
                .arg( kLeakageReportSerializationVersion ),
            DiagnosticSeverity::Error } );
    }
    LeakageReport report;
    report.m_datasetVersionId = json.value( QStringLiteral( "dataset_version_id" ) ).toString();
    report.m_splitManifestId = json.value( QStringLiteral( "split_manifest_id" ) ).toString();
    report.m_auditedChecks =
        json.value( QStringLiteral( "audited_checks" ) ).toVariant().toStringList();
    // EN-25-F09: audited_checks claims which checks produced this report.
    // A hand-built report claiming "bogus" (or any name the auditor cannot
    // emit) used to parse and feed verdictFromLeakageReport — the verdict
    // would rest on checks that never existed. Refuse unknown names.
    for ( const QString &check : report.m_auditedChecks )
    {
        if ( !isKnownLeakageCheck( check ) )
        {
            return Result::failure( Diagnostic{
                QStringLiteral( "dataset.leakage_report_invalid" ),
                QStringLiteral( "leakage report claims unknown audited check '%1'" )
                    .arg( check ),
                DiagnosticSeverity::Error } );
        }
    }
    report.m_sampleCount = json.value( QStringLiteral( "sample_count" ) ).toInteger();
    if ( json.contains( QStringLiteral( "digest_unknown_count" ) ) )
        report.m_digestUnknownCount =
            int( json.value( QStringLiteral( "digest_unknown_count" ) ).toInteger() );
    if ( json.contains( QStringLiteral( "unbucketed_count" ) ) )
        report.m_unbucketedCount =
            int( json.value( QStringLiteral( "unbucketed_count" ) ).toInteger() );
    for ( const auto &value : json.value( QStringLiteral( "findings" ) ).toArray() )
    {
        auto finding = LeakageFinding::fromJson( value.toObject() );
        if ( !finding )
            return Result::failure( finding.diagnostics() );
        report.m_findings.append( finding.value() );
    }
    return Result::success( report );
}

bool LeakageAuditor::crossSplit( const AuditSample &a, const AuditSample &b, bool foldBased )
{
    if ( foldBased )
        return a.fold >= 0 && b.fold >= 0 && a.fold != b.fold;
    return a.role != b.role;
}

sicnu::data::Result<LeakageReport> LeakageAuditor::audit( const QString &datasetVersionId,
                                                          const QString &splitManifestId,
                                                          const QVector<AuditSample> &samples,
                                                          const LeakageAuditConfig &config )
{
    using Result = sicnu::data::Result<LeakageReport>;
    if ( samples.isEmpty() )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.leakage_empty" ),
                                            QStringLiteral( "no samples to audit" ),
                                            DiagnosticSeverity::Error } );

    const bool foldBased = std::any_of( samples.cbegin(), samples.cend(),
                                        []( const AuditSample &sample ) {
                                            return sample.fold >= 0;
                                        } );

    const int count = samples.size();

    LeakageReport report;
    report.setDatasetVersionId( datasetVersionId );
    report.setSplitManifestId( splitManifestId );
    report.setSampleCount( count );
    int digestUnknown = 0;
    for ( const AuditSample &sample : samples )
    {
        if ( sample.contentDigest.isEmpty() )
            ++digestUnknown;
    }
    report.setDigestUnknownCount( digestUnknown );
    // R24-B: samples excluded from the spatial grid because their center
    // quotient cannot be cast (see bucketOf) — quantified like
    // digestUnknown so "clean" never overstates coverage.
    int unbucketedCount = 0;

    // The checks the evidence could support; a named-but-unrunnable check is
    // dropped from auditedChecks (the report never claims it ran).
    QStringList supported;
    for ( const char *name : kAllChecks )
        supported.append( QString::fromLatin1( name ) );
    if ( foldBased )
    {
        // Temporal future leakage is defined against final train/test roles;
        // fold manifests materialize per fold, so this check would need a
        // per-fold audit. It is removed from the supported set even when
        // explicitly configured — running it on Unassigned roles would emit
        // findings of a kind the report does not claim.
        supported.removeAll( QStringLiteral( "temporal_future_leakage" ) );
    }
    // swarm-review DAT-1: a non-positive threshold switches the check off
    // below (distanceCheck/bufferCheck gate on `> 0.0`), so a configured but
    // switched-off check must not stay in the supported set — the default
    // config (both thresholds 0) would otherwise report the checks as audited
    // and clean on evidence that never ran, and verdictFromLeakageReport
    // could hand back Pass. Same drop pattern as the fold case above.
    if ( config.distanceThreshold <= 0.0 )
        supported.removeAll( QStringLiteral( "distance_below_threshold" ) );
    if ( config.bufferDistance <= 0.0 )
        supported.removeAll( QStringLiteral( "buffer_overlap" ) );
    // Evidence gates (swarm-review DAT-2): a check whose entire input
    // surface is absent cannot find anything. Leaving it in the audited set
    // would let an empty scan read as "no leakage" and verdictFromLeakage-
    // Report hand back Pass on evidence that never existed — the same
    // honesty rule as the fold/threshold drops above.
    const auto anySampleWith = [ &samples ]( const std::function<bool( const AuditSample & )> &pred ) {
        return std::any_of( samples.cbegin(), samples.cend(), pred );
    };
    const auto countSamplesWith = [ &samples ]( const std::function<bool( const AuditSample & )> &pred ) {
        return std::count_if( samples.cbegin(), samples.cend(), pred );
    };
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.contentDigest.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "exact_duplicate" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.parentPolygonId.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "same_parent_polygon" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.sourceObjectId.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "same_source_object" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.sceneId.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "same_source_scene" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.eventGroup.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "same_event_crossing" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.input.groupId.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "same_temporal_group_crossing" ) );
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.parentSampleId.isEmpty(); } ) )
    {
        supported.removeAll( QStringLiteral( "augmentation_parent_leakage" ) );
        supported.removeAll( QStringLiteral( "pseudo_label_parent_leakage" ) );
    }
    if ( !anySampleWith( []( const AuditSample &s ) { return !s.pairCounterpartId.isEmpty(); } ) )
        supported.removeAll( QStringLiteral( "pre_post_pair_leakage" ) );
    // Pair checks need at least two usable endpoints; temporal_future needs
    // two samples carrying both a time and a group.
    if ( countSamplesWith( []( const AuditSample &s ) { return s.input.validBounds; } ) < 2 )
    {
        supported.removeAll( QStringLiteral( "distance_below_threshold" ) );
        supported.removeAll( QStringLiteral( "buffer_overlap" ) );
        supported.removeAll( QStringLiteral( "overlapping_patch" ) );
    }
    if ( countSamplesWith( []( const AuditSample &s ) {
             return s.input.validBounds && s.windowWidth > 0.0 && s.windowHeight > 0.0;
         } ) < 2 )
    {
        supported.removeAll( QStringLiteral( "overlapping_patch" ) );
    }
    if ( countSamplesWith( []( const AuditSample &s ) {
             return s.input.timeMs > 0 && !s.input.groupId.isEmpty();
         } ) < 2 )
    {
        supported.removeAll( QStringLiteral( "temporal_future_leakage" ) );
    }
    // The audited set is the INTERSECTION of the evidence-supported checks
    // and the requested ones; a named-but-unsupported check is dropped from
    // the claims (and therefore from execution) rather than run on invalid
    // preconditions.
    QStringList audited;
    for ( const QString &name : supported )
    {
        if ( config.checks.isEmpty() || config.checks.contains( name ) )
            audited.append( name );
    }
    report.setAuditedChecks( audited );
    const auto enabled = [ &audited ]( const QString &name ) {
        return audited.contains( name );
    };


    // Pairwise hash checks below are quadratic in a shared key. Crossing the
    // cap fails the audit (typed error) — a prefix of the findings must not
    // come back as a successful, possibly clean, report.
    bool pairCapExceeded = false;
    auto addBoundedFinding = [&]( LeakageKind kind, const AuditSample &left,
                                  const AuditSample &right, const QJsonObject &evidence ) -> bool {
        if ( report.findings().size() >= kMaxLeakagePairFindings )
        {
            pairCapExceeded = true;
            return false;
        }
        addFinding( report, kind, left, right, evidence, foldBased );
        return true;
    };
    // Work budget for the quadratic sections (temporal groups and spatial
    // bucket unions). Findings-based bounding alone does not stop an n² scan
    // whose pairs are all gated out (F-S-dataset-03-02, #2165).
    qint64 pairComparisons = 0;
    bool pairScanExceeded = false;
    const auto consumePairBudget = [&]() -> bool {
        if ( pairScanExceeded )
            return false;
        if ( ++pairComparisons > kMaxLeakagePairComparisons )
        {
            pairScanExceeded = true;
            return false;
        }
        return true;
    };
    const auto pairScanFailure = [&]( bool findingsCap ) {
        return Result::failure( Diagnostic{
            findingsCap ? QStringLiteral( "dataset.leakage_pair_cap" )
                        : QStringLiteral( "dataset.leakage_pair_scan_cap" ),
            findingsCap
                ? QStringLiteral( "pairwise leakage findings exceeded the hard cap of %1; "
                                  "audit refused instead of returning a truncated report" )
                      .arg( kMaxLeakagePairFindings )
                : QStringLiteral( "pairwise leakage scan exceeded the hard cap of %1 comparisons; "
                                  "audit refused instead of scanning a subset" )
                      .arg( kMaxLeakagePairComparisons ),
            DiagnosticSeverity::Error } );
    };

    // EN-25-F04 (review correction): under crossSplitOnly a same-side pair is
    // never a finding, so it is not enumerated at all — the work budget counts
    // EXAMINED pairs, and a legitimately single-side group (every patch of a
    // scene in Train) costs O(n) instead of refusing the audit at n²/2 skips.
    // Every cross-side pair is emitted once, normalised to (lower, higher)
    // group position like the full scan. Without crossSplitOnly every pair is
    // examined.
    const auto forEachPair = [&]( const QVector<int> &indices,
                                  const std::function<bool( int, int )> &examine ) {
        if ( !config.crossSplitOnly )
        {
            for ( int a = 0; a < indices.size(); ++a )
                for ( int b = a + 1; b < indices.size(); ++b )
                    if ( !examine( a, b ) )
                        return;
            return;
        }
        QHash<int, QVector<int>> bySide;
        QVector<int> sideOfPosition( indices.size() );
        for ( int a = 0; a < indices.size(); ++a )
        {
            const AuditSample &sample = samples.at( indices.at( a ) );
            const int side = foldBased ? sample.fold : static_cast<int>( sample.role );
            // A fold-based sample without a fold never crosses (crossSplit).
            sideOfPosition[a] = ( foldBased && sample.fold < 0 ) ? -1 : side;
            if ( sideOfPosition[a] >= 0 )
                bySide[side].append( a );
        }
        QList<int> sides = bySide.keys();
        std::sort( sides.begin(), sides.end() );
        for ( int a = 0; a < indices.size(); ++a )
        {
            const int sideA = sideOfPosition.at( a );
            if ( sideA < 0 )
                continue;
            for ( const int side : sides )
            {
                if ( side == sideA )
                    continue;
                const QVector<int> &others = bySide.constFind( side ).value();
                const auto first = std::lower_bound( others.cbegin(), others.cend(), a );
                for ( auto it = first; it != others.cend(); ++it )
                    if ( !examine( std::min( a, *it ), std::max( a, *it ) ) )
                        return;
            }
        }
    };

    // --- exact duplicates (hash map) ---------------------------------------
    if ( enabled( QStringLiteral( "exact_duplicate" ) ) )
    {
        QHash<QString, QVector<int>> byDigest;
        for ( int i = 0; i < count; ++i )
        {
            if ( !samples.at( i ).contentDigest.isEmpty() )
                byDigest[samples.at( i ).contentDigest].append( i );
        }
        for ( auto it = byDigest.constBegin(); it != byDigest.constEnd() && !pairCapExceeded && !pairScanExceeded; ++it )
        {
            const QVector<int> &indices = it.value();
            // Every examined pair consumes the work budget: the hash checks
            // are the quadratic twins of the temporal/spatial scans
            // (F-S-dataset-03-02).
            forEachPair( indices, [&]( int a, int b ) {
                if ( !consumePairBudget() )
                    return false;
                QJsonObject evidence;
                evidence.insert( QStringLiteral( "digest" ), it.key() );
                return addBoundedFinding( LeakageKind::ExactDuplicate,
                                          samples.at( indices.at( a ) ),
                                          samples.at( indices.at( b ) ), evidence );
            } );
        }
    }

    // --- hash-keyed parent/group collisions ---------------------------------
    auto hashKeyedCheck = [&]( LeakageKind kind,
                               const std::function<QString( const AuditSample & )> &keyFn ) {
        if ( pairCapExceeded || pairScanExceeded )
            return;
        QHash<QString, QVector<int>> byKey;
        for ( int i = 0; i < count; ++i )
        {
            const QString key = keyFn( samples.at( i ) );
            if ( !key.isEmpty() )
                byKey[key].append( i );
        }
        for ( auto it = byKey.constBegin(); it != byKey.constEnd() && !pairCapExceeded && !pairScanExceeded; ++it )
        {
            const QVector<int> &indices = it.value();
            forEachPair( indices, [&]( int a, int b ) {
                if ( !consumePairBudget() )
                    return false;
                QJsonObject evidence;
                evidence.insert( QStringLiteral( "key" ), it.key() );
                return addBoundedFinding( kind,
                                          samples.at( indices.at( a ) ),
                                          samples.at( indices.at( b ) ), evidence );
            } );
        }
    };

    if ( enabled( QStringLiteral( "same_parent_polygon" ) ) )
        hashKeyedCheck( LeakageKind::SameParentPolygon,
                        []( const AuditSample &s ) { return s.parentPolygonId; } );
    if ( enabled( QStringLiteral( "same_source_object" ) ) )
        hashKeyedCheck( LeakageKind::SameSourceObject,
                        []( const AuditSample &s ) { return s.sourceObjectId; } );
    if ( enabled( QStringLiteral( "same_source_scene" ) ) )
        hashKeyedCheck( LeakageKind::SameSourceScene,
                        []( const AuditSample &s ) { return s.sceneId; } );
    if ( enabled( QStringLiteral( "same_event_crossing" ) ) )
        hashKeyedCheck( LeakageKind::SameEventCrossing,
                        []( const AuditSample &s ) { return s.eventGroup; } );
    if ( enabled( QStringLiteral( "same_temporal_group_crossing" ) ) )
        hashKeyedCheck( LeakageKind::SameTemporalGroupCrossing,
                        []( const AuditSample &s ) { return s.input.groupId; } );

    if ( pairCapExceeded )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.leakage_pair_cap" ),
            QStringLiteral( "pairwise leakage findings exceeded the hard cap of %1; "
                            "audit refused instead of returning a truncated report" )
                .arg( kMaxLeakagePairFindings ),
            DiagnosticSeverity::Error } );
    }
    if ( pairScanExceeded )
        return pairScanFailure( false );

    // --- parent-sample leakage (augmentation / pseudo) -----------------------
    auto parentLeakCheck = [&]( const QString &check, LeakageKind kind, bool pseudoOnly ) {
        // Parent must participate in the same audit set for the edge to be
        // observable; otherwise the parent reference is dangling (reported
        // by lineage, not leakage).
        QHash<QString, int> byId;
        for ( int i = 0; i < count; ++i )
            byId.insert( samples.at( i ).input.sampleId, i );
        for ( int i = 0; i < count; ++i )
        {
            const AuditSample &sample = samples.at( i );
            if ( pseudoOnly && !sample.pseudoDerived )
                continue;
            if ( sample.parentSampleId.isEmpty() )
                continue;
            const auto parentIt = byId.constFind( sample.parentSampleId );
            if ( parentIt == byId.constEnd() )
                continue;
            const AuditSample &parent = samples.at( *parentIt );
            if ( config.crossSplitOnly && !crossSplit( sample, parent, foldBased ) )
                continue;
            QJsonObject evidence;
            evidence.insert( QStringLiteral( "parent_sample" ), parent.input.sampleId );
            addFinding( report, kind, sample, parent, evidence, foldBased );
        }
    };
    if ( enabled( QStringLiteral( "augmentation_parent_leakage" ) ) )
        parentLeakCheck( QStringLiteral( "augmentation_parent_leakage" ),
                         LeakageKind::AugmentationParentLeakage, false );
    if ( enabled( QStringLiteral( "pseudo_label_parent_leakage" ) ) )
        parentLeakCheck( QStringLiteral( "pseudo_label_parent_leakage" ),
                         LeakageKind::PseudoLabelParentLeakage, true );

    // --- pre/post pair leakage -------------------------------------------------
    if ( enabled( QStringLiteral( "pre_post_pair_leakage" ) ) )
    {
        QHash<QString, int> byId;
        for ( int i = 0; i < count; ++i )
            byId.insert( samples.at( i ).input.sampleId, i );
        for ( int i = 0; i < count; ++i )
        {
            const AuditSample &sample = samples.at( i );
            if ( sample.pairCounterpartId.isEmpty() )
                continue;
            const auto otherIt = byId.constFind( sample.pairCounterpartId );
            if ( otherIt == byId.constEnd() )
                continue;
            const AuditSample &other = samples.at( *otherIt );
            // Each unordered pair once: both endpoints carry the counterpart
            // id, and emitting from both sides duplicated the finding (the
            // kind count read as two contacts where one existed).
            //
            // Dedup only genuinely SYMMETRIC pairs (both endpoints link
            // back): emit once, anchored on the lower id. A one-sided
            // reference — the counterpart does not link back, e.g.
            // asymmetric import data — still reports from its linking side;
            // suppressing it would convert the old double-emission into a
            // silent audit gap, the wrong failure direction.
            if ( other.pairCounterpartId == sample.input.sampleId &&
                 !( sample.input.sampleId < other.input.sampleId ) )
                continue;
            if ( config.crossSplitOnly && !crossSplit( sample, other, foldBased ) )
                continue;
            QJsonObject evidence;
            evidence.insert( QStringLiteral( "counterpart" ), other.input.sampleId );
            addFinding( report, LeakageKind::PrePostPairLeakage, sample, other, evidence,
                        foldBased );
        }
    }

    // --- temporal future leakage -------------------------------------------------
    if ( enabled( QStringLiteral( "temporal_future_leakage" ) ) )
    {
        // Same (non-empty) group where a TRAIN sample is observed at/after
        // a TEST sample: the model would train on the future of a
        // test-series. Only Train-vs-Test pairs count; fold manifests are
        // excluded upstream (the check is removed from the supported list).
        QHash<QString, QVector<int>> byGroup;
        for ( int i = 0; i < count; ++i )
        {
            if ( samples.at( i ).input.timeMs > 0 && !samples.at( i ).input.groupId.isEmpty() )
                byGroup[samples.at( i ).input.groupId].append( i );
        }
        for ( auto it = byGroup.constBegin(); it != byGroup.constEnd(); ++it )
        {
            const QVector<int> &indices = it.value();
            for ( int a = 0; a < indices.size(); ++a )
            {
                if ( pairScanExceeded || pairCapExceeded )
                    break;
                for ( int b = a + 1; b < indices.size(); ++b )
                {
                    if ( !consumePairBudget() )
                        break;
                    const AuditSample &left = samples.at( indices.at( a ) );
                    const AuditSample &right = samples.at( indices.at( b ) );
                    // Strictly Train-vs-Test: Validation pairs carry no
                    // future-leakage semantics.
                    const bool leftTrain = left.role == SplitRole::Train;
                    const bool rightTrain = right.role == SplitRole::Train;
                    if ( !( ( leftTrain && right.role == SplitRole::Test ) ||
                            ( rightTrain && left.role == SplitRole::Test ) ) )
                        continue;
                    const AuditSample &trainSample = leftTrain ? left : right;
                    const AuditSample &testSample = leftTrain ? right : left;
                    if ( trainSample.input.timeMs < testSample.input.timeMs )
                        continue;
                    QJsonObject evidence;
                    evidence.insert( QStringLiteral( "train_time_ms" ),
                                     trainSample.input.timeMs );
                    evidence.insert( QStringLiteral( "test_time_ms" ), testSample.input.timeMs );
                    if ( !addBoundedFinding( LeakageKind::TemporalFutureLeakage, left, right,
                                             evidence ) )
                        break;
                }
            }
        }
        if ( pairScanExceeded || pairCapExceeded )
            return pairScanFailure( pairCapExceeded );
    }

    // --- spatial pair checks (bucketed) --------------------------------------
    const bool overlapCheck =
        enabled( QStringLiteral( "overlapping_patch" ) );
    const bool distanceCheck =
        config.distanceThreshold > 0.0 &&
        enabled( QStringLiteral( "distance_below_threshold" ) );
    const bool bufferCheck =
        config.bufferDistance > 0.0 &&
        enabled( QStringLiteral( "buffer_overlap" ) );
    if ( overlapCheck || distanceCheck || bufferCheck )
    {
        // 2-D grid with a 3x3 neighborhood whose reach is consistent with
        // the widest check (#1046). Two windows overlap on an axis only when
        // |cA − cB| < hA + hB (sum of half-extents), so the cell must span
        // the full largest extent per axis — half of it lets neighboring
        // centers land 2 buckets apart and the ±1 neighborhood never
        // compares them. The half-extents are taken from the SAME ground
        // bounds the overlap predicate intersects (windowWidth/windowHeight
        // are pixel counts — sizing ground-unit cells from them silently
        // misses again whenever GSD ≠ 1). With cell ≥ the reach of its
        // checks, any pair that could overlap (distance/buffer/patch) lands
        // in cells whose indices differ by at most 1 per axis and the
        // half-space 3×3 scan compares every candidate pair. Per-axis cells
        // keep elongated footprints from over-inflating the opposite axis.
        double maxHalfWidth = 0.0;
        double maxHalfHeight = 0.0;
        for ( const AuditSample &sample : samples )
        {
            if ( !sample.input.validBounds )
                continue;
            maxHalfWidth =
                qMax( maxHalfWidth, ( sample.input.maxX - sample.input.minX ) / 2.0 );
            maxHalfHeight =
                qMax( maxHalfHeight, ( sample.input.maxY - sample.input.minY ) / 2.0 );
        }
        const double radiusCell =
            qMax( 1.0, qMax( config.distanceThreshold, config.bufferDistance ) );
        const double cellX = qMax( radiusCell, overlapCheck ? 2.0 * maxHalfWidth : 1.0 );
        const double cellY = qMax( radiusCell, overlapCheck ? 2.0 * maxHalfHeight : 1.0 );
        // Injective (cellX, cellY) keys (#787): the previous combined key
        // `cy * xSpan + cx` collided for negative cells (e.g. xSpan=10:
        // (9,-1) ≡ (-1,0)), merging unrelated cells — duplicated pair
        // comparisons, duplicate findings and neighbor lookups against
        // reconstructed wrong cells. qMakePair is lossless for negative
        // floors, so scenes straddling the axes hash correctly.
        QHash<QPair<qint64, qint64>, QVector<int>> buckets;
        for ( int i = 0; i < count; ++i )
        {
            const AuditSample &sample = samples.at( i );
            if ( sample.input.validBounds )
            {
                qint64 cx = 0;
                qint64 cy = 0;
                // R24-B: unbucketable centers are EXCLUDED from the grid and
                // counted (below) — casting them anyway is UB and used to
                // collapse extreme samples into one garbage bucket that the
                // pair scan then silently never compared.
                if ( bucketOf( ( sample.input.minX + sample.input.maxX ) / 2.0, cellX, cx )
                     && bucketOf( ( sample.input.minY + sample.input.maxY ) / 2.0, cellY, cy ) )
                {
                    buckets[qMakePair( cx, cy )].append( i );
                }
                else
                {
                    ++unbucketedCount;
                }
            }
        }
        for ( auto it = buckets.constBegin(); it != buckets.constEnd(); ++it )
        {
            if ( pairScanExceeded || pairCapExceeded )
                break;
            const qint64 cx = it.key().first;
            const qint64 cy = it.key().second;
            QVector<int> bucketIndices = it.value();
            const int selfCount = bucketIndices.size();
            // Self-cell + right/lower neighbors.
            for ( qint64 dy = 0; dy <= 1; ++dy )
            {
                for ( qint64 dx = ( dy == 0 ? 0 : -1 ); dx <= 1; ++dx )
                {
                    if ( dx == 0 && dy == 0 )
                        continue;
                    const auto neighbor = buckets.constFind( qMakePair( cx + dx, cy + dy ) );
                    if ( neighbor != buckets.constEnd() )
                        bucketIndices += neighbor.value();
                }
            }
            for ( int a = 0; a < bucketIndices.size(); ++a )
            {
                if ( pairScanExceeded || pairCapExceeded )
                    break;
                for ( int b = a + 1; b < bucketIndices.size(); ++b )
                {
                    if ( !consumePairBudget() )
                        break;
                    // Every unordered pair is compared by the bucket that
                    // owns the lower cell of the two. Pairs made ENTIRELY of
                    // neighbors are seen by several unions (e.g. (1,0)+(1,1)
                    // in both A's NE/E union and (1,0)'s self+N union), which
                    // double-counted findings and inflated by_kind
                    // (F-S-dataset-03-01, #2165). Require at least one end in
                    // the current self cell.
                    if ( a >= selfCount && b >= selfCount )
                        continue;
                    const AuditSample &left = samples.at( bucketIndices.at( a ) );
                    const AuditSample &right = samples.at( bucketIndices.at( b ) );
                    if ( left.input.sampleId == right.input.sampleId )
                        continue; // neighbor scan can repeat the self cell
                    if ( config.crossSplitOnly && !crossSplit( left, right, foldBased ) )
                        continue;
                    const double distance = std::sqrt(
                        std::pow( ( left.input.minX + left.input.maxX ) / 2.0 -
                                      ( right.input.minX + right.input.maxX ) / 2.0,
                                  2 ) +
                        std::pow( ( left.input.minY + left.input.maxY ) / 2.0 -
                                      ( right.input.minY + right.input.maxY ) / 2.0,
                                  2 ) );
                    if ( distanceCheck && distance < config.distanceThreshold )
                    {
                        QJsonObject evidence;
                        evidence.insert( QStringLiteral( "distance" ), distance );
                        if ( !addBoundedFinding( LeakageKind::DistanceBelowThreshold, left, right,
                                                 evidence ) )
                            break;
                    }
                    if ( bufferCheck && distance < config.bufferDistance )
                    {
                        QJsonObject evidence;
                        evidence.insert( QStringLiteral( "buffer_distance" ),
                                         config.bufferDistance );
                        if ( !addBoundedFinding( LeakageKind::BufferOverlap, left, right,
                                                 evidence ) )
                            break;
                    }
                    // Patch overlap needs window evidence on BOTH sides:
                    // left/right follow bucket enumeration order (self cell
                    // first, then right/lower neighbors), so gating on one
                    // side alone makes the same pair's report depend on which
                    // sample happened to land in the earlier bucket.
                    if ( overlapCheck && left.windowWidth > 0.0 && left.windowHeight > 0.0 &&
                         right.windowWidth > 0.0 && right.windowHeight > 0.0 )
                    {
                        // Overlap fraction on the ground bounds relative to
                        // the smaller footprint area.
                        const double intersectionWidth =
                            qMin( left.input.maxX, right.input.maxX ) -
                            qMax( left.input.minX, right.input.minX );
                        const double intersectionHeight =
                            qMin( left.input.maxY, right.input.maxY ) -
                            qMax( left.input.minY, right.input.minY );
                        if ( intersectionWidth > 0.0 && intersectionHeight > 0.0 )
                        {
                            const double areaA =
                                ( left.input.maxX - left.input.minX ) *
                                ( left.input.maxY - left.input.minY );
                            const double areaB =
                                ( right.input.maxX - right.input.minX ) *
                                ( right.input.maxY - right.input.minY );
                            const double intersection =
                                intersectionWidth * intersectionHeight;
                            const double fraction =
                                intersection / qMin( areaA, qMax( areaB, 1e-12 ) );
                            if ( fraction >= qMax( config.overlapFractionThreshold, 0.0 ) )
                            {
                                QJsonObject evidence;
                                evidence.insert( QStringLiteral( "overlap_fraction" ), fraction );
                                if ( !addBoundedFinding( LeakageKind::OverlappingPatch, left,
                                                         right, evidence ) )
                                    break;
                            }
                        }
                    }
                }
            }
        }
        if ( pairScanExceeded || pairCapExceeded )
            return pairScanFailure( pairCapExceeded );
    }

    // Stable order: findings sorted by (sampleA, sampleB, kind) so identical
    // inputs produce identical reports.
    std::sort( report.findings().begin(), report.findings().end(),
               []( const LeakageFinding &a, const LeakageFinding &b ) {
                   if ( a.sampleA != b.sampleA )
                       return a.sampleA < b.sampleA;
                   if ( a.sampleB != b.sampleB )
                       return a.sampleB < b.sampleB;
                   return leakageKindToString( a.kind ) < leakageKindToString( b.kind );
               } );
    // -1 when the spatial grid never ran (R1 review): 0 would read as
    // "grid ran, zero exclusions" — the overstatement this field exists to
    // prevent.
    report.setUnbucketedCount(
        ( overlapCheck || distanceCheck || bufferCheck ) ? unbucketedCount : -1 );
    return Result::success( report );
}

} // namespace sicnu::dataset
