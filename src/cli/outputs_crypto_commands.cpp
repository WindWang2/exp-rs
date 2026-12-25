// outputs_crypto_commands.cpp — `outputs pack` / `outputs unpack`
// (outputs encryption track, GOAL 04 / WP-B). Exit codes follow ADR 0211's
// published table (see DECISIONS D-6 in the track planning notes):
//   usage / missing argument / unreadable input   → 6 INVALID_INPUT
//   wrong password / tampered vault / backend io  → 3 EXECUTION_FAILURE
//   cipher backend (system openssl) unavailable   → 5 MISSING_DEPENDENCY
//   unpack ok but restored manifest chain fails   → 2 VALIDATION_FAILURE
// The password never appears in argv: SICNU_EXPORT_VAULT_PASSWORD or an
// echo-disabled terminal prompt, nothing else (gate 5).
#include "cli_commands.h"
#include "outputs_crypto_commands.h"

#include "processing/framework/export_archive.h"

#include <exprs/exit_codes.h>

#include <json/json.h>

#include <QFileInfo>
#include <QString>

#include <cstdlib>
#include <cstring>
#include <string>

namespace exprs_ns = exprs;

#if defined( _WIN32 )
#include <conio.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace sicnu::cli
{

namespace
{

constexpr const char *kUsagePack =
    "outputs pack <dir> --out=<vault> [--iterations=N]";
constexpr const char *kUsageUnpack =
    "outputs unpack <vault> --dest=<dir>";
constexpr const char *kPasswordEnv = "SICNU_EXPORT_VAULT_PASSWORD";

QString argValue( const QStringList &args, const QString &key, bool *found = nullptr )
{
    for ( const QString &arg : args )
    {
        if ( arg.startsWith( key + QLatin1Char( '=' ) ) )
        {
            if ( found )
                *found = true;
            return arg.mid( key.size() + 1 );
        }
    }
    if ( found )
        *found = false;
    return QString();
}

bool takeFlag( QStringList &args, const QString &name )
{
    if ( !args.contains( name ) )
        return false;
    args.removeAll( name );
    return true;
}

int invalidUsage( const CliIO &io, const QString &sub, const QString &usage, const QString &reason )
{
    CliErrorDetails details;
    details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    details.expected = "usage: " + usage.toStdString();
    details.actual = reason.toStdString();
    details.hint = details.expected;
    return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                      reason.isEmpty()
                          ? QStringLiteral( "invalid arguments for outputs %1" ).arg( sub ).toStdString()
                          : reason.toStdString(),
                      &details );
}

/// Maps a container failure onto the ADR 0211 table (D-6).
int exitCodeForVaultError( sicnu::outputs::VaultError error )
{
    using sicnu::outputs::VaultError;
    switch ( error )
    {
        case VaultError::BackendUnavailable:
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::MissingDependency );
        case VaultError::AuthFailed:
        case VaultError::IoError:
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::ExecutionFailure );
        case VaultError::None:
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok );
        case VaultError::BadFormat:
        case VaultError::UnsupportedVersion:
        case VaultError::BadHeader:
        case VaultError::NameUnsafe:
        case VaultError::TooLarge:
        default:
            return exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
    }
}

int vaultFailure( const CliIO &io, const sicnu::outputs::ExportArchiveResult &result )
{
    CliErrorDetails details;
    details.exitCode = exitCodeForVaultError( result.error );
    details.actual = result.message;
    details.hint = result.error == sicnu::outputs::VaultError::BackendUnavailable
                       ? "install the system openssl tool or link an in-process crypto backend"
                       : "";
    return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                      result.message.empty() ? std::string( vaultErrorToString( result.error ) )
                                             : result.message,
                      &details );
}

/// Best-effort wipe of a std::string holding password bytes.
void secureWipeString( std::string &text )
{
    sicnu::outputs::secureZero( text.data(), text.size() );
    text.clear();
}

/// Reads one password line with echo disabled; @p prompt is written to
/// stderr first. Returns false when stdin cannot serve a prompt.
bool promptLine( const char *prompt, std::string *out )
{
#if defined( _WIN32 )
    fputs( prompt, stderr );
    std::string line;
    for ( ;; )
    {
        const int ch = _getch();
        if ( ch == '\r' || ch == '\n' )
            break;
        if ( ch == 3 || ch == 27 )
            return false; // Ctrl-C / Esc
        if ( ch == '\b' )
        {
            if ( !line.empty() )
                line.pop_back();
            continue;
        }
        line.push_back( static_cast<char>( ch ) );
    }
    fputc( '\n', stderr );
    *out = std::move( line );
    return true;
#else
    termios original{};
    if ( tcgetattr( STDIN_FILENO, &original ) != 0 )
        return false;
    termios noEcho = original;
    noEcho.c_lflag &= ~ECHO;
    if ( tcsetattr( STDIN_FILENO, TCSANOW, &noEcho ) != 0 )
        return false;
    fputs( prompt, stderr );
    std::string line;
    int ch = 0;
    while ( ( ch = fgetc( stdin ) ) != EOF && ch != '\n' )
        line.push_back( static_cast<char>( ch ) );
    tcsetattr( STDIN_FILENO, TCSANOW, &original );
    fputc( '\n', stderr );
    if ( ch == EOF && line.empty() )
        return false;
    *out = std::move( line );
    return true;
#endif
}

/// Password sourcing (DECISIONS D-12): environment variable first, then an
/// interactive prompt when pack (confirm) / unpack (single). Returns the
/// exit code for the failure path (0 on success).
int obtainPassword( const CliIO &io, bool confirm, std::string *password )
{
    const char *fromEnv = std::getenv( kPasswordEnv );
    if ( fromEnv != nullptr && fromEnv[0] != '\0' )
    {
        *password = fromEnv;
        return 0;
    }
#if defined( _WIN32 )
    const bool interactive = true; // _getch works on a console regardless
#else
    const bool interactive = isatty( fileno( stdin ) ) != 0;
#endif
    if ( !interactive )
    {
        CliErrorDetails details;
        details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput );
        details.expected = std::string( "password via env " ) + kPasswordEnv +
                           " or an interactive terminal";
        details.actual = "stdin is not a terminal and no password environment was set";
        details.hint = details.expected;
        return io.finish( false, "outputs", Json::Value( Json::nullValue ), details.exitCode, {},
                          std::string( "vault password required" ), &details );
    }
    std::string first;
    if ( confirm )
    {
        if ( !promptLine( "Set vault password: ", &first ) )
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              std::string( "password prompt failed" ), nullptr );
        std::string second;
        if ( !promptLine( "Confirm vault password: ", &second ) )
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              std::string( "password prompt failed" ), nullptr );
        if ( first != second )
        {
            secureWipeString( second );
            secureWipeString( first );
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              std::string( "passwords do not match" ), nullptr );
        }
        secureWipeString( second );
    }
    else
    {
        if ( !promptLine( "Vault password: ", &first ) )
            return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                              exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                              std::string( "password prompt failed" ), nullptr );
    }
    // An empty password would produce a vault anyone can open — the GUI
    // already refuses it; the CLI refuses it here too.
    if ( first.empty() )
        return io.finish( false, "outputs", Json::Value( Json::nullValue ),
                          exprs_ns::exitCodeValue( exprs_ns::ExitCode::InvalidInput ), {},
                          std::string( "vault password must not be empty" ), nullptr );
    *password = std::move( first );
    return 0;
}

int runPack( const CliIO &io, QStringList args )
{
    const bool outFound = [&] {
        bool found = false;
        argValue( args, "--out", &found );
        return found;
    }();
    if ( args.isEmpty() || !outFound )
        return invalidUsage( io, QStringLiteral( "pack" ), QLatin1String( kUsagePack ),
                             args.isEmpty() ? QStringLiteral( "missing source directory" )
                                            : QStringLiteral( "missing --out=<vault>" ) );
    const QString dir = args.takeFirst();
    const QString vaultPath = argValue( args, "--out" );
    bool iterationsFound = false;
    const QString iterationsText = argValue( args, "--iterations", &iterationsFound );

    QFileInfo sourceInfo( dir );
    if ( !sourceInfo.isDir() )
        return invalidUsage( io, QStringLiteral( "pack" ), QLatin1String( kUsagePack ),
                             QStringLiteral( "source directory does not exist: %1" ).arg( dir ) );
    if ( QFileInfo::exists( vaultPath ) )
        return invalidUsage( io, QStringLiteral( "pack" ), QLatin1String( kUsagePack ),
                             QStringLiteral( "vault path already exists: %1" ).arg( vaultPath ) );

    sicnu::outputs::VaultOptions options;
    if ( iterationsFound )
    {
        bool ok = false;
        const qlonglong parsed = iterationsText.toLongLong( &ok );
        if ( !ok || parsed <= 0 || parsed > 100000000 )
            return invalidUsage( io, QStringLiteral( "pack" ), QLatin1String( kUsagePack ),
                                 QStringLiteral( "--iterations must be 1..100000000" ) );
        options.iterations = static_cast<uint32_t>( parsed );
    }

    std::string password;
    if ( const int passwordExit = obtainPassword( io, /*confirm=*/true, &password ); passwordExit != 0 )
        return passwordExit;

    const sicnu::outputs::ExportArchiveResult result =
        sicnu::outputs::ExportArchive::packDirectory( dir.toStdString(), vaultPath.toStdString(),
                                                      password, options );
    secureWipeString( password );
    if ( !result.ok )
        return vaultFailure( io, result );

    Json::Value data( Json::objectValue );
    data["vault"] = vaultPath.toStdString();
    data["source"] = dir.toStdString();
    data["entries"] = static_cast<Json::Int64>( result.entryCount );
    data["bytes"] = static_cast<Json::Int64>( result.totalBytes );
    if ( !result.message.empty() )
        data["note"] = result.message;
    return io.finish( true, "outputs", data, exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
}

int runUnpack( const CliIO &io, QStringList args )
{
    const bool destFound = [&] {
        bool found = false;
        argValue( args, "--dest", &found );
        return found;
    }();
    if ( args.isEmpty() || !destFound )
        return invalidUsage( io, QStringLiteral( "unpack" ), QLatin1String( kUsageUnpack ),
                             args.isEmpty() ? QStringLiteral( "missing vault path" )
                                            : QStringLiteral( "missing --dest=<dir>" ) );
    const QString vaultPath = args.takeFirst();
    const QString destDir = argValue( args, "--dest" );
    if ( !QFileInfo::exists( vaultPath ) )
        return invalidUsage( io, QStringLiteral( "unpack" ), QLatin1String( kUsageUnpack ),
                             QStringLiteral( "vault does not exist: %1" ).arg( vaultPath ) );

    std::string password;
    if ( const int passwordExit = obtainPassword( io, /*confirm=*/false, &password ); passwordExit != 0 )
        return passwordExit;

    const sicnu::outputs::ExportArchiveResult result =
        sicnu::outputs::ExportArchive::unpackDirectory( vaultPath.toStdString(),
                                                        destDir.toStdString(), password );
    secureWipeString( password );
    if ( !result.ok )
        return vaultFailure( io, result );

    Json::Value data( Json::objectValue );
    data["vault"] = vaultPath.toStdString();
    data["dest"] = destDir.toStdString();
    data["entries"] = static_cast<Json::Int64>( result.entryCount );
    data["bytes"] = static_cast<Json::Int64>( result.totalBytes );
    data["manifestChecked"] = result.manifestChecked;
    data["manifestVerdict"] = result.manifestVerdict;

    // unpack delivered the vault bytes; a failing restored-manifest chain
    // means the SOURCE tree was inconsistent — validation failure, exit 2,
    // mirroring `outputs verify`'s tampered verdict.
    if ( result.manifestChecked && result.manifestVerdict != "ok" )
    {
        CliErrorDetails details;
        details.exitCode = exprs_ns::exitCodeValue( exprs_ns::ExitCode::ValidationFailure );
        details.actual = result.manifestVerdict;
        details.hint = "compare against the original manifest; the vault bytes authenticated fine";
        return io.finish( false, "outputs", data, details.exitCode, {},
                          "restored manifest chain failed: " + result.manifestVerdict, &details );
    }
    return io.finish( true, "outputs", data, exprs_ns::exitCodeValue( exprs_ns::ExitCode::Ok ), {} );
}

} // namespace

int commandOutputsCrypto( const QString &sub, QStringList args, const CliIO &io )
{
    takeFlag( args, QStringLiteral( "--json" ) );
    takeFlag( args, QStringLiteral( "--json-lines" ) );
    takeFlag( args, QStringLiteral( "--quiet" ) );
    takeFlag( args, QStringLiteral( "--progress-json" ) );
    if ( sub == QLatin1String( "pack" ) )
        return runPack( io, std::move( args ) );
    if ( sub == QLatin1String( "unpack" ) )
        return runUnpack( io, std::move( args ) );
    return invalidUsage( io, sub.isEmpty() ? QStringLiteral( "<pack|unpack>" ) : sub,
                         QLatin1String( "<pack|unpack>" ),
                         sub.isEmpty() ? QStringLiteral( "missing subcommand (pack|unpack)" )
                                       : QStringLiteral( "unknown outputs subcommand: %1" ).arg( sub ) );
}

} // namespace sicnu::cli

// ── Test-only shim (DECISIONS D-5) ─────────────────────────────────────────
// The REAL sicnu_geo_rs_cli dispatch lives in cli_commands.cpp — owned by
// open PR #2863, unwritable in this track. Until that wiring lands, the
// cli_outputs_crypto_shim test executable compiles THIS file with the macro
// below and exercises the exact same command entry point + envelope + exit
// codes in a subprocess (tests/cli_outputs_crypto.py).
#ifdef SICNU_CLI_CRYPTO_SHIM

#include <exprs/version.h>

#include <iostream>

namespace sicnu::cli
{

// Minimal CliIO implementation mirroring the published envelope (the real
// definitions live in cli_commands.cpp, which the shim must not link).
void CliIO::reportProgress( int stepIndex, int totalSteps, double stepProgress,
                            const std::string &message ) const
{
    if ( quiet || !progressJson )
        return;
    Json::Value record( Json::objectValue );
    record["type"] = "progress";
    record["step"] = stepIndex;
    record["totalSteps"] = totalSteps;
    record["progress"] = stepProgress;
    record["message"] = message;
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    std::cerr << Json::writeString( builder, record ) << "\n";
}

void CliIO::reportLog( const std::string &level, const std::string &message ) const
{
    if ( quiet )
        return;
    if ( json || jsonLines || progressJson )
    {
        Json::Value record( Json::objectValue );
        record["type"] = "log";
        record["level"] = level;
        record["message"] = message;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cerr << Json::writeString( builder, record ) << "\n";
        return;
    }
    std::cerr << "[" << level << "] " << message << "\n";
}

int CliIO::finish( bool ok, const std::string &command, Json::Value data, int exitCode,
                   const Json::Value &diagnostics, const std::string &errorMessage,
                   const CliErrorDetails *errorDetails ) const
{
    if ( json || jsonLines )
    {
        Json::Value envelope( Json::objectValue );
        envelope["ok"] = ok;
        envelope["command"] = command;
        if ( !errorMessage.empty() )
            envelope["error"] = errorMessage;
        envelope["data"] = data;
        if ( !diagnostics.isNull() )
            envelope["diagnostics"] = diagnostics;
        if ( errorDetails )
            envelope["error_details"] = errorDetails->toJson();
        envelope["api_version"] = std::string( EXP_RS_PLUGIN_API_VERSION );
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::cout << Json::writeString( builder, envelope ) << "\n";
    }
    else if ( !ok && !errorMessage.empty() )
    {
        if ( !errorDetails )
        {
            std::cerr << errorMessage << "\n";
        }
        else
        {
            std::string line = "[" + errorDetails->codeToken() + "] " + errorMessage;
            if ( !errorDetails->expected.empty() )
                line += "; expected: " + errorDetails->expected;
            if ( !errorDetails->actual.empty() )
                line += "; actual: " + errorDetails->actual;
            if ( !errorDetails->hint.empty() )
                line += "; hint: " + errorDetails->hint;
            std::cerr << line << "\n";
        }
    }
    return exitCode;
}

} // namespace sicnu::cli

#include <QFileInfo>

int main( int argc, char **argv )
{
    if ( argc < 2 )
    {
        std::cerr << "usage: cli_outputs_crypto_shim <pack|unpack> [args...]" << std::endl;
        return 6;
    }
    sicnu::cli::CliIO io;
    QStringList args;
    // argv[1] is the subcommand — it joins the list and commandOutputsCrypto
    // takes it from the front (the loop previously started at 2 and the sub
    // slot swallowed the first real argument).
    for ( int i = 1; i < argc; ++i )
        args << QString::fromLocal8Bit( argv[i] );
    io.json = sicnu::cli::takeGlobalFlag( args, QStringLiteral( "--json" ) );
    io.jsonLines = sicnu::cli::takeGlobalFlag( args, QStringLiteral( "--json-lines" ) );
    io.quiet = sicnu::cli::takeGlobalFlag( args, QStringLiteral( "--quiet" ) );
    io.progressJson = sicnu::cli::takeGlobalFlag( args, QStringLiteral( "--progress-json" ) );
    if ( io.jsonLines )
        io.json = true;
    // hoist the sub BEFORE the move: argument evaluation order is
    // unspecified, and move-constructing the list parameter first would
    // leave takeFirst() staring at an empty list
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();
    return sicnu::cli::commandOutputsCrypto( sub, std::move( args ), io );
}

#endif // SICNU_CLI_CRYPTO_SHIM
