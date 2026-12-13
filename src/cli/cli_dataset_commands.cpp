// cli_dataset_commands.cpp — dataset/experiment/reproduce CLI groups.
#include "cli_dataset_commands.h"

#include "agent/harness/jsonio.h"
#include "cli_commands.h"
#include "exprs/exit_codes.h"

#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/label_schema.h"
#include "dataset/leakage_audit.h"
#include "dataset/sample.h"
#include "dataset/dataset_types.h"
#include "dataset/dataset_version.h"
#include "dataset/split.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"
#include "experiment/replay_readiness.h"
#include "experiment/reproduction_bundle.h"
#include "experiment/reproduction_bundle_import.h"

#include <json/json.h>

#include <QFileInfo>
#include <QJsonDocument>

namespace sicnu::cli
{

namespace
{

struct CommonOptions
{
    QString datasetDb;
    QString experimentDb;
    QString name;
    QString description;
    QString objective;
    QString datasetId;
    QString versionFrom;
    QString versionTo;
    QString versionId;
    QString experimentId;
    QString runA;
    QString runB;
    QString runId;
    QString outputDir;
    QString bundleDir;
    QString schemaId;
    QString schemaVersion;
    QString splitManifestId;
    QString mode;
    QString relocateDataDir; // reproduce import: --relocate-data <dir>
    bool dryRun = false;         // reproduce import: --dry-run
    bool keepOriginalRunId = false; // reproduce import: --keep-original-run-id
    bool overwriteData = false;  // reproduce import: --overwrite-data
    qint64 limit = 0;
    qint64 cursor = 0;
    qint64 maxBytes = -1;        // reproduce export --max-bytes <N>
    double tolerance = 1e-6;     // reproduce compare --tolerance <eps>
    // Track 14 (WP-E): tokens this parser does not recognize. They used to be
    // skipped together with any value they carried, so a misspelled optional
    // flag changed the result while the command still exited 0.
    QStringList leftover;
};

// swarm-review WFC-5: hoisted from parseOptions' body to the anonymous
// namespace so rejectUnknownArgs can tell a known value flag whose value went
// missing from a genuinely unknown token (same list, one definition).
const QStringList kValueFlags = {
    QStringLiteral( "--dataset-db" ), QStringLiteral( "--experiment-db" ),
    QStringLiteral( "--name" ),       QStringLiteral( "--description" ),
    QStringLiteral( "--objective" ),  QStringLiteral( "--dataset" ),
    QStringLiteral( "--version" ),    QStringLiteral( "--from" ),
    QStringLiteral( "--to" ),         QStringLiteral( "--experiment" ),
    QStringLiteral( "--a" ),          QStringLiteral( "--b" ),
    QStringLiteral( "--run" ),        QStringLiteral( "--out" ),
    QStringLiteral( "--bundle" ),     QStringLiteral( "--schema" ),
    QStringLiteral( "--schema-version" ), QStringLiteral( "--split" ),
    QStringLiteral( "--mode" ),       QStringLiteral( "--limit" ),
    QStringLiteral( "--cursor" ),     QStringLiteral( "--relocate-data" ),
    QStringLiteral( "--max-bytes" ),  QStringLiteral( "--tolerance" ),
};
// Value-less flags this parser understands (reproduce import). Like global
// flags they carry no value; unlike globals they are subcommand options.
const QStringList kBoolFlags = {
    QStringLiteral( "--dry-run" ),
    QStringLiteral( "--keep-original-run-id" ),
    QStringLiteral( "--overwrite-data" ),
};
// Global envelope flags: main() reads them off argv and leaves them in
// place (cli_commands.h "Global output flags"), so the parser tolerates
// them in any position — they never carry a value of their own.
const QStringList kGlobalFlags = {
    QStringLiteral( "--json" ),      QStringLiteral( "--json-lines" ),
    QStringLiteral( "--quiet" ),     QStringLiteral( "--progress-json" ),
};

CommonOptions parseOptions( QStringList args )
{
    CommonOptions options;
    while ( !args.isEmpty() )
    {
        const QString flag = args.takeFirst();
        // Only known flags consume a value. Global flags are skipped as
        // before; every other unrecognized token is recorded as leftover so
        // the caller refuses the invocation instead of guessing its meaning.
        if ( !kValueFlags.contains( flag ) )
        {
            if ( kBoolFlags.contains( flag ) )
            {
                if ( flag == QLatin1String( "--dry-run" ) )
                    options.dryRun = true;
                else if ( flag == QLatin1String( "--keep-original-run-id" ) )
                    options.keepOriginalRunId = true;
                else if ( flag == QLatin1String( "--overwrite-data" ) )
                    options.overwriteData = true;
                continue;
            }
            if ( !kGlobalFlags.contains( flag ) )
                options.leftover.append( flag );
            continue;
        }
        if ( args.isEmpty() )
        {
            // swarm-review WFC-5: a value flag in LAST position used to break
            // out of the loop, dropping the flag (and its missing value)
            // silently. Record it so rejectUnknownArgs refuses the call.
            options.leftover.append( flag );
            break;
        }
        // swarm-review WFC-5: a value flag used to swallow the next token
        // unconditionally, so `dataset list --limit --json` set
        // limit="--json" (→ 0, silently narrowing the query) and ate the
        // global envelope flag. A `--` token is a MISSING value, not a value
        // (same rule as cli_commands.cpp's takeValue).
        if ( args.first().startsWith( QStringLiteral( "--" ) ) )
        {
            options.leftover.append( flag );
            continue;
        }
        const QString value = args.takeFirst();
        if ( flag == QLatin1String( "--dataset-db" ) )
            options.datasetDb = value;
        else if ( flag == QLatin1String( "--experiment-db" ) )
            options.experimentDb = value;
        else if ( flag == QLatin1String( "--name" ) )
            options.name = value;
        else if ( flag == QLatin1String( "--description" ) )
            options.description = value;
        else if ( flag == QLatin1String( "--objective" ) )
            options.objective = value;
        else if ( flag == QLatin1String( "--dataset" ) )
            options.datasetId = value;
        else if ( flag == QLatin1String( "--version" ) )
            options.versionId = value;
        else if ( flag == QLatin1String( "--from" ) )
            options.versionFrom = value;
        else if ( flag == QLatin1String( "--to" ) )
            options.versionTo = value;
        else if ( flag == QLatin1String( "--experiment" ) )
            options.experimentId = value;
        else if ( flag == QLatin1String( "--a" ) )
            options.runA = value;
        else if ( flag == QLatin1String( "--b" ) )
            options.runB = value;
        else if ( flag == QLatin1String( "--run" ) )
            options.runId = value;
        else if ( flag == QLatin1String( "--out" ) )
            options.outputDir = value;
        else if ( flag == QLatin1String( "--bundle" ) )
            options.bundleDir = value;
        else if ( flag == QLatin1String( "--schema" ) )
            options.schemaId = value;
        else if ( flag == QLatin1String( "--schema-version" ) )
            options.schemaVersion = value;
        else if ( flag == QLatin1String( "--split" ) )
            options.splitManifestId = value;
        else if ( flag == QLatin1String( "--mode" ) )
            options.mode = value;
        else if ( flag == QLatin1String( "--limit" ) )
        {
            // Typed numeric parse: toLongLong() without the ok flag folds
            // garbage (or the next swallowed flag) into 0, silently
            // narrowing every paginated query. Refuse the invocation
            // instead of guessing.
            bool numericOk = false;
            const qint64 parsed = value.toLongLong( &numericOk );
            if ( !numericOk )
                options.leftover.append( flag + QStringLiteral( "=" ) + value );
            else
                options.limit = parsed;
        }
        else if ( flag == QLatin1String( "--cursor" ) )
        {
            bool numericOk = false;
            const qint64 parsed = value.toLongLong( &numericOk );
            if ( !numericOk )
                options.leftover.append( flag + QStringLiteral( "=" ) + value );
            else
                options.cursor = parsed;
        }
        else if ( flag == QLatin1String( "--relocate-data" ) )
            options.relocateDataDir = value;
        else if ( flag == QLatin1String( "--max-bytes" ) )
            options.maxBytes = value.toLongLong();
        else if ( flag == QLatin1String( "--tolerance" ) )
            options.tolerance = value.toDouble();
    }
    return options;
}

Json::Value toJsonValue( const QJsonObject &json )
{
    // Bridge QJson → jsoncpp by re-parsing the serialized text: both sides
    // are plain JSON documents, and the CLI envelope is jsoncpp-native.
    Json::Value parsed;
    // The input here is a QJsonDocument round-trip, so the text is always
    // well-formed — but the deprecated Json::Reader must not survive
    // anywhere (#2315 acceptance: zero legacy readers in src/).
    sicnu::jsonio::parseBounded(
        QString::fromUtf8( QJsonDocument( json ).toJson( QJsonDocument::Compact ) ).toStdString(),
        parsed, nullptr );
    return parsed;
}

Json::Value diagnosticsToJson( const QVector<sicnu::data::Diagnostic> &diagnostics )
{
    Json::Value array( Json::arrayValue );
    for ( const auto &diagnostic : diagnostics )
    {
        Json::Value item( Json::objectValue );
        item["code"] = diagnostic.code.toStdString();
        item["message"] = diagnostic.message.toStdString();
        item["severity"] = diagnostic.severity == sicnu::data::DiagnosticSeverity::Error
                               ? "error"
                               : ( diagnostic.severity == sicnu::data::DiagnosticSeverity::Warning
                                       ? "warning"
                                       : "info" );
        array.append( item );
    }
    return array;
}

// Track 14 (WP-A/WP-B): the dataset/experiment/reproduce family classifies
// every failure through this one helper — the exit-code classes and the
// structured four-tuple (code + reason + expected/actual + hint) are built at
// this single exit, never per call site.
namespace {

namespace exprs_ns = exprs;

const int kInvalidInput = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
const int kValidationFailure =
    exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
const int kExecutionFailure =
    exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
const int kMissingDependency =
    exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency );

constexpr const char *kDatasetSubcommands =
    "create|inspect|validate|diff|stats|list|version|label-schema|split|leakage";
constexpr const char *kExperimentSubcommands = "create|inspect|compare|list|run";
constexpr const char *kReproduceSubcommands = "export|validate|inspect|import|compare";

constexpr const char *kDatasetStoreHint =
    "create a store first: dataset create --dataset-db <path> --name <name>";

// Track 14 (WP-E): every flag the shared parser recognizes — the value flags
// plus the global envelope flags. A token outside this set is refused instead
// of being silently skipped (and its value with it).
constexpr const char *kAcceptedFlags =
    "--json|--json-lines|--quiet|--progress-json|--dataset-db|--experiment-db|"
    "--name|--description|--objective|--dataset|--version|--from|--to|"
    "--experiment|--a|--b|--run|--out|--bundle|--schema|--schema-version|"
    "--split|--mode|--limit|--cursor|--relocate-data|--max-bytes|--tolerance";

} // namespace

int fail( const CliIO &io, const std::string &command, const std::string &message,
          int exitCode, const sicnu::cli::CliErrorDetails &details = {},
          const QVector<sicnu::data::Diagnostic> &diagnostics = {} )
{
    sicnu::cli::CliErrorDetails classified = details;
    classified.exitCode = exitCode;
    return io.finish( false, command, {}, exitCode, diagnosticsToJson( diagnostics ), message,
                      &classified );
}

// Track 14 (WP-E): parseOptions used to swallow every token it did not know,
// so `--datasset x` (a typo for an optional flag) ran the command anyway and
// exited 0 with a different result. Returns the exit code of the refusal, or
// 0 when the invocation carried nothing unrecognized. Called before any store
// opens so a rejected invocation leaves no artifact behind.
int rejectUnknownArgs( const CommonOptions &options, const std::string &command,
                       const CliIO &io )
{
    if ( options.leftover.isEmpty() )
        return 0;
    const QString token = options.leftover.first();
    // swarm-review WFC-5: a KNOWN value flag reaches the leftover list only
    // when its value was missing (last position) or was itself a `--` token,
    // so report the missing value instead of mislabeling the flag unknown.
    if ( kValueFlags.contains( token ) )
        return fail( io, command, token.toStdString() + " needs a value", kInvalidInput,
                     { .expected = "a value after " + token.toStdString() } );
    const std::string reason = token.startsWith( QStringLiteral( "--" ) )
                                   ? std::string( "unknown flag: " )
                                   : std::string( "unknown argument: " );
    return fail( io, command, reason + token.toStdString(), kInvalidInput,
                 { .expected = kAcceptedFlags, .actual = token.toStdString() } );
}

std::string versionIdStdString( const QString &text )
{
    return text.toStdString();
}

int datasetSubcommand( const QString &sub, QStringList args, const CliIO &io )
{
    const CommonOptions options = parseOptions( args );
    // Track 14 (WP-C): the verb is validated first — the unknown-subcommand
    // rejection doubles as the machine-readable subcommand vocabulary, and a
    // bogus verb must be rejected regardless of any other flags.
    // An EMPTY verb (bare `dataset`) is not an unknown verb — let the flag
    // gates answer with the missing --dataset-db requirement instead.
    if ( !sub.isEmpty() && sub != QLatin1String( "create" ) && sub != QLatin1String( "inspect" ) &&
         sub != QLatin1String( "validate" ) && sub != QLatin1String( "diff" ) &&
         sub != QLatin1String( "stats" ) && sub != QLatin1String( "list" ) &&
         sub != QLatin1String( "version" ) && sub != QLatin1String( "label-schema" ) &&
         sub != QLatin1String( "split" ) && sub != QLatin1String( "leakage" ) )
        return fail( io, "dataset", "unknown dataset subcommand: " + sub.toStdString(),
                     kInvalidInput,
                     { .expected = kDatasetSubcommands, .actual = sub.toStdString() } );
    // Track 14 (WP-E): refuse what the parser could not recognize — still
    // before the store opens, so a rejected invocation leaves no artifact.
    if ( const int unknown = rejectUnknownArgs( options, "dataset", io ) )
        return unknown;
    if ( options.datasetDb.isEmpty() )
        return fail( io, "dataset", "--dataset-db <path> is required", kInvalidInput,
                     { .expected = "--dataset-db <path>",
                       .hint = "usage: dataset <subcommand> --dataset-db <path> [options]" } );

    // Track 14 (WP-E): every subcommand's required flags are validated BEFORE
    // the store opens — DatasetStore::open() creates the SQLite file, so a
    // rejected invocation must leave no artifact behind. These checks used to
    // run inside the subcommand branches, after the store existed.
    if ( sub == QLatin1String( "create" ) && options.name.isEmpty() )
        return fail( io, "dataset", "--name is required", kInvalidInput,
                     { .expected = "--name <name>",
                       .hint = "usage: dataset create --dataset-db <path> --name <name>" } );
    // validate and stats both iterate a version (master behaviour); the
    // version subcommand takes --dataset instead (gated below).
    if ( ( sub == QLatin1String( "validate" ) || sub == QLatin1String( "stats" ) ) &&
         options.versionId.isEmpty() )
        return fail( io, "dataset", "--version is required", kInvalidInput,
                     { .expected = "--version <id>" } );
    if ( sub == QLatin1String( "diff" ) &&
         ( options.versionFrom.isEmpty() || options.versionTo.isEmpty() ) )
        return fail( io, "dataset", "--from and --to are required", kInvalidInput,
                     { .expected = "--from <id> --to <id>" } );
    if ( sub == QLatin1String( "label-schema" ) && options.schemaId.isEmpty() )
        return fail( io, "dataset", "--schema is required", kInvalidInput,
                     { .expected = "--schema <id>" } );
    if ( sub == QLatin1String( "split" ) && options.splitManifestId.isEmpty() &&
         options.versionId.isEmpty() )
        return fail( io, "dataset", "--split or --version is required", kInvalidInput,
                     { .expected = "--split <id> or --version <id>" } );
    if ( sub == QLatin1String( "leakage" ) && options.splitManifestId.isEmpty() )
        return fail( io, "dataset", "--split is required", kInvalidInput,
                     { .expected = "--split <id>" } );
    if ( sub == QLatin1String( "version" ) && options.datasetId.isEmpty() )
        return fail( io, "dataset", "--dataset is required", kInvalidInput,
                     { .expected = "--dataset <id>" } );

    sicnu::dataset::DatasetStore store;
    QString error;
    if ( !store.open( options.datasetDb, &error ) )
        return fail( io, "dataset", error.toStdString(), kInvalidInput,
                     { .expected = "an openable dataset store",
                       .actual = options.datasetDb.toStdString(),
                       .hint = kDatasetStoreHint } );

    if ( sub == QLatin1String( "create" ) )
    {
        const auto created = store.createDataset( sicnu::dataset::DatasetId::generate(),
                                                  options.name, options.description );
        if ( !created )
            return fail( io, "dataset", "create failed", kExecutionFailure, {},
                         created.diagnostics() );
        Json::Value data( Json::objectValue );
        data["dataset_id"] = created.value().toStdString();
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "inspect" ) )
    {
        Json::Value data( Json::objectValue );
        if ( !options.versionId.isEmpty() )
        {
            const auto version = store.versionById(
                sicnu::dataset::DatasetVersionId::fromString( options.versionId )
                    .value_or( sicnu::dataset::DatasetVersionId{} ) );
            if ( !version )
                return fail( io, "dataset", "version not found", kMissingDependency,
                             { .expected = "an existing dataset version id",
                               .actual = options.versionId.toStdString() } );
            data["version"] = toJsonValue(
                QJsonDocument::fromJson( version->manifestJson().toUtf8() ).object() );
            data["status"] =
                sicnu::dataset::datasetVersionStatusToString( version->status() ).toStdString();
            data["fingerprint"] = version->fingerprint().toStdString();
            data["sample_count"] = static_cast<Json::Int64>( store.sampleCount(
                sicnu::dataset::DatasetVersionId::fromString( options.versionId )
                    .value_or( sicnu::dataset::DatasetVersionId{} ) ) );
        }
        else if ( !options.datasetId.isEmpty() )
        {
            const auto record = store.datasetById(
                sicnu::dataset::DatasetId::fromString( options.datasetId )
                    .value_or( sicnu::dataset::DatasetId{} ) );
            if ( !record )
                return fail( io, "dataset", "dataset not found", kMissingDependency,
                             { .expected = "an existing dataset id",
                               .actual = options.datasetId.toStdString() } );
            data["dataset"] = toJsonValue( QJsonObject::fromVariantMap( record.value() ) );
            Json::Value versions( Json::arrayValue );
            for ( const auto &entry : store.versionsOfDataset(
                      sicnu::dataset::DatasetId::fromString( options.datasetId )
                          .value_or( sicnu::dataset::DatasetId{} ) ) )
            {
                Json::Value item( Json::objectValue );
                item["version_id"] = entry.versionId().toStdString();
                item["status"] =
                    sicnu::dataset::datasetVersionStatusToString( entry.status() ).toStdString();
                item["fingerprint"] = entry.fingerprint().toStdString();
                versions.append( item );
            }
            data["versions"] = versions;
        }
        else
        {
            const auto page = store.listDatasets( 0, sicnu::dataset::DatasetStore::kMaxPageSize );
            if ( !page )
                return fail( io, "dataset", "listing failed", kExecutionFailure );
            data["total"] = static_cast<Json::Int64>( page.value().first );
            Json::Value rows( Json::arrayValue );
            for ( const QVariantMap &row : page.value().second )
            {
                Json::Value item( Json::objectValue );
                item["id"] = row.value( QStringLiteral( "id" ) ).toString().toStdString();
                item["name"] = row.value( QStringLiteral( "name" ) ).toString().toStdString();
                rows.append( item );
            }
            data["datasets"] = rows;
        }
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "validate" ) )
    {
        const auto staged = store.stageVersion(
            sicnu::dataset::DatasetVersionId::fromString( options.versionId )
                .value_or( sicnu::dataset::DatasetVersionId{} ) );
        if ( !staged )
            return fail( io, "dataset", "validation failed", kValidationFailure, {},
                         staged.diagnostics() );
        Json::Value data( Json::objectValue );
        data["version_id"] = versionIdStdString( options.versionId );
        data["staged"] = true;
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "diff" ) )
    {
        auto load = [&]( const QString &id ) -> std::optional<sicnu::dataset::DatasetManifest> {
            const auto version = store.versionById(
                sicnu::dataset::DatasetVersionId::fromString( id )
                    .value_or( sicnu::dataset::DatasetVersionId{} ) );
            if ( !version )
                return std::nullopt;
            const auto parsed = sicnu::dataset::DatasetManifest::fromJson(
                QJsonDocument::fromJson( version->manifestJson().toUtf8() ).object() );
            return parsed.has_value() ? std::optional<sicnu::dataset::DatasetManifest>( parsed.value() )
                                      : std::nullopt;
        };
        const auto from = load( options.versionFrom );
        const auto to = load( options.versionTo );
        if ( !from || !to )
            return fail( io, "dataset", "version(s) not found", kMissingDependency,
                         { .expected = "existing version ids for --from/--to" } );
        const auto diff = sicnu::dataset::diffManifests( from.value(), to.value() );
        if ( !diff )
            return fail( io, "dataset", "diff failed", kExecutionFailure, {},
                         diff.diagnostics() );
        Json::Value data( Json::objectValue );
        data["diff"] = toJsonValue( diff.value().toJson() );
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "stats" ) )
    {
        // samplesPage() answers an unknown version with a legal empty page
        // (total 0), so an unchecked id used to print sample_count 0 and exit
        // 0 — a fabricated "empty dataset" statistic. Resolve and verify the
        // version first, exactly as the split branch above resolves its id.
        const auto versionId = sicnu::dataset::DatasetVersionId::fromString( options.versionId );
        if ( !versionId )
            return fail( io, "dataset", "invalid version id", kInvalidInput,
                         { .expected = "a well-formed version id",
                           .actual = options.versionId.toStdString() } );
        if ( !store.versionById( versionId.value() ) )
            return fail( io, "dataset", "version not found", kMissingDependency,
                         { .expected = "an existing dataset version id",
                           .actual = options.versionId.toStdString() } );
        qint64 offset = 0;
        qint64 count = 0;
        Json::Value byGroup( Json::objectValue );
        while ( true )
        {
            const auto page = store.samplesPage( versionId.value(), offset, 500 );
            if ( !page )
                return fail( io, "dataset", "sample page failed", kExecutionFailure );
            if ( page.value().second.isEmpty() )
                break;
            for ( const auto &sample : page.value().second )
            {
                ++count;
                const std::string group = sample.groupId().isEmpty()
                                              ? "(ungrouped)"
                                              : sample.groupId().toStdString();
                byGroup[group] = byGroup[group].asInt64() + 1;
            }
            offset += page.value().second.size();
        }
        Json::Value data( Json::objectValue );
        data["sample_count"] = static_cast<Json::Int64>( count );
        data["by_group"] = byGroup;
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "list" ) )
    {
        const qint64 limit = options.limit > 0 ? qMin( options.limit, qint64( 500 ) ) : 50;
        const qint64 cursor = options.cursor > 0 ? options.cursor : 0;
        const auto page = store.listDatasets( cursor, limit );
        if ( !page )
            return fail( io, "dataset", "listing failed", kExecutionFailure );
        Json::Value data( Json::objectValue );
        data["total"] = static_cast<Json::Int64>( page.value().first );
        Json::Value rows( Json::arrayValue );
        for ( const QVariantMap &row : page.value().second )
        {
            Json::Value item( Json::objectValue );
            item["id"] = row.value( QStringLiteral( "id" ) ).toString().toStdString();
            item["name"] = row.value( QStringLiteral( "name" ) ).toString().toStdString();
            item["description"] =
                row.value( QStringLiteral( "description" ) ).toString().toStdString();
            rows.append( item );
        }
        data["datasets"] = rows;
        data["next_cursor"] = static_cast<Json::Int64>(
            cursor + limit < page.value().first ? cursor + limit : -1 );
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "version" ) )
    {
        const auto datasetId = sicnu::dataset::DatasetId::fromString( options.datasetId );
        if ( !datasetId )
            return fail( io, "dataset", "invalid dataset id: " + options.datasetId.toStdString(),
                         kInvalidInput,
                         { .expected = "a well-formed dataset id",
                           .actual = options.datasetId.toStdString() } );
        Json::Value data( Json::objectValue );
        data["dataset_id"] = options.datasetId.toStdString();
        Json::Value rows( Json::arrayValue );
        for ( const auto &entry : store.versionsOfDataset( datasetId.value() ) )
        {
            Json::Value item( Json::objectValue );
            item["version_id"] = entry.versionId().toStdString();
            item["parent_version_id"] = entry.parentVersionId().toStdString();
            item["status"] =
                sicnu::dataset::datasetVersionStatusToString( entry.status() ).toStdString();
            item["quality_level"] =
                sicnu::dataset::datasetQualityLevelToString( entry.qualityLevel() ).toStdString();
            item["fingerprint"] = entry.fingerprint().toStdString();
            item["note"] = entry.note().toStdString();
            rows.append( item );
        }
        data["versions"] = rows;
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "label-schema" ) )
    {
        Json::Value data( Json::objectValue );
        if ( !options.schemaVersion.isEmpty() )
        {
            bool versionOk = false;
            const quint64 version = options.schemaVersion.toULongLong( &versionOk );
            if ( !versionOk )
                return fail( io, "dataset", "invalid --schema-version", kInvalidInput,
                             { .expected = "a known schema version",
                               .actual = options.schemaVersion.toStdString() } );
            const auto schema = store.labelSchema( options.schemaId, version );
            if ( !schema )
                return fail( io, "dataset", "label schema not found", kMissingDependency,
                             { .expected = "an existing label schema id",
                               .actual = options.schemaId.toStdString() } );
            data["schema"] = toJsonValue( schema->toJson() );
        }
        else
        {
            Json::Value rows( Json::arrayValue );
            for ( const auto &entry : store.labelSchemaVersions( options.schemaId ) )
            {
                Json::Value item( Json::objectValue );
                item["version"] = static_cast<Json::UInt64>( entry.first );
                item["fingerprint"] = entry.second.toStdString();
                rows.append( item );
            }
            data["schema_id"] = options.schemaId.toStdString();
            data["versions"] = rows;
        }
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "split" ) )
    {
        if ( options.splitManifestId.isEmpty() )
        {
            if ( options.versionId.isEmpty() )
                return fail( io, "dataset", "--split or --version is required", kInvalidInput,
                             { .expected = "--split <id> or --version <id>" } );
            const auto versionId =
                sicnu::dataset::DatasetVersionId::fromString( options.versionId );
            if ( !versionId )
                return fail( io, "dataset", "invalid version id", kInvalidInput,
                             { .expected = "a well-formed version id",
                               .actual = options.versionId.toStdString() } );
            Json::Value data( Json::objectValue );
            Json::Value rows( Json::arrayValue );
            for ( const auto &manifest : store.splitManifestsForVersion( versionId.value() ) )
            {
                Json::Value item( Json::objectValue );
                item["manifest_id"] = manifest.manifestId().toStdString();
                item["method"] =
                    sicnu::dataset::splitMethodToString( manifest.config().method ).toStdString();
                item["fingerprint"] = manifest.fingerprint().toStdString();
                item["assignments"] = static_cast<Json::Int64>( manifest.assignments().size() );
                rows.append( item );
            }
            data["manifests"] = rows;
            return io.finish( true, "dataset", data, 0 );
        }
        const auto manifest = store.splitManifestById( options.splitManifestId );
        if ( !manifest )
            return fail( io, "dataset", "split manifest not found", kMissingDependency,
                         { .expected = "an existing split manifest id",
                           .actual = options.splitManifestId.toStdString() } );
        Json::Value data = toJsonValue( manifest->toJson() );
        // A 100k-assignment manifest is summarized by default; the assignment
        // page (bounded by --limit) is opt-in.
        if ( options.limit <= 0 )
            data.removeMember( "assignments" );
        else
        {
            const auto &assignments = manifest->assignments();
            const qint64 bound = qMin( options.limit, qint64( 500 ) );
            Json::Value rows( Json::arrayValue );
            const qint64 end = qMin( qint64( assignments.size() ), bound );
            for ( qint64 i = 0; i < end; ++i )
            {
                Json::Value item( Json::objectValue );
                item["sample_id"] = assignments[int( i )].sampleId.toStdString();
                item["role"] =
                    sicnu::dataset::splitRoleToString( assignments[int( i )].role ).toStdString();
                item["fold"] = assignments[int( i )].fold;
                rows.append( item );
            }
            data["assignments"] = rows;
            data["assignment_total"] = static_cast<Json::Int64>( assignments.size() );
        }
        Json::Value roleCounts( Json::objectValue );
        Json::Value foldCounts( Json::objectValue );
        for ( const auto &assignment : manifest->assignments() )
        {
            const std::string role =
                sicnu::dataset::splitRoleToString( assignment.role ).toStdString();
            roleCounts[role] = roleCounts[role].asInt64() + 1;
            if ( assignment.fold >= 0 )
            {
                const std::string foldKey = std::to_string( assignment.fold );
                foldCounts[foldKey] = foldCounts[foldKey].asInt64() + 1;
            }
        }
        data["role_counts"] = roleCounts;
        if ( !foldCounts.empty() )
            data["fold_counts"] = foldCounts;
        return io.finish( true, "dataset", data, 0 );
    }

    if ( sub == QLatin1String( "leakage" ) )
    {
        const auto report = store.latestLeakageReport( options.splitManifestId );
        if ( !report )
            return fail( io, "dataset",
                         "no stored leakage report for split " +
                             options.splitManifestId.toStdString(),
                         kMissingDependency,
                         { .expected = "a split manifest with a stored leakage report",
                           .actual = options.splitManifestId.toStdString() } );
        Json::Value data = toJsonValue( report->toJson() );
        data["clean"] = report->isClean();
        return io.finish( true, "dataset", data, 0 );
    }

    return fail( io, "dataset", "unknown dataset subcommand: " + sub.toStdString(),
                 kInvalidInput,
                 { .expected = kDatasetSubcommands, .actual = sub.toStdString() } );
}

int experimentSubcommand( const QString &sub, QStringList args, const CliIO &io )
{
    const CommonOptions options = parseOptions( args );
    // Track 14 (WP-C): verb validated first (see dataset side).
    if ( !sub.isEmpty() && sub != QLatin1String( "create" ) && sub != QLatin1String( "inspect" ) &&
         sub != QLatin1String( "compare" ) && sub != QLatin1String( "list" ) &&
         sub != QLatin1String( "run" ) )
        return fail( io, "experiment", "unknown experiment subcommand: " + sub.toStdString(),
                     kInvalidInput,
                     { .expected = kExperimentSubcommands, .actual = sub.toStdString() } );
    // Track 14 (WP-E): refuse what the parser could not recognize — still
    // before the store opens, so a rejected invocation leaves no artifact.
    if ( const int unknown = rejectUnknownArgs( options, "experiment", io ) )
        return unknown;
    if ( options.experimentDb.isEmpty() )
        return fail( io, "experiment", "--experiment-db <path> is required", kInvalidInput,
                     { .expected = "--experiment-db <path>",
                       .hint = "usage: experiment <subcommand> --experiment-db <path> [options]" } );

    // Track 14 (WP-E): validate required flags before the store opens
    // (SQLITE_OPEN_CREATE side effect).
    if ( sub == QLatin1String( "create" ) && options.name.isEmpty() )
        return fail( io, "experiment", "--name is required", kInvalidInput,
                     { .expected = "--name <name>",
                       .hint = "usage: experiment create --experiment-db <path> --name <name>" } );
    if ( sub == QLatin1String( "inspect" ) && options.experimentId.isEmpty() )
        return fail( io, "experiment", "--experiment is required", kInvalidInput,
                     { .expected = "--experiment <id>" } );
    if ( sub == QLatin1String( "compare" ) &&
         ( options.runA.isEmpty() || options.runB.isEmpty() ) )
        return fail( io, "experiment", "--a and --b are required", kInvalidInput,
                     { .expected = "--a <run-id> --b <run-id>" } );
    if ( sub == QLatin1String( "run" ) && options.runId.isEmpty() )
        return fail( io, "experiment", "--run is required", kInvalidInput,
                     { .expected = "--run <id>" } );

    sicnu::experiment::ExperimentStore store;
    QString error;
    if ( !store.open( options.experimentDb, &error ) )
        return fail( io, "experiment", error.toStdString(), kInvalidInput,
                     { .expected = "an openable experiment store",
                       .actual = options.experimentDb.toStdString(),
                       .hint = "create one first: experiment create --experiment-db <path> --name <name>" } );

    if ( sub == QLatin1String( "create" ) )
    {
        sicnu::experiment::Experiment experiment;
        experiment.setExperimentId( sicnu::experiment::ExperimentId::generate().toString() );
        experiment.setName( options.name );
        experiment.setObjective( options.objective );
        experiment.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
        const auto created = store.upsertExperiment( experiment );
        if ( !created )
            return fail( io, "experiment", "create failed", kExecutionFailure, {},
                         created.diagnostics() );
        Json::Value data( Json::objectValue );
        data["experiment_id"] = experiment.experimentId().toStdString();
        return io.finish( true, "experiment", data, 0 );
    }

    if ( sub == QLatin1String( "inspect" ) )
    {
        const auto experiment = store.experimentById( options.experimentId );
        if ( !experiment )
            return fail( io, "experiment", "experiment not found", kMissingDependency,
                         { .expected = "an existing experiment id",
                           .actual = options.experimentId.toStdString() } );
        Json::Value data = toJsonValue( experiment->toJson() );
        Json::Value runs( Json::arrayValue );
        const auto runPage = store.listRuns( options.experimentId );
        // A failed run query is an error, not an empty run list: folding it
        // into `runs: []` let a broken store report "no runs" with exit 0
        // (same rule as the equivalent-runs query in the reproduce path,
        // #R33-T04/WP16).
        if ( !runPage )
            return fail( io, "experiment", "run listing failed", kExecutionFailure, {},
                         runPage.diagnostics() );
        for ( const auto &run : runPage.value().second )
        {
            Json::Value item( Json::objectValue );
            item["run_id"] = run.runId().toStdString();
            item["status"] =
                sicnu::dataset::runStatusToString( run.status() ).toStdString();
            item["dataset_version_id"] = run.datasetVersionId().toStdString();
            runs.append( item );
        }
        data["runs"] = runs;
        return io.finish( true, "experiment", data, 0 );
    }

    if ( sub == QLatin1String( "compare" ) )
    {
        const auto a = store.runById( options.runA );
        const auto b = store.runById( options.runB );
        if ( !a || !b )
            return fail( io, "experiment", "run(s) not found", kMissingDependency,
                         { .expected = "two existing run ids",
                           .actual = "--a " + options.runA.toStdString() + " --b " +
                                     options.runB.toStdString() } );
        const auto comparison = sicnu::experiment::RunComparison::compare( a.value(), b.value() );
        Json::Value data = toJsonValue( comparison.toJson() );
        data["metric_diff"] = toJsonValue( comparison.metricDiff( a.value(), b.value() ) );
        return io.finish( true, "experiment", data, 0 );
    }

    if ( sub == QLatin1String( "list" ) )
    {
        const qint64 limit = options.limit > 0 ? qMin( options.limit, qint64( 500 ) ) : 50;
        const qint64 cursor = options.cursor > 0 ? options.cursor : 0;
        const auto page = store.listExperiments( cursor, limit );
        if ( !page )
            return fail( io, "experiment", "listing failed", kExecutionFailure );
        Json::Value data( Json::objectValue );
        data["total"] = static_cast<Json::Int64>( page.value().first );
        Json::Value rows( Json::arrayValue );
        for ( const auto &experiment : page.value().second )
        {
            Json::Value item( Json::objectValue );
            item["experiment_id"] = experiment.experimentId().toStdString();
            item["name"] = experiment.name().toStdString();
            item["run_count"] = static_cast<Json::Int64>( experiment.runIds().size() );
            rows.append( item );
        }
        data["experiments"] = rows;
        data["next_cursor"] = static_cast<Json::Int64>(
            cursor + limit < page.value().first ? cursor + limit : -1 );
        return io.finish( true, "experiment", data, 0 );
    }

    if ( sub == QLatin1String( "run" ) )
    {
        const auto run = store.runById( options.runId );
        if ( !run )
            return fail( io, "experiment", "run not found", kMissingDependency,
                         { .expected = "an existing run id",
                           .actual = options.runId.toStdString() } );
        Json::Value data = toJsonValue( sicnu::experiment::RunEnvironment::redactSecretKeys(
            run->toJson() ) );
        data["config_hash"] = run->configHash().toStdString();
        const auto metricRecord = store.metricRecordForRun( options.runId );
        if ( metricRecord )
        {
            data["protocol"] = toJsonValue( metricRecord->protocol.toJson() );
            data["metrics_record"] = toJsonValue(
                sicnu::experiment::RunEnvironment::redactSecretKeys( metricRecord->metrics ) );
        }
        return io.finish( true, "experiment", data, 0 );
    }

    return fail( io, "experiment", "unknown experiment subcommand: " + sub.toStdString(),
                 kInvalidInput,
                 { .expected = kExperimentSubcommands, .actual = sub.toStdString() } );
}

int reproduceSubcommand( const QString &sub, QStringList args, const CliIO &io )
{
    const CommonOptions options = parseOptions( args );
    // Track 14 (WP-C): verb validated first (see dataset side).
    if ( !sub.isEmpty() && sub != QLatin1String( "export" ) && sub != QLatin1String( "validate" ) &&
         sub != QLatin1String( "inspect" ) && sub != QLatin1String( "import" ) &&
         sub != QLatin1String( "compare" ) )
        return fail( io, "reproduce", "unknown reproduce subcommand: " + sub.toStdString(),
                     kInvalidInput,
                     { .expected = kReproduceSubcommands, .actual = sub.toStdString() } );
    // Track 14 (WP-E): refuse what the parser could not recognize — still
    // before either store opens, so a rejected invocation leaves no artifact.
    if ( const int unknown = rejectUnknownArgs( options, "reproduce", io ) )
        return unknown;
    if ( options.experimentDb.isEmpty() || options.datasetDb.isEmpty() )
        return fail( io, "reproduce", "--experiment-db and --dataset-db are required",
                     kInvalidInput,
                     { .expected = "--experiment-db <path> --dataset-db <path>",
                       .hint = "usage: reproduce <subcommand> --experiment-db <path> --dataset-db <path> [options]" } );

    // Track 14 (WP-E): validate subcommand flags before either store opens.
    if ( sub == QLatin1String( "export" ) &&
         ( options.runId.isEmpty() || options.outputDir.isEmpty() ) )
        return fail( io, "reproduce", "--run and --out are required", kInvalidInput,
                     { .expected = "--run <id> --out <dir>" } );
    if ( sub == QLatin1String( "validate" ) && options.bundleDir.isEmpty() )
        return fail( io, "reproduce", "--bundle is required", kInvalidInput,
                     { .expected = "--bundle <path>" } );
    if ( sub == QLatin1String( "inspect" ) && options.runId.isEmpty() )
        return fail( io, "reproduce", "--run is required", kInvalidInput,
                     { .expected = "--run <id>" } );
    if ( sub == QLatin1String( "import" ) && options.bundleDir.isEmpty() )
        return fail( io, "reproduce", "--bundle is required", kInvalidInput,
                     { .expected = "--bundle <dir> --experiment <id> [--dry-run] "
                                   "[--keep-original-run-id] [--relocate-data <dir>] "
                                   "[--overwrite-data]" } );
    if ( sub == QLatin1String( "import" ) && options.experimentId.isEmpty() )
        return fail( io, "reproduce", "--experiment is required", kInvalidInput,
                     { .expected = "--experiment <id> (target experiment in --experiment-db)" } );
    if ( sub == QLatin1String( "compare" ) &&
         ( options.bundleDir.isEmpty() || options.runId.isEmpty() ) )
        return fail( io, "reproduce", "--bundle and --run are required", kInvalidInput,
                     { .expected = "--bundle <dir> --run <actual-run-id> [--tolerance <eps>]" } );

    sicnu::dataset::DatasetStore datasetStore;
    sicnu::experiment::ExperimentStore experimentStore;
    QString error;
    if ( !datasetStore.open( options.datasetDb, &error ) ||
         !experimentStore.open( options.experimentDb, &error ) )
        return fail( io, "reproduce", error.toStdString(), kInvalidInput,
                     { .expected = "openable experiment and dataset stores",
                       .actual = options.experimentDb.toStdString() + " / " +
                                 options.datasetDb.toStdString() } );

    sicnu::experiment::ReproductionBundleExporter exporter( experimentStore, datasetStore );

    if ( sub == QLatin1String( "export" ) )
    {
        sicnu::experiment::ReproductionBundleOptions bundleOptions;
        bundleOptions.outputDir = options.outputDir;
        if ( !options.mode.isEmpty() )
        {
            if ( options.mode.compare( QLatin1String( "portable" ), Qt::CaseInsensitive ) == 0 )
                bundleOptions.mode = sicnu::experiment::ReproductionBundleOptions::Mode::Portable;
            else if ( options.mode.compare( QLatin1String( "reference" ), Qt::CaseInsensitive ) == 0 )
                bundleOptions.mode = sicnu::experiment::ReproductionBundleOptions::Mode::Reference;
            else
                return fail( io, "reproduce", "unknown --mode: " + options.mode.toStdString(),
                             kInvalidInput,
                             { .expected = "reference|portable",
                               .actual = options.mode.toStdString() } );
        }
        if ( options.maxBytes >= 0 )
            bundleOptions.portableMaxBytes = options.maxBytes;
        const auto report = exporter.exportRun( options.runId, bundleOptions );
        if ( !report.ok && report.fileCount == 0 )
            return fail( io, "reproduce", "export failed", kExecutionFailure );
        Json::Value data = toJsonValue( report.toJson() );
        return io.finish( report.ok, "reproduce", data,
                          report.ok ? 0 : kExecutionFailure );
    }

    if ( sub == QLatin1String( "validate" ) )
    {
        sicnu::experiment::ReproductionHooks hooks;
        const auto validation = exporter.validateBundle( options.bundleDir, hooks );
        Json::Value data = toJsonValue( validation.toJson() );
        const bool replayable =
            validation.level != sicnu::dataset::ReproductionLevel::Impossible;
        return io.finish( replayable, "reproduce", data,
                          replayable ? 0 : kValidationFailure );
    }

    if ( sub == QLatin1String( "inspect" ) )
    {
        if ( options.runId.isEmpty() )
            return fail( io, "reproduce", "--run is required", kInvalidInput,
                         { .expected = "--run <id>" } );
        const auto run = experimentStore.runById( options.runId );
        if ( !run )
            return fail( io, "reproduce", "run not found", kMissingDependency,
                         { .expected = "an existing run id",
                           .actual = options.runId.toStdString() } );
        // Same library assessment as the MCP surface: dataset/split pins
        // against the store, artifact existence probe, model/algorithm via
        // hooks (unwired here -> unknown, never a fabricated ok).
        sicnu::experiment::ReproductionHooks hooks;
        hooks.artifactAvailable = []( const QString &path, qint64 sizeBytes ) {
            const QFileInfo info( path );
            return info.exists() && ( sizeBytes <= 0 || info.size() == sizeBytes );
        };
        const auto report =
            sicnu::experiment::ReplayReadiness::assess( run.value(), &datasetStore, hooks );
        const auto fingerprint =
            sicnu::experiment::runExecutionFingerprint( run->executionIdentity() );
        const auto equivalent = sicnu::experiment::ReplayReadiness::equivalentRuns(
            experimentStore, fingerprint, options.runId );
        // #R33-T04/WP16: a failed run query is an error, not an empty
        // equivalent set — the report must not claim "first occurrence".
        if ( !equivalent )
            return fail( io, "reproduce", "equivalent run query failed", kExecutionFailure );
        Json::Value data = toJsonValue( report.toJson() );
        data["run_id"] = options.runId.toStdString();
        data["execution_fingerprint"] = fingerprint.toStdString();
        Json::Value equivalentJson( Json::arrayValue );
        for ( const auto &id : equivalent.value() )
            equivalentJson.append( id.toStdString() );
        data["equivalent_runs"] = equivalentJson;
        const bool impossible =
            report.level == sicnu::dataset::ReproductionLevel::Impossible;
        return io.finish( !impossible, "reproduce", data,
                          impossible ? kValidationFailure : 0 );
    }

    if ( sub == QLatin1String( "import" ) )
    {
        // R29-T04 (D4): the offline bundle importer finally has a first-class
        // CLI entry — the engine (dry-run, conflicts, capacity, id policy)
        // has been shipped since #1804 with only the test suite as caller.
        sicnu::experiment::ReproductionBundleImportOptions importOptions;
        importOptions.bundleDir = options.bundleDir;
        importOptions.targetExperimentId = options.experimentId;
        importOptions.keepOriginalRunId = options.keepOriginalRunId;
        importOptions.relocateDataDir = options.relocateDataDir;
        importOptions.overwriteExistingData = options.overwriteData;
        importOptions.dryRun = options.dryRun;
        const sicnu::experiment::ReproductionBundleImporter importer( experimentStore,
                                                                      datasetStore );
        const auto report = importer.importRun( importOptions );
        Json::Value data = toJsonValue( report.toJson() );
        return io.finish( report.ok, "reproduce", data,
                          report.ok ? 0 : kExecutionFailure );
    }

    if ( sub == QLatin1String( "compare" ) )
    {
        const auto comparison = exporter.compareBundleWithRun(
            options.bundleDir, options.runId, options.tolerance );
        Json::Value data = toJsonValue( comparison.toJson() );
        return io.finish( comparison.ok, "reproduce", data,
                          comparison.ok ? 0 : kValidationFailure );
    }

    // Unreachable (the head guard restricts the verb set above) — kept so
    // every path through the dispatcher returns.
    return fail( io, "reproduce", "unknown reproduce subcommand: " + sub.toStdString(),
                 kInvalidInput,
                 { .expected = kReproduceSubcommands, .actual = sub.toStdString() } );
}

} // namespace

int commandDataset( QStringList args, const CliIO &io )
{
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();
    return datasetSubcommand( sub, std::move( args ), io );
}

int commandExperiment( QStringList args, const CliIO &io )
{
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();
    return experimentSubcommand( sub, std::move( args ), io );
}

int commandReproduce( QStringList args, const CliIO &io )
{
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();
    return reproduceSubcommand( sub, std::move( args ), io );
}

} // namespace sicnu::cli
