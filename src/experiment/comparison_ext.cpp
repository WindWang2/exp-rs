// comparison_ext.cpp — see comparison_ext.h for the contract.
#include "comparison_ext.h"
#include <QJsonArray>

#include "../dataset/label_schema.h"

#include <algorithm>
#include <cmath>

namespace sicnu::experiment
{

namespace
{

QStringList sortedDiff( const QStringList &a, const QStringList &b )
{
    QStringList onlyB;
    for ( const QString &value : b )
        if ( !a.contains( value ) )
            onlyB.append( value );
    onlyB.sort();
    return onlyB;
}

} // namespace

QJsonObject ProtocolCompatibility::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "compatible" ), compatible );
    json.insert( QStringLiteral( "differences" ), QJsonArray::fromStringList( differences ) );
    return json;
}

ProtocolCompatibility compareProtocols( const EvaluationProtocol &a, const EvaluationProtocol &b )
{
    ProtocolCompatibility result;
    result.compatible = true;
    auto check = [ & ]( const QString &dimension, bool differs, const QString &detail ) {
        if ( !differs )
            return;
        result.compatible = false;
        result.differences.append( QStringLiteral( "%1: %2" ).arg( dimension, detail ) );
    };
    check( QStringLiteral( "dataset_version" ), a.datasetVersionId() != b.datasetVersionId(),
           QStringLiteral( "%1 vs %2" ).arg( a.datasetVersionId(), b.datasetVersionId() ) );
    check( QStringLiteral( "split_manifest" ), a.splitManifestId() != b.splitManifestId(),
           QStringLiteral( "%1 vs %2" ).arg( a.splitManifestId(), b.splitManifestId() ) );
    check( QStringLiteral( "subset" ), a.subset() != b.subset(),
           QStringLiteral( "%1 vs %2" ).arg( a.subset(), b.subset() ) );
    QStringList sortedA = a.ignoreLabels();
    QStringList sortedB = b.ignoreLabels();
    sortedA.sort();
    sortedB.sort();
    const bool ignoreDiff = sortedA != sortedB;
    check( QStringLiteral( "ignore_labels" ), ignoreDiff,
           QStringLiteral( "%1 vs %2" )
               .arg( a.ignoreLabels().join( QLatin1Char( ',' ) ),
                     b.ignoreLabels().join( QLatin1Char( ',' ) ) ) );
    check( QStringLiteral( "mask" ), a.maskRef() != b.maskRef(),
           QStringLiteral( "%1 vs %2" ).arg( a.maskRef(), b.maskRef() ) );
    check( QStringLiteral( "iou_threshold" ),
           a.iouThreshold() != b.iouThreshold(),
           QStringLiteral( "%1 vs %2" ).arg( a.iouThreshold() ).arg( b.iouThreshold() ) );
    check( QStringLiteral( "confidence_threshold" ),
           a.confidenceThreshold() != b.confidenceThreshold(),
           QStringLiteral( "%1 vs %2" )
               .arg( a.confidenceThreshold() )
               .arg( b.confidenceThreshold() ) );
    check( QStringLiteral( "aggregation" ), a.aggregation() != b.aggregation(),
           QStringLiteral( "%1 vs %2" ).arg( a.aggregation(), b.aggregation() ) );
    return result;
}

QJsonObject SchemaCompatibility::toJson() const
{
    QJsonObject json;
    static const char *verdictNames[] = { "compatible", "compatible_with_differences",
                                          "not_comparable" };
    json.insert( QStringLiteral( "verdict" ),
                 QString::fromUtf8( verdictNames[int( verdict )] ) );
    json.insert( QStringLiteral( "added_codes" ), QJsonArray::fromStringList( addedCodes ) );
    json.insert( QStringLiteral( "removed_codes" ), QJsonArray::fromStringList( removedCodes ) );
    json.insert( QStringLiteral( "reasons" ), QJsonArray::fromStringList( reasons ) );
    return json;
}

SchemaCompatibility compareLabelSchemas( const sicnu::dataset::LabelSchema &a,
                                         const sicnu::dataset::LabelSchema &b )
{
    SchemaCompatibility result;
    if ( a.schemaId() == b.schemaId() && a.version() == b.version() )
    {
        result.verdict = SchemaCompatibility::Verdict::Compatible;
        return result;
    }

    QStringList codesA;
    for ( const auto &klass : a.classes() )
        codesA.append( klass.code() );
    QStringList codesB;
    for ( const auto &klass : b.classes() )
        codesB.append( klass.code() );
    result.addedCodes = sortedDiff( codesA, codesB );
    result.removedCodes = sortedDiff( codesB, codesA );

    if ( !a.schemaId().isEmpty() && !b.schemaId().isEmpty() && a.schemaId() != b.schemaId() )
    {
        result.verdict = SchemaCompatibility::Verdict::NotComparable;
        result.reasons.append( QStringLiteral( "different schema identities: %1 vs %2" )
                                   .arg( a.schemaId(), b.schemaId() ) );
        return result;
    }
    if ( !result.removedCodes.isEmpty() )
    {
        result.verdict = SchemaCompatibility::Verdict::NotComparable;
        result.reasons.append( QStringLiteral( "classes removed: %1" )
                                   .arg( result.removedCodes.join( QLatin1String( ", " ) ) ) );
        return result;
    }
    if ( a.schemaId() == b.schemaId() && a.version() != b.version() )
        result.reasons.append( QStringLiteral( "same schema, version %1 vs %2" )
                                   .arg( a.version() )
                                   .arg( b.version() ) );
    if ( !result.addedCodes.isEmpty() )
    {
        result.verdict = SchemaCompatibility::Verdict::CompatibleWithDifferences;
        result.reasons.append( QStringLiteral( "classes added: %1" )
                                   .arg( result.addedCodes.join( QLatin1String( ", " ) ) ) );
        return result;
    }
    result.verdict = SchemaCompatibility::Verdict::Compatible;
    return result;
}

QJsonObject PairedMetricDelta::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "metric" ), metric );
    json.insert( QStringLiteral( "a" ), valueA );
    json.insert( QStringLiteral( "b" ), valueB );
    json.insert( QStringLiteral( "delta" ), delta );
    if ( supportA >= 0 )
        json.insert( QStringLiteral( "support_a" ), supportA );
    if ( supportB >= 0 )
        json.insert( QStringLiteral( "support_b" ), supportB );
    if ( insufficientSupport )
        json.insert( QStringLiteral( "insufficient_support" ), true );
    return json;
}

QJsonObject PairedRunSummary::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "protocols_compatible" ), protocolsCompatible );
    json.insert( QStringLiteral( "schemas_compatible" ), schemasCompatible );
    QJsonArray deltaArray;
    for ( const auto &delta : deltas )
        deltaArray.append( delta.toJson() );
    json.insert( QStringLiteral( "deltas" ), deltaArray );
    json.insert( QStringLiteral( "notes" ), QJsonArray::fromStringList( notes ) );
    return json;
}

namespace
{

/// Recursively flattens numeric leaves; per-class objects keyed by class code
/// stay nested as structured (class code, metric) pairs (#1056) — class codes
/// may contain "::" (LabelSchema::validate only requires non-empty), so the
/// previous "code::metric" string encoding was ambiguous (right-splitting
/// cannot disambiguate codes vs metric names either) and colliding keys
/// silently overwrote each other. The "family::code::metric" strings that
/// reach PairedMetricDelta::metric are presentation only.
void flattenMetrics( const QJsonObject &object, const QString &prefix,
                     QHash<QString, double> &scalars,
                     QHash<QString, QHash<QPair<QString, QString>, double>> &perClass,
                     QHash<QString, QHash<QString, qint64>> &perClassSupport,
                     QStringList *arrayPaths, QStringList *invalidSupportPaths )
{
    for ( auto it = object.constBegin(); it != object.constEnd(); ++it )
    {
        const QString key = prefix.isEmpty() ? it.key() : prefix + QLatin1String( "::" ) + it.key();
        const QJsonValue value = it.value();
        if ( value.isDouble() )
        {
            scalars.insert( key, value.toDouble() );
        }
        else if ( value.isArray() )
        {
            // Recorded but shape-excluded from paired deltas (#1333 item 1):
            // the caller receives the path list so the summary can name what
            // it could not pair.
            if ( arrayPaths )
                arrayPaths->append( key );
        }
        else if ( value.isObject() )
        {
            const QJsonObject child = value.toObject();
            // Per-class document convention: {"water": {"iou":…, "support":…}}
            bool classLike = !child.isEmpty();
            for ( auto cit = child.constBegin(); cit != child.constEnd(); ++cit )
            {
                if ( !cit.value().isObject() )
                {
                    classLike = false;
                    break;
                }
            }
            if ( classLike )
            {
                for ( auto cit = child.constBegin(); cit != child.constEnd(); ++cit )
                {
                    const QJsonObject classDoc = cit.value().toObject();
                    for ( auto mit = classDoc.constBegin(); mit != classDoc.constEnd(); ++mit )
                    {
                        if ( mit.value().isDouble() )
                        {
                            if ( mit.key() == QLatin1String( "support" ) )
                            {
                                // JSON supports are integer counts. Truncating
                                // a fractional value, accepting a negative one,
                                // or casting an out-of-range double corrupts the
                                // support gate (and the out-of-range cast is
                                // undefined). Invalid support is unknown (-1)
                                // and is disclosed by the caller as a note.
                                const double support = mit.value().toDouble();
                                constexpr double kExactIntegerLimit = 9007199254740992.0; // 2^53
                                if ( std::isfinite( support ) && std::floor( support ) == support &&
                                     support >= 0.0 && support < kExactIntegerLimit )
                                    perClassSupport[key][cit.key()] = qint64( support );
                                else if ( invalidSupportPaths )
                                    invalidSupportPaths->append( key + QLatin1String( "::" ) +
                                                                 cit.key() + QLatin1String( "::support" ) );
                            }
                            else
                                perClass[key][qMakePair( cit.key(), mit.key() )] =
                                    mit.value().toDouble();
                        }
                    }
                }
            }
            else
            {
                flattenMetrics( child, key, scalars, perClass, perClassSupport,
                                arrayPaths, invalidSupportPaths );
            }
        }
    }
}

} // namespace

PairedRunSummary pairedRunComparison( const MetricRecord &a, const MetricRecord &b,
                                      const SchemaCompatibility *schemaCompat,
                                      qint64 minTestClassSupport )
{
    PairedRunSummary summary;
    const auto protocolCompat = compareProtocols( a.protocol, b.protocol );
    summary.protocolsCompatible = protocolCompat.compatible;
    if ( !protocolCompat.compatible )
        summary.notes.append(
            QStringLiteral( "protocols differ; deltas are reported but are NOT comparable"
                            " evidence" ) );
    summary.schemasCompatible =
        !schemaCompat ||
        schemaCompat->verdict != SchemaCompatibility::Verdict::NotComparable;

    QHash<QString, double> scalarsA;
    QHash<QString, double> scalarsB;
    QHash<QString, QHash<QPair<QString, QString>, double>> perClassA;
    QHash<QString, QHash<QPair<QString, QString>, double>> perClassB;
    QHash<QString, QHash<QString, qint64>> supportA;
    QHash<QString, QHash<QString, qint64>> supportB;
    QStringList arrayPathsA;
    QStringList arrayPathsB;
    QStringList invalidSupportA;
    QStringList invalidSupportB;
    flattenMetrics( a.metrics, QString(), scalarsA, perClassA, supportA, &arrayPathsA,
                    &invalidSupportA );
    flattenMetrics( b.metrics, QString(), scalarsB, perClassB, supportB, &arrayPathsB,
                    &invalidSupportB );

    // Scalar leaves present in both documents.
    QStringList scalarNames;
    for ( auto it = scalarsA.constBegin(); it != scalarsA.constEnd(); ++it )
        if ( scalarsB.contains( it.key() ) )
            scalarNames.append( it.key() );
    scalarNames.sort();
    for ( const QString &name : scalarNames )
    {
        PairedMetricDelta delta;
        delta.metric = name;
        delta.valueA = scalarsA.value( name );
        delta.valueB = scalarsB.value( name );
        delta.delta = delta.valueB - delta.valueA;
        summary.deltas.append( delta );
    }

    // Per-class leaves: matched by (family, class code), with support gates.
    // Families are iterated in sorted order so the summary layout is
    // deterministic across processes (QHash iteration order is seeded).
    QStringList matchedFamilies;
    for ( auto it = perClassA.constBegin(); it != perClassA.constEnd(); ++it )
        if ( perClassB.contains( it.key() ) )
            matchedFamilies.append( it.key() );
    matchedFamilies.sort();
    for ( const QString &family : matchedFamilies )
    {
        const auto &classMetricsA = perClassA.value( family );
        const auto &classMetricsB = perClassB.value( family );
        QList<QPair<QString, QString>> metricNames;
        for ( auto mit = classMetricsA.constBegin(); mit != classMetricsA.constEnd(); ++mit )
            if ( classMetricsB.contains( mit.key() ) )
                metricNames.append( mit.key() );
        std::sort( metricNames.begin(), metricNames.end() );
        for ( const auto &classMetric : metricNames )
        {
            const QString &code = classMetric.first;
            const QString &metric = classMetric.second;
            PairedMetricDelta delta;
            delta.metric = family + QLatin1String( "::" ) + code +
                           QLatin1String( "::" ) + metric;
            delta.valueA = classMetricsA.value( classMetric );
            delta.valueB = classMetricsB.value( classMetric );
            delta.delta = delta.valueB - delta.valueA;
            // Support is keyed by the exact class code: a code containing
            // "::" resolves here without any string splitting.
            const qint64 familySupportA = supportA.value( family ).value( code, -1 );
            const qint64 familySupportB = supportB.value( family ).value( code, -1 );
            delta.supportA = familySupportA;
            delta.supportB = familySupportB;
            // Present-but-malformed support resolves to -1 too, but it is
            // DISCLOSED as an invalid_support note below and — per the
            // F-S-experiment-01-06 contract — does not trip the gate.
            const QString supportLeaf =
                family + QLatin1String( "::" ) + code + QLatin1String( "::support" );
            const bool invalidReportedA = invalidSupportA.contains( supportLeaf );
            const bool invalidReportedB = invalidSupportB.contains( supportLeaf );
            if ( familySupportA >= 0 && familySupportA < minTestClassSupport )
                delta.insufficientSupport = true;
            if ( familySupportB >= 0 && familySupportB < minTestClassSupport )
                delta.insufficientSupport = true;
            // EN-26-F06: an ABSENT support value (-1 with no invalid_support
            // disclosure — the key, the class or the whole family is simply
            // not there) cannot prove the threshold was met — that is
            // insufficient EVIDENCE, not sufficient support. The -1 lookup
            // used to pass the gate silently. Only enforced while the gate
            // is active (threshold > 0).
            if ( minTestClassSupport > 0 )
            {
                if ( familySupportA < 0 && !invalidReportedA )
                    delta.insufficientSupport = true;
                if ( familySupportB < 0 && !invalidReportedB )
                    delta.insufficientSupport = true;
            }
            summary.deltas.append( delta );
        }
    }

    // Structural asymmetry made explicit (#1333 item 1): a logical metric
    // that exists on BOTH sides but lands in different shapes (scalar leaf
    // vs per-class document, or an array neither side could pair) produces
    // no delta — it used to vanish with no trace. Each affected path is
    // named in a typed note; the delta tables stay honest about being
    // partial. Bounded so a hostile document cannot flood the notes.
    QStringList mismatches;
    const auto scalarUnderFamily = []( const QHash<QString, double> &scalars,
                                       const QString &family ) {
        const QString prefix = family + QLatin1String( "::" );
        for ( auto it = scalars.constBegin(); it != scalars.constEnd(); ++it )
            if ( it.key().startsWith( prefix ) )
                return true;
        return false;
    };
    for ( auto it = scalarsA.constBegin(); it != scalarsA.constEnd(); ++it )
        if ( !scalarsB.contains( it.key() ) &&
             perClassB.contains( it.key().section( QLatin1String( "::" ), 0, 0 ) ) )
            mismatches.append( it.key() );
    for ( auto it = scalarsB.constBegin(); it != scalarsB.constEnd(); ++it )
        if ( !scalarsA.contains( it.key() ) &&
             perClassA.contains( it.key().section( QLatin1String( "::" ), 0, 0 ) ) )
            mismatches.append( it.key() );
    for ( auto it = perClassA.constBegin(); it != perClassA.constEnd(); ++it )
        if ( !perClassB.contains( it.key() ) && scalarUnderFamily( scalarsB, it.key() ) )
            mismatches.append( it.key() );
    for ( auto it = perClassB.constBegin(); it != perClassB.constEnd(); ++it )
        if ( !perClassA.contains( it.key() ) && scalarUnderFamily( scalarsA, it.key() ) &&
             !mismatches.contains( it.key() ) )
            mismatches.append( it.key() );
    mismatches.sort();
    mismatches.erase( std::unique( mismatches.begin(), mismatches.end() ),
                      mismatches.end() );
    constexpr int kMaxMismatchNotes = 16;
    for ( int i = 0; i < mismatches.size() && i < kMaxMismatchNotes; ++i )
    {
        summary.notes.append(
            QStringLiteral( "structure_mismatch:%1 (scalar leaf on one side, per-class"
                            " document on the other — no paired delta exists)" )
                .arg( mismatches.at( i ) ) );
    }
    if ( mismatches.size() > kMaxMismatchNotes )
        summary.notes.append( QStringLiteral( "structure_mismatch_count:%1" )
                                  .arg( mismatches.size() ) );

    QStringList arrayPaths = arrayPathsA + arrayPathsB;
    arrayPaths.sort();
    arrayPaths.erase( std::unique( arrayPaths.begin(), arrayPaths.end() ),
                      arrayPaths.end() );
    for ( int i = 0; i < arrayPaths.size() && i < kMaxMismatchNotes; ++i )
    {
        summary.notes.append(
            QStringLiteral( "array_excluded:%1 (array-valued metrics are recorded but"
                            " never paired)" )
                .arg( arrayPaths.at( i ) ) );
    }

    QStringList invalidSupports = invalidSupportA + invalidSupportB;
    invalidSupports.sort();
    invalidSupports.erase( std::unique( invalidSupports.begin(), invalidSupports.end() ),
                           invalidSupports.end() );
    for ( int i = 0; i < invalidSupports.size() && i < kMaxMismatchNotes; ++i )
    {
        summary.notes.append(
            QStringLiteral( "invalid_support:%1 (support must be an integer in [0,2^53);"
                            " treated as unknown)" )
                .arg( invalidSupports.at( i ) ) );
    }
    if ( invalidSupports.size() > kMaxMismatchNotes )
        summary.notes.append( QStringLiteral( "invalid_support_count:%1" )
                                  .arg( invalidSupports.size() ) );

    if ( !summary.protocolsCompatible || !summary.schemasCompatible )
        summary.notes.append( QStringLiteral(
            "paired comparison requires equal evaluation protocols and comparable"
            " class schemas; consult the flags before citing any delta" ) );
    return summary;
}

} // namespace sicnu::experiment
