#include "experiment_studio/studio_export.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include "platform/durable_sidecar.h"
#include <QRegularExpression>
#include <QTextStream>

namespace sicnu::experiment_studio
{

namespace
{
/// Offline export bundles are teaching artifacts, not unbounded byte sinks.
/// 16 MiB matches the provenance-document discipline elsewhere in the
/// experiment surface and keeps hostile files out of memory.
constexpr qint64 kStudioExportMaxBytes = 16LL * 1024 * 1024;
}

QJsonObject StudioExportBundle::toJson() const
{
    QJsonObject o;
    o.insert( QStringLiteral( "schema" ), schema );
    o.insert( QStringLiteral( "document_type" ), QStringLiteral( "sicnu.experiment_studio.export/1" ) );
    o.insert( QStringLiteral( "study_id" ), studyId );
    QJsonArray runs;
    for ( const QString &id : runIds )
        runs.append( id );
    o.insert( QStringLiteral( "run_ids" ), runs );
    o.insert( QStringLiteral( "study_report" ), studyReport );
    o.insert( QStringLiteral( "fault_teaching" ), faultTeaching );
    o.insert( QStringLiteral( "first_divergence" ), firstDivergence );
    o.insert( QStringLiteral( "designer" ), designer );
    o.insert( QStringLiteral( "run_matrix" ), runMatrix );
    if ( !submission.isEmpty() )
        o.insert( QStringLiteral( "submission" ), submission );
    if ( !metricCells.isEmpty() )
        o.insert( QStringLiteral( "metric_cells" ), metricCells );
    QJsonArray caps;
    for ( const QString &c : capsuleRefs )
        caps.append( c );
    o.insert( QStringLiteral( "capsule_refs" ), caps );
    o.insert( QStringLiteral( "csv_run_table" ), csvRunTable );
    QJsonArray iss;
    for ( const QString &s : issues )
        iss.append( s );
    o.insert( QStringLiteral( "issues" ), iss );
    return o;
}

Result<StudioExportBundle> StudioExportBundle::fromJson( const QJsonObject &json )
{
    const QString schema = json.value( QStringLiteral( "schema" ) ).toString();
    const QString docType = json.value( QStringLiteral( "document_type" ) ).toString();
    // Fail-closed on EITHER identity mismatch, the same rule as
    // StudyReport::fromJson: the old && only refused when BOTH were foreign,
    // so a stale schema riding the known document_type imported as current
    // (#1448).
    if ( schema != QString::fromUtf8( kStudioExportSchema )
         || docType != QStringLiteral( "sicnu.experiment_studio.export/1" ) )
    {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_schema_mismatch" ),
                         QStringLiteral( "foreign export schema refused" ) ) );
    }
    StudioExportBundle b;
    const auto typeFailure = []( const QString &field, const QString &expected ) {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_field_type" ),
                         QStringLiteral( "export field %1 must be %2" ).arg( field, expected ) ) );
    };
    b.studyId = json.value( QStringLiteral( "study_id" ) ).toString();

    QString badStringListField;
    const auto readStringList = [ &json, &badStringListField ]( const QString &key, QStringList &out ) {
        const QJsonValue value = json.value( key );
        if ( value.isUndefined() )
            return true;
        if ( !value.isArray() )
        {
            badStringListField = key;
            return false;
        }
        const QJsonArray array = value.toArray();
        for ( const auto &item : array )
        {
            if ( !item.isString() )
            {
                badStringListField = key;
                return false;
            }
            out.append( item.toString() );
        }
        return true;
    };
    if ( !readStringList( QStringLiteral( "run_ids" ), b.runIds )
         || !readStringList( QStringLiteral( "capsule_refs" ), b.capsuleRefs )
         || !readStringList( QStringLiteral( "issues" ), b.issues ) )
        return typeFailure( badStringListField, QStringLiteral( "an array of strings" ) );

    const struct
    {
        const char *key;
        QJsonObject StudioExportBundle::*member;
    } objectFields[] = {
        { "study_report", &StudioExportBundle::studyReport },
        { "fault_teaching", &StudioExportBundle::faultTeaching },
        { "first_divergence", &StudioExportBundle::firstDivergence },
        { "designer", &StudioExportBundle::designer },
        { "run_matrix", &StudioExportBundle::runMatrix },
        // Additive R30-T07 fields: absent in older bundles, tolerated as empty.
        { "submission", &StudioExportBundle::submission },
        { "metric_cells", &StudioExportBundle::metricCells },
    };
    for ( const auto &field : objectFields )
    {
        const QString key = QString::fromLatin1( field.key );
        const QJsonValue value = json.value( key );
        if ( value.isUndefined() )
            continue;
        if ( !value.isObject() )
            return typeFailure( key, QStringLiteral( "an object" ) );
        b.*( field.member ) = value.toObject();
    }
    b.csvRunTable = json.value( QStringLiteral( "csv_run_table" ) ).toString();
    return Result<StudioExportBundle>::success( b );
}

QString studyRunTableToCsv( const QJsonObject &studyReportJson )
{
    QString out;
    QTextStream ts( &out );
    ts << "point_id,replicate_index,run_id,status,seed,error_summary,output_asset_path\n";
    const QJsonArray table = studyReportJson.value( QStringLiteral( "run_table" ) ).toArray();
    for ( const auto &v : table )
    {
        const QJsonObject r = v.toObject();
        auto esc = []( const QString &s ) {
            QString t = s;
            // CSV formula injection: spreadsheet apps execute a cell whose
            // first character is =, +, - or @ — an operator-supplied error
            // summary (or asset path) must not become a live formula in the
            // exported table.
            // Leading whitespace is trimmed BEFORE the first-character
            // test (R18-E H2): spreadsheet engines trim leading blanks
            // before formula evaluation, so " =cmd|..." executed while
            // looking harmless to a position-0 scan. The cell keeps its
            // original text when safe — only the test sees through the
            // padding.
            const int firstMeaningful = t.indexOf( QRegularExpression( QStringLiteral( "\\S" ) ) );
            if ( firstMeaningful >= 0 )
            {
                const QChar first = t.at( firstMeaningful );
                // '-' is safe only for a complete plain number ("-123" and
                // "-1.5e3" survive verbatim — NDVI/coordinates are negative
                // every day); "-1+cmd" is formula bait, so the whole cell
                // must match the numeric grammar (F-S-experiment-studio-01-01).
                static const QRegularExpression kPlainNumber(
                    QStringLiteral( "^-?[0-9]+(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$" ) );
                const bool negativeNumber =
                    first == QLatin1Char( '-' )
                    && kPlainNumber.match( t.mid( firstMeaningful ) ).hasMatch();
                const bool dangerous =
                    first == QLatin1Char( '=' ) || first == QLatin1Char( '+' )
                    || first == QLatin1Char( '@' )
                    || ( first == QLatin1Char( '-' ) && !negativeNumber );
                if ( dangerous )
                    t.prepend( QLatin1Char( '\'' ) );
            }
            t.replace( QLatin1Char( '"' ), QStringLiteral( "\"\"" ) );
            // CR and TAB also break the exported row structure even when the
            // cell contains no comma (same finding).
            if ( t.contains( QLatin1Char( ',' ) ) || t.contains( QLatin1Char( '"' ) )
                 || t.contains( QLatin1Char( '\n' ) ) || t.contains( QLatin1Char( '\r' ) )
                 || t.contains( QLatin1Char( '\t' ) ) )
                return QStringLiteral( "\"%1\"" ).arg( t );
            return t;
        };
        // Exact seed width: the report's "seed_u64" decimal string survives
        // seeds a JSON double cannot hold (>2^53 — and ≥2^63 flips sign on
        // the old double→qint64 cast); the double form is a legacy fallback.
        const QString seedText =
            r.contains( QStringLiteral( "seed_u64" ) )
                ? r.value( QStringLiteral( "seed_u64" ) ).toString()
                : QString::number(
                      static_cast<qint64>( r.value( QStringLiteral( "seed" ) ).toDouble() ) );
        ts << esc( r.value( QStringLiteral( "point_id" ) ).toString() ) << ','
           << r.value( QStringLiteral( "replicate_index" ) ).toInt() << ','
           << esc( r.value( QStringLiteral( "run_id" ) ).toString() ) << ','
           << esc( r.value( QStringLiteral( "status" ) ).toString() ) << ','
           << esc( seedText ) << ','
           << esc( r.value( QStringLiteral( "error_summary" ) ).toString() ) << ','
           << esc( r.value( QStringLiteral( "output_asset_path" ) ).toString() ) << '\n';
    }
    return out;
}

Result<void> writeStudioExportJson( const StudioExportBundle &bundle, const QString &path )
{
    const QByteArray bytes = QJsonDocument( bundle.toJson() ).toJson( QJsonDocument::Indented );
    // R6: the single sidecar write authority — temp + fsync + atomic publish.
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
      { path.toUtf8().constData(),
        std::string( bytes.constData(), static_cast<std::size_t>( bytes.size() ) ), "" } );
    if ( !result )
    {
        return Result<void>::failure(
            studioError( QStringLiteral( "experiment_studio.export_write_failed" ),
                         QStringLiteral( "cannot publish %1: %2" )
                             .arg( path, QString::fromUtf8( result.error.c_str() ) ) ) );
    }
    return Result<void>::success();
}
Result<StudioExportBundle> readStudioExportJson( const QString &path )
{
    const QFileInfo info( path );
    if ( info.exists() && info.isFile() && info.size() > kStudioExportMaxBytes )
    {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_oversize" ),
                         QStringLiteral( "export bundle exceeds the %1 byte read budget" )
                             .arg( kStudioExportMaxBytes ) ) );
    }
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_read_failed" ),
                         QStringLiteral( "cannot open %1" ).arg( path ) ) );
    }
    const QByteArray bytes = file.read( kStudioExportMaxBytes + 1 );
    if ( bytes.size() > kStudioExportMaxBytes )
    {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_oversize" ),
                         QStringLiteral( "export bundle exceeds the %1 byte read budget" )
                             .arg( kStudioExportMaxBytes ) ) );
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson( bytes, &err );
    if ( err.error != QJsonParseError::NoError || !doc.isObject() )
    {
        return Result<StudioExportBundle>::failure(
            studioError( QStringLiteral( "experiment_studio.export_read_failed" ),
                         QStringLiteral( "invalid JSON: %1" ).arg( err.errorString() ) ) );
    }
    return StudioExportBundle::fromJson( doc.object() );
}

} // namespace sicnu::experiment_studio
