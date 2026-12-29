// tests/test_gdal_tool_wrapper.cpp — Test GDAL tool wrapper error handling
#include <catch2/catch_test_macros.hpp>

#include "processing/providers/generic_cli/generic_cli_algorithm.h"
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include "qgsexception.h"

#include "processing/providers/gdal_tools/gdal_tool_wrapper.h"
#include "processing/providers/gdal_tools/algorithms/gdal_dem.h"
#include "processing/providers/otb_tools/otb_tool_wrapper.h"
#include <processing/qgsprocessingparameters.h>
#include <qgsapplication.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QJsonArray>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#if defined( _WIN32 )
#include <stdlib.h>
#endif
#if defined( __APPLE__ )
#include <crt_externs.h>
#endif

// Test that MergedChannels mode captures stderr in readAllStandardOutput
TEST_CASE("QProcess MergedChannels captures stderr", "[gdal][tool][error]") {
    // Run a command that writes to stderr and fails
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
#ifdef _WIN32
    proc.start("cmd.exe", {"/c", "echo error message 1>&2 & exit 1"});
#else
    proc.start("bash", {"-c", "echo 'error message' >&2; exit 1"});
#endif

    REQUIRE(proc.waitForStarted(5000));
    proc.waitForFinished(5000);

    // With MergedChannels, stderr should be in readAllStandardOutput
    QByteArray stdoutOutput = proc.readAllStandardOutput();
    QByteArray stderrOutput = proc.readAllStandardError();

    // The error message should be in stdout, not stderr
    CHECK(stdoutOutput.contains("error message"));
    CHECK(stderrOutput.isEmpty()); // stderr is empty because channels are merged
}

// Test that SeparateChannels mode keeps stderr separate
TEST_CASE("QProcess SeparateChannels keeps stderr separate", "[gdal][tool][error]") {
    QProcess proc;
    proc.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef _WIN32
    proc.start("cmd.exe", {"/c", "echo error message 1>&2 & exit 1"});
#else
    proc.start("bash", {"-c", "echo 'error message' >&2; exit 1"});
#endif

    REQUIRE(proc.waitForStarted(5000));
    proc.waitForFinished(5000);

    // With SeparateChannels, stderr should be in readAllStandardError
    QByteArray stdoutOutput = proc.readAllStandardOutput();
    QByteArray stderrOutput = proc.readAllStandardError();

    // The error message should be in stderr
    CHECK(stdoutOutput.isEmpty());
    CHECK(stderrOutput.contains("error message"));
}

TEST_CASE("GenericCliAlgorithm initializes parameters and preview", "[gdal][tool][error]") {
    QJsonObject config;
    config["id"] = "test_custom_gdal";
    config["name"] = "Custom GDAL Tool";
    config["command"] = "gdalinfo";
    QJsonArray params;
    QJsonObject p1;
    p1["name"] = "INPUT";
    p1["type"] = "raster";
    params.append(p1);
    config["parameters"] = params;
    config["args"] = QJsonArray{"-stats", "{INPUT}"};

    GenericCliAlgorithm alg(config, "gdal");
    REQUIRE(alg.name() == "test_custom_gdal");
    REQUIRE(alg.displayName() == "Custom GDAL Tool");

    QgsProcessingContext context;
    QVariantMap inputParams;
    inputParams["INPUT"] = "/tmp/fake_input.tif";
    QString preview = alg.commandLinePreview(inputParams, context);
    CHECK(preview.contains("gdalinfo"));
    CHECK(preview.contains("-stats"));
    CHECK(preview.contains("/tmp/fake_input.tif"));
}

TEST_CASE("GenericCliAlgorithm catches exit failures with QgsProcessingException", "[gdal][tool][error]") {
    QJsonObject config;
    config["id"] = "test_failing_cli";
    config["name"] = "Failing Tool";
    config["command"] = "bash";
    config["args"] = QJsonArray{"-c", "echo 'critical gdal failure' >&2; exit 3"};

    GenericCliAlgorithm alg(config, "gdal");
    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    QVariantMap params;
    bool ok = true;
    bool threw = false;
    QString caughtMessage;
    try {
        alg.run(params, context, &feedback, &ok, {}, false);
    } catch (const QgsProcessingException &e) {
        threw = true;
        caughtMessage = e.what();
    } catch (const std::exception &e) {
        threw = true;
        caughtMessage = QString::fromUtf8(e.what());
    }

    CHECK(threw);
    CHECK(caughtMessage.contains("3"));
}

namespace {
void ensureCliTestApplication()
{
    if ( !QCoreApplication::instance() ) {
        static int argc = 1;
        static char name[] = "cli-output-contracts";
        static char *argv[] = { name, nullptr };
        static auto *application = new QgsApplication( argc, argv, false );
        Q_UNUSED( application );
    }
}
class DiagnosticProbe : public GdalToolWrapper {
public:
    QString name() const override { return QStringLiteral( "diagnostic_probe" ); }
    QString displayName() const override { return name(); }
    QString toolName() const override { return QCoreApplication::applicationFilePath(); }
    void initAlgorithm( const QVariantMap & ) override {}
    QgsProcessingAlgorithm *createInstance() const override { return new DiagnosticProbe; }
    QStringList buildArgs( const QVariantMap &, QgsProcessingContext &, QgsProcessingFeedback * ) override {
        return { QStringLiteral( "--sicnu-intentionally-invalid-option" ) };
    }
};
class OutputProbe : public OtbToolWrapper {
public:
    QString name() const override { return QStringLiteral( "output_probe" ); }
    QString displayName() const override { return name(); }
    QString applicationName() const override {
#ifdef Q_OS_WIN
        return QStringLiteral( "SicnuOutputProbe.exe" );
#else
        return QStringLiteral( "SicnuOutputProbe" );
#endif
    }
    void initAlgorithm( const QVariantMap & ) override {
        addParameter( new QgsProcessingParameterFileDestination( QStringLiteral( "OUTPUT" ), QStringLiteral( "Output" ) ) );
    }
    QgsProcessingAlgorithm *createInstance() const override { return new OutputProbe; }
    QStringList buildArgs( const QVariantMap &, QgsProcessingContext &, QgsProcessingFeedback * ) override {
        return { QStringLiteral( "--help" ) };
    }
};
class GenericOutputProbe : public GenericCliAlgorithm {
public:
    using GenericCliAlgorithm::GenericCliAlgorithm;
    using GenericCliAlgorithm::initAlgorithm;
    using GenericCliAlgorithm::processAlgorithm;
};
struct CliEnvironment {
    QByteArray key, previous;
    bool existed;
    CliEnvironment( const QByteArray &name, const QByteArray &value )
        : key( name ), previous( qgetenv( name.constData() ) ), existed( qEnvironmentVariableIsSet( name.constData() ) ) {
        qputenv( key.constData(), value );
    }
    ~CliEnvironment() {
        if ( existed ) qputenv( key.constData(), previous );
        else qunsetenv( key.constData() );
    }
};

// Re-exec contract, argv after the program path (#2714, #2715):
//   --sicnu-gdal-wrapper-fake <argv-log> <input> <output>
// Only the output entry equals the FileDestination, so staging may replace
// that entry and no other. The input entry contains the destination as a
// proper substring; the child copies it unchanged into the log, writes
// kGdalFakeToolPayload to the output entry, and prints stdout so a published
// file is not mistaken for a stale stdout result.
constexpr char kGdalFakeToolSentinel[] = "--sicnu-gdal-wrapper-fake";
constexpr char kGdalFakeToolPayload[] = "tool-bytes";

bool writeExact( const QString &path, const QByteArray &bytes )
{
    QFile file( path );
    if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        return false;
    const bool wrote = file.write( bytes ) == bytes.size();
    file.flush();
    file.close();
    return wrote;
}

#if defined( _WIN32 )
bool isWideSentinel( const wchar_t *arg )
{
    if ( !arg )
        return false;
    const char *sentinel = kGdalFakeToolSentinel;
    for ( ; *sentinel; ++sentinel, ++arg )
    {
        if ( *arg != static_cast<wchar_t>( *sentinel ) )
            return false;
    }
    return *arg == L'\0';
}
#else
bool loadPosixArguments( std::vector<std::string> *args )
{
#if defined( __APPLE__ )
    char **argv = *_NSGetArgv();
    const int argc = *_NSGetArgc();
    if ( !argv || argc < 0 )
        return false;
    args->reserve( static_cast<std::size_t>( argc ) );
    for ( int i = 0; i < argc; ++i )
        args->emplace_back( argv[i] ? argv[i] : "" );
    return true;
#else
    FILE *file = std::fopen( "/proc/self/cmdline", "rb" );
    if ( !file )
        return false;
    std::string data;
    char buffer[1024];
    for ( ;; )
    {
        const std::size_t n = std::fread( buffer, 1, sizeof buffer, file );
        if ( n == 0 )
            break;
        data.append( buffer, n );
    }
    std::fclose( file );
    std::size_t start = 0;
    for ( std::size_t i = 0; i < data.size(); ++i )
    {
        if ( data[i] != '\0' )
            continue;
        args->emplace_back( data.data() + start, i - start );
        start = i + 1;
    }
    return !args->empty();
#endif
}
#endif

// Runs before main. A child re-exec used as the fake GDAL tool exits here,
// before Catch2. The test process itself does not carry the sentinel.
void serveGdalWrapperFakeToolIfRequested()
{
#if defined( _WIN32 )
    const int argc = __argc;
    wchar_t **argv = __wargv;
    if ( argc < 5 || !argv || !isWideSentinel( argv[1] ) )
        return;
#else
    std::vector<std::string> args;
    if ( !loadPosixArguments( &args ) || args.size() < 5 || args[1] != kGdalFakeToolSentinel )
        return;
#endif
    try
    {
#if defined( _WIN32 )
        if ( argv[2] && argv[3] )
            writeExact( QString::fromWCharArray( argv[2] ), QString::fromWCharArray( argv[3] ).toUtf8() );
        if ( argv[4] )
            writeExact( QString::fromWCharArray( argv[4] ), QByteArray( kGdalFakeToolPayload ) );
#else
        writeExact( QString::fromLocal8Bit( args[2].c_str() ),
                    QByteArray( args[3].data(), static_cast<qsizetype>( args[3].size() ) ) );
        writeExact( QString::fromLocal8Bit( args[4].c_str() ), QByteArray( kGdalFakeToolPayload ) );
#endif
        std::fputs( "stdout-noise\n", stdout );
        std::fflush( stdout );
    }
    catch ( ... )
    {
        // Sentinel already matched: still exit below so Catch2 cannot start.
    }
    // _Exit skips destructors, so the writes above are flushed first.
    // Falling through into Catch2 would re-run the suite as the fake tool.
    std::_Exit( 0 );
}

struct GdalWrapperFakeToolHook
{
    GdalWrapperFakeToolHook() { serveGdalWrapperFakeToolIfRequested(); }
};
const GdalWrapperFakeToolHook gdalWrapperFakeToolHook;

class StagedFileProbe : public GdalToolWrapper {
public:
    QString inputPath;
    QString argvLogPath;
    QString name() const override { return QStringLiteral( "staged_file_probe" ); }
    QString displayName() const override { return name(); }
    QString toolName() const override { return QCoreApplication::applicationFilePath(); }
    void initAlgorithm( const QVariantMap & ) override
    {
        addParameter( new QgsProcessingParameterFileDestination( QStringLiteral( "OUTPUT" ), QStringLiteral( "Output" ) ) );
    }
    QgsProcessingAlgorithm *createInstance() const override { return new StagedFileProbe; }
    QStringList buildArgs( const QVariantMap &parameters, QgsProcessingContext &, QgsProcessingFeedback * ) override
    {
        return { QString::fromLatin1( kGdalFakeToolSentinel ), argvLogPath, inputPath,
                 parameters.value( QStringLiteral( "OUTPUT" ) ).toString() };
    }
};
}

TEST_CASE( "GDAL wrapper preserves the child exit code and streamed diagnostic", "[gdal][wrapper-diagnostic]" )
{
    ensureCliTestApplication();
    DiagnosticProbe algorithm;
    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    const auto args = algorithm.buildArgs( {}, context, &feedback );
    QProcess control;
    control.start( QCoreApplication::applicationFilePath(), args );
    REQUIRE( control.waitForStarted() );
    REQUIRE( control.waitForFinished() );
    REQUIRE( control.exitStatus() == QProcess::NormalExit );
    REQUIRE( control.exitCode() != 0 );
    QString message;
    try { algorithm.processAlgorithm( {}, context, &feedback ); }
    catch ( const QgsProcessingException &error ) { message = error.what(); }
    CHECK( message.contains( QString::number( control.exitCode() ) ) );
    CHECK( message.contains( QStringLiteral( "--sicnu-intentionally-invalid-option" ) ) );
}

namespace {
class OtbRunnerProbe : public OtbToolWrapper {
public:
    using OtbToolWrapper::runOtbApplication;
    QString name() const override { return QStringLiteral( "otb_runner_probe" ); }
    QString displayName() const override { return name(); }
    QString applicationName() const override { return name(); }
    void initAlgorithm( const QVariantMap & ) override {}
    QgsProcessingAlgorithm *createInstance() const override { return new OtbRunnerProbe; }
    QStringList buildArgs( const QVariantMap &, QgsProcessingContext &, QgsProcessingFeedback * ) override {
        return {};
    }
};
class CapturingFeedback final : public QgsProcessingFeedback {
public:
    QString errors;
    void reportError( const QString &error, bool fatalError = false ) override {
        QgsProcessingFeedback::reportError( error, fatalError );
        errors += error + QLatin1Char( '\n' );
    }
};
}

TEST_CASE( "OTB wrapper failure diagnostics retain streamed tool output", "[gdal][otb][wrapper-diagnostic]" )
{
    ensureCliTestApplication();
    OtbRunnerProbe algorithm;
    CapturingFeedback feedback;
#ifdef Q_OS_WIN
    const QString program = QStringLiteral( "cmd.exe" );
    const QStringList args{ QStringLiteral( "/c" ),
                            QStringLiteral( "echo otb diagnostic 1>&2 & exit /b 7" ) };
#else
    const QString program = QStringLiteral( "/bin/bash" );
    const QStringList args{ QStringLiteral( "-c" ),
                            QStringLiteral( "echo 'otb diagnostic' >&2; exit 7" ) };
#endif
    REQUIRE_FALSE( algorithm.runOtbApplication( program, args, &feedback ) );
    CHECK( feedback.errors.contains( QStringLiteral( "exit code 7" ) ) );
    CHECK( feedback.errors.contains( QStringLiteral( "otb diagnostic" ) ) );
}

TEST_CASE( "CLI wrappers reject a sidecar when the declared output is missing", "[gdal][output-sidecar]" )
{
    ensureCliTestApplication();
    QTemporaryDir temporary;
    REQUIRE( temporary.isValid() );
    OutputProbe otb;
    otb.initAlgorithm( {} );
    // The same test executable acts as a successful CLI by displaying help.
    // It never executes tests or generates the declared output.
    const QString child = temporary.filePath( QStringLiteral( "otbcli_" ) + otb.applicationName() );
    REQUIRE( QFile::copy( QCoreApplication::applicationFilePath(), child ) );
    REQUIRE( QFile::setPermissions( child, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther ) );
    CliEnvironment otbPath( "SICNU_OTB_PATH", temporary.path().toUtf8() );
    CliEnvironment executablePath( "PATH", QFileInfo( QCoreApplication::applicationFilePath() ).absolutePath().toUtf8()
        + QDir::listSeparator().toLatin1() + qgetenv( "PATH" ) );
    QProcess control;
    control.start( child, { QStringLiteral( "--help" ) } );
    REQUIRE( control.waitForStarted() );
    REQUIRE( control.waitForFinished() );
    REQUIRE( control.exitStatus() == QProcess::NormalExit );
    REQUIRE( control.exitCode() == 0 );
    const QString output = temporary.filePath( QStringLiteral( "result.shp" ) );
    QFile sidecar( output + QStringLiteral( ".xml" ) );
    REQUIRE( sidecar.open( QIODevice::WriteOnly ) );
    sidecar.close();
    QJsonObject config;
    config["id"] = "generic_output_probe";
    config["name"] = "Output probe";
    config["command"] = QCoreApplication::applicationFilePath();
    config["args"] = QJsonArray{ "--help" };
    config["parameters"] = QJsonArray{ QJsonObject{ { "name", "OUTPUT" }, { "type", "output_vector" } } };
    GenericOutputProbe generic( config, QStringLiteral( "test" ) );
    generic.initAlgorithm( {} );
    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    const QVariantMap params{ { QStringLiteral( "OUTPUT" ), output } };
    REQUIRE_FALSE( QFileInfo::exists( output ) );
    QString genericError, otbError;
    try { generic.processAlgorithm( params, context, &feedback ); }
    catch ( const QgsProcessingException &error ) { genericError = error.what(); }
    try { otb.processAlgorithm( params, context, &feedback ); }
    catch ( const QgsProcessingException &error ) { otbError = error.what(); }
    CHECK( genericError.contains( output ) );
    CHECK( otbError.contains( output ) );
    QFile mainOutput( output );
    REQUIRE( mainOutput.open( QIODevice::WriteOnly ) );
    mainOutput.close();
    CHECK( generic.processAlgorithm( params, context, &feedback ).value( QStringLiteral( "OUTPUT" ) ).toString() == output );
    CHECK( otb.processAlgorithm( params, context, &feedback ).value( QStringLiteral( "OUTPUT" ) ).toString() == output );
}

TEST_CASE( "GDAL wrapper keeps a published staged FileDestination and rewrites only an exact output argument",
           "[gdal][wrapper-staging]" )
{
    // #2714: gdal2xyz / gdalbuildvrt publish a staged FileDestination, then the
    // result loop deleted it (merged stdout is non-empty, so the stale-file
    // branch ran). #2715: an input path that merely contains the destination
    // was rewritten too. The fake tool is this executable; it does not run GDAL.
    ensureCliTestApplication();
    QTemporaryDir temporary;
    REQUIRE( temporary.isValid() );
    const QString output = temporary.filePath( QStringLiteral( "result.xyz" ) );
    const QString input = output + QStringLiteral( ".source" );
    const QString argvLog = temporary.filePath( QStringLiteral( "argv-input.bin" ) );
    REQUIRE( input.contains( output ) );
    REQUIRE( input != output );

    StagedFileProbe algorithm;
    algorithm.inputPath = input;
    algorithm.argvLogPath = argvLog;
    algorithm.initAlgorithm( {} );
    QgsProcessingContext context;
    QgsProcessingFeedback feedback;
    const QVariantMap params{ { QStringLiteral( "OUTPUT" ), output } };
    QVariantMap results;
    try
    {
        results = algorithm.processAlgorithm( params, context, &feedback );
    }
    catch ( const QgsProcessingException &error )
    {
        FAIL( error.what().toStdString() );
    }

    CHECK( results.value( QStringLiteral( "OUTPUT" ) ).toString() == output );
    QFile published( output );
    REQUIRE( published.open( QIODevice::ReadOnly ) );
    CHECK( published.readAll() == QByteArray( kGdalFakeToolPayload ) );

    QFile log( argvLog );
    REQUIRE( log.open( QIODevice::ReadOnly ) );
    const QByteArray recorded = log.readAll();
#if defined( Q_OS_WIN )
    CHECK( recorded == input.toUtf8() );
#else
    CHECK( recorded == input.toLocal8Bit() );
#endif
}

// ---------------------------------------------------------------------------
// EN-08-F12 (wave-2 R11, behavioural twin of the r11 pin): gdal_dem refuses
// a non-positive / non-numeric SCALE and ZFACTOR instead of silently
// dropping the flag, and the advertised parameter minimum says so.
// ---------------------------------------------------------------------------

class TestableGdalDem : public GdalDemAlgorithm {
public:
    TestableGdalDem() { initAlgorithm(); }
    QStringList args(const QVariantMap &parameters)
    {
        QgsProcessingContext context;
        return buildArgs(parameters, context, nullptr);
    }
};

TEST_CASE("EN-08-F12: gdal_dem refuses non-positive SCALE/ZFACTOR and advertises a positive minimum",
          "[gdal][wrapper][w2][EN-08-F12]")
{
    TestableGdalDem dem;
    for (const QString &key : {QStringLiteral("SCALE"), QStringLiteral("ZFACTOR")}) {
        for (const QVariant &bad : {QVariant(0.0), QVariant(-1.0), QVariant("abc")}) {
            QVariantMap parameters;
            parameters.insert(key, bad);
            REQUIRE_THROWS_AS(dem.args(parameters), QgsProcessingException);
        }
        const auto *number = dynamic_cast<const QgsProcessingParameterNumber *>(dem.parameterDefinition(key));
        REQUIRE(number != nullptr);
        REQUIRE(number->minimum() > 0.0);
    }
}
