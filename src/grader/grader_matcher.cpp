// grader_matcher.cpp — evidence indexing and per-criterion judgment.
// See grader_matcher.h for the normative judgment semantics and the
// append-only reason vocabulary.
#include "grader/grader_matcher.h"

#include "grader/grader_json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <string_view>

namespace sicnu::grader {

namespace {

/// Band-edge epsilon: pure function of doubles, keeps `0.83 >= 0.85 - 0.02`
/// deterministic across compilers without loosening the teacher's band
/// beyond noise.
constexpr double kBandEps = 1e-12;

/// Declared expectation for a stage key: the stage criterion owning the key
/// wins; a requiredStages entry is the fallback; `nullopt` = any state.
std::optional<std::string> declaredStageExpectation( const std::string &stageKey,
                                                     const GradingRubric &rubric )
{
    for ( const auto &dimension : rubric.dimensions )
        for ( const auto &criterion : dimension.criteria )
            if ( criterion.kind == CriterionKind::Stage && criterion.evidenceKey == stageKey &&
                 !criterion.stage.expectedState.empty() )
                return criterion.stage.expectedState;
    for ( const auto &requirement : rubric.requiredStages )
        if ( requirement.stageKey == stageKey && !requirement.expectedState.empty() )
            return requirement.expectedState;
    return std::nullopt;
}

/// Stage-kind evidence satisfying a stage key's declared expectation.
/// SP-04-F01 (#2313): judgeStage unions a criterion's acceptedAlternatives
/// into its any-of candidates, so the probes that ask the same question —
/// sequencing prerequisites and requiredStages satisfaction — must union
/// them too, or one bundle reads Earned to the criterion and "no stage
/// evidence" to the probes. The declared expectation (requiredStages entry,
/// or any state when none) filters the union exactly as it filtered the
/// primary key before.
std::vector<const GradeEvidenceItem *> satisfyingStageEvidence( const std::string &stageKey,
                                                               const GradingRubric &rubric,
                                                               const EvidenceIndex &index )
{
    std::vector<const GradeEvidenceItem *> satisfying;
    const auto expectation = declaredStageExpectation( stageKey, rubric );
    std::vector<std::string> keys{ stageKey };
    for ( const Dimension &dimension : rubric.dimensions )
        for ( const Criterion &criterion : dimension.criteria )
            // Only Stage criteria carry a stage expectation with
            // alternatives (the loader parses stage specs exclusively for
            // CriterionKind::Stage), so the probe's key set stays exactly
            // the set judgeStage could union for a criterion at stageKey.
            if ( criterion.kind == CriterionKind::Stage && criterion.evidenceKey == stageKey )
                keys.insert( keys.end(), criterion.stage.acceptedAlternatives.begin(),
                             criterion.stage.acceptedAlternatives.end() );
    for ( const std::string &key : keys ) {
        for ( const GradeEvidenceItem *item : index.stageItems( key ) ) {
            if ( !expectation || item->state == *expectation )
                satisfying.push_back( item );
        }
    }
    // Alternatives may overlap the primary key (or each other); the
    // evidenceId-sorted dedup mirrors judgeStage's candidate handling.
    std::sort( satisfying.begin(), satisfying.end(),
               []( const GradeEvidenceItem *a, const GradeEvidenceItem *b ) {
                   return a->evidenceId < b->evidenceId;
               } );
    satisfying.erase( std::unique( satisfying.begin(), satisfying.end(),
                                   []( const GradeEvidenceItem *a, const GradeEvidenceItem *b ) {
                                       return a->evidenceId == b->evidenceId;
                                   } ),
                      satisfying.end() );
    return satisfying;
}

/// A parsed sequencing stamp: the UTC instant a recordedAtUtc string
/// denotes, plus a sub-second tiebreaker. #1464: ISO-8601 legally spells
/// one instant several ways ('.500Z' vs 'Z', '+08:00' vs 'Z', numeric
/// offsets), and byte order disagrees with chronological order exactly
/// there ('.' 0x2E and '+' 0x2B sort before 'Z' 0x5A) — sequencing must
/// compare instants, not strings. A stamp that fails to parse is exactly a
/// missing one (the order cannot be proven or disproven → indeterminate),
/// so legacy evidence documents with free-text stamps stay loadable and
/// never receive a byte-order verdict.
struct SequencingStamp
{
    long long epochSeconds = 0;
    long long nanoseconds = 0;
    bool valid = false;

    bool atOrBefore( const SequencingStamp &other ) const
    {
        return epochSeconds < other.epochSeconds ||
               ( epochSeconds == other.epochSeconds && nanoseconds <= other.nanoseconds );
    }
};

bool stampDigits( const std::string &text, std::size_t pos, int count )
{
    if ( pos + static_cast<std::size_t>( count ) > text.size() )
        return false;
    for ( int i = 0; i < count; ++i ) {
        const char c = text[pos + static_cast<std::size_t>( i )];
        if ( c < '0' || c > '9' )
            return false;
    }
    return true;
}

int stampNumber( const std::string &text, std::size_t pos, int count )
{
    int value = 0;
    for ( int i = 0; i < count; ++i )
        value = value * 10 + ( text[pos + static_cast<std::size_t>( i )] - '0' );
    return value;
}

/// Days from a civil (year, month, day) date, proleptic Gregorian — the
/// same Qt-free shape scientific_state's asset_state_resolver uses.
long long stampDaysFromCivil( int year, int month, int day )
{
    year -= month <= 2;
    const int era = ( year >= 0 ? year : year - 399 ) / 400;
    const unsigned yoe = static_cast<unsigned>( year - era * 400 );
    const unsigned doy = ( 153u * static_cast<unsigned>( month + ( month > 2 ? -3 : 9 ) ) + 2u ) / 5u +
                          static_cast<unsigned>( day ) - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return static_cast<long long>( era ) * 146097 + static_cast<long long>( doe ) - 719468;
}

/// Closed ISO-8601 subset: YYYY-MM-DD('T'|' ')HH:MM[:SS[.frac]]
/// [Z|z|±HH[:MM]|±HHMM]. Naive stamps (no zone) are read as UTC — the
/// grader's contract has always declared UTC. More than 9 fractional
/// digits refuses: silently truncating them would equate distinct
/// instants. No trailing content after the zone is accepted.
SequencingStamp parseSequencingStamp( const std::string &text )
{
    SequencingStamp stamp;
    if ( text.size() < 16 )
        return stamp;
    if ( !stampDigits( text, 0, 4 ) || text[4] != '-' ||
         !stampDigits( text, 5, 2 ) || text[7] != '-' ||
         !stampDigits( text, 8, 2 ) )
        return stamp;
    if ( ( text[10] != 'T' && text[10] != ' ' ) ||
         !stampDigits( text, 11, 2 ) || text[13] != ':' ||
         !stampDigits( text, 14, 2 ) )
        return stamp;
    const int year = stampNumber( text, 0, 4 );
    const int month = stampNumber( text, 5, 2 );
    const int day = stampNumber( text, 8, 2 );
    const int hour = stampNumber( text, 11, 2 );
    const int minute = stampNumber( text, 14, 2 );
    int second = 0;
    long long nanoseconds = 0;
    std::size_t pos = 16;

    if ( text.size() > 16 && text[16] == ':' ) {
        if ( !stampDigits( text, 17, 2 ) )
            return stamp;
        second = stampNumber( text, 17, 2 );
        pos = 19;
    }
    if ( pos < text.size() && text[pos] == '.' ) {
        // Fraction only after :SS (the documented grammar). A '.' at pos 16
        // (minutes, no seconds) is ISO minute-fraction territory — a
        // different instant than a fractional second — so refuse rather
        // than misread (review finding: "08:00.9Z" graded as 08:00:00.9).
        if ( pos == 16 )
            return stamp;
        ++pos;
        int digits = 0;
        long long scale = 100000000; // first fractional digit is 1e8 ns
        while ( pos < text.size() && text[pos] >= '0' && text[pos] <= '9' ) {
            if ( digits >= 9 )
                return stamp;
            nanoseconds += ( text[pos] - '0' ) * scale;
            scale /= 10;
            ++digits;
            ++pos;
        }
        if ( digits == 0 )
            return stamp;
    }

    long long offsetSeconds = 0;
    if ( pos < text.size() ) {
        const char zone = text[pos];
        if ( zone == 'Z' || zone == 'z' ) {
            ++pos;
        } else if ( zone == '+' || zone == '-' ) {
            ++pos;
            int offsetHours = 0;
            int offsetMinutes = 0;
            if ( !stampDigits( text, pos, 2 ) )
                return stamp;
            offsetHours = stampNumber( text, pos, 2 );
            pos += 2;
            if ( pos < text.size() && text[pos] == ':' ) {
                ++pos;
                if ( !stampDigits( text, pos, 2 ) )
                    return stamp;
                offsetMinutes = stampNumber( text, pos, 2 );
                pos += 2;
            } else if ( stampDigits( text, pos, 2 ) ) {
                offsetMinutes = stampNumber( text, pos, 2 );
                pos += 2;
            }
            if ( offsetHours > 23 || offsetMinutes > 59 )
                return stamp;
            offsetSeconds = static_cast<long long>( offsetHours ) * 3600 + offsetMinutes * 60;
            if ( zone == '-' )
                offsetSeconds = -offsetSeconds;
        } else {
            return stamp;
        }
    }
    if ( pos != text.size() )
        return stamp;

    // Calendar validation: month first (the table index), then month length
    // with the leap-year rule, then wall-clock ranges.
    if ( month < 1 || month > 12 )
        return stamp;
    static const int kDaysInMonth[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int maxDay = kDaysInMonth[month - 1];
    if ( month == 2 && ( ( year % 4 == 0 && year % 100 != 0 ) || year % 400 == 0 ) )
        maxDay = 29;
    if ( day < 1 || day > maxDay )
        return stamp;
    if ( hour > 23 || minute > 59 || second > 59 )
        return stamp;

    stamp.epochSeconds = stampDaysFromCivil( year, month, day ) * 86400 +
                         static_cast<long long>( hour ) * 3600 +
                         static_cast<long long>( minute ) * 60 +
                         static_cast<long long>( second ) - offsetSeconds;
    stamp.nanoseconds = nanoseconds;
    stamp.valid = true;
    return stamp;
}

/// Sequencing check shared by criteria and requiredStages: does some
/// candidate evidence for `key` record at/after every orderedAfter target?
/// Returns earned/order-violated/order-unprovable.
enum class SequenceVerdict
{
    Satisfied,
    Violated,
    Unprovable,
};

SequenceVerdict checkSequencing( const std::string &key,
                                 const std::vector<const GradeEvidenceItem *> &candidates,
                                 const std::vector<std::string> &orderedAfter,
                                 const GradingRubric &rubric, const EvidenceIndex &index,
                                 std::vector<const GradeEvidenceItem *> &cited,
                                 bool *sawValidInversion = nullptr )
{
    if ( orderedAfter.empty() )
        return SequenceVerdict::Satisfied;

    // Prerequisite satisfaction first: a stage that never happened cannot
    // have been "after" anything.
    std::vector<std::vector<const GradeEvidenceItem *>> prerequisites;
    prerequisites.reserve( orderedAfter.size() );
    for ( const std::string &after : orderedAfter ) {
        auto prereq = satisfyingStageEvidence( after, rubric, index );
        if ( prereq.empty() )
            return SequenceVerdict::Violated; // reason decided by the caller
        prerequisites.push_back( std::move( prereq ) );
    }

    // ∃ candidate evidence for `key` recorded at/after EVERY prerequisite.
    // Every needed stamp must be present; a missing (or unparseable) stamp
    // cannot prove or disprove the declared order. Stamps compare as the
    // instants they denote — timezone-equivalent, fraction-aware (#1464).
    bool sawMissingStamp = false;
    bool inversion = false;
    for ( const GradeEvidenceItem *candidate : candidates ) {
        const SequencingStamp candidateStamp = parseSequencingStamp( candidate->recordedAtUtc );
        if ( !candidateStamp.valid ) {
            sawMissingStamp = true;
            continue;
        }
        bool afterAll = true;
        for ( const auto &prereq : prerequisites ) {
            bool afterThis = false;
            for ( const GradeEvidenceItem *before : prereq ) {
                const SequencingStamp beforeStamp = parseSequencingStamp( before->recordedAtUtc );
                if ( !beforeStamp.valid ) {
                    sawMissingStamp = true;
                    continue;
                }
                if ( beforeStamp.atOrBefore( candidateStamp ) ) {
                    afterThis = true;
                    break;
                }
                inversion = true;
            }
            if ( !afterThis ) {
                afterAll = false;
                break;
            }
        }
        if ( afterAll ) {
            cited.push_back( candidate );
            for ( const auto &prereq : prerequisites )
                cited.insert( cited.end(), prereq.begin(), prereq.end() );
            return SequenceVerdict::Satisfied;
        }
    }
    if ( sawValidInversion )
        *sawValidInversion = inversion;
    return sawMissingStamp ? SequenceVerdict::Unprovable : SequenceVerdict::Violated;
}

} // namespace

// ---------------------------------------------------------------------------
// EvidenceIndex
// ---------------------------------------------------------------------------

EvidenceIndex::EvidenceIndex( const std::vector<GradeEvidenceItem> &items )
    // #1804 (WE-19): index-owned storage — the caller's vector may move or
    // die after construction; the pointers bucketed below stay valid because
    // they point into m_items, which nobody else can reallocate.
    : m_items( items )
{
    for ( const GradeEvidenceItem &item : m_items ) {
        std::vector<const GradeEvidenceItem *> &bucket = m_byKey[item.key];
        const auto position =
            std::lower_bound( bucket.begin(), bucket.end(), &item,
                              []( const GradeEvidenceItem *a, const GradeEvidenceItem *b ) {
                                  return a->evidenceId < b->evidenceId;
                              } );
        bucket.insert( position, &item );
    }
}

const std::vector<const GradeEvidenceItem *> &EvidenceIndex::byKey( const std::string &key ) const
{
    static const std::vector<const GradeEvidenceItem *> kEmpty;
    const auto it = m_byKey.find( key );
    return it == m_byKey.end() ? kEmpty : it->second;
}

std::vector<const GradeEvidenceItem *> EvidenceIndex::stageItems( const std::string &key ) const
{
    std::vector<const GradeEvidenceItem *> stage;
    for ( const GradeEvidenceItem *item : byKey( key ) )
        if ( item->kind == EvidenceKind::Stage )
            stage.push_back( item );
    return stage;
}

// ---------------------------------------------------------------------------
// Stage
// ---------------------------------------------------------------------------

CriterionJudgment match::judgeStage( const Criterion &criterion, const EvidenceIndex &index,
                                     const GradingRubric &rubric )
{
    CriterionJudgment judgment;

    // Candidates: this key plus accepted alternatives (any-of), stage kind,
    // evidenceId-sorted via the index.
    std::vector<const GradeEvidenceItem *> candidates = index.stageItems( criterion.evidenceKey );
    for ( const std::string &alternative : criterion.stage.acceptedAlternatives ) {
        std::vector<const GradeEvidenceItem *> alt = index.stageItems( alternative );
        candidates.insert( candidates.end(), alt.begin(), alt.end() );
    }
    std::sort( candidates.begin(), candidates.end(),
               []( const GradeEvidenceItem *a, const GradeEvidenceItem *b ) {
                   return a->evidenceId < b->evidenceId;
               } );
    candidates.erase( std::unique( candidates.begin(), candidates.end(),
                                   []( const GradeEvidenceItem *a, const GradeEvidenceItem *b ) {
                                       return a->evidenceId == b->evidenceId;
                                   } ),
                      candidates.end() );

    if ( candidates.empty() ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:stage-missing" );
        judgment.explanation = "no stage evidence was recorded for key '" + criterion.evidenceKey + "'";
        return judgment;
    }

    std::vector<const GradeEvidenceItem *> matching;
    for ( const GradeEvidenceItem *candidate : candidates )
        if ( candidate->state == criterion.stage.expectedState )
            matching.push_back( candidate );

    if ( matching.empty() ) {
        judgment.status = OutcomeStatus::NotEarned;
        judgment.reasonCodes.push_back( "grader:stage-state-mismatch" );
        for ( const GradeEvidenceItem *candidate : candidates )
            judgment.evidenceIds.push_back( candidate->evidenceId );
        judgment.explanation = "stage '" + criterion.evidenceKey + "' was recorded, but never in state '" +
                               criterion.stage.expectedState + "'";
        return judgment;
    }

    if ( static_cast<int>( matching.size() ) < criterion.stage.minDistinct ) {
        judgment.status = OutcomeStatus::NotEarned;
        judgment.reasonCodes.push_back( "grader:stage-insufficient-distinct" );
        for ( const GradeEvidenceItem *item : matching )
            judgment.evidenceIds.push_back( item->evidenceId );
        judgment.explanation = "stage '" + criterion.evidenceKey + "' needs " +
                               std::to_string( criterion.stage.minDistinct ) +
                               " distinct matching record(s), found " + std::to_string( matching.size() );
        return judgment;
    }

    if ( !criterion.stage.orderedAfter.empty() ) {
        std::vector<const GradeEvidenceItem *> cited;
        bool sawValidInversion = false;
        const SequenceVerdict verdict =
            checkSequencing( criterion.evidenceKey, matching, criterion.stage.orderedAfter, rubric, index, cited,
                             &sawValidInversion );
        for ( const GradeEvidenceItem *item : matching )
            judgment.evidenceIds.push_back( item->evidenceId );
        if ( verdict != SequenceVerdict::Satisfied ) {
            // Cite the deciding prerequisite evidence too: the violation is
            // only meaningful against the records it contradicts.
            for ( const std::string &after : criterion.stage.orderedAfter )
                for ( const GradeEvidenceItem *item : satisfyingStageEvidence( after, rubric, index ) )
                    judgment.evidenceIds.push_back( item->evidenceId );
            std::sort( judgment.evidenceIds.begin(), judgment.evidenceIds.end() );
            judgment.evidenceIds.erase( std::unique( judgment.evidenceIds.begin(), judgment.evidenceIds.end() ),
                                        judgment.evidenceIds.end() );
        }
        if ( verdict == SequenceVerdict::Unprovable ) {
            judgment.status = OutcomeStatus::Indeterminate;
            judgment.reasonCodes.push_back( "grader:stage-order-unprovable" );
            if ( sawValidInversion )
                judgment.reasonCodes.push_back( "grader:stage-order-violated-elsewhere" );
            judgment.explanation = "the declared stage order cannot be proven from the recorded timestamps";
            if ( sawValidInversion )
                judgment.explanation += "; another timestamped record contradicts that order";
            return judgment;
        }
        if ( verdict == SequenceVerdict::Violated ) {
            judgment.status = OutcomeStatus::NotEarned;
            // Distinguish a never-satisfied prerequisite from a real inversion.
            bool prereqMissing = false;
            for ( const std::string &after : criterion.stage.orderedAfter )
                if ( satisfyingStageEvidence( after, rubric, index ).empty() )
                    prereqMissing = true;
            judgment.reasonCodes.push_back( prereqMissing ? "grader:prerequisite-stage-missing"
                                                          : "grader:stage-order-violated" );
            judgment.explanation = prereqMissing
                                       ? "a stage declared as a prerequisite was never satisfied"
                                       : "the recorded evidence contradicts the declared stage order";
            return judgment;
        }
        for ( const GradeEvidenceItem *item : cited )
            judgment.evidenceIds.push_back( item->evidenceId );
        std::sort( judgment.evidenceIds.begin(), judgment.evidenceIds.end() );
        judgment.evidenceIds.erase( std::unique( judgment.evidenceIds.begin(), judgment.evidenceIds.end() ),
                                    judgment.evidenceIds.end() );
    }
    else
    {
        for ( const GradeEvidenceItem *item : matching )
            judgment.evidenceIds.push_back( item->evidenceId );
    }

    judgment.rawEarned = criterion.maxPoints;
    judgment.status = OutcomeStatus::Earned;
    judgment.explanation = "stage '" + criterion.evidenceKey + "' recorded in state '" +
                           criterion.stage.expectedState + "'";
    return judgment;
}

// ---------------------------------------------------------------------------
// Metric
// ---------------------------------------------------------------------------

namespace {

/// Scores one observation against the metric expectation. Returns the earned
/// fraction in [0,1] plus the not-full reason slug (empty when full).
std::pair<double, std::string> scoreMetricValue( const MetricExpectation &metric, double value )
{
    switch ( metric.mode ) {
    case MetricExpectation::Mode::AtLeast: {
        const double full = metric.value - metric.tolerance;
        if ( value >= full - kBandEps )
            return { 1.0, {} };
        // #1744 (WE-11): full credit is reserved for the band. The teacher's
        // ramp [windowFrom, windowTo] rises toward the band edge, and its
        // ceiling is what a ramp anchored at the band edge would award at
        // windowTo: (windowTo - windowFrom) / (full - windowFrom). A window
        // that touches the band edge (windowTo == full) has ceiling 1, so
        // mid-window values keep their R18-E pinned fractions; a window that
        // stops short caps every band-failing value — inside the ramp or in
        // the (windowTo, full) gap — strictly below full. The old clamp let
        // the gap award 1.0 to a value that failed the band.
        if ( metric.hasLinearWindow && value > metric.windowFrom ) {
            const double span = metric.windowTo - metric.windowFrom;
            const double toBand = full - metric.windowFrom;
            if ( span > 0.0 && toBand > 0.0 ) {
                const double fraction = ( value - metric.windowFrom ) / span;
                const double ceiling = span / toBand;
                return { std::clamp( std::min( fraction, ceiling ), 0.0, 1.0 ),
                         "grader:metric-partial-window" };
            }
        }
        return { 0.0, "grader:metric-below-band" };
    }
    case MetricExpectation::Mode::AtMost: {
        const double full = metric.value + metric.tolerance;
        if ( value <= full + kBandEps )
            return { 1.0, {} };
        // R18-E V1: the window is oriented exactly like AtLeast's
        // ({from < to}, loader-enforced): from = where decay starts, to =
        // where credit ends. The old branch required from > to — a shape
        // the loader refuses — so every parseable AtMost window silently
        // awarded zero instead of the declared partial credit.
        // #1744 (WE-11), exact AtLeast mirror: the ramp ceiling is
        // (windowTo - windowFrom) / (windowTo - full) — full credit stays
        // reserved for the band (values <= full). The old clamp awarded the
        // (full, windowFrom] gap FULL credit.
        if ( metric.hasLinearWindow && value < metric.windowTo ) {
            const double span = metric.windowTo - metric.windowFrom;
            const double toBand = metric.windowTo - full;
            if ( span > 0.0 && toBand > 0.0 ) {
                const double fraction = ( metric.windowTo - value ) / span;
                const double ceiling = span / toBand;
                return { std::clamp( std::min( fraction, ceiling ), 0.0, 1.0 ),
                         "grader:metric-partial-window" };
            }
        }
        return { 0.0, "grader:metric-above-band" };
    }
    case MetricExpectation::Mode::Equals:
        if ( std::fabs( value - metric.value ) <= metric.tolerance + kBandEps )
            return { 1.0, {} };
        return { 0.0, "grader:metric-value-mismatch" };
    case MetricExpectation::Mode::Range:
        // Tolerance and linear windows are Equals/AtLeast/AtMost surfaces;
        // a range is the teacher's full band, verbatim.
        if ( value >= metric.value - kBandEps && value <= metric.valueMax + kBandEps )
            return { 1.0, {} };
        return { 0.0, "grader:metric-out-of-range" };
    }
    return { 0.0, "grader:metric-value-mismatch" };
}

} // namespace

CriterionJudgment match::judgeMetric( const Criterion &criterion, const EvidenceIndex &index )
{
    CriterionJudgment judgment;
    const std::vector<const GradeEvidenceItem *> &candidates = index.byKey( criterion.evidenceKey );

    std::vector<const GradeEvidenceItem *> observations;
    for ( const GradeEvidenceItem *item : candidates )
        if ( item->kind == EvidenceKind::Metric && item->hasValue )
            observations.push_back( item );

    if ( observations.empty() ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:metric-missing" );
        judgment.explanation = "no metric observation was recorded for key '" + criterion.evidenceKey + "'";
        return judgment;
    }

    // Ambiguity: conflicting observations on one key cannot be silently
    // resolved — the bundle carries contradictory recorded truth.
    // #1804 (WE-19): compare with a RELATIVE band epsilon, not raw !=:
    // two recordings of the SAME metric can differ by a last-ulp round-trip
    // (JSON double → double), and an absolute-only epsilon still false-flagged
    // large-magnitude metrics (ulp of 1e12 is ~1.2e-4 >> 1e-12). R1 review
    // (P2-6): scale the tolerance with the reference magnitude.
    bool conflicting = false;
    const double reference = observations.front()->value;
    const double conflictEps = kBandEps * std::max( 1.0, std::fabs( reference ) );
    for ( const GradeEvidenceItem *item : observations )
    {
        // NaN/Inf must never compare "equal" through `fabs(NaN) > eps == false`.
        // Treat non-finite observations as contradictory recorded truth.
        if ( !std::isfinite( item->value ) || !std::isfinite( reference ) )
        {
            conflicting = true;
            break;
        }
        if ( std::fabs( item->value - reference ) > conflictEps )
            conflicting = true;
    }
    if ( conflicting ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:metric-ambiguous" );
        for ( const GradeEvidenceItem *item : observations )
            judgment.evidenceIds.push_back( item->evidenceId );
        judgment.explanation =
            "metric '" + criterion.evidenceKey + "' carries conflicting recorded values";
        return judgment;
    }

    for ( const GradeEvidenceItem *item : observations )
        judgment.evidenceIds.push_back( item->evidenceId );

    const auto [fraction, reason] = scoreMetricValue( criterion.metric, reference );
    judgment.rawEarned = criterion.maxPoints * fraction;
    if ( reason.empty() ) {
        judgment.status = OutcomeStatus::Earned;
        judgment.explanation = "metric '" + criterion.evidenceKey + "' satisfies the declared band";
    }
    else if ( fraction > 0.0 ) {
        judgment.status = OutcomeStatus::Partial;
        judgment.reasonCodes.push_back( reason );
        judgment.explanation = "metric '" + criterion.evidenceKey +
                               "' earns partial credit inside the teacher-declared window";
    }
    else
    {
        judgment.status = OutcomeStatus::NotEarned;
        judgment.reasonCodes.push_back( reason );
        judgment.explanation = "metric '" + criterion.evidenceKey + "' is outside the declared band";
    }
    return judgment;
}

// ---------------------------------------------------------------------------
// Fact
// ---------------------------------------------------------------------------

bool match::factsSatisfy( const GradeEvidenceItem &item,
                          const std::map<std::string, std::string> &required )
{
    for ( const auto &[key, expected] : required ) {
        if ( !item.facts.isMember( key ) )
            return false;
        GraderError error;
        const auto canonical = canonicalizeJson( item.facts[key], error );
        if ( !canonical || *canonical != expected )
            return false;
    }
    return true;
}

/// Fact-capable taxonomy check shared by judgeFact and the engine's
/// required-evidence constraints.
bool isFactCapableKind( EvidenceKind kind )
{
    switch ( kind ) {
    case EvidenceKind::ArtifactState:
    case EvidenceKind::Provenance:
    case EvidenceKind::Checkpoint:
    case EvidenceKind::ArtifactGrade:
    case EvidenceKind::VerifierVerdict:
    case EvidenceKind::ReplayReadiness:
    case EvidenceKind::Custom:
        return true;
    case EvidenceKind::Stage:
    case EvidenceKind::Metric:
    case EvidenceKind::Answer:
        return false;
    }
    return false;
}

bool match::factGate( const GradeEvidenceItem &item, const FactExpectation &fact )
{
    if ( !fact.expectedState.empty() && item.state != fact.expectedState )
        return false;
    return factsSatisfy( item, fact.requiredFacts );
}

bool match::isFactCapable( EvidenceKind kind )
{
    return isFactCapableKind( kind );
}

CriterionJudgment match::judgeFact( const Criterion &criterion, const EvidenceIndex &index )
{
    CriterionJudgment judgment;
    std::vector<const GradeEvidenceItem *> candidates;
    for ( const GradeEvidenceItem *item : index.byKey( criterion.evidenceKey ) ) {
        if ( !isFactCapableKind( item->kind ) )
            continue;
        if ( criterion.requireEvidenceKind && item->kind != *criterion.requireEvidenceKind )
            continue;
        candidates.push_back( item );
    }

    if ( candidates.empty() ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:fact-missing" );
        judgment.explanation = criterion.requireEvidenceKind
                                   ? "no evidence of the required kind was recorded for key '" +
                                         criterion.evidenceKey + "'"
                                   : "no evidence was recorded for key '" + criterion.evidenceKey + "'";
        return judgment;
    }

    std::vector<const GradeEvidenceItem *> matched;
    bool sawStateMismatch = false;
    for ( const GradeEvidenceItem *item : candidates ) {
        if ( !criterion.fact.expectedState.empty() && item->state != criterion.fact.expectedState ) {
            sawStateMismatch = true;
            continue;
        }
        if ( !factsSatisfy( *item, criterion.fact.requiredFacts ) )
            continue;
        matched.push_back( item );
    }

    for ( const GradeEvidenceItem *item : matched )
        judgment.evidenceIds.push_back( item->evidenceId );

    if ( matched.empty() ) {
        judgment.status = OutcomeStatus::NotEarned;
        // Cite the contradicted candidates: the reason names the first gate
        // that failed, the evidence list shows everything considered.
        for ( const GradeEvidenceItem *item : candidates )
            judgment.evidenceIds.push_back( item->evidenceId );
        std::sort( judgment.evidenceIds.begin(), judgment.evidenceIds.end() );
        judgment.evidenceIds.erase( std::unique( judgment.evidenceIds.begin(), judgment.evidenceIds.end() ),
                                    judgment.evidenceIds.end() );
        if ( sawStateMismatch ) {
            judgment.reasonCodes.push_back( "grader:fact-state-mismatch" );
            judgment.explanation = "evidence for key '" + criterion.evidenceKey +
                                   "' was recorded, but never in the expected state";
        }
        else
        {
            judgment.reasonCodes.push_back( "grader:fact-missing-required-fact" );
            judgment.explanation =
                "evidence for key '" + criterion.evidenceKey + "' lacks one or more required facts";
        }
        return judgment;
    }

    if ( static_cast<int>( matched.size() ) < criterion.fact.minCount ) {
        judgment.status = OutcomeStatus::NotEarned;
        judgment.reasonCodes.push_back( "grader:fact-insufficient-count" );
        judgment.explanation = "key '" + criterion.evidenceKey + "' needs " +
                               std::to_string( criterion.fact.minCount ) +
                               " matching record(s), found " + std::to_string( matched.size() );
        return judgment;
    }

    judgment.rawEarned = criterion.maxPoints;
    judgment.status = OutcomeStatus::Earned;
    judgment.explanation = "evidence for key '" + criterion.evidenceKey + "' satisfies the fact gate";
    return judgment;
}

// ---------------------------------------------------------------------------
// Answer
// ---------------------------------------------------------------------------

namespace {

/// Locale-free ASCII classification: std::isspace/std::tolower follow
/// LC_CTYPE, and a locale where tolower('I') != 'i' would silently change
/// judgments (and therefore digests) — the same locale determinism rule the
/// number canonicalizer already enforces.
bool isAsciiSpace( char ch )
{
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

char asciiLower( char ch )
{
    return ( ch >= 'A' && ch <= 'Z' ) ? static_cast<char>( ch - 'A' + 'a' ) : ch;
}

bool isAsciiWordChar( char ch )
{
    const char lowered = asciiLower( ch );
    return ( lowered >= 'a' && lowered <= 'z' ) || ( lowered >= '0' && lowered <= '9' ) || lowered == '_';
}

} // namespace

std::string match::normalizeAnswerText( const std::string &text )
{
    // #1777 (WE-16): teaching answers arrive in mixed scripts. The old
    // normalizer was ASCII-only, so a full-width "ＮＤＶＩ" never matched
    // the keyword "ndvi" and the conflict check compared raw bytes. Fold
    // the Unicode width/compatibility ranges that matter for grading
    // (U+FF01..U+FF5E full-width ASCII, U+3000/U+00A0 ideographic and NB
    // spaces) to their ASCII equivalents, pass every other code point
    // (CJK included) through unchanged, then apply the ASCII case/space
    // rules. Still locale-free and deterministic.
    std::string folded;
    folded.reserve( text.size() );
    std::size_t i = 0;
    while ( i < text.size() ) {
        const unsigned char lead = static_cast<unsigned char>( text[i] );
        if ( lead < 0x80 ) {
            folded.push_back( static_cast<char>( lead ) );
            ++i;
            continue;
        }
        // Decode one UTF-8 sequence (2..4 bytes, best-effort pass-through
        // for malformed input — grading must never crash on hostile bytes).
        const std::size_t sequence = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if ( sequence == 1 || i + sequence > text.size() ) {
            folded.push_back( static_cast<char>( lead ) );
            ++i;
            continue;
        }
        std::uint32_t codePoint = lead & ( 0xFF >> ( sequence + 1 ) );
        bool valid = true;
        for ( std::size_t k = 1; k < sequence; ++k ) {
            const unsigned char cont = static_cast<unsigned char>( text[i + k] );
            if ( ( cont & 0xC0 ) != 0x80 ) {
                valid = false;
                break;
            }
            codePoint = ( codePoint << 6 ) | ( cont & 0x3F );
        }
        if ( !valid ) {
            folded.push_back( static_cast<char>( lead ) );
            ++i;
            continue;
        }
        std::uint32_t mapped = codePoint;
        if ( codePoint >= 0xFF01 && codePoint <= 0xFF5E )
            mapped = codePoint - 0xFEE0; // full-width ASCII → ASCII
        else if ( codePoint == 0x3000 || codePoint == 0x00A0 )
            mapped = ' ';
        if ( mapped < 0x80 ) {
            folded.push_back( static_cast<char>( mapped ) );
        } else {
            // Re-encode the (possibly unmapped) code point as UTF-8.
            if ( mapped < 0x800 ) {
                folded.push_back( static_cast<char>( 0xC0 | ( mapped >> 6 ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( mapped & 0x3F ) ) );
            } else if ( mapped < 0x10000 ) {
                folded.push_back( static_cast<char>( 0xE0 | ( mapped >> 12 ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( ( mapped >> 6 ) & 0x3F ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( mapped & 0x3F ) ) );
            } else {
                folded.push_back( static_cast<char>( 0xF0 | ( mapped >> 18 ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( ( mapped >> 12 ) & 0x3F ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( ( mapped >> 6 ) & 0x3F ) ) );
                folded.push_back( static_cast<char>( 0x80 | ( mapped & 0x3F ) ) );
            }
        }
        i += sequence;
    }

    std::string out;
    out.reserve( folded.size() );
    bool pendingSpace = false;
    for ( const char raw : folded ) {
        if ( isAsciiSpace( raw ) ) {
            pendingSpace = !out.empty();
            continue;
        }
        if ( pendingSpace ) {
            out.push_back( ' ' );
            pendingSpace = false;
        }
        out.push_back( asciiLower( raw ) );
    }
    return out;
}

bool match::containsKeyword( const std::string &haystack, const std::string &needle )
{
    if ( needle.empty() || haystack.empty() )
        return false;
    const auto isWordChar = []( char ch ) { return isAsciiWordChar( ch ); };
    std::size_t position = 0;
    while ( ( position = haystack.find( needle, position ) ) != std::string::npos ) {
        const bool leftOk = position == 0 || !isWordChar( haystack[position - 1] );
        const std::size_t end = position + needle.size();
        const bool rightOk = end == haystack.size() || !isWordChar( haystack[end] );
        if ( leftOk && rightOk )
            return true;
        ++position;
    }
    return false;
}

namespace
{

/// #1777 (WE-16): negation tokens for answer matching, ASCII and CJK.
/// Kept in normalized (lowercased) form; matched boundary-aligned against
/// the text immediately preceding a keyword occurrence.
const char *const kNegationTokens[] = {
    "not",     "no",      "non",     "never",  "without", "isn't",  "is not",
    "aren't",  "doesn't", "don't",   "didn't", "won't",   "can't",  "cannot",
    "lacks",   "lacks of",
    "不",       "不是",     "没",      "没有",    "非",      "无",     "未",
    "并非",     "缺乏",
};

/// True when the normalized @p haystack contains @p needle as a whole word
/// at least once WITHOUT a negation token directly in front of it (#1777:
/// "not deforestation" must not credit the concept "deforestation").
bool containsKeywordUnnegated( const std::string &haystack, const std::string &needle )
{
    const auto isWordChar = []( char ch ) { return isAsciiWordChar( ch ); };
    std::size_t position = 0;
    while ( ( position = haystack.find( needle, position ) ) != std::string::npos ) {
        const bool leftOk = position == 0 || !isWordChar( haystack[position - 1] );
        const std::size_t end = position + needle.size();
        const bool rightOk = end == haystack.size() || !isWordChar( haystack[end] );
        if ( leftOk && rightOk ) {
            // Look at up to 16 bytes before the occurrence (one optional
            // separating space): a boundary-aligned negation token negates
            // THIS occurrence; later occurrences may still be unnegated.
            std::size_t windowBegin = position > 16 ? position - 16 : 0;
            std::string window = haystack.substr( windowBegin, position - windowBegin );
            if ( !window.empty() && window.back() == ' ' )
                window.pop_back();
            bool negated = false;
            for ( const char *token : kNegationTokens ) {
                const std::string_view candidate( token );
                if ( window.size() >= candidate.size()
                     && window.compare( window.size() - candidate.size(), candidate.size(),
                                        candidate ) == 0
                     && ( window.size() == candidate.size()
                          || !isWordChar( window[window.size() - candidate.size() - 1] ) ) ) {
                    negated = true;
                    break;
                }
            }
            if ( !negated )
                return true;
        }
        ++position;
    }
    return false;
}

} // namespace

namespace {

bool conceptHit( const AnswerConcept &answerConcept, const std::string &normalized )
{
    for ( const auto &group : answerConcept.keywordGroups ) {
        bool all = true;
        for ( const std::string &keyword : group ) {
            if ( !containsKeywordUnnegated( normalized, match::normalizeAnswerText( keyword ) ) ) {
                all = false;
                break;
            }
        }
        if ( all )
            return true;
    }
    return false;
}

bool misconceptionHit( const AnswerMisconception &answerMisconception, const std::string &normalized )
{
    for ( const std::string &pattern : answerMisconception.patterns )
        if ( containsKeywordUnnegated( normalized, match::normalizeAnswerText( pattern ) ) )
            return true;
    return false;
}

} // namespace

CriterionJudgment match::judgeAnswer( const Criterion &criterion, const EvidenceIndex &index )
{
    CriterionJudgment judgment;
    std::vector<const GradeEvidenceItem *> answers;
    for ( const GradeEvidenceItem *item : index.byKey( criterion.answer.questionId ) )
        if ( item->kind == EvidenceKind::Answer )
            answers.push_back( item );

    if ( answers.empty() ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:answer-missing" );
        judgment.explanation = "no answer was recorded for question '" + criterion.answer.questionId + "'";
        return judgment;
    }

    // Conflicting submissions on one question are ambiguous recorded truth.
    // #1777 (WE-16): compare NORMALIZED text — "ＮＤＶＩ上升" and "ndvi上升"
    // are the same answer, not a conflict.
    bool conflicting = false;
    const Json::Value &reference = answers.front()->facts["answerText"];
    const std::string referenceNormalized = normalizeAnswerText( reference.asString() );
    for ( const GradeEvidenceItem *item : answers )
        if ( normalizeAnswerText( item->facts["answerText"].asString() ) != referenceNormalized )
            conflicting = true;
    if ( conflicting ) {
        judgment.status = OutcomeStatus::Indeterminate;
        judgment.reasonCodes.push_back( "grader:answer-ambiguous" );
        for ( const GradeEvidenceItem *item : answers )
            judgment.evidenceIds.push_back( item->evidenceId );
        judgment.explanation =
            "question '" + criterion.answer.questionId + "' carries conflicting recorded answers";
        return judgment;
    }

    for ( const GradeEvidenceItem *item : answers )
        judgment.evidenceIds.push_back( item->evidenceId );

    const std::string &normalized = referenceNormalized;

    double earned = 0.0;
    bool missingConcept = false;
    std::string missingConceptIds;
    for ( const AnswerConcept &answerConcept : criterion.answer.concepts ) {
        if ( conceptHit( answerConcept, normalized ) )
            earned += answerConcept.points;
        else
        {
            missingConcept = true;
            if ( !missingConceptIds.empty() )
                missingConceptIds += ", ";
            missingConceptIds += answerConcept.conceptId;
        }
    }

    double deduction = 0.0;
    std::string hitMisconceptionIds;
    for ( const AnswerMisconception &answerMisconception : criterion.answer.misconceptions ) {
        if ( misconceptionHit( answerMisconception, normalized ) ) {
            deduction += answerMisconception.deductPoints;
            if ( !hitMisconceptionIds.empty() )
                hitMisconceptionIds += ", ";
            hitMisconceptionIds += answerMisconception.misconceptionId;
        }
    }

    const bool clampedHigh = earned > criterion.maxPoints + 1e-12;
    judgment.rawEarned = std::clamp( earned - deduction, 0.0, criterion.maxPoints );

    if ( deduction > 0.0 ) {
        judgment.reasonCodes.push_back( "grader:misconception-deduction" );
        judgment.explanation += "deduction applied for: " + hitMisconceptionIds + ".";
    }
    if ( clampedHigh ) {
        judgment.reasonCodes.push_back( "grader:answer-points-clamped" );
        judgment.explanation += " concept points exceed the criterion maximum; payout is clamped.";
    }
    if ( missingConcept && judgment.rawEarned < criterion.maxPoints ) {
        judgment.reasonCodes.push_back( "grader:concept-missing" );
        judgment.explanation += " concepts not addressed: " + missingConceptIds + ".";
    }

    if ( judgment.rawEarned <= 0.0 )
        judgment.status = OutcomeStatus::NotEarned;
    else if ( judgment.rawEarned >= criterion.maxPoints - 1e-12 )
        judgment.status = OutcomeStatus::Earned;
    else
        judgment.status = OutcomeStatus::Partial;

    // Reason-chain invariant (ADR 0174 §4): a non-full outcome always
    // carries at least one slug. Two teacher-legal rubric shapes would
    // otherwise fall through silently: declared concept points that do not
    // sum to the criterion maximum (all concepts hit, points still short),
    // and misconception-only criteria whose patterns never matched.
    if ( judgment.status != OutcomeStatus::Earned && judgment.reasonCodes.empty() ) {
        judgment.reasonCodes.push_back( "grader:answer-points-short" );
        judgment.explanation +=
            ( judgment.explanation.empty() ? std::string {} : std::string { " " } ) +
            "the criterion's declared concept points do not reach its maximum; the shortfall is not earned";
    }
    if ( judgment.explanation.empty() )
        judgment.explanation = "answer for question '" + criterion.answer.questionId +
                               "' addressed all declared concepts";
    return judgment;
}

// ---------------------------------------------------------------------------
// Required stages
// ---------------------------------------------------------------------------

StageOutcome match::judgeStageRequirement( const StageRequirement &requirement,
                                           const EvidenceIndex &index, const GradingRubric &rubric )
{
    StageOutcome outcome;
    outcome.stageKey = requirement.stageKey;

    auto candidates = satisfyingStageEvidence( requirement.stageKey, rubric, index );
    if ( candidates.empty() ) {
        outcome.explanation = "no stage evidence for key '" + requirement.stageKey + "'" +
                              ( requirement.expectedState.empty()
                                    ? std::string {}
                                    : " in state '" + requirement.expectedState + "'" );
        return outcome;
    }

    if ( requirement.orderedAfter.empty() ) {
        outcome.satisfied = true;
        for ( const GradeEvidenceItem *item : candidates )
            outcome.evidenceIds.push_back( item->evidenceId );
        outcome.explanation = "stage '" + requirement.stageKey + "' satisfied by recorded evidence";
        return outcome;
    }

    std::vector<const GradeEvidenceItem *> cited;
    bool sawValidInversion = false;
    const SequenceVerdict verdict =
        checkSequencing( requirement.stageKey, candidates, requirement.orderedAfter, rubric, index, cited,
                         &sawValidInversion );
    if ( verdict == SequenceVerdict::Satisfied ) {
        outcome.satisfied = true;
        for ( const GradeEvidenceItem *item : cited )
            outcome.evidenceIds.push_back( item->evidenceId );
        std::sort( outcome.evidenceIds.begin(), outcome.evidenceIds.end() );
        outcome.evidenceIds.erase( std::unique( outcome.evidenceIds.begin(), outcome.evidenceIds.end() ),
                                   outcome.evidenceIds.end() );
        outcome.explanation = "stage '" + requirement.stageKey + "' satisfied in the declared order";
    }
    else if ( verdict == SequenceVerdict::Unprovable )
    {
        outcome.explanation = "the declared order for stage '" + requirement.stageKey +
                              "' cannot be proven from the recorded timestamps";
        if ( sawValidInversion )
            outcome.explanation += "; another timestamped record contradicts that order";
    }
    else
    {
        bool prereqMissing = false;
        for ( const std::string &after : requirement.orderedAfter )
            if ( satisfyingStageEvidence( after, rubric, index ).empty() )
                prereqMissing = true;
        outcome.explanation = prereqMissing
                                  ? "a prerequisite stage of '" + requirement.stageKey + "' was never satisfied"
                                  : "recorded evidence contradicts the declared order for stage '" +
                                        requirement.stageKey + "'";
    }
    return outcome;
}

} // namespace sicnu::grader
