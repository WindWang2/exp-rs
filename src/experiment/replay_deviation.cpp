// replay_deviation.cpp — Replay deviation reporting (goal M7).
//
// Pure read-side projection over two recorded runs. The Incomplete verdict
// exists because "cannot tell" is a scientific answer; inventing a verdict
// from partial evidence is not.
#include "replay_deviation.h"

#include <QJsonArray>

namespace sicnu::experiment
{

using sicnu::data::Diagnostic;
using sicnu::data::DiagnosticSeverity;
using sicnu::data::Result;

namespace
{

Diagnostic deviationError( const QString &message )
{
    return Diagnostic{ QStringLiteral( "experiment.replay_unknown_run" ), message,
                       DiagnosticSeverity::Error };
}

// --- v2: domain attribution + remediation for every deviation ---------------

ReplayDeviationDomain domainOf( const QString &dimension )
{
    if ( dimension == QLatin1String( "dataset" ) || dimension == QLatin1String( "split" ) )
        return ReplayDeviationDomain::Data;
    if ( dimension == QLatin1String( "model" ) )
        return ReplayDeviationDomain::Model;
    if ( dimension == QLatin1String( "environment" ) )
        return ReplayDeviationDomain::Environment;
    // config / seed / algorithm and the artifacts / runtime diagnostics all
    // describe the experiment's own execution record.
    return ReplayDeviationDomain::Experiment;
}

QString remediationFor( const QString &dimension, bool identityPin )
{
    if ( dimension == QLatin1String( "dataset" ) )
        return QStringLiteral(
            "pin the original dataset version id before replaying (the replay must "
            "read the same dataset version, not a re-imported sibling)" );
    if ( dimension == QLatin1String( "split" ) )
        return QStringLiteral(
            "regenerate the split from the recorded split manifest/seed instead of "
            "re-partitioning, so train/holdout membership is identical" );
    if ( dimension == QLatin1String( "model" ) )
        return QStringLiteral(
            "resolve the same model identity@version and content digest before "
            "replaying; a re-trained or re-serialized model is a different model" );
    if ( dimension == QLatin1String( "algorithm" ) )
        return QStringLiteral(
            "run the same algorithm/operator version as the original (the revision "
            "pin is part of the experiment identity)" );
    if ( dimension == QLatin1String( "config" ) )
        return QStringLiteral(
            "diff the canonical parameter JSON of both runs and align the replay "
            "with the recorded configuration" );
    if ( dimension == QLatin1String( "seed" ) )
        return QStringLiteral( "re-run with the recorded random seed" );
    if ( dimension == QLatin1String( "environment" ) )
        return QStringLiteral(
            "environment drift is reported, not punished; align the drifted fields "
            "only when the experiment declares Strict determinism" );
    if ( dimension == QLatin1String( "artifacts" ) )
        return QStringLiteral(
            "output digests differ on otherwise-equal identity: compare the two "
            "artifact sets directly (this is a record, not an identity break)" );
    if ( dimension == QLatin1String( "runtime" ) )
        return QStringLiteral(
            "wall time beyond the jitter policy on otherwise-equal identity: "
            "informational only — performance reruns are expected to drift" );
    if ( dimension == QLatin1String( "result" ) )
        return QStringLiteral(
            "all identity pins are equal but the result fingerprints differ under "
            "Strict determinism: audit threading/vendor-kernel nondeterminism or "
            "declare the true determinism grade in the run record" );
    return identityPin
             ? QStringLiteral( "align this identity pin with the recorded original "
                               "before treating the replay as the same experiment" )
             : QStringLiteral( "review the recorded diagnostic before consuming the replay" );
}

/// Appends one deviation in BOTH forms: the exact v1 human string (kept
/// byte-identical for existing consumers) and the typed v2 entry.
void appendDeviation( ReplayDeviationReport &report, const QString &dimension,
                      bool identityPin, const QString &v1String, const QString &detail )
{
    report.deviations.append( v1String );
    ReplayDeviationEntry entry;
    entry.dimension = dimension;
    entry.domain = domainOf( dimension );
    entry.identityPin = identityPin;
    entry.detail = detail;
    entry.remediation = remediationFor( dimension, identityPin );
    report.deviationDetails.append( entry );
}

void collectEnvironmentDrift( const ExperimentRun &original, const ExperimentRun &replay,
                              QJsonObject &drift )
{
    // Field-level drift, not a diff of the two top-level serialization
    // buckets. Keys are namespaced because a platform field and an
    // allowlisted environment variable may share the same spelling:
    //   field:<name> → {original, replay}
    //   env:<name>   → {original, replay}
    const RunEnvironment originalEnvironment = original.environment().redacted();
    const RunEnvironment replayEnvironment = replay.environment().redacted();
    const QJsonObject originalFields = originalEnvironment.fields();
    const QJsonObject replayFields = replayEnvironment.fields();

    QStringList fieldNames;
    for ( auto it = originalFields.constBegin(); it != originalFields.constEnd(); ++it )
        fieldNames.append( it.key() );
    for ( auto it = replayFields.constBegin(); it != replayFields.constEnd(); ++it )
    {
        if ( !fieldNames.contains( it.key() ) )
            fieldNames.append( it.key() );
    }
    fieldNames.sort();
    for ( const QString &name : fieldNames )
    {
        const QJsonValue before = originalFields.value( name );
        const QJsonValue after = replayFields.value( name );
        if ( before == after )
            continue;
        QJsonObject entry;
        entry.insert( QStringLiteral( "original" ), before );
        entry.insert( QStringLiteral( "replay" ), after );
        drift.insert( QStringLiteral( "field:%1" ).arg( name ), entry );
    }

    const QHash<QString, QString> originalVariables = originalEnvironment.envVariables();
    const QHash<QString, QString> replayVariables = replayEnvironment.envVariables();
    QStringList variableNames;
    for ( auto it = originalVariables.constBegin(); it != originalVariables.constEnd(); ++it )
        variableNames.append( it.key() );
    for ( auto it = replayVariables.constBegin(); it != replayVariables.constEnd(); ++it )
    {
        if ( !variableNames.contains( it.key() ) )
            variableNames.append( it.key() );
    }
    variableNames.sort();
    for ( const QString &name : variableNames )
    {
        const QString before = originalVariables.value( name );
        const QString after = replayVariables.value( name );
        const bool presentBefore = originalVariables.contains( name );
        const bool presentAfter = replayVariables.contains( name );
        if ( presentBefore == presentAfter && before == after )
            continue;
        QJsonObject entry;
        entry.insert( QStringLiteral( "original" ),
                      presentBefore ? QJsonValue( before ) : QJsonValue() );
        entry.insert( QStringLiteral( "replay" ),
                      presentAfter ? QJsonValue( after ) : QJsonValue() );
        drift.insert( QStringLiteral( "env:%1" ).arg( name ), entry );
    }
}

} // namespace

namespace
{

QString domainToString( ReplayDeviationDomain domain )
{
    switch ( domain )
    {
        case ReplayDeviationDomain::Data:
            return QStringLiteral( "data" );
        case ReplayDeviationDomain::Model:
            return QStringLiteral( "model" );
        case ReplayDeviationDomain::Experiment:
            return QStringLiteral( "experiment" );
        case ReplayDeviationDomain::Environment:
            return QStringLiteral( "environment" );
    }
    return QStringLiteral( "experiment" );
}

} // namespace

QJsonObject ReplayDeviationEntry::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "dimension" ), dimension );
    json.insert( QStringLiteral( "domain" ), domainToString( domain ) );
    json.insert( QStringLiteral( "identity_pin" ), identityPin );
    json.insert( QStringLiteral( "detail" ), detail );
    json.insert( QStringLiteral( "remediation" ), remediation );
    return json;
}

QJsonObject ReplayDeviationReport::toJson() const
{
    const auto verdictString = []( Verdict verdict ) {
        switch ( verdict )
        {
            case Verdict::Identical:
                return QStringLiteral( "identical" );
            case Verdict::Equivalent:
                return QStringLiteral( "equivalent" );
            case Verdict::Deviated:
                return QStringLiteral( "deviated" );
            case Verdict::Incomplete:
                return QStringLiteral( "incomplete" );
        }
        return QStringLiteral( "incomplete" );
    };

    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), kReplayDeviationSchemaVersion );
    json.insert( QStringLiteral( "verdict" ), verdictString( verdict ) );
    json.insert( QStringLiteral( "original_run_id" ), originalRunId );
    json.insert( QStringLiteral( "replay_run_id" ), replayRunId );
    json.insert( QStringLiteral( "pin_comparison" ), pinComparison );
    json.insert( QStringLiteral( "metric_delta" ), metricDelta );
    json.insert( QStringLiteral( "environment_drift" ), environmentDrift );
    json.insert( QStringLiteral( "deviations" ),
                 QJsonArray::fromStringList( deviations ) );
    QJsonArray details;
    for ( const ReplayDeviationEntry &entry : deviationDetails )
        details.append( entry.toJson() );
    json.insert( QStringLiteral( "deviation_details" ), details );
    json.insert( QStringLiteral( "evidence_gaps" ),
                 QJsonArray::fromStringList( evidenceGaps ) );
    return json;
}

ReplayDeviationAnalyzer::ReplayDeviationAnalyzer( ExperimentStore &store )
    : m_store( &store )
{
}

Result<ReplayDeviationReport> ReplayDeviationAnalyzer::analyze( const QString &originalRunId,
                                                                const QString &replayRunId ) const
{
    // This is a decision path, not a display projection: corrupt rows must
    // stay corrupt evidence instead of collapsing into "not in the store".
    // Only a genuine experiment.run_not_found is rephrased in the replay
    // vocabulary; store/corruption diagnostics propagate byte-for-byte.
    const auto original = m_store->runRecordById( originalRunId );
    if ( !original )
    {
        const auto &diagnostics = original.diagnostics();
        if ( !diagnostics.isEmpty() &&
             diagnostics.constFirst().code != QLatin1String( "experiment.run_not_found" ) )
            return Result<ReplayDeviationReport>::failure( diagnostics );
        return Result<ReplayDeviationReport>::failure(
            deviationError( QStringLiteral( "original run %1 is not in the store" )
                                .arg( originalRunId ) ) );
    }
    const auto replay = m_store->runRecordById( replayRunId );
    if ( !replay )
    {
        const auto &diagnostics = replay.diagnostics();
        if ( !diagnostics.isEmpty() &&
             diagnostics.constFirst().code != QLatin1String( "experiment.run_not_found" ) )
            return Result<ReplayDeviationReport>::failure( diagnostics );
        return Result<ReplayDeviationReport>::failure(
            deviationError( QStringLiteral( "replay run %1 is not in the store" )
                                .arg( replayRunId ) ) );
    }

    ReplayDeviationReport report;
    report.originalRunId = originalRunId;
    report.replayRunId = replayRunId;

    const RunComparison comparison = RunComparison::compare( original.value(), replay.value() );
    report.pinComparison = comparison.toJson();

    // Only IDENTITY pins drive the verdict. The M6 artifacts/runtime
    // dimensions ride the comparison as diagnostics (review round 1): wall
    // time beyond the jitter policy or an output-digest drift on equal pins
    // is reported, but must not flip a same-identity replay to "deviated" —
    // that verdict is reserved for identity, per the header contract.
    // #1772 (WE-09): environment is NOT an unconditional identity pin. The
    // remediation text has always promised "environment drift is reported,
    // not punished; align only when the experiment declares Strict
    // determinism" — the judgement now matches the text: env drift is an
    // identity deviation only when BOTH runs declare Strict determinism
    // (the same policy the result-fingerprint ladder below applies);
    // otherwise it is a deviation of record that cannot flip the verdict.
    const bool bothStrict = original->determinism() == DeterminismGrade::Strict &&
                            replay->determinism() == DeterminismGrade::Strict;
    static const QStringList kIdentityDimensions{
        QStringLiteral( "dataset" ), QStringLiteral( "split" ),
        QStringLiteral( "model" ),   QStringLiteral( "algorithm" ),
        QStringLiteral( "config" ),  QStringLiteral( "seed" ),
    };
    bool identityDiffers = false;
    for ( const RunDiffItem &item : comparison.dimensions )
    {
        if ( !item.differs )
            continue;
        const bool isIdentity = item.dimension == QStringLiteral( "environment" )
                                    ? bothStrict
                                    : kIdentityDimensions.contains( item.dimension );
        if ( isIdentity )
        {
            identityDiffers = true;
            appendDeviation(
                report, item.dimension, true,
                QStringLiteral( "pin '%1' differs: %2" ).arg( item.dimension, item.detail ),
                item.detail );
        }
        else if ( item.dimension == QStringLiteral( "environment" )
                  || !kIdentityDimensions.contains( item.dimension ) )
        {
            appendDeviation(
                report, item.dimension, false,
                QStringLiteral( "diagnostic '%1' differs: %2" ).arg( item.dimension, item.detail ),
                item.detail );
        }
    }

    // Evidence completeness gates the verdict strength.
    if ( original->status() != RunStatus::Completed ||
         replay->status() != RunStatus::Completed )
        report.evidenceGaps.append( QStringLiteral( "both runs must be Completed" ) );
    if ( original->artifacts().isEmpty() || replay->artifacts().isEmpty() )
        report.evidenceGaps.append( QStringLiteral( "artifact evidence missing on one side" ) );

    collectEnvironmentDrift( original.value(), replay.value(), report.environmentDrift );
    // The comparison pass above already records the environment dimension
    // exactly once (as identity under mutual Strict determinism, otherwise
    // as a diagnostic). The field-level object is the structured breakdown
    // behind that single deviation; appending one deviation per field here
    // double-counted the same environmental evidence in both deviations[]
    // and deviationDetails[].

    if ( !report.evidenceGaps.isEmpty() )
    {
        report.verdict = ReplayDeviationReport::Verdict::Incomplete;
    }
    else if ( identityDiffers )
    {
        // Identity-only gate, per the header contract: "deviated" means at
        // least one identity pin differs. The artifacts/runtime diagnostics
        // above ride along as deviations of record — wall time beyond the
        // jitter policy or a digest-set drift on equal pins is reported, but
        // never flips a same-identity replay by itself.
        report.verdict = ReplayDeviationReport::Verdict::Deviated;
    }
    else if ( original->resultFingerprint() == replay->resultFingerprint() )
    {
        report.verdict = ReplayDeviationReport::Verdict::Identical;
        report.metricDelta = comparison.metricDiff( original.value(), replay.value() );
    }
    else if ( original->determinism() != DeterminismGrade::Strict ||
              replay->determinism() != DeterminismGrade::Strict )
    {
        // Same identity, different outputs: legitimate only under a declared
        // determinism grade below Strict (either side claiming Strict makes
        // the mismatch a deviation).
        report.verdict = ReplayDeviationReport::Verdict::Equivalent;
        report.metricDelta = comparison.metricDiff( original.value(), replay.value() );
    }
    else
    {
        report.verdict = ReplayDeviationReport::Verdict::Deviated;
        appendDeviation(
            report, QStringLiteral( "result" ), true,
            QStringLiteral( "result fingerprints differ under Strict determinism" ),
            QStringLiteral( "result fingerprints differ under Strict determinism" ) );
    }
    return Result<ReplayDeviationReport>::success( report );
}

} // namespace sicnu::experiment
